#include "core/protocol/Flx1Client.h"

#include "core/crypto/XxHash64.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTcpSocket>
#include <algorithm>
#include <cstring>

namespace fluxcopy::protocol {

namespace {

constexpr int64_t kDefaultChunkBytes = 1024LL * 1024LL;

} // namespace

Flx1Client::Flx1Client() = default;

Flx1Client::~Flx1Client() {
    disconnect();
}

bool Flx1Client::isConnected() const {
    return socket_ && socket_->state() == QAbstractSocket::ConnectedState;
}

void Flx1Client::disconnect() {
    if (socket_) {
        socket_->disconnectFromHost();
        if (socket_->state() != QAbstractSocket::UnconnectedState) {
            socket_->waitForDisconnected(150);
        }
        socket_.reset();
    }
}

bool Flx1Client::writeAll(const void* data, int64_t len) {
    if (!socket_ || len <= 0) return len == 0;
    const auto* ptr = static_cast<const char*>(data);
    int64_t sent = 0;
    while (sent < len) {
        const qint64 n = socket_->write(ptr + sent, len - sent);
        if (n < 0) {
            lastError_ = socket_->errorString();
            return false;
        }
        sent += n;
        while (socket_->bytesToWrite() > 4 * 1024 * 1024) {
            if (!socket_->waitForBytesWritten(15000)) {
                lastError_ = socket_->errorString();
                return false;
            }
        }
    }
    while (socket_->bytesToWrite() > 0) {
        if (!socket_->waitForBytesWritten(15000)) {
            lastError_ = socket_->errorString();
            return false;
        }
    }
    return true;
}

bool Flx1Client::readAll(void* dst, int64_t len, int timeoutMs) {
    if (!socket_ || len <= 0) return len == 0;
    auto* ptr = static_cast<char*>(dst);
    int64_t got = 0;
    while (got < len) {
        if (socket_->bytesAvailable() == 0) {
            if (!socket_->waitForReadyRead(timeoutMs)) {
                lastError_ = socket_->errorString().isEmpty()
                    ? QStringLiteral("Timeout esperando respuesta FLX1")
                    : socket_->errorString();
                return false;
            }
        }
        const qint64 n = socket_->read(ptr + got, len - got);
        if (n <= 0) {
            if (socket_->state() != QAbstractSocket::ConnectedState) {
                lastError_ = QStringLiteral("Conexión cerrada por el teléfono");
                return false;
            }
            continue;
        }
        got += n;
    }
    return true;
}

bool Flx1Client::sendFrame(Opcode op, uint8_t flags, const std::vector<uint8_t>& payload) {
    const uint32_t reqId = ++nextReqId_;
    const auto frame = encodeFrame(static_cast<uint8_t>(op), flags, reqId, payload);
    return writeAll(frame.data(), static_cast<int64_t>(frame.size()));
}

bool Flx1Client::readFrame(FrameHeader& outHeader, std::vector<uint8_t>& outPayload, int timeoutMs) {
    uint8_t hdr[10]{};
    if (!readAll(hdr, 10, timeoutMs)) return false;
    try {
        outHeader = decodeFrameHeader(hdr);
    } catch (const std::exception& ex) {
        lastError_ = QString::fromUtf8(ex.what());
        return false;
    }
    outPayload.resize(outHeader.payloadLen);
    if (outHeader.payloadLen > 0) {
        if (!readAll(outPayload.data(), outHeader.payloadLen, timeoutMs)) {
            return false;
        }
    }
    return true;
}

bool Flx1Client::connectAndHandshake(
    const QString& host,
    uint16_t port,
    Role role,
    const QString& clientName,
    const QString& pin,
    int timeoutMs) {
    disconnect();
    lastError_.clear();
    lastStatus_ = Status::Ok;

    socket_ = std::make_unique<QTcpSocket>();
    socket_->setSocketOption(QAbstractSocket::LowDelayOption, 1);
    socket_->setSocketOption(QAbstractSocket::KeepAliveOption, 1);
    socket_->setSocketOption(QAbstractSocket::ReceiveBufferSizeSocketOption, 2 * 1024 * 1024);
    socket_->setSocketOption(QAbstractSocket::SendBufferSizeSocketOption, 2 * 1024 * 1024);

    socket_->connectToHost(host, port);
    if (!socket_->waitForConnected(timeoutMs)) {
        lastError_ = socket_->errorString();
        socket_.reset();
        return false;
    }

    const auto hello = buildHelloPacket(role, AllClientCaps, clientName.toStdString(), pin.toStdString());
    if (!writeAll(hello.data(), static_cast<int64_t>(hello.size()))) {
        disconnect();
        return false;
    }

    uint8_t magic[4]{};
    if (!readAll(magic, 4, timeoutMs)) {
        disconnect();
        return false;
    }
    if (std::memcmp(magic, kMagic.data(), 4) != 0) {
        if (std::memcmp(magic, "HTTP", 4) == 0) {
            lastError_ = QStringLiteral("El puerto %1 respondió HTTP en lugar de FluxCopy (FLX1)").arg(port);
        } else {
            lastError_ = QStringLiteral("Respuesta inválida en puerto %1").arg(port);
        }
        disconnect();
        return false;
    }

    uint8_t fixed[30]{};
    if (!readAll(fixed, sizeof(fixed), timeoutMs)) {
        disconnect();
        return false;
    }

    BinaryReader r(fixed, sizeof(fixed));
    const auto status = static_cast<Status>(r.readU8());
    welcome_.serverCaps = r.readU32();
    welcome_.recommendedWorkers = r.readU8();
    welcome_.ioBufferBytes = std::max<uint32_t>(65536U, r.readU32());
    welcome_.sdkInt = r.readU16();
    welcome_.totalStorageBytes = r.readI64();
    welcome_.freeStorageBytes = r.readI64();
    const uint16_t devLen = r.readU16();

    welcome_.deviceName.resize(devLen);
    if (devLen > 0 && !readAll(welcome_.deviceName.data(), devLen, timeoutMs)) {
        disconnect();
        return false;
    }

    lastStatus_ = status;
    if (status != Status::Ok) {
        lastError_ = (status == Status::ErrAuth)
            ? QStringLiteral("PIN incorrecto o rechazado")
            : QStringLiteral("Handshake rechazado (código %1)").arg(static_cast<int>(status));
        disconnect();
        return false;
    }
    return true;
}

bool Flx1Client::ping(int64_t& outRttMs) {
    const int64_t t0 = QDateTime::currentMSecsSinceEpoch();
    BinaryWriter w(8);
    w.writeI64(t0);
    if (!sendFrame(Opcode::Ping, 0, w.take())) return false;

    FrameHeader hdr;
    std::vector<uint8_t> payload;
    if (!readFrame(hdr, payload, 5000)) return false;
    outRttMs = QDateTime::currentMSecsSinceEpoch() - t0;
    return hdr.opcode == responseOpcode(Opcode::Ping);
}

bool Flx1Client::listRoots(std::vector<device::StorageVolume>& outVolumes) {
    outVolumes.clear();
    if (!sendFrame(Opcode::ListRoots, 0, {})) return false;

    FrameHeader hdr;
    std::vector<uint8_t> payload;
    if (!readFrame(hdr, payload)) return false;

    try {
        BinaryReader r(payload);
        const uint16_t count = r.readU16();
        outVolumes.reserve(count);
        for (uint16_t i = 0; i < count; ++i) {
            device::StorageVolume v;
            v.id = r.readStringU16();
            v.label = r.readStringU16();
            v.path = r.readStringU16();
            v.totalBytes = r.readI64();
            v.freeBytes = r.readI64();
            v.isRemovable = (r.readU8() != 0);
            outVolumes.push_back(std::move(v));
        }
        return true;
    } catch (const std::exception& ex) {
        lastError_ = QString::fromUtf8(ex.what());
        return false;
    }
}

bool Flx1Client::scanTree(const std::string& remotePath, uint8_t flags, std::vector<device::RemoteFileEntry>& outEntries) {
    outEntries.clear();
    BinaryWriter w(remotePath.size() + 4);
    w.writeStringU16(remotePath);
    if (!sendFrame(Opcode::ScanTree, flags, w.take())) return false;

    FrameHeader hdr;
    std::vector<uint8_t> payload;
    if (!readFrame(hdr, payload, 20000)) return false;
    if (payload.size() < 5) return false;

    BinaryReader r(payload);
    const auto status = static_cast<Status>(r.readU8());
    const uint32_t hint = r.readU32();
    lastStatus_ = status;
    if (status != Status::Ok) {
        lastError_ = QStringLiteral("SCAN_TREE falló (status=%1)").arg(static_cast<int>(status));
        return false;
    }
    if (hint > 0) outEntries.reserve(std::min<uint32_t>(hint, 200000U));

    while (true) {
        uint8_t etype = 0;
        if (!readAll(&etype, 1, 20000)) return false;
        if (etype == 0) break;

        uint8_t entryBuf[19]{};
        if (!readAll(entryBuf, sizeof(entryBuf), 20000)) return false;
        BinaryReader er(entryBuf, sizeof(entryBuf));
        device::RemoteFileEntry entry;
        entry.isDirectory = (etype == 2);
        entry.sizeBytes = er.readI64();
        entry.mtimeMs = er.readI64();
        const uint8_t attrs = er.readU8();
        entry.isHidden = (attrs & 0x01) != 0;
        entry.isReadOnly = (attrs & 0x02) != 0;
        const uint16_t pathLen = er.readU16();
        entry.relativePath.resize(pathLen);
        if (pathLen > 0 && !readAll(entry.relativePath.data(), pathLen, 20000)) {
            return false;
        }
        const auto slashPos = entry.relativePath.find_last_of('/');
        entry.name = (slashPos == std::string::npos)
            ? entry.relativePath
            : entry.relativePath.substr(slashPos + 1);
        outEntries.push_back(std::move(entry));
    }
    return true;
}

StatResult Flx1Client::stat(const std::string& remotePath) {
    StatResult res;
    BinaryWriter w(remotePath.size() + 4);
    w.writeStringU16(remotePath);
    if (!sendFrame(Opcode::Stat, 0, w.take())) return res;

    FrameHeader hdr;
    std::vector<uint8_t> payload;
    if (!readFrame(hdr, payload)) return res;
    if (payload.size() < 20) return res;

    BinaryReader r(payload);
    res.status = static_cast<Status>(r.readU8());
    res.entryType = r.readU8();
    res.sizeBytes = r.readI64();
    res.mtimeMs = r.readI64();
    res.canRead = r.readU8() != 0;
    res.canWrite = r.readU8() != 0;
    lastStatus_ = res.status;
    return res;
}

bool Flx1Client::mkdir(const std::string& remotePath) {
    BinaryWriter w(remotePath.size() + 4);
    w.writeStringU16(remotePath);
    if (!sendFrame(Opcode::Mkdir, 0, w.take())) return false;

    FrameHeader hdr;
    std::vector<uint8_t> payload;
    if (!readFrame(hdr, payload) || payload.empty()) return false;
    lastStatus_ = static_cast<Status>(payload[0]);
    return lastStatus_ == Status::Ok;
}

bool Flx1Client::remove(const std::string& remotePath, bool recursive, uint32_t* outDeletedCount) {
    BinaryWriter w(remotePath.size() + 4);
    w.writeStringU16(remotePath);
    if (!sendFrame(Opcode::Delete, recursive ? 0x01 : 0x00, w.take())) return false;

    FrameHeader hdr;
    std::vector<uint8_t> payload;
    if (!readFrame(hdr, payload) || payload.size() < 5) return false;
    BinaryReader r(payload);
    lastStatus_ = static_cast<Status>(r.readU8());
    const uint32_t cnt = r.readU32();
    if (outDeletedCount) *outDeletedCount = cnt;
    return lastStatus_ == Status::Ok;
}

bool Flx1Client::renameMove(const std::string& srcPath, const std::string& dstPath, bool overwrite) {
    BinaryWriter w(srcPath.size() + dstPath.size() + 8);
    w.writeStringU16(srcPath).writeStringU16(dstPath);
    if (!sendFrame(Opcode::RenameMove, overwrite ? 0x01 : 0x00, w.take())) return false;

    FrameHeader hdr;
    std::vector<uint8_t> payload;
    if (!readFrame(hdr, payload) || payload.empty()) return false;
    lastStatus_ = static_cast<Status>(payload[0]);
    return lastStatus_ == Status::Ok;
}

PartialHashResult Flx1Client::partialHash(const std::string& remotePath) {
    PartialHashResult res;
    BinaryWriter w(remotePath.size() + 4);
    w.writeStringU16(remotePath);
    if (!sendFrame(Opcode::PartialHash, 0, w.take())) return res;

    FrameHeader hdr;
    std::vector<uint8_t> payload;
    if (!readFrame(hdr, payload) || payload.size() < 25) return res;
    BinaryReader r(payload);
    res.status = static_cast<Status>(r.readU8());
    res.sizeBytes = r.readI64();
    res.mtimeMs = r.readI64();
    res.xxhash64 = r.readI64();
    lastStatus_ = res.status;
    return res;
}

bool Flx1Client::fullHash(const std::string& remotePath, int64_t& outSize, int64_t& outHash) {
    BinaryWriter w(remotePath.size() + 4);
    w.writeStringU16(remotePath);
    if (!sendFrame(Opcode::FullHash, 0, w.take())) return false;

    FrameHeader hdr;
    std::vector<uint8_t> payload;
    if (!readFrame(hdr, payload, 60000) || payload.size() < 17) return false;
    BinaryReader r(payload);
    lastStatus_ = static_cast<Status>(r.readU8());
    outSize = r.readI64();
    outHash = r.readI64();
    return lastStatus_ == Status::Ok;
}

bool Flx1Client::setLocalFileMtime(const QString& localPath, int64_t mtimeMs) {
    if (mtimeMs <= 0) return true;
    QFile f(localPath);
    if (!f.open(QIODevice::ReadWrite)) return false;
    const bool ok = f.setFileTime(QDateTime::fromMSecsSinceEpoch(mtimeMs), QFileDevice::FileModificationTime);
    f.close();
    return ok;
}

bool Flx1Client::pullFile(
    const std::string& remotePath,
    const QString& localPath,
    int64_t offset,
    int64_t length,
    bool verifyXxHash,
    bool preserveMtime,
    const ProgressCallback& onProgress,
    const std::atomic<bool>& cancelFlag) {
    BinaryWriter w(remotePath.size() + 24);
    w.writeI64(offset).writeI64(length).writeStringU16(remotePath);
    const uint8_t flags = verifyXxHash ? PullComputeXxHash64 : 0;
    if (!sendFrame(Opcode::PullFile, flags, w.take())) return false;

    FrameHeader hdr;
    std::vector<uint8_t> payload;
    if (!readFrame(hdr, payload, 20000) || payload.size() < 25) return false;

    BinaryReader r(payload);
    const auto status = static_cast<Status>(r.readU8());
    const int64_t totalFileSize = r.readI64();
    const int64_t transferBytes = r.readI64();
    const int64_t mtimeMs = r.readI64();
    Q_UNUSED(totalFileSize);
    lastStatus_ = status;
    if (status != Status::Ok) {
        lastError_ = QStringLiteral("PULL_FILE rechazado (status=%1)").arg(static_cast<int>(status));
        return false;
    }

    QFileInfo fi(localPath);
    QDir().mkpath(fi.absolutePath());
    const QString partPath = localPath + QStringLiteral(".fluxcopy.part");

    QFile outFile(offset > 0 ? partPath : partPath);
    const QIODevice::OpenMode mode = (offset > 0)
        ? (QIODevice::ReadWrite)
        : (QIODevice::WriteOnly | QIODevice::Truncate);
    if (!outFile.open(mode)) {
        lastError_ = QStringLiteral("No se pudo abrir %1").arg(partPath);
        return false;
    }
    if (offset > 0 && !outFile.seek(offset)) {
        outFile.close();
        return false;
    }

    const int64_t chunkCap = std::max<int64_t>(65536LL, static_cast<int64_t>(welcome_.ioBufferBytes));
    std::vector<uint8_t> buf(static_cast<size_t>(chunkCap));
    crypto::XxHash64 hasher;

    int64_t remaining = transferBytes;
    while (remaining > 0) {
        if (cancelFlag.load(std::memory_order_relaxed)) {
            outFile.close();
            lastError_ = QStringLiteral("Cancelado");
            return false;
        }
        const int64_t toRead = std::min(remaining, chunkCap);
        if (!readAll(buf.data(), toRead, 20000)) {
            outFile.close();
            return false;
        }
        if (verifyXxHash) {
            hasher.update(buf.data(), static_cast<size_t>(toRead));
        }
        if (outFile.write(reinterpret_cast<const char*>(buf.data()), toRead) != toRead) {
            outFile.close();
            lastError_ = QStringLiteral("Error de escritura en disco local");
            return false;
        }
        remaining -= toRead;
        if (onProgress) onProgress(toRead);
    }

    outFile.flush();
    outFile.close();

    uint8_t trailer[9]{};
    if (!readAll(trailer, sizeof(trailer), 20000)) return false;
    BinaryReader tr(trailer, sizeof(trailer));
    const auto trailerStatus = static_cast<Status>(tr.readU8());
    const int64_t expectedHash = tr.readI64();

    if (trailerStatus != Status::Ok) {
        lastStatus_ = trailerStatus;
        lastError_ = QStringLiteral("Error en trailer remoto");
        return false;
    }
    if (verifyXxHash && hasher.digestInt64() != expectedHash) {
        lastStatus_ = Status::ErrHashMismatch;
        lastError_ = QStringLiteral("Verificación xxHash64 fallida");
        return false;
    }

    if (QFile::exists(localPath)) {
        QFile::remove(localPath);
    }
    if (!QFile::rename(partPath, localPath)) {
        lastError_ = QStringLiteral("No se pudo renombrar archivo temporal");
        return false;
    }
    if (preserveMtime && mtimeMs > 0) {
        setLocalFileMtime(localPath, mtimeMs);
    }
    return true;
}

bool Flx1Client::pushFile(
    const QString& localPath,
    const std::string& remotePath,
    int64_t offset,
    bool verifyXxHash,
    bool preserveMtime,
    bool useTempPart,
    bool preallocate,
    bool triggerMediaScan,
    const ProgressCallback& onProgress,
    const std::atomic<bool>& cancelFlag) {
    QFile inFile(localPath);
    if (!inFile.open(QIODevice::ReadOnly)) {
        lastError_ = QStringLiteral("No se pudo leer %1").arg(localPath);
        return false;
    }
    const int64_t totalSize = inFile.size();
    const int64_t transferBytes = std::max<int64_t>(0LL, totalSize - offset);
    if (offset > 0 && !inFile.seek(offset)) {
        inFile.close();
        return false;
    }

    const QFileInfo fi(localPath);
    const int64_t mtimeMs = fi.lastModified().toMSecsSinceEpoch();

    uint8_t flags = 0;
    if (verifyXxHash) flags |= PushVerifyXxHash64;
    if (preserveMtime) flags |= PushPreserveMtime;
    if (useTempPart) flags |= PushUseTempPart;
    if (preallocate) flags |= PushPreallocate;
    if (triggerMediaScan) flags |= PushTriggerMediaScan;

    BinaryWriter w(remotePath.size() + 40);
    w.writeI64(offset)
        .writeI64(transferBytes)
        .writeI64(totalSize)
        .writeI64(mtimeMs)
        .writeStringU16(remotePath);

    if (!sendFrame(Opcode::PushFile, flags, w.take())) {
        inFile.close();
        return false;
    }

    FrameHeader readyHdr;
    std::vector<uint8_t> readyPayload;
    if (!readFrame(readyHdr, readyPayload, 20000) || readyPayload.empty()) {
        inFile.close();
        return false;
    }
    const auto readyStatus = static_cast<Status>(readyPayload[0]);
    if (readyStatus != Status::ReadyForData) {
        lastStatus_ = readyStatus;
        lastError_ = QStringLiteral("Teléfono rechazó PUSH_FILE (status=%1)").arg(static_cast<int>(readyStatus));
        inFile.close();
        return false;
    }

    const int64_t chunkCap = std::max<int64_t>(65536LL, static_cast<int64_t>(welcome_.ioBufferBytes));
    std::vector<uint8_t> buf(static_cast<size_t>(chunkCap));
    crypto::XxHash64 hasher;

    int64_t remaining = transferBytes;
    while (remaining > 0) {
        if (cancelFlag.load(std::memory_order_relaxed)) {
            inFile.close();
            lastError_ = QStringLiteral("Cancelado");
            return false;
        }
        const int64_t toRead = std::min(remaining, chunkCap);
        const qint64 n = inFile.read(reinterpret_cast<char*>(buf.data()), toRead);
        if (n <= 0) {
            inFile.close();
            lastError_ = QStringLiteral("Error leyendo archivo local");
            return false;
        }
        if (verifyXxHash) {
            hasher.update(buf.data(), static_cast<size_t>(n));
        }
        if (!writeAll(buf.data(), n)) {
            inFile.close();
            return false;
        }
        remaining -= n;
        if (onProgress) onProgress(n);
    }
    inFile.close();

    if (verifyXxHash) {
        BinaryWriter hw(8);
        hw.writeI64(hasher.digestInt64());
        if (!writeAll(hw.buffer().data(), 8)) return false;
    }

    FrameHeader doneHdr;
    std::vector<uint8_t> donePayload;
    if (!readFrame(doneHdr, donePayload, 30000) || donePayload.size() < 17) return false;
    BinaryReader dr(donePayload);
    lastStatus_ = static_cast<Status>(dr.readU8());
    if (lastStatus_ != Status::Ok) {
        lastError_ = QStringLiteral("Error finalizando PUSH_FILE (status=%1)").arg(static_cast<int>(lastStatus_));
        return false;
    }
    return true;
}

bool Flx1Client::pullBatch(
    const std::vector<std::string>& remotePaths,
    const std::vector<QString>& localPaths,
    bool preserveMtime,
    const ProgressCallback& onProgress,
    const BatchItemCallback& onItemDone,
    const std::atomic<bool>& cancelFlag) {
    if (remotePaths.size() != localPaths.size() || remotePaths.empty()) return false;

    BinaryWriter w(remotePaths.size() * 64 + 8);
    w.writeI32(static_cast<int32_t>(remotePaths.size()));
    for (const auto& p : remotePaths) {
        w.writeStringU16(p);
    }
    if (!sendFrame(Opcode::PullBatch, 0, w.take())) return false;

    FrameHeader hdr;
    std::vector<uint8_t> payload;
    if (!readFrame(hdr, payload, 20000) || payload.size() < 5) return false;
    BinaryReader r(payload);
    lastStatus_ = static_cast<Status>(r.readU8());
    const uint32_t count = r.readU32();
    if (lastStatus_ != Status::Ok) return false;

    std::vector<uint8_t> buf(kDefaultChunkBytes);
    for (uint32_t i = 0; i < count; ++i) {
        uint8_t itemStatusRaw = 0;
        uint8_t lenBuf[2]{};
        if (!readAll(&itemStatusRaw, 1, 20000) || !readAll(lenBuf, 2, 20000)) return false;
        const uint16_t pathLen = (static_cast<uint16_t>(lenBuf[0]) << 8) | lenBuf[1];
        std::string rpath(pathLen, '\0');
        if (pathLen > 0 && !readAll(rpath.data(), pathLen, 20000)) return false;

        const auto itemStatus = static_cast<Status>(itemStatusRaw);
        if (itemStatus != Status::Ok) {
            if (onItemDone) onItemDone(i, false, 0, "Remote item error");
            continue;
        }

        uint8_t meta[16]{};
        if (!readAll(meta, sizeof(meta), 20000)) return false;
        BinaryReader mr(meta, sizeof(meta));
        const int64_t fileSize = mr.readI64();
        const int64_t mtimeMs = mr.readI64();

        const QString& localPath = (i < localPaths.size()) ? localPaths[i] : localPaths.back();
        QFileInfo fi(localPath);
        QDir().mkpath(fi.absolutePath());
        QFile outFile(localPath);
        const bool fileOpened = outFile.open(QIODevice::WriteOnly | QIODevice::Truncate);

        crypto::XxHash64 hasher;
        int64_t rem = fileSize;
        bool writeOk = fileOpened;
        while (rem > 0) {
            if (cancelFlag.load(std::memory_order_relaxed)) {
                outFile.close();
                return false;
            }
            const int64_t toRead = std::min<int64_t>(rem, static_cast<int64_t>(buf.size()));
            if (!readAll(buf.data(), toRead, 20000)) {
                outFile.close();
                return false;
            }
            hasher.update(buf.data(), static_cast<size_t>(toRead));
            if (writeOk && outFile.write(reinterpret_cast<const char*>(buf.data()), toRead) != toRead) {
                writeOk = false;
            }
            rem -= toRead;
            if (onProgress) onProgress(toRead);
        }
        if (fileOpened) outFile.close();

        uint8_t hashBuf[8]{};
        if (!readAll(hashBuf, sizeof(hashBuf), 20000)) return false;
        BinaryReader hr(hashBuf, sizeof(hashBuf));
        const int64_t expectedHash = hr.readI64();
        const bool ok = writeOk && (hasher.digestInt64() == expectedHash);
        if (ok && preserveMtime && mtimeMs > 0) {
            setLocalFileMtime(localPath, mtimeMs);
        }
        if (onItemDone) {
            onItemDone(i, ok, fileSize, ok ? "" : "Batch item write or hash error");
        }
    }
    return true;
}

bool Flx1Client::pushBatch(
    const std::vector<QString>& localPaths,
    const std::vector<std::string>& remotePaths,
    bool verifyXxHash,
    bool preserveMtime,
    bool triggerMediaScan,
    const ProgressCallback& onProgress,
    const BatchItemCallback& onItemDone,
    const std::atomic<bool>& cancelFlag) {
    if (localPaths.size() != remotePaths.size() || localPaths.empty()) return false;

    uint8_t flags = 0;
    if (verifyXxHash) flags |= PushBatchVerifyXxHash64;
    if (preserveMtime) flags |= PushBatchPreserveMtime;
    if (triggerMediaScan) flags |= PushBatchTriggerMediaScan;

    BinaryWriter w(4);
    w.writeI32(static_cast<int32_t>(localPaths.size()));
    if (!sendFrame(Opcode::PushBatch, flags, w.take())) return false;

    FrameHeader readyHdr;
    std::vector<uint8_t> readyPayload;
    if (!readFrame(readyHdr, readyPayload, 20000) || readyPayload.empty()) return false;
    if (static_cast<Status>(readyPayload[0]) != Status::ReadyForData) {
        lastStatus_ = static_cast<Status>(readyPayload[0]);
        return false;
    }

    std::vector<uint8_t> buf(kDefaultChunkBytes);
    for (size_t i = 0; i < localPaths.size(); ++i) {
        if (cancelFlag.load(std::memory_order_relaxed)) return false;
        QFile inFile(localPaths[i]);
        const QFileInfo fi(localPaths[i]);
        const int64_t size = fi.exists() ? fi.size() : 0;
        const int64_t mtimeMs = fi.exists() ? fi.lastModified().toMSecsSinceEpoch() : 0;

        BinaryWriter itemHdr(remotePaths[i].size() + 20);
        itemHdr.writeStringU16(remotePaths[i]).writeI64(size).writeI64(mtimeMs);
        if (!writeAll(itemHdr.buffer().data(), static_cast<int64_t>(itemHdr.buffer().size()))) {
            return false;
        }

        crypto::XxHash64 hasher;
        int64_t rem = size;
        if (rem > 0 && inFile.open(QIODevice::ReadOnly)) {
            while (rem > 0) {
                const int64_t toRead = std::min<int64_t>(rem, static_cast<int64_t>(buf.size()));
                const qint64 n = inFile.read(reinterpret_cast<char*>(buf.data()), toRead);
                if (n <= 0) break;
                if (verifyXxHash) hasher.update(buf.data(), static_cast<size_t>(n));
                if (!writeAll(buf.data(), n)) {
                    inFile.close();
                    return false;
                }
                rem -= n;
                if (onProgress) onProgress(n);
            }
            inFile.close();
        }
        while (rem > 0) {
            const int64_t z = std::min<int64_t>(rem, static_cast<int64_t>(buf.size()));
            std::fill_n(buf.data(), static_cast<size_t>(z), 0);
            if (verifyXxHash) hasher.update(buf.data(), static_cast<size_t>(z));
            if (!writeAll(buf.data(), z)) return false;
            rem -= z;
        }

        if (verifyXxHash) {
            BinaryWriter hw(8);
            hw.writeI64(hasher.digestInt64());
            if (!writeAll(hw.buffer().data(), 8)) return false;
        }
        if (onItemDone) onItemDone(i, true, size, "");
    }

    FrameHeader doneHdr;
    std::vector<uint8_t> donePayload;
    if (!readFrame(doneHdr, donePayload, 30000) || donePayload.size() < 17) return false;
    BinaryReader dr(donePayload);
    lastStatus_ = static_cast<Status>(dr.readU8());
    return lastStatus_ == Status::Ok;
}

bool Flx1Client::clipboardGet(QString& outText) {
    if (!sendFrame(Opcode::ClipboardGet, 0, {})) return false;
    FrameHeader hdr;
    std::vector<uint8_t> payload;
    if (!readFrame(hdr, payload, 5000) || payload.size() < 5) return false;
    BinaryReader r(payload);
    lastStatus_ = static_cast<Status>(r.readU8());
    if (lastStatus_ != Status::Ok) return false;
    outText = QString::fromStdString(r.readStringU32());
    return true;
}

bool Flx1Client::clipboardSet(const QString& text) {
    const std::string utf8 = text.toStdString();
    BinaryWriter w(utf8.size() + 4);
    w.writeStringU32(utf8);
    if (!sendFrame(Opcode::ClipboardSet, 0, w.take())) return false;
    FrameHeader hdr;
    std::vector<uint8_t> payload;
    if (!readFrame(hdr, payload, 5000) || payload.empty()) return false;
    lastStatus_ = static_cast<Status>(payload[0]);
    return lastStatus_ == Status::Ok;
}

DeviceMetricsResult Flx1Client::deviceMetrics() {
    DeviceMetricsResult res;
    if (!sendFrame(Opcode::DeviceMetrics, 0, {})) return res;
    FrameHeader hdr;
    std::vector<uint8_t> payload;
    if (!readFrame(hdr, payload, 5000) || payload.size() < 29) return res;
    BinaryReader r(payload);
    res.batteryPercent = r.readU8();
    res.isCharging = r.readU8() != 0;
    const auto tempTenths = static_cast<int16_t>(r.readU16());
    res.batteryTempC = tempTenths / 10.0;
    res.freeStorageBytes = r.readI64();
    res.activeWorkers = r.readU16();
    res.rxBytesPerSec = r.readI64();
    res.txBytesPerSec = r.readI64();
    res.ok = true;
    return res;
}

bool Flx1Client::mediaScan(const std::vector<std::string>& remotePaths) {
    if (remotePaths.empty()) return true;
    BinaryWriter w(remotePaths.size() * 64 + 4);
    w.writeU16(static_cast<uint16_t>(std::min<size_t>(remotePaths.size(), 65535)));
    for (size_t i = 0; i < remotePaths.size() && i < 65535; ++i) {
        w.writeStringU16(remotePaths[i]);
    }
    if (!sendFrame(Opcode::MediaScan, 0, w.take())) return false;
    FrameHeader hdr;
    std::vector<uint8_t> payload;
    if (!readFrame(hdr, payload, 5000) || payload.empty()) return false;
    lastStatus_ = static_cast<Status>(payload[0]);
    return lastStatus_ == Status::Ok;
}

EngineShutdownResult Flx1Client::engineShutdown(bool force) {
    EngineShutdownResult res;
    if (!sendFrame(Opcode::EngineShutdown, force ? 0x01 : 0x00, {})) return res;
    FrameHeader hdr;
    std::vector<uint8_t> payload;
    if (!readFrame(hdr, payload, 4000) || payload.size() < 3) return res;
    BinaryReader r(payload);
    lastStatus_ = static_cast<Status>(r.readU8());
    res.willShutdown = r.readU8() != 0;
    res.launchOrigin = static_cast<LaunchOrigin>(r.readU8());
    res.ok = (lastStatus_ == Status::Ok);
    return res;
}

EngineStatusResult Flx1Client::engineStatus() {
    EngineStatusResult res;
    if (!sendFrame(Opcode::EngineStatus, 0, {})) return res;
    FrameHeader hdr;
    std::vector<uint8_t> payload;
    if (!readFrame(hdr, payload, 4000) || payload.size() < 6) return res;
    BinaryReader r(payload);
    lastStatus_ = static_cast<Status>(r.readU8());
    res.launchOrigin = static_cast<LaunchOrigin>(r.readU8());
    res.port = r.readU16();
    res.activeWorkers = r.readU16();
    res.ok = (lastStatus_ == Status::Ok);
    return res;
}

} // namespace fluxcopy::protocol
