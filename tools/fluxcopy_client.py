#!/usr/bin/env python3
"""
Cliente de prueba y referencia para el protocolo binario FLX1 de FluxCopy.
Sin dependencias externas (solo librería estándar de Python 3).

Ejemplos:
  python3 tools/fluxcopy_client.py --adb roots
  adb forward tcp:39876 tcp:39876
  python3 tools/fluxcopy_client.py --host 127.0.0.1 roots
  python3 tools/fluxcopy_client.py --host 127.0.0.1 scan /storage/emulated/0/DCIM
  python3 tools/fluxcopy_client.py --host 127.0.0.1 pull /storage/emulated/0/DCIM/Camera/foto.jpg ./foto.jpg
  python3 tools/fluxcopy_client.py --host 127.0.0.1 push ./video.mp4 /storage/emulated/0/Download/video.mp4
  python3 tools/fluxcopy_client.py --host 192.168.1.50 --pin 123456 metrics
"""

import argparse
import os
import socket
import struct
import subprocess
import time
from concurrent.futures import ThreadPoolExecutor, as_completed

MAGIC = b"FLX1"
VERSION = 1

OP_PING = 0x01
OP_LIST_ROOTS = 0x02
OP_SCAN_TREE = 0x03
OP_STAT = 0x04
OP_MKDIR = 0x05
OP_PARTIAL_HASH = 0x08
OP_PULL_FILE = 0x10
OP_PUSH_FILE = 0x11
OP_PULL_BATCH = 0x12
OP_PUSH_BATCH = 0x13
OP_DEVICE_METRICS = 0x22

STATUS_OK = 0x00
STATUS_READY_FOR_DATA = 0xFE

P1 = 0x9E3779B185EBCA87
P2 = 0xC2B2AE3D27D4EB4F
P3 = 0x165667B19E3779F9
P4 = 0x85EBCA77C2B2AE63
P5 = 0x27D4EB2F165667C5
M64 = 0xFFFFFFFFFFFFFFFF


class XxHash64:
    @staticmethod
    def _rotl(x: int, r: int) -> int:
        return ((x << r) | (x >> (64 - r))) & M64

    @classmethod
    def _round(cls, acc: int, inp: int) -> int:
        acc = (acc + inp * P2) & M64
        acc = cls._rotl(acc, 31)
        return (acc * P1) & M64

    @classmethod
    def _merge(cls, acc: int, val: int) -> int:
        val = cls._round(0, val)
        acc ^= val
        return (acc * P1 + P4) & M64

    def __init__(self, seed: int = 0):
        self.seed = seed & M64
        self.v1 = (self.seed + P1 + P2) & M64
        self.v2 = (self.seed + P2) & M64
        self.v3 = self.seed
        self.v4 = (self.seed - P1) & M64
        self.total_len = 0
        self.buf = bytearray()

    def update(self, data: bytes):
        if not data:
            return
        self.total_len += len(data)
        self.buf.extend(data)
        pos = 0
        limit = len(self.buf) - 32
        with memoryview(self.buf) as mv:
            while pos <= limit:
                l1, l2, l3, l4 = struct.unpack_from("<QQQQ", mv, pos)
                self.v1 = self._round(self.v1, l1)
                self.v2 = self._round(self.v2, l2)
                self.v3 = self._round(self.v3, l3)
                self.v4 = self._round(self.v4, l4)
                pos += 32
        if pos > 0:
            del self.buf[:pos]

    def digest_int64(self) -> int:
        if self.total_len >= 32:
            h = (
                self._rotl(self.v1, 1)
                + self._rotl(self.v2, 7)
                + self._rotl(self.v3, 12)
                + self._rotl(self.v4, 18)
            ) & M64
            h = self._merge(h, self.v1)
            h = self._merge(h, self.v2)
            h = self._merge(h, self.v3)
            h = self._merge(h, self.v4)
        else:
            h = (self.seed + P5) & M64

        h = (h + self.total_len) & M64
        pos = 0
        n = len(self.buf)
        while pos + 8 <= n:
            k1 = self._round(0, int.from_bytes(self.buf[pos:pos + 8], "little"))
            h ^= k1
            h = (self._rotl(h, 27) * P1 + P4) & M64
            pos += 8
        while pos + 4 <= n:
            h ^= (int.from_bytes(self.buf[pos:pos + 4], "little") * P1) & M64
            h = (self._rotl(h, 23) * P2 + P3) & M64
            pos += 4
        while pos < n:
            h ^= (self.buf[pos] * P5) & M64
            h = (self._rotl(h, 11) * P1) & M64
            pos += 1

        h ^= (h >> 33)
        h = (h * P2) & M64
        h ^= (h >> 29)
        h = (h * P3) & M64
        h ^= (h >> 32)
        return h - 0x10000000000000000 if h >= 0x8000000000000000 else h


def recv_exact(sock: socket.socket, n: int) -> bytes:
    out = bytearray()
    while len(out) < n:
        chunk = sock.recv(n - len(out))
        if not chunk:
            raise EOFError("Conexión cerrada por el teléfono")
        out.extend(chunk)
    return bytes(out)


def pack_str16(s: str) -> bytes:
    b = s.encode("utf-8")
    return struct.pack(">H", len(b)) + b


class FluxCopyClient:
    def __init__(self, host: str, port: int, pin: str = "", role: int = 1, client_name: str = "FluxCopyCLI"):
        self.host = host
        self.port = port
        self.pin = pin
        self.role = role
        self.client_name = client_name
        self.req_id = 0
        self.sock = socket.create_connection((host, port), timeout=15)
        self.sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self.io_buffer_bytes = 1024 * 1024
        self.recommended_workers = 4
        self.device_name = ""
        self._handshake()

    def _handshake(self):
        hello = bytearray()
        hello.extend(MAGIC)
        hello.extend(struct.pack(">HBI", VERSION, self.role, 0xFF))
        hello.extend(pack_str16(self.client_name))
        hello.extend(pack_str16(self.pin))
        self.sock.sendall(bytes(hello))

        magic = recv_exact(self.sock, 4)
        if magic != MAGIC:
            if magic.startswith(b"HTTP"):
                raise RuntimeError(
                    f"El puerto {self.port} en {self.host} respondió HTTP en lugar de FluxCopy (FLX1). "
                    f"Otro servicio ocupa el puerto {self.port}. Revisa el puerto exacto que muestra la app FluxCopy "
                    f"en tu teléfono y pásalo con --port <PUERTO> (o ejecuta 'adb forward tcp:<PUERTO> tcp:<PUERTO>')."
                )
            raise RuntimeError(f"Magic inválido en {self.host}:{self.port}: {magic!r}")
        status, server_caps, rec_workers, io_buf, sdk_int, total_b, free_b, dev_len = struct.unpack(
            ">BIBIHqqH", recv_exact(self.sock, 30)
        )
        self.device_name = recv_exact(self.sock, dev_len).decode("utf-8", errors="replace")
        if status != STATUS_OK:
            raise RuntimeError(f"Handshake rechazado (status={status})")
        self.recommended_workers = rec_workers
        self.io_buffer_bytes = io_buf
        self.total_storage = total_b
        self.free_storage = free_b

    def send_frame(self, opcode: int, flags: int, payload: bytes) -> int:
        self.req_id += 1
        header = struct.pack(">BBII", opcode, flags, self.req_id, len(payload))
        self.sock.sendall(header + payload)
        return self.req_id

    def recv_frame(self):
        opcode, flags, req_id, payload_len = struct.unpack(">BBII", recv_exact(self.sock, 10))
        payload = recv_exact(self.sock, payload_len) if payload_len > 0 else b""
        return opcode, flags, req_id, payload

    def list_roots(self):
        self.send_frame(OP_LIST_ROOTS, 0, b"")
        _, _, _, payload = self.recv_frame()
        pos = 0
        (count,) = struct.unpack_from(">H", payload, pos)
        pos += 2
        roots = []
        for _ in range(count):
            (id_l,) = struct.unpack_from(">H", payload, pos); pos += 2
            rid = payload[pos:pos + id_l].decode(); pos += id_l
            (lbl_l,) = struct.unpack_from(">H", payload, pos); pos += 2
            lbl = payload[pos:pos + lbl_l].decode(); pos += lbl_l
            (p_l,) = struct.unpack_from(">H", payload, pos); pos += 2
            path = payload[pos:pos + p_l].decode(); pos += p_l
            total_b, free_b, rem = struct.unpack_from(">qqB", payload, pos); pos += 17
            roots.append((rid, lbl, path, total_b, free_b, bool(rem)))
        return roots

    def scan_tree(self, remote_path: str):
        self.send_frame(OP_SCAN_TREE, 0, pack_str16(remote_path))
        _, _, _, payload = self.recv_frame()
        status, _ = struct.unpack(">BI", payload)
        if status != STATUS_OK:
            raise RuntimeError(f"SCAN_TREE falló: status={status}")
        entries = []
        while True:
            (etype,) = struct.unpack(">B", recv_exact(self.sock, 1))
            if etype == 0:
                break
            size, mtime, attr, path_len = struct.unpack(">qqBH", recv_exact(self.sock, 19))
            rel = recv_exact(self.sock, path_len).decode("utf-8")
            entries.append((etype, size, mtime, attr, rel))
        return entries

    def pull_file(self, remote_path: str, local_path: str):
        req_payload = struct.pack(">qq", 0, -1) + pack_str16(remote_path)
        self.send_frame(OP_PULL_FILE, 0x01, req_payload)
        _, _, _, payload = self.recv_frame()
        status, total_size, transfer_bytes, mtime_ms = struct.unpack(">Bqqq", payload)
        if status != STATUS_OK:
            raise RuntimeError(f"PULL_FILE falló: status={status}")

        os.makedirs(os.path.dirname(os.path.abspath(local_path)), exist_ok=True)
        hasher = XxHash64()
        remaining = transfer_bytes
        with open(local_path, "wb") as f:
            while remaining > 0:
                chunk = self.sock.recv(min(remaining, self.io_buffer_bytes))
                if not chunk:
                    raise EOFError("Stream cortado durante pull")
                hasher.update(chunk)
                f.write(chunk)
                remaining -= len(chunk)

        t_status, expected_hash = struct.unpack(">Bq", recv_exact(self.sock, 9))
        actual_hash = hasher.digest_int64()
        if t_status != STATUS_OK or expected_hash != actual_hash:
            raise RuntimeError(f"Integridad fallida: status={t_status}, esperado={expected_hash}, real={actual_hash}")
        if mtime_ms > 0:
            os.utime(local_path, (mtime_ms / 1000.0, mtime_ms / 1000.0))
        return transfer_bytes

    def push_file(self, local_path: str, remote_path: str):
        st = os.stat(local_path)
        size = st.st_size
        mtime_ms = int(st.st_mtime * 1000)
        req_payload = struct.pack(">qqqq", 0, size, size, mtime_ms) + pack_str16(remote_path)
        flags = 0x01 | 0x02 | 0x04 | 0x08 | 0x10
        self.send_frame(OP_PUSH_FILE, flags, req_payload)
        _, _, _, ready_payload = self.recv_frame()
        ready_status, _, _ = struct.unpack(">Bqq", ready_payload)
        if ready_status != STATUS_READY_FOR_DATA:
            raise RuntimeError(f"PUSH_FILE rechazado: status={ready_status}")

        hasher = XxHash64()
        with open(local_path, "rb") as f:
            while True:
                buf = f.read(self.io_buffer_bytes)
                if not buf:
                    break
                hasher.update(buf)
                self.sock.sendall(buf)
        self.sock.sendall(struct.pack(">q", hasher.digest_int64()))

        _, _, _, done_payload = self.recv_frame()
        done_status, written, _ = struct.unpack(">Bqq", done_payload)
        if done_status != STATUS_OK:
            raise RuntimeError(f"PUSH_FILE falló al confirmar: status={done_status}")
        return written

    def device_metrics(self):
        self.send_frame(OP_DEVICE_METRICS, 0, b"")
        _, _, _, payload = self.recv_frame()
        bat, chg, temp, free_b, workers, rx, tx = struct.unpack(">BBhqHqq", payload)
        return {
            "battery_pct": bat,
            "charging": bool(chg),
            "temp_c": temp / 10.0,
            "free_gb": free_b / (1024 ** 3),
            "active_workers": workers,
            "rx_mbps": rx / (1024 ** 2),
            "tx_mbps": tx / (1024 ** 2),
        }

    def close(self):
        self.sock.close()


def main():
    parser = argparse.ArgumentParser(description="Cliente CLI FLX1 para FluxCopy")
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=39876)
    parser.add_argument("--pin", default="")
    parser.add_argument("--adb", action="store_true", help="Ejecuta 'adb forward tcp:PORT tcp:PORT' antes de conectar")
    sub = parser.add_subparsers(dest="cmd", required=True)

    sub.add_parser("roots")
    sub.add_parser("metrics")

    p_scan = sub.add_parser("scan")
    p_scan.add_argument("remote_path")

    p_pull = sub.add_parser("pull")
    p_pull.add_argument("remote_path")
    p_pull.add_argument("local_path")

    p_push = sub.add_parser("push")
    p_push.add_argument("local_path")
    p_push.add_argument("remote_path")

    p_pull_dir = sub.add_parser("pull-dir")
    p_pull_dir.add_argument("remote_dir")
    p_pull_dir.add_argument("local_dir")
    p_pull_dir.add_argument("--workers", type=int, default=4)

    args = parser.parse_args()
    if args.adb:
        subprocess.run(
            ["adb", "forward", f"tcp:{args.port}", f"tcp:{args.port}"],
            check=True
        )
        args.host = "127.0.0.1"
    client = FluxCopyClient(args.host, args.port, args.pin)
    print(f"Conectado a: {client.device_name} (buffer={client.io_buffer_bytes // 1024} KB)")

    t0 = time.perf_counter()
    if args.cmd == "roots":
        for rid, lbl, path, total, free, rem in client.list_roots():
            print(f"[{rid}] {lbl}: {path} ({free / (1024**3):.2f} GB libres / {total / (1024**3):.2f} GB)")
    elif args.cmd == "metrics":
        print(client.device_metrics())
    elif args.cmd == "scan":
        entries = client.scan_tree(args.remote_path)
        files = [e for e in entries if e[0] == 1]
        total_bytes = sum(e[1] for e in files)
        dt = time.perf_counter() - t0
        print(f"Escaneado en {dt*1000:.1f} ms: {len(files)} archivos, {total_bytes / (1024**2):.2f} MB")
    elif args.cmd == "pull":
        n = client.pull_file(args.remote_path, args.local_path)
        dt = max(time.perf_counter() - t0, 1e-6)
        print(f"Descargados {n} bytes en {dt:.2f}s ({(n / (1024**2)) / dt:.2f} MB/s) [xxHash64 OK]")
    elif args.cmd == "push":
        n = client.push_file(args.local_path, args.remote_path)
        dt = max(time.perf_counter() - t0, 1e-6)
        print(f"Subidos {n} bytes en {dt:.2f}s ({(n / (1024**2)) / dt:.2f} MB/s) [xxHash64 OK]")
    elif args.cmd == "pull-dir":
        entries = client.scan_tree(args.remote_dir)
        files = [e for e in entries if e[0] == 1]
        base = args.remote_dir.rstrip("/")
        total_copied = 0

        def worker_task(rel_path: str):
            w = FluxCopyClient(args.host, args.port, args.pin, role=2, client_name="FluxCopyWorker")
            try:
                return w.pull_file(f"{base}/{rel_path}", os.path.join(args.local_dir, rel_path))
            finally:
                w.close()

        with ThreadPoolExecutor(max_workers=args.workers) as pool:
            futs = [pool.submit(worker_task, rel) for _, _, _, _, rel in files]
            for fut in as_completed(futs):
                total_copied += fut.result()

        dt = max(time.perf_counter() - t0, 1e-6)
        print(f"Copia paralela ({args.workers} hilos): {len(files)} archivos, {total_copied / (1024**2):.2f} MB en {dt:.2f}s ({(total_copied / (1024**2)) / dt:.2f} MB/s)")

    client.close()


if __name__ == "__main__":
    main()
