package cu.maxwell.fluxcopy.protocol

import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.os.Build
import android.os.Handler
import android.os.Looper
import cu.maxwell.fluxcopy.model.EngineLogLevel
import cu.maxwell.fluxcopy.model.EngineSettings
import cu.maxwell.fluxcopy.model.TransferDirection
import cu.maxwell.fluxcopy.network.TelemetryTracker
import cu.maxwell.fluxcopy.storage.FastFileEngine
import cu.maxwell.fluxcopy.storage.StorageInspector
import java.io.EOFException
import java.io.File
import java.net.InetAddress
import java.net.InetSocketAddress
import java.nio.ByteBuffer
import java.nio.channels.SocketChannel
import java.security.MessageDigest
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit

class ConnectionSession(
    private val context: Context,
    private val workerId: Int,
    private val channel: SocketChannel,
    private val settingsProvider: () -> EngineSettings,
    private val storageInspector: StorageInspector,
    private val fileEngine: FastFileEngine,
    private val telemetry: TelemetryTracker,
    private val onRemoteShutdownRequest: (force: Boolean) -> Pair<Boolean, Int> = { false to 0 }
) {
    private val io = BinaryChannelIO(channel)
    private val remoteAddr: String =
        (channel.remoteAddress as? InetSocketAddress)?.address?.hostAddress ?: "unknown"
    private var clientName: String = "PC"
    private val mainHandler = Handler(Looper.getMainLooper())

    fun run() {
        telemetry.onConnectionOpened()
        try {
            if (!performHandshake()) {
                return
            }
            commandLoop()
        } catch (_: EOFException) {
            // Desconexión limpia del cliente
        } catch (t: Throwable) {
            telemetry.log(EngineLogLevel.WARN, "Sesión #$workerId ($remoteAddr) cerrada: ${t.message}")
        } finally {
            telemetry.onConnectionClosed(workerId)
            try {
                channel.close()
            } catch (_: Throwable) {
            }
        }
    }

    private fun performHandshake(): Boolean {
        val magic = io.readBytes(4)
        if (!magic.contentEquals(FluxCopyProtocol.MAGIC)) {
            return false
        }
        val version = io.readU16()
        val role = io.readU8()
        /* clientCaps = */ io.readI32()
        clientName = io.readStringU16().ifBlank { "Windows PC" }
        val providedPin = io.readStringU16()

        val currentSettings = settingsProvider()
        if (version != FluxCopyProtocol.VERSION) {
            sendWelcome(FluxCopyProtocol.Status.ERR_UNSUPPORTED_VERSION, currentSettings)
            return false
        }

        val isLoopback = isLoopbackAddress()
        val authBypass = isLoopback && currentSettings.trustLocalhostAdb
        val authRequired = !authBypass && currentSettings.requirePinOnNetwork

        if (authRequired && !constantTimeEquals(providedPin, currentSettings.sessionPin)) {
            telemetry.log(
                EngineLogLevel.WARN,
                "Autenticación rechazada para '$clientName' desde $remoteAddr"
            )
            sendWelcome(FluxCopyProtocol.Status.ERR_AUTH, currentSettings)
            Thread.sleep(450L)
            return false
        }

        sendWelcome(FluxCopyProtocol.Status.OK, currentSettings)
        val roleLabel = if (role == FluxCopyProtocol.Role.CONTROL) "CONTROL" else "WORKER"
        telemetry.log(
            EngineLogLevel.INFO,
            "Conectado #$workerId [$roleLabel] '$clientName' ($remoteAddr)"
        )
        return true
    }

    private fun sendWelcome(status: Int, settings: EngineSettings) {
        val metrics = storageInspector.getDeviceMetrics()
        val deviceName = "${Build.MANUFACTURER} ${Build.MODEL}".trim()
        val w = BinaryWriter(128)
            .writeBytes(FluxCopyProtocol.MAGIC)
            .writeU8(status)
            .writeI32(FluxCopyProtocol.Caps.ALL_SERVER_CAPS)
            .writeU8(settings.maxParallelWorkers)
            .writeI32(settings.ioBufferBytes)
            .writeU16(Build.VERSION.SDK_INT)
            .writeI64(metrics.totalStorageBytes)
            .writeI64(metrics.freeStorageBytes)
            .writeStringU16(deviceName)
        io.writeFully(ByteBuffer.wrap(w.toByteArray()))
    }

    private fun commandLoop() {
        while (channel.isOpen) {
            val header = io.readFrameHeader()
            val payload = if (header.payloadLen > 0) io.readBytes(header.payloadLen) else ByteArray(0)
            val reader = BinaryReader(payload)
            val settings = settingsProvider()

            when (header.opcode) {
                FluxCopyProtocol.Opcodes.PING -> handlePing(header, reader)
                FluxCopyProtocol.Opcodes.LIST_ROOTS -> handleListRoots(header)
                FluxCopyProtocol.Opcodes.SCAN_TREE -> handleScanTree(header, reader, settings)
                FluxCopyProtocol.Opcodes.STAT -> handleStat(header, reader)
                FluxCopyProtocol.Opcodes.MKDIR -> handleMkdir(header, reader)
                FluxCopyProtocol.Opcodes.DELETE -> handleDelete(header, reader)
                FluxCopyProtocol.Opcodes.RENAME_MOVE -> handleRenameMove(header, reader)
                FluxCopyProtocol.Opcodes.PARTIAL_HASH -> handlePartialHash(header, reader)
                FluxCopyProtocol.Opcodes.FULL_HASH -> handleFullHash(header, reader, settings)
                FluxCopyProtocol.Opcodes.PULL_FILE -> handlePullFile(header, reader, settings)
                FluxCopyProtocol.Opcodes.PUSH_FILE -> handlePushFile(header, reader, settings)
                FluxCopyProtocol.Opcodes.PULL_BATCH -> handlePullBatch(header, reader, settings)
                FluxCopyProtocol.Opcodes.PUSH_BATCH -> handlePushBatch(header, reader, settings)
                FluxCopyProtocol.Opcodes.CLIPBOARD_GET -> handleClipboardGet(header)
                FluxCopyProtocol.Opcodes.CLIPBOARD_SET -> handleClipboardSet(header, reader)
                FluxCopyProtocol.Opcodes.DEVICE_METRICS -> handleDeviceMetrics(header)
                FluxCopyProtocol.Opcodes.MEDIA_SCAN -> handleMediaScan(header, reader)
                FluxCopyProtocol.Opcodes.ENGINE_SHUTDOWN -> handleEngineShutdown(header)
                FluxCopyProtocol.Opcodes.ENGINE_STATUS -> handleEngineStatus(header)
                else -> {
                    io.writeSingleByteStatusFrame(
                        FluxCopyProtocol.Opcodes.responseFor(header.opcode),
                        header.requestId,
                        FluxCopyProtocol.Status.ERR_INVALID_REQUEST
                    )
                }
            }
        }
    }

    private fun handlePing(header: FluxCopyProtocol.FrameHeader, reader: BinaryReader) {
        val clientTs = if (reader.remaining >= 8) reader.readI64() else 0L
        val resp = BinaryWriter(16)
            .writeI64(clientTs)
            .writeI64(System.currentTimeMillis())
            .toByteArray()
        io.writeFrame(FluxCopyProtocol.Opcodes.responseFor(header.opcode), 0, header.requestId, resp)
    }

    private fun handleListRoots(header: FluxCopyProtocol.FrameHeader) {
        val roots = storageInspector.listStorageRoots()
        val w = BinaryWriter(512).writeU16(roots.size)
        for (root in roots) {
            w.writeStringU16(root.id)
                .writeStringU16(root.label)
                .writeStringU16(root.path)
                .writeI64(root.totalBytes)
                .writeI64(root.freeBytes)
                .writeU8(if (root.isRemovable) 1 else 0)
        }
        io.writeFrame(FluxCopyProtocol.Opcodes.responseFor(header.opcode), 0, header.requestId, w.toByteArray())
    }

    private fun handleScanTree(
        header: FluxCopyProtocol.FrameHeader,
        reader: BinaryReader,
        settings: EngineSettings
    ) {
        val reqPath = reader.readStringU16()
        val resolved = storageInspector.resolveSafePath(reqPath)
        if (resolved == null) {
            io.writeFrame(
                FluxCopyProtocol.Opcodes.responseFor(header.opcode),
                0,
                header.requestId,
                BinaryWriter(8).writeU8(FluxCopyProtocol.Status.ERR_ACCESS_DENIED).writeI32(0).toByteArray()
            )
            return
        }
        val effectiveFlags = if (!settings.excludeJunkInScan) {
            header.flags or FluxCopyProtocol.ScanFlags.INCLUDE_JUNK
        } else {
            header.flags
        }
        val started = System.currentTimeMillis()
        val count = fileEngine.scanTreeStream(resolved, effectiveFlags, header.requestId, io, channel)
        val elapsed = System.currentTimeMillis() - started
        telemetry.log(
            EngineLogLevel.INFO,
            "Índice '${resolved.name}': $count entradas en ${elapsed}ms"
        )
    }

    private fun handleStat(header: FluxCopyProtocol.FrameHeader, reader: BinaryReader) {
        val reqPath = reader.readStringU16()
        val file = storageInspector.resolveSafePath(reqPath)
        val respOp = FluxCopyProtocol.Opcodes.responseFor(header.opcode)
        if (file == null) {
            io.writeFrame(respOp, 0, header.requestId, buildStatPayload(FluxCopyProtocol.Status.ERR_ACCESS_DENIED, null))
            return
        }
        if (!file.exists()) {
            io.writeFrame(respOp, 0, header.requestId, buildStatPayload(FluxCopyProtocol.Status.ERR_NOT_FOUND, null))
            return
        }
        io.writeFrame(respOp, 0, header.requestId, buildStatPayload(FluxCopyProtocol.Status.OK, file))
    }

    private fun buildStatPayload(status: Int, file: File?): ByteArray {
        val w = BinaryWriter(24).writeU8(status)
        if (file == null) {
            return w.writeU8(0).writeI64(0L).writeI64(0L).writeU8(0).writeU8(0).toByteArray()
        }
        val entryType = if (file.isDirectory) 2 else 1
        val size = if (file.isFile) file.length() else 0L
        return w.writeU8(entryType)
            .writeI64(size)
            .writeI64(file.lastModified())
            .writeU8(if (file.canRead()) 1 else 0)
            .writeU8(if (file.canWrite()) 1 else 0)
            .toByteArray()
    }

    private fun handleMkdir(header: FluxCopyProtocol.FrameHeader, reader: BinaryReader) {
        val dir = storageInspector.resolveSafePath(reader.readStringU16())
        val status = when {
            dir == null -> FluxCopyProtocol.Status.ERR_ACCESS_DENIED
            dir.exists() && dir.isDirectory -> FluxCopyProtocol.Status.OK
            dir.mkdirs() -> FluxCopyProtocol.Status.OK
            else -> FluxCopyProtocol.Status.ERR_IO
        }
        io.writeSingleByteStatusFrame(FluxCopyProtocol.Opcodes.responseFor(header.opcode), header.requestId, status)
    }

    private fun handleDelete(header: FluxCopyProtocol.FrameHeader, reader: BinaryReader) {
        val target = storageInspector.resolveSafePath(reader.readStringU16())
        val recursive = (header.flags and 0x01) != 0
        val respOp = FluxCopyProtocol.Opcodes.responseFor(header.opcode)

        if (target == null) {
            io.writeFrame(respOp, 0, header.requestId, BinaryWriter(5).writeU8(FluxCopyProtocol.Status.ERR_ACCESS_DENIED).writeI32(0).toByteArray())
            return
        }
        if (!target.exists()) {
            io.writeFrame(respOp, 0, header.requestId, BinaryWriter(5).writeU8(FluxCopyProtocol.Status.ERR_NOT_FOUND).writeI32(0).toByteArray())
            return
        }
        if (storageInspector.getAllowedBaseCanonicalPaths().contains(target.canonicalPath)) {
            io.writeFrame(respOp, 0, header.requestId, BinaryWriter(5).writeU8(FluxCopyProtocol.Status.ERR_ACCESS_DENIED).writeI32(0).toByteArray())
            return
        }

        var deleted = 0
        val ok = if (target.isDirectory && recursive) {
            target.walkBottomUp().all { f ->
                val res = f.delete()
                if (res) deleted++
                res
            }
        } else {
            val res = target.delete()
            if (res) deleted = 1
            res
        }

        val status = if (ok) FluxCopyProtocol.Status.OK else FluxCopyProtocol.Status.ERR_IO
        io.writeFrame(respOp, 0, header.requestId, BinaryWriter(5).writeU8(status).writeI32(deleted).toByteArray())
    }

    private fun handleRenameMove(header: FluxCopyProtocol.FrameHeader, reader: BinaryReader) {
        val src = storageInspector.resolveSafePath(reader.readStringU16())
        val dst = storageInspector.resolveSafePath(reader.readStringU16())
        val overwrite = (header.flags and 0x01) != 0
        val respOp = FluxCopyProtocol.Opcodes.responseFor(header.opcode)

        val status = when {
            src == null || dst == null -> FluxCopyProtocol.Status.ERR_ACCESS_DENIED
            !src.exists() -> FluxCopyProtocol.Status.ERR_NOT_FOUND
            dst.exists() && !overwrite -> FluxCopyProtocol.Status.ERR_IO
            else -> {
                if (dst.exists() && overwrite) dst.delete()
                dst.parentFile?.mkdirs()
                if (src.renameTo(dst)) FluxCopyProtocol.Status.OK else FluxCopyProtocol.Status.ERR_IO
            }
        }
        io.writeSingleByteStatusFrame(respOp, header.requestId, status)
    }

    private fun handlePartialHash(header: FluxCopyProtocol.FrameHeader, reader: BinaryReader) {
        val file = storageInspector.resolveSafePath(reader.readStringU16())
        val respOp = FluxCopyProtocol.Opcodes.responseFor(header.opcode)
        if (file == null) {
            io.writeFrame(respOp, 0, header.requestId, BinaryWriter(25).writeU8(FluxCopyProtocol.Status.ERR_ACCESS_DENIED).writeI64(0L).writeI64(0L).writeI64(0L).toByteArray())
            return
        }
        val (status, hash) = fileEngine.computePartialHash(file)
        val w = BinaryWriter(25)
            .writeU8(status)
            .writeI64(if (file.exists()) file.length() else 0L)
            .writeI64(if (file.exists()) file.lastModified() else 0L)
            .writeI64(hash)
        io.writeFrame(respOp, 0, header.requestId, w.toByteArray())
    }

    private fun handleFullHash(
        header: FluxCopyProtocol.FrameHeader,
        reader: BinaryReader,
        settings: EngineSettings
    ) {
        val file = storageInspector.resolveSafePath(reader.readStringU16())
        val respOp = FluxCopyProtocol.Opcodes.responseFor(header.opcode)
        if (file == null) {
            io.writeFrame(respOp, 0, header.requestId, BinaryWriter(17).writeU8(FluxCopyProtocol.Status.ERR_ACCESS_DENIED).writeI64(0L).writeI64(0L).toByteArray())
            return
        }
        val (status, hash) = fileEngine.computeFullHash(file, settings.ioBufferBytes)
        val w = BinaryWriter(17)
            .writeU8(status)
            .writeI64(if (file.exists()) file.length() else 0L)
            .writeI64(hash)
        io.writeFrame(respOp, 0, header.requestId, w.toByteArray())
    }

    private fun handlePullFile(
        header: FluxCopyProtocol.FrameHeader,
        reader: BinaryReader,
        settings: EngineSettings
    ) {
        val offset = reader.readI64()
        val length = reader.readI64()
        val reqPath = reader.readStringU16()
        val file = storageInspector.resolveSafePath(reqPath)

        if (file == null) {
            io.writeFrame(
                FluxCopyProtocol.Opcodes.responseFor(header.opcode),
                0,
                header.requestId,
                BinaryWriter(32)
                    .writeU8(FluxCopyProtocol.Status.ERR_ACCESS_DENIED)
                    .writeI64(0L).writeI64(0L).writeI64(0L)
                    .toByteArray()
            )
            return
        }

        val expectedTotal = if (file.exists()) {
            if (length < 0L) (file.length() - offset).coerceAtLeast(0L) else length
        } else 0L

        val started = System.currentTimeMillis()
        telemetry.startWorkerTransfer(
            workerId = workerId,
            remoteAddress = remoteAddr,
            clientName = clientName,
            direction = TransferDirection.PULL_TO_PC,
            fileName = file.name,
            totalBytes = expectedTotal
        )

        val result = fileEngine.pullFile(
            file = file,
            offset = offset,
            requestedLength = length,
            flags = header.flags,
            requestId = header.requestId,
            ioBufferBytes = settings.ioBufferBytes,
            io = io,
            onBytesSent = { delta ->
                telemetry.addWorkerProgress(workerId, TransferDirection.PULL_TO_PC, delta)
            }
        )

        val elapsed = System.currentTimeMillis() - started
        telemetry.finishWorkerTransfer(
            workerId = workerId,
            direction = TransferDirection.PULL_TO_PC,
            summary = file.name,
            bytes = result.bytesTransferred,
            durationMs = elapsed,
            verifiedXxHash = (header.flags and FluxCopyProtocol.PullFlags.COMPUTE_XXHASH64) != 0
        )
    }

    private fun handlePushFile(
        header: FluxCopyProtocol.FrameHeader,
        reader: BinaryReader,
        settings: EngineSettings
    ) {
        val offset = reader.readI64()
        val transferBytes = reader.readI64()
        val totalFileSize = reader.readI64()
        val mtimeMs = reader.readI64()
        val reqPath = reader.readStringU16()
        val destFile = storageInspector.resolveSafePath(reqPath)

        if (destFile == null) {
            io.writeFrame(
                FluxCopyProtocol.Opcodes.responseFor(header.opcode),
                0,
                header.requestId,
                BinaryWriter(24)
                    .writeU8(FluxCopyProtocol.Status.ERR_ACCESS_DENIED)
                    .writeI64(0L).writeI64(0L)
                    .toByteArray()
            )
            return
        }

        var effectiveFlags = header.flags
        if (!settings.useTempPartFiles) {
            effectiveFlags = effectiveFlags and FluxCopyProtocol.PushFlags.USE_TEMP_PART.inv()
        }
        if (!settings.preallocateSpace) {
            effectiveFlags = effectiveFlags and FluxCopyProtocol.PushFlags.PREALLOCATE.inv()
        }
        if (!settings.autoMediaScan) {
            effectiveFlags = effectiveFlags and FluxCopyProtocol.PushFlags.TRIGGER_MEDIA_SCAN.inv()
        }

        val started = System.currentTimeMillis()
        telemetry.startWorkerTransfer(
            workerId = workerId,
            remoteAddress = remoteAddr,
            clientName = clientName,
            direction = TransferDirection.PUSH_TO_PHONE,
            fileName = destFile.name,
            totalBytes = transferBytes
        )

        val result = fileEngine.pushFile(
            destFile = destFile,
            offset = offset,
            transferBytes = transferBytes,
            totalFileSize = totalFileSize,
            mtimeMs = mtimeMs,
            flags = effectiveFlags,
            requestId = header.requestId,
            ioBufferBytes = settings.ioBufferBytes,
            io = io,
            onBytesReceived = { delta ->
                telemetry.addWorkerProgress(workerId, TransferDirection.PUSH_TO_PHONE, delta)
            }
        )

        val elapsed = System.currentTimeMillis() - started
        telemetry.finishWorkerTransfer(
            workerId = workerId,
            direction = TransferDirection.PUSH_TO_PHONE,
            summary = destFile.name,
            bytes = result.bytesTransferred,
            durationMs = elapsed,
            verifiedXxHash = (effectiveFlags and FluxCopyProtocol.PushFlags.VERIFY_XXHASH64) != 0
        )
    }

    private fun handlePullBatch(
        header: FluxCopyProtocol.FrameHeader,
        reader: BinaryReader,
        settings: EngineSettings
    ) {
        val count = reader.readI32()
        val paths = ArrayList<String>(count.coerceAtMost(65536))
        for (i in 0 until count) {
            paths.add(reader.readStringU16())
        }

        val started = System.currentTimeMillis()
        telemetry.startWorkerTransfer(
            workerId = workerId,
            remoteAddress = remoteAddr,
            clientName = clientName,
            direction = TransferDirection.PULL_TO_PC,
            fileName = "Ráfaga ($count archivos)",
            totalBytes = 0L
        )

        val res = fileEngine.pullBatchStream(
            requestedPaths = paths,
            requestId = header.requestId,
            ioBufferBytes = settings.ioBufferBytes,
            io = io,
            onBytesSent = { delta ->
                telemetry.addWorkerProgress(workerId, TransferDirection.PULL_TO_PC, delta)
            }
        )

        val elapsed = System.currentTimeMillis() - started
        telemetry.finishWorkerTransfer(
            workerId = workerId,
            direction = TransferDirection.PULL_TO_PC,
            summary = "Lote ${res.succeededCount} archivos",
            bytes = res.totalBytes,
            durationMs = elapsed,
            verifiedXxHash = true,
            filesCount = res.succeededCount
        )
    }

    private fun handlePushBatch(
        header: FluxCopyProtocol.FrameHeader,
        reader: BinaryReader,
        settings: EngineSettings
    ) {
        val count = reader.readI32()
        var effectiveFlags = header.flags
        if (!settings.autoMediaScan) {
            effectiveFlags = effectiveFlags and 0x04.inv()
        }

        val started = System.currentTimeMillis()
        telemetry.startWorkerTransfer(
            workerId = workerId,
            remoteAddress = remoteAddr,
            clientName = clientName,
            direction = TransferDirection.PUSH_TO_PHONE,
            fileName = "Ráfaga entrante ($count archivos)",
            totalBytes = 0L
        )

        val res = fileEngine.pushBatchStream(
            itemCount = count,
            flags = effectiveFlags,
            requestId = header.requestId,
            ioBufferBytes = settings.ioBufferBytes,
            io = io,
            onBytesReceived = { delta ->
                telemetry.addWorkerProgress(workerId, TransferDirection.PUSH_TO_PHONE, delta)
            }
        )

        val elapsed = System.currentTimeMillis() - started
        telemetry.finishWorkerTransfer(
            workerId = workerId,
            direction = TransferDirection.PUSH_TO_PHONE,
            summary = "Lote ${res.succeededCount} archivos",
            bytes = res.totalBytes,
            durationMs = elapsed,
            verifiedXxHash = (effectiveFlags and 0x01) != 0,
            filesCount = res.succeededCount
        )
    }

    private fun handleClipboardGet(header: FluxCopyProtocol.FrameHeader) {
        var text = ""
        var ok = false
        val latch = CountDownLatch(1)
        mainHandler.post {
            try {
                val cm = context.getSystemService(Context.CLIPBOARD_SERVICE) as? ClipboardManager
                val clip = cm?.primaryClip
                if (clip != null && clip.itemCount > 0) {
                    text = clip.getItemAt(0).coerceToText(context)?.toString() ?: ""
                    ok = true
                }
            } catch (_: Throwable) {
            } finally {
                latch.countDown()
            }
        }
        latch.await(1500L, TimeUnit.MILLISECONDS)
        val status = if (ok) FluxCopyProtocol.Status.OK else FluxCopyProtocol.Status.ERR_ACCESS_DENIED
        val payload = BinaryWriter(16 + text.length)
            .writeU8(status)
            .writeStringU32(text)
            .toByteArray()
        io.writeFrame(FluxCopyProtocol.Opcodes.responseFor(header.opcode), 0, header.requestId, payload)
    }

    private fun handleClipboardSet(header: FluxCopyProtocol.FrameHeader, reader: BinaryReader) {
        val text = reader.readStringU32()
        var ok = false
        val latch = CountDownLatch(1)
        mainHandler.post {
            try {
                val cm = context.getSystemService(Context.CLIPBOARD_SERVICE) as? ClipboardManager
                cm?.setPrimaryClip(ClipData.newPlainText("FluxCopy PC", text))
                ok = true
            } catch (_: Throwable) {
            } finally {
                latch.countDown()
            }
        }
        latch.await(1500L, TimeUnit.MILLISECONDS)
        val status = if (ok) FluxCopyProtocol.Status.OK else FluxCopyProtocol.Status.ERR_IO
        io.writeSingleByteStatusFrame(FluxCopyProtocol.Opcodes.responseFor(header.opcode), header.requestId, status)
    }

    private fun handleDeviceMetrics(header: FluxCopyProtocol.FrameHeader) {
        val snap = storageInspector.getDeviceMetrics()
        val tel = telemetry.state.value
        val payload = BinaryWriter(36)
            .writeU8(snap.batteryPercent)
            .writeU8(if (snap.isCharging) 1 else 0)
            .writeU16(snap.batteryTempTenthsC and 0xFFFF)
            .writeI64(snap.freeStorageBytes)
            .writeU16(tel.activeWorkers.size)
            .writeI64(tel.currentRxBytesPerSec)
            .writeI64(tel.currentTxBytesPerSec)
            .toByteArray()
        io.writeFrame(FluxCopyProtocol.Opcodes.responseFor(header.opcode), 0, header.requestId, payload)
    }

    private fun handleMediaScan(header: FluxCopyProtocol.FrameHeader, reader: BinaryReader) {
        val count = reader.readU16()
        val validPaths = ArrayList<String>(count)
        for (i in 0 until count) {
            val resolved = storageInspector.resolveSafePath(reader.readStringU16())
            if (resolved != null && resolved.exists()) {
                validPaths.add(resolved.absolutePath)
            }
        }
        if (validPaths.isNotEmpty()) {
            storageInspector.enqueueMediaScanBatch(validPaths)
        }
        io.writeSingleByteStatusFrame(
            FluxCopyProtocol.Opcodes.responseFor(header.opcode),
            header.requestId,
            FluxCopyProtocol.Status.OK
        )
    }

    private fun handleEngineShutdown(header: FluxCopyProtocol.FrameHeader) {
        val force = (header.flags and 0x01) != 0
        val (willShutdown, originCode) = onRemoteShutdownRequest(force)
        val payload = BinaryWriter(3)
            .writeU8(FluxCopyProtocol.Status.OK)
            .writeU8(if (willShutdown) 1 else 0)
            .writeU8(originCode)
            .toByteArray()
        io.writeFrame(FluxCopyProtocol.Opcodes.responseFor(header.opcode), 0, header.requestId, payload)
    }

    private fun handleEngineStatus(header: FluxCopyProtocol.FrameHeader) {
        val tel = telemetry.state.value
        val payload = BinaryWriter(6)
            .writeU8(FluxCopyProtocol.Status.OK)
            .writeU8(tel.launchOrigin.code)
            .writeU16(tel.port)
            .writeU16(tel.activeWorkers.size)
            .toByteArray()
        io.writeFrame(FluxCopyProtocol.Opcodes.responseFor(header.opcode), 0, header.requestId, payload)
    }

    private fun isLoopbackAddress(): Boolean {
        return try {
            val addr = (channel.remoteAddress as? InetSocketAddress)?.address
            addr != null && (addr.isLoopbackAddress || addr == InetAddress.getLoopbackAddress())
        } catch (_: Throwable) {
            false
        }
    }

    private fun constantTimeEquals(a: String, b: String): Boolean {
        val aBytes = a.toByteArray(Charsets.UTF_8)
        val bBytes = b.toByteArray(Charsets.UTF_8)
        return MessageDigest.isEqual(aBytes, bBytes)
    }
}
