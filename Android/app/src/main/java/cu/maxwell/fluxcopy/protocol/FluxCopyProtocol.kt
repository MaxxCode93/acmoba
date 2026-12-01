package cu.maxwell.fluxcopy.protocol

import java.io.EOFException
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.nio.channels.SocketChannel
import java.nio.charset.StandardCharsets

object FluxCopyProtocol {
    val MAGIC: ByteArray = byteArrayOf(0x46, 0x4C, 0x58, 0x31) // "FLX1"
    const val VERSION: Int = 1
    const val MAX_CONTROL_PAYLOAD: Int = 16 * 1024 * 1024

    object Role {
        const val CONTROL: Int = 1
        const val DATA_WORKER: Int = 2
    }

    object Caps {
        const val XXHASH64: Int = 0x0001
        const val PARTIAL_HASH: Int = 0x0002
        const val RANGE_RESUME: Int = 0x0004
        const val BATCH_STREAM: Int = 0x0008
        const val MTIME_PRESERVE: Int = 0x0010
        const val FILE_MGMT: Int = 0x0020
        const val CLIPBOARD: Int = 0x0040
        const val PREALLOCATE: Int = 0x0080
        const val PC_LIFECYCLE: Int = 0x0100

        const val ALL_SERVER_CAPS: Int =
            XXHASH64 or PARTIAL_HASH or RANGE_RESUME or BATCH_STREAM or
                MTIME_PRESERVE or FILE_MGMT or CLIPBOARD or PREALLOCATE or PC_LIFECYCLE
    }

    object Opcodes {
        const val PING: Int = 0x01
        const val LIST_ROOTS: Int = 0x02
        const val SCAN_TREE: Int = 0x03
        const val STAT: Int = 0x04
        const val MKDIR: Int = 0x05
        const val DELETE: Int = 0x06
        const val RENAME_MOVE: Int = 0x07
        const val PARTIAL_HASH: Int = 0x08
        const val FULL_HASH: Int = 0x09

        const val PULL_FILE: Int = 0x10
        const val PUSH_FILE: Int = 0x11
        const val PULL_BATCH: Int = 0x12
        const val PUSH_BATCH: Int = 0x13

        const val CLIPBOARD_GET: Int = 0x20
        const val CLIPBOARD_SET: Int = 0x21
        const val DEVICE_METRICS: Int = 0x22
        const val MEDIA_SCAN: Int = 0x23
        const val ENGINE_SHUTDOWN: Int = 0x24
        const val ENGINE_STATUS: Int = 0x25

        fun responseFor(opcode: Int): Int = opcode or 0x80
    }

    object Status {
        const val OK: Int = 0x00
        const val ERR_AUTH: Int = 0x01
        const val ERR_UNSUPPORTED_VERSION: Int = 0x02
        const val ERR_INVALID_REQUEST: Int = 0x03
        const val ERR_NOT_FOUND: Int = 0x04
        const val ERR_IO: Int = 0x05
        const val ERR_ACCESS_DENIED: Int = 0x06
        const val ERR_HASH_MISMATCH: Int = 0x07
        const val ERR_NO_SPACE: Int = 0x08
        const val READY_FOR_DATA: Int = 0xFE
        const val ERR_UNKNOWN: Int = 0xFF
    }

    object ScanFlags {
        const val INCLUDE_HIDDEN: Int = 0x01
        const val INCLUDE_JUNK: Int = 0x02
        const val NON_RECURSIVE: Int = 0x04
    }

    object PullFlags {
        const val COMPUTE_XXHASH64: Int = 0x01
    }

    object PushFlags {
        const val VERIFY_XXHASH64: Int = 0x01
        const val PRESERVE_MTIME: Int = 0x02
        const val USE_TEMP_PART: Int = 0x04
        const val PREALLOCATE: Int = 0x08
        const val TRIGGER_MEDIA_SCAN: Int = 0x10
    }

    data class FrameHeader(
        val opcode: Int,
        val flags: Int,
        val requestId: Int,
        val payloadLen: Int
    )
}

/**
 * Wrapper de E/S binaria Big-Endian sobre SocketChannel con buffers reutilizables.
 */
class BinaryChannelIO(private val channel: SocketChannel) {
    private val headerBuf: ByteBuffer = ByteBuffer.allocate(10).order(ByteOrder.BIG_ENDIAN)
    private val scratch: ByteBuffer = ByteBuffer.allocate(64).order(ByteOrder.BIG_ENDIAN)

    fun readFully(buf: ByteBuffer) {
        while (buf.hasRemaining()) {
            val n = channel.read(buf)
            if (n < 0) throw EOFException("Socket cerrado por el cliente remoto")
        }
    }

    fun writeFully(buf: ByteBuffer) {
        while (buf.hasRemaining()) {
            channel.write(buf)
        }
    }

    fun readBytes(length: Int): ByteArray {
        val out = ByteArray(length)
        if (length == 0) return out
        val buf = ByteBuffer.wrap(out)
        readFully(buf)
        return out
    }

    fun readFrameHeader(): FluxCopyProtocol.FrameHeader {
        headerBuf.clear()
        readFully(headerBuf)
        headerBuf.flip()
        val opcode = headerBuf.get().toInt() and 0xFF
        val flags = headerBuf.get().toInt() and 0xFF
        val requestId = headerBuf.getInt()
        val payloadLen = headerBuf.getInt()
        if (payloadLen < 0 || payloadLen > FluxCopyProtocol.MAX_CONTROL_PAYLOAD) {
            throw IllegalStateException("Longitud de payload inválida: $payloadLen")
        }
        return FluxCopyProtocol.FrameHeader(opcode, flags, requestId, payloadLen)
    }

    fun writeFrame(opcode: Int, flags: Int, requestId: Int, payload: ByteArray) {
        val total = 10 + payload.size
        val buf = if (total <= 65536) {
            ByteBuffer.allocate(total).order(ByteOrder.BIG_ENDIAN)
        } else {
            ByteBuffer.allocateDirect(total).order(ByteOrder.BIG_ENDIAN)
        }
        buf.put(opcode.toByte())
        buf.put(flags.toByte())
        buf.putInt(requestId)
        buf.putInt(payload.size)
        if (payload.isNotEmpty()) {
            buf.put(payload)
        }
        buf.flip()
        writeFully(buf)
    }

    fun writeSingleByteStatusFrame(opcode: Int, requestId: Int, status: Int) {
        writeFrame(opcode, 0, requestId, byteArrayOf(status.toByte()))
    }

    fun readU8(): Int {
        scratch.clear()
        scratch.limit(1)
        readFully(scratch)
        scratch.flip()
        return scratch.get().toInt() and 0xFF
    }

    fun readU16(): Int {
        scratch.clear()
        scratch.limit(2)
        readFully(scratch)
        scratch.flip()
        return scratch.short.toInt() and 0xFFFF
    }

    fun readI32(): Int {
        scratch.clear()
        scratch.limit(4)
        readFully(scratch)
        scratch.flip()
        return scratch.int
    }

    fun readI64(): Long {
        scratch.clear()
        scratch.limit(8)
        readFully(scratch)
        scratch.flip()
        return scratch.long
    }

    fun readStringU16(): String {
        val len = readU16()
        if (len == 0) return ""
        return String(readBytes(len), StandardCharsets.UTF_8)
    }
}

class BinaryWriter(initialCapacity: Int = 512) {
    private var buf = ByteArray(initialCapacity)
    private var pos = 0

    private fun ensure(extra: Int) {
        val needed = pos + extra
        if (needed <= buf.size) return
        var newCap = buf.size * 2
        while (newCap < needed) newCap *= 2
        buf = buf.copyOf(newCap)
    }

    fun writeU8(v: Int): BinaryWriter {
        ensure(1)
        buf[pos++] = v.toByte()
        return this
    }

    fun writeU16(v: Int): BinaryWriter {
        ensure(2)
        buf[pos++] = (v ushr 8).toByte()
        buf[pos++] = v.toByte()
        return this
    }

    fun writeI32(v: Int): BinaryWriter {
        ensure(4)
        buf[pos++] = (v ushr 24).toByte()
        buf[pos++] = (v ushr 16).toByte()
        buf[pos++] = (v ushr 8).toByte()
        buf[pos++] = v.toByte()
        return this
    }

    fun writeI64(v: Long): BinaryWriter {
        ensure(8)
        buf[pos++] = (v ushr 56).toByte()
        buf[pos++] = (v ushr 48).toByte()
        buf[pos++] = (v ushr 40).toByte()
        buf[pos++] = (v ushr 32).toByte()
        buf[pos++] = (v ushr 24).toByte()
        buf[pos++] = (v ushr 16).toByte()
        buf[pos++] = (v ushr 8).toByte()
        buf[pos++] = v.toByte()
        return this
    }

    fun writeStringU16(s: String): BinaryWriter {
        val bytes = s.toByteArray(StandardCharsets.UTF_8)
        require(bytes.size <= 65535) { "String excede 65535 bytes" }
        writeU16(bytes.size)
        writeBytes(bytes)
        return this
    }

    fun writeStringU32(s: String): BinaryWriter {
        val bytes = s.toByteArray(StandardCharsets.UTF_8)
        writeI32(bytes.size)
        writeBytes(bytes)
        return this
    }

    fun writeBytes(bytes: ByteArray): BinaryWriter {
        if (bytes.isEmpty()) return this
        ensure(bytes.size)
        System.arraycopy(bytes, 0, buf, pos, bytes.size)
        pos += bytes.size
        return this
    }

    fun toByteArray(): ByteArray = buf.copyOf(pos)
}

class BinaryReader(private val data: ByteArray) {
    private var pos = 0

    val remaining: Int get() = data.size - pos

    fun readU8(): Int {
        checkRemaining(1)
        return data[pos++].toInt() and 0xFF
    }

    fun readU16(): Int {
        checkRemaining(2)
        val v = ((data[pos].toInt() and 0xFF) shl 8) or (data[pos + 1].toInt() and 0xFF)
        pos += 2
        return v
    }

    fun readI32(): Int {
        checkRemaining(4)
        val v = ((data[pos].toInt() and 0xFF) shl 24) or
            ((data[pos + 1].toInt() and 0xFF) shl 16) or
            ((data[pos + 2].toInt() and 0xFF) shl 8) or
            (data[pos + 3].toInt() and 0xFF)
        pos += 4
        return v
    }

    fun readI64(): Long {
        checkRemaining(8)
        var v = 0L
        for (i in 0 until 8) {
            v = (v shl 8) or (data[pos + i].toLong() and 0xFFL)
        }
        pos += 8
        return v
    }

    fun readStringU16(): String {
        val len = readU16()
        if (len == 0) return ""
        checkRemaining(len)
        val s = String(data, pos, len, StandardCharsets.UTF_8)
        pos += len
        return s
    }

    fun readStringU32(): String {
        val len = readI32()
        require(len >= 0) { "Longitud negativa: $len" }
        if (len == 0) return ""
        checkRemaining(len)
        val s = String(data, pos, len, StandardCharsets.UTF_8)
        pos += len
        return s
    }

    private fun checkRemaining(needed: Int) {
        if (pos + needed > data.size) {
            throw IllegalArgumentException("Payload truncado: faltan $needed bytes")
        }
    }
}
