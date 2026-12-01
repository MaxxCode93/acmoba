package cu.maxwell.fluxcopy.storage

import cu.maxwell.fluxcopy.crypto.XxHash64
import cu.maxwell.fluxcopy.protocol.BinaryChannelIO
import cu.maxwell.fluxcopy.protocol.BinaryWriter
import cu.maxwell.fluxcopy.protocol.FluxCopyProtocol
import java.io.File
import java.io.RandomAccessFile
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.nio.channels.SocketChannel
import java.nio.charset.StandardCharsets

class FastFileEngine(
    private val storageInspector: StorageInspector
) {
    private val junkDirNames = setOf(".thumbnails", ".trash", "thumbnails")

    data class TransferResult(
        val status: Int,
        val bytesTransferred: Long,
        val xxHash64: Long,
        val message: String = ""
    )

    data class BatchResult(
        val status: Int,
        val succeededCount: Int,
        val failedCount: Int,
        val totalBytes: Long
    )

    fun scanTreeStream(
        rootDir: File,
        flags: Int,
        requestId: Int,
        io: BinaryChannelIO,
        channel: SocketChannel
    ): Int {
        if (!rootDir.exists() || !rootDir.isDirectory) {
            io.writeFrame(
                FluxCopyProtocol.Opcodes.responseFor(FluxCopyProtocol.Opcodes.SCAN_TREE),
                0,
                requestId,
                BinaryWriter(8).writeU8(FluxCopyProtocol.Status.ERR_NOT_FOUND).writeI32(0).toByteArray()
            )
            return 0
        }

        val includeHidden = (flags and FluxCopyProtocol.ScanFlags.INCLUDE_HIDDEN) != 0
        val includeJunk = (flags and FluxCopyProtocol.ScanFlags.INCLUDE_JUNK) != 0
        val nonRecursive = (flags and FluxCopyProtocol.ScanFlags.NON_RECURSIVE) != 0

        io.writeFrame(
            FluxCopyProtocol.Opcodes.responseFor(FluxCopyProtocol.Opcodes.SCAN_TREE),
            0,
            requestId,
            BinaryWriter(8).writeU8(FluxCopyProtocol.Status.OK).writeI32(0).toByteArray()
        )

        val rootPath = rootDir.absolutePath.trimEnd(File.separatorChar)
        val rootPrefixLen = if (rootPath.isEmpty()) 0 else rootPath.length + 1
        val stack = ArrayDeque<File>()
        stack.addLast(rootDir)

        val chunkBuf = ByteBuffer.allocateDirect(65536).order(ByteOrder.BIG_ENDIAN)
        var entryCount = 0

        fun flushIfNeeded(minFreeBytes: Int) {
            if (chunkBuf.remaining() < minFreeBytes) {
                chunkBuf.flip()
                io.writeFully(chunkBuf)
                chunkBuf.clear()
            }
        }

        while (stack.isNotEmpty()) {
            val dir = stack.removeLast()
            val children = dir.listFiles() ?: continue
            for (child in children) {
                val name = child.name
                val isHidden = name.startsWith(".")
                if (!includeHidden && isHidden) continue
                if (!includeJunk && (name in junkDirNames || name.startsWith(".trashed-"))) continue

                val isDir = child.isDirectory
                val abs = child.absolutePath
                val rel = if (abs.length > rootPrefixLen) {
                    abs.substring(rootPrefixLen).replace(File.separatorChar, '/')
                } else {
                    name
                }
                val relBytes = rel.toByteArray(StandardCharsets.UTF_8)
                if (relBytes.size > 65535) continue

                val needed = 1 + 8 + 8 + 1 + 2 + relBytes.size
                flushIfNeeded(needed)

                var attrFlags = 0
                if (isHidden) attrFlags = attrFlags or 0x01
                if (!child.canWrite()) attrFlags = attrFlags or 0x02

                chunkBuf.put(if (isDir) 2.toByte() else 1.toByte())
                chunkBuf.putLong(if (isDir) 0L else child.length())
                chunkBuf.putLong(child.lastModified())
                chunkBuf.put(attrFlags.toByte())
                chunkBuf.putShort(relBytes.size.toShort())
                chunkBuf.put(relBytes)
                entryCount++

                if (isDir && !nonRecursive) {
                    stack.addLast(child)
                }
            }
        }

        flushIfNeeded(1)
        chunkBuf.put(0.toByte())
        chunkBuf.flip()
        if (chunkBuf.hasRemaining()) {
            io.writeFully(chunkBuf)
        }

        return entryCount
    }

    fun computePartialHash(file: File): Pair<Int, Long> {
        if (!file.exists() || !file.isFile) {
            return FluxCopyProtocol.Status.ERR_NOT_FOUND to 0L
        }
        val size = file.length()
        val hasher = XxHash64.Streaming()
        val sampleSize = 65536
        val buf = ByteBuffer.allocateDirect(sampleSize)

        RandomAccessFile(file, "r").use { raf ->
            val fc = raf.channel
            if (size <= sampleSize * 2L) {
                while (true) {
                    buf.clear()
                    val n = fc.read(buf)
                    if (n <= 0) break
                    buf.flip()
                    hasher.update(buf)
                }
            } else {
                var readHead = 0
                while (readHead < sampleSize) {
                    buf.clear()
                    buf.limit(sampleSize - readHead)
                    val n = fc.read(buf)
                    if (n <= 0) break
                    buf.flip()
                    hasher.update(buf)
                    readHead += n
                }
                fc.position(size - sampleSize)
                var readTail = 0
                while (readTail < sampleSize) {
                    buf.clear()
                    buf.limit(sampleSize - readTail)
                    val n = fc.read(buf)
                    if (n <= 0) break
                    buf.flip()
                    hasher.update(buf)
                    readTail += n
                }
            }
        }

        val sizeBytes = ByteArray(8)
        for (i in 0 until 8) {
            sizeBytes[i] = (size ushr ((7 - i) * 8)).toByte()
        }
        hasher.update(sizeBytes)
        return FluxCopyProtocol.Status.OK to hasher.digest()
    }

    fun computeFullHash(file: File, ioBufferBytes: Int): Pair<Int, Long> {
        if (!file.exists() || !file.isFile) {
            return FluxCopyProtocol.Status.ERR_NOT_FOUND to 0L
        }
        val hasher = XxHash64.Streaming()
        val buf = ByteBuffer.allocateDirect(ioBufferBytes.coerceIn(65536, 4 * 1024 * 1024))
        RandomAccessFile(file, "r").use { raf ->
            val fc = raf.channel
            while (true) {
                buf.clear()
                val n = fc.read(buf)
                if (n <= 0) break
                buf.flip()
                hasher.update(buf)
            }
        }
        return FluxCopyProtocol.Status.OK to hasher.digest()
    }

    fun pullFile(
        file: File,
        offset: Long,
        requestedLength: Long,
        flags: Int,
        requestId: Int,
        ioBufferBytes: Int,
        io: BinaryChannelIO,
        onBytesSent: (Long) -> Unit
    ): TransferResult {
        if (!file.exists() || !file.isFile) {
            io.writeFrame(
                FluxCopyProtocol.Opcodes.responseFor(FluxCopyProtocol.Opcodes.PULL_FILE),
                0,
                requestId,
                BinaryWriter(32)
                    .writeU8(FluxCopyProtocol.Status.ERR_NOT_FOUND)
                    .writeI64(0L)
                    .writeI64(0L)
                    .writeI64(0L)
                    .toByteArray()
            )
            return TransferResult(FluxCopyProtocol.Status.ERR_NOT_FOUND, 0L, 0L, "No existe")
        }

        val totalSize = file.length()
        if (offset < 0 || offset > totalSize) {
            io.writeFrame(
                FluxCopyProtocol.Opcodes.responseFor(FluxCopyProtocol.Opcodes.PULL_FILE),
                0,
                requestId,
                BinaryWriter(32)
                    .writeU8(FluxCopyProtocol.Status.ERR_INVALID_REQUEST)
                    .writeI64(totalSize)
                    .writeI64(0L)
                    .writeI64(file.lastModified())
                    .toByteArray()
            )
            return TransferResult(FluxCopyProtocol.Status.ERR_INVALID_REQUEST, 0L, 0L, "Offset fuera de rango")
        }

        val maxRemaining = totalSize - offset
        val transferBytes = if (requestedLength < 0L) {
            maxRemaining
        } else {
            requestedLength.coerceAtMost(maxRemaining)
        }
        val mtimeMs = file.lastModified()
        val computeHash = (flags and FluxCopyProtocol.PullFlags.COMPUTE_XXHASH64) != 0

        io.writeFrame(
            FluxCopyProtocol.Opcodes.responseFor(FluxCopyProtocol.Opcodes.PULL_FILE),
            0,
            requestId,
            BinaryWriter(32)
                .writeU8(FluxCopyProtocol.Status.OK)
                .writeI64(totalSize)
                .writeI64(transferBytes)
                .writeI64(mtimeMs)
                .toByteArray()
        )

        val bufSize = ioBufferBytes.coerceIn(65536, 4 * 1024 * 1024)
        val buffer = ByteBuffer.allocateDirect(bufSize)
        val hasher = if (computeHash) XxHash64.Streaming() else null
        var sent = 0L

        RandomAccessFile(file, "r").use { raf ->
            val fc = raf.channel
            fc.position(offset)
            while (sent < transferBytes) {
                buffer.clear()
                val remaining = transferBytes - sent
                if (remaining < bufSize) {
                    buffer.limit(remaining.toInt())
                }
                val n = fc.read(buffer)
                if (n <= 0) break
                buffer.flip()
                if (hasher != null) {
                    val dup = buffer.duplicate()
                    hasher.update(dup)
                }
                io.writeFully(buffer)
                sent += n
                onBytesSent(n.toLong())
            }
        }

        val finalHash = hasher?.digest() ?: 0L
        val trailer = ByteBuffer.allocate(9).order(ByteOrder.BIG_ENDIAN)
        val trailerStatus = if (sent == transferBytes) {
            FluxCopyProtocol.Status.OK
        } else {
            FluxCopyProtocol.Status.ERR_IO
        }
        trailer.put(trailerStatus.toByte())
        trailer.putLong(finalHash)
        trailer.flip()
        io.writeFully(trailer)

        return TransferResult(trailerStatus, sent, finalHash)
    }

    fun pushFile(
        destFile: File,
        offset: Long,
        transferBytes: Long,
        totalFileSize: Long,
        mtimeMs: Long,
        flags: Int,
        requestId: Int,
        ioBufferBytes: Int,
        io: BinaryChannelIO,
        onBytesReceived: (Long) -> Unit
    ): TransferResult {
        val respOpcode = FluxCopyProtocol.Opcodes.responseFor(FluxCopyProtocol.Opcodes.PUSH_FILE)

        val parent = destFile.parentFile
        if (parent == null || (!parent.exists() && !parent.mkdirs())) {
            io.writeFrame(
                respOpcode,
                0,
                requestId,
                BinaryWriter(24)
                    .writeU8(FluxCopyProtocol.Status.ERR_IO)
                    .writeI64(0L)
                    .writeI64(0L)
                    .toByteArray()
            )
            return TransferResult(FluxCopyProtocol.Status.ERR_IO, 0L, 0L, "No se pudo crear carpeta destino")
        }

        val (_, freeBytes) = storageInspector.safeStatFs(parent)
        val neededExtra = (totalFileSize - offset).coerceAtLeast(transferBytes)
        if (freeBytes in 1 until neededExtra) {
            io.writeFrame(
                respOpcode,
                0,
                requestId,
                BinaryWriter(24)
                    .writeU8(FluxCopyProtocol.Status.ERR_NO_SPACE)
                    .writeI64(0L)
                    .writeI64(0L)
                    .toByteArray()
            )
            return TransferResult(FluxCopyProtocol.Status.ERR_NO_SPACE, 0L, 0L, "Espacio insuficiente")
        }

        val verifyHash = (flags and FluxCopyProtocol.PushFlags.VERIFY_XXHASH64) != 0
        val preserveMtime = (flags and FluxCopyProtocol.PushFlags.PRESERVE_MTIME) != 0
        val useTempPart = (flags and FluxCopyProtocol.PushFlags.USE_TEMP_PART) != 0
        val preallocate = (flags and FluxCopyProtocol.PushFlags.PREALLOCATE) != 0
        val triggerMediaScan = (flags and FluxCopyProtocol.PushFlags.TRIGGER_MEDIA_SCAN) != 0

        val partFile = File(parent, "${destFile.name}.fluxcopy.part")
        val targetFile = if (useTempPart && (offset == 0L || partFile.exists())) partFile else destFile

        io.writeFrame(
            respOpcode,
            0,
            requestId,
            BinaryWriter(24)
                .writeU8(FluxCopyProtocol.Status.READY_FOR_DATA)
                .writeI64(0L)
                .writeI64(0L)
                .toByteArray()
        )

        val bufSize = ioBufferBytes.coerceIn(65536, 4 * 1024 * 1024)
        val buffer = ByteBuffer.allocateDirect(bufSize)
        val hasher = if (verifyHash) XxHash64.Streaming() else null
        var received = 0L

        RandomAccessFile(targetFile, "rw").use { raf ->
            if (preallocate && totalFileSize > 0L && raf.length() < totalFileSize) {
                raf.setLength(totalFileSize)
            } else if (offset == 0L && totalFileSize >= 0L) {
                raf.setLength(totalFileSize)
            }
            val fc = raf.channel
            fc.position(offset)

            while (received < transferBytes) {
                buffer.clear()
                val remaining = transferBytes - received
                if (remaining < bufSize) {
                    buffer.limit(remaining.toInt())
                }
                io.readFully(buffer)
                buffer.flip()
                if (hasher != null) {
                    val dup = buffer.duplicate()
                    hasher.update(dup)
                }
                var blockWritten = 0L
                while (buffer.hasRemaining()) {
                    blockWritten += fc.write(buffer)
                }
                received += blockWritten
                onBytesReceived(blockWritten)
            }
        }

        val actualHash = hasher?.digest() ?: 0L
        var finalStatus = FluxCopyProtocol.Status.OK

        if (verifyHash) {
            val expectedHash = io.readI64()
            if (expectedHash != actualHash) {
                finalStatus = FluxCopyProtocol.Status.ERR_HASH_MISMATCH
            }
        }

        if (finalStatus == FluxCopyProtocol.Status.OK) {
            if (targetFile != destFile && (totalFileSize <= 0L || offset + received >= totalFileSize)) {
                if (destFile.exists()) {
                    destFile.delete()
                }
                if (!targetFile.renameTo(destFile)) {
                    finalStatus = FluxCopyProtocol.Status.ERR_IO
                }
            }
            val effectiveFinal = if (destFile.exists()) destFile else targetFile
            if (preserveMtime && mtimeMs > 0L) {
                effectiveFinal.setLastModified(mtimeMs)
            }
            if (triggerMediaScan && effectiveFinal == destFile) {
                storageInspector.enqueueMediaScan(destFile.absolutePath)
            }
        }

        io.writeFrame(
            respOpcode,
            0,
            requestId,
            BinaryWriter(24)
                .writeU8(finalStatus)
                .writeI64(received)
                .writeI64(actualHash)
                .toByteArray()
        )

        return TransferResult(finalStatus, received, actualHash)
    }

    fun pullBatchStream(
        requestedPaths: List<String>,
        requestId: Int,
        ioBufferBytes: Int,
        io: BinaryChannelIO,
        onBytesSent: (Long) -> Unit
    ): BatchResult {
        val respOpcode = FluxCopyProtocol.Opcodes.responseFor(FluxCopyProtocol.Opcodes.PULL_BATCH)
        io.writeFrame(
            respOpcode,
            0,
            requestId,
            BinaryWriter(8)
                .writeU8(FluxCopyProtocol.Status.OK)
                .writeI32(requestedPaths.size)
                .toByteArray()
        )

        val bufSize = ioBufferBytes.coerceIn(65536, 2 * 1024 * 1024)
        val buffer = ByteBuffer.allocateDirect(bufSize)
        val hashTrailer = ByteBuffer.allocate(8).order(ByteOrder.BIG_ENDIAN)
        var succeeded = 0
        var failed = 0
        var totalBytes = 0L

        for (rawPath in requestedPaths) {
            val pathBytes = rawPath.toByteArray(StandardCharsets.UTF_8)
            val resolved = storageInspector.resolveSafePath(rawPath)
            if (resolved == null || !resolved.exists() || !resolved.isFile) {
                failed++
                val errHeader = ByteBuffer.allocate(3 + pathBytes.size).order(ByteOrder.BIG_ENDIAN)
                errHeader.put(
                    (if (resolved == null) FluxCopyProtocol.Status.ERR_ACCESS_DENIED else FluxCopyProtocol.Status.ERR_NOT_FOUND).toByte()
                )
                errHeader.putShort(pathBytes.size.toShort())
                errHeader.put(pathBytes)
                errHeader.flip()
                io.writeFully(errHeader)
                continue
            }

            val size = resolved.length()
            val mtime = resolved.lastModified()
            val header = ByteBuffer.allocate(1 + 2 + pathBytes.size + 8 + 8).order(ByteOrder.BIG_ENDIAN)
            header.put(FluxCopyProtocol.Status.OK.toByte())
            header.putShort(pathBytes.size.toShort())
            header.put(pathBytes)
            header.putLong(size)
            header.putLong(mtime)
            header.flip()
            io.writeFully(header)

            val hasher = XxHash64.Streaming()
            var sentForFile = 0L
            RandomAccessFile(resolved, "r").use { raf ->
                val fc = raf.channel
                while (sentForFile < size) {
                    buffer.clear()
                    val rem = size - sentForFile
                    if (rem < bufSize) {
                        buffer.limit(rem.toInt())
                    }
                    val n = fc.read(buffer)
                    if (n <= 0) break
                    buffer.flip()
                    val dup = buffer.duplicate()
                    hasher.update(dup)
                    io.writeFully(buffer)
                    sentForFile += n
                    totalBytes += n
                    onBytesSent(n.toLong())
                }
            }

            hashTrailer.clear()
            hashTrailer.putLong(hasher.digest())
            hashTrailer.flip()
            io.writeFully(hashTrailer)
            succeeded++
        }

        return BatchResult(FluxCopyProtocol.Status.OK, succeeded, failed, totalBytes)
    }

    fun pushBatchStream(
        itemCount: Int,
        flags: Int,
        requestId: Int,
        ioBufferBytes: Int,
        io: BinaryChannelIO,
        onBytesReceived: (Long) -> Unit
    ): BatchResult {
        val respOpcode = FluxCopyProtocol.Opcodes.responseFor(FluxCopyProtocol.Opcodes.PUSH_BATCH)
        io.writeFrame(
            respOpcode,
            0,
            requestId,
            BinaryWriter(18)
                .writeU8(FluxCopyProtocol.Status.READY_FOR_DATA)
                .writeI32(0)
                .writeI32(0)
                .writeI64(0L)
                .toByteArray()
        )

        val verifyHash = (flags and 0x01) != 0
        val preserveMtime = (flags and 0x02) != 0
        val triggerMediaScan = (flags and 0x04) != 0

        val bufSize = ioBufferBytes.coerceIn(65536, 2 * 1024 * 1024)
        val buffer = ByteBuffer.allocateDirect(bufSize)
        val mediaPaths = ArrayList<String>(minOf(itemCount, 256))

        var succeeded = 0
        var failed = 0
        var totalBytes = 0L

        for (i in 0 until itemCount) {
            val rawPath = io.readStringU16()
            val size = io.readI64()
            val mtimeMs = io.readI64()

            val destFile = storageInspector.resolveSafePath(rawPath)
            val hasher = if (verifyHash) XxHash64.Streaming() else null

            if (destFile == null) {
                drainSocketBytes(io, size, buffer)
                if (verifyHash) io.readI64()
                failed++
                continue
            }

            val parent = destFile.parentFile
            if (parent == null || (!parent.exists() && !parent.mkdirs())) {
                drainSocketBytes(io, size, buffer)
                if (verifyHash) io.readI64()
                failed++
                continue
            }

            var written = 0L
            RandomAccessFile(destFile, "rw").use { raf ->
                raf.setLength(size)
                val fc = raf.channel
                while (written < size) {
                    buffer.clear()
                    val rem = size - written
                    if (rem < bufSize) {
                        buffer.limit(rem.toInt())
                    }
                    io.readFully(buffer)
                    buffer.flip()
                    if (hasher != null) {
                        val dup = buffer.duplicate()
                        hasher.update(dup)
                    }
                    var blockWritten = 0L
                    while (buffer.hasRemaining()) {
                        blockWritten += fc.write(buffer)
                    }
                    written += blockWritten
                    totalBytes += blockWritten
                    onBytesReceived(blockWritten)
                }
            }

            var ok = written == size
            if (verifyHash) {
                val expectedHash = io.readI64()
                if (expectedHash != hasher!!.digest()) {
                    ok = false
                    destFile.delete()
                }
            }

            if (ok) {
                if (preserveMtime && mtimeMs > 0L) {
                    destFile.setLastModified(mtimeMs)
                }
                if (triggerMediaScan) {
                    mediaPaths.add(destFile.absolutePath)
                }
                succeeded++
            } else {
                failed++
            }
        }

        if (mediaPaths.isNotEmpty()) {
            storageInspector.enqueueMediaScanBatch(mediaPaths)
        }

        val finalStatus = if (failed == 0) FluxCopyProtocol.Status.OK else FluxCopyProtocol.Status.ERR_IO
        io.writeFrame(
            respOpcode,
            0,
            requestId,
            BinaryWriter(18)
                .writeU8(finalStatus)
                .writeI32(succeeded)
                .writeI32(failed)
                .writeI64(totalBytes)
                .toByteArray()
        )

        return BatchResult(finalStatus, succeeded, failed, totalBytes)
    }

    private fun drainSocketBytes(io: BinaryChannelIO, count: Long, buffer: ByteBuffer) {
        var remaining = count
        while (remaining > 0L) {
            buffer.clear()
            if (remaining < buffer.capacity()) {
                buffer.limit(remaining.toInt())
            }
            io.readFully(buffer)
            remaining -= buffer.limit()
        }
    }
}
