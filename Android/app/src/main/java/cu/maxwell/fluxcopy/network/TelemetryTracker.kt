package cu.maxwell.fluxcopy.network

import cu.maxwell.fluxcopy.model.ActiveWorkerStream
import cu.maxwell.fluxcopy.model.EngineLaunchOrigin
import cu.maxwell.fluxcopy.model.EngineLogEntry
import cu.maxwell.fluxcopy.model.EngineLogLevel
import cu.maxwell.fluxcopy.model.NetworkEndpointInfo
import cu.maxwell.fluxcopy.model.ServerTelemetryState
import cu.maxwell.fluxcopy.model.TransferDirection
import cu.maxwell.fluxcopy.model.TransferHistoryItem
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import java.util.concurrent.ConcurrentHashMap
import java.util.concurrent.atomic.AtomicInteger
import java.util.concurrent.atomic.AtomicLong

class TelemetryTracker {
    private val _state = MutableStateFlow(ServerTelemetryState())
    val state: StateFlow<ServerTelemetryState> = _state.asStateFlow()

    private val activeConnCount = AtomicInteger(0)
    private val totalSent = AtomicLong(0L)
    private val totalReceived = AtomicLong(0L)
    private val totalFiles = AtomicLong(0L)

    private val windowSent = AtomicLong(0L)
    private val windowReceived = AtomicLong(0L)
    private val peakSpeed = AtomicLong(0L)

    private val logSeq = AtomicLong(0L)
    private val historySeq = AtomicLong(0L)

    private val activeWorkers = ConcurrentHashMap<Int, ActiveWorkerStream>()
    private var samplerJob: Job? = null

    fun startSampling(scope: CoroutineScope, port: Int, endpoints: List<NetworkEndpointInfo>) {
        samplerJob?.cancel()
        _state.update {
            it.copy(
                isRunning = true,
                isStarting = false,
                port = port,
                endpoints = endpoints,
                lastError = null
            )
        }
        samplerJob = scope.launch {
            var lastTickMs = System.currentTimeMillis()
            while (isActive) {
                delay(500L)
                val now = System.currentTimeMillis()
                val elapsedMs = (now - lastTickMs).coerceAtLeast(1L)
                lastTickMs = now

                val sentDelta = windowSent.getAndSet(0L)
                val recvDelta = windowReceived.getAndSet(0L)
                val txRate = (sentDelta * 1000L) / elapsedMs
                val rxRate = (recvDelta * 1000L) / elapsedMs
                val combined = txRate + rxRate

                var prevPeak = peakSpeed.get()
                while (combined > prevPeak && !peakSpeed.compareAndSet(prevPeak, combined)) {
                    prevPeak = peakSpeed.get()
                }

                _state.update { curr ->
                    curr.copy(
                        activeConnections = activeConnCount.get(),
                        activeWorkers = activeWorkers.values.sortedBy { it.workerId },
                        currentTxBytesPerSec = txRate,
                        currentRxBytesPerSec = rxRate,
                        peakBytesPerSec = peakSpeed.get(),
                        totalBytesSent = totalSent.get(),
                        totalBytesReceived = totalReceived.get(),
                        totalFilesTransferred = totalFiles.get()
                    )
                }
            }
        }
    }

    fun setStopped() {
        samplerJob?.cancel()
        samplerJob = null
        activeWorkers.clear()
        activeConnCount.set(0)
        windowSent.set(0L)
        windowReceived.set(0L)
        _state.update {
            it.copy(
                isRunning = false,
                isStarting = false,
                launchOrigin = EngineLaunchOrigin.NONE,
                activeConnections = 0,
                activeWorkers = emptyList(),
                currentTxBytesPerSec = 0L,
                currentRxBytesPerSec = 0L,
                nsdRegisteredName = null
            )
        }
    }

    fun setLaunchOrigin(origin: EngineLaunchOrigin) {
        _state.update { it.copy(launchOrigin = origin) }
    }

    fun setStarting(starting: Boolean) {
        _state.update { it.copy(isStarting = starting, lastError = null) }
    }

    fun setError(message: String) {
        _state.update {
            it.copy(
                isStarting = false,
                isRunning = false,
                launchOrigin = EngineLaunchOrigin.NONE,
                lastError = message
            )
        }
        log(EngineLogLevel.ERROR, message)
    }

    fun setNsdName(name: String?) {
        _state.update { it.copy(nsdRegisteredName = name) }
    }

    fun updateEndpoints(endpoints: List<NetworkEndpointInfo>) {
        _state.update { it.copy(endpoints = endpoints) }
    }

    fun onConnectionOpened() {
        activeConnCount.incrementAndGet()
    }

    fun onConnectionClosed(workerId: Int) {
        activeConnCount.updateAndGet { (it - 1).coerceAtLeast(0) }
        activeWorkers.remove(workerId)
    }

    fun startWorkerTransfer(
        workerId: Int,
        remoteAddress: String,
        clientName: String,
        direction: TransferDirection,
        fileName: String,
        totalBytes: Long
    ) {
        activeWorkers[workerId] = ActiveWorkerStream(
            workerId = workerId,
            remoteAddress = remoteAddress,
            clientName = clientName,
            direction = direction,
            fileName = fileName,
            bytesTransferred = 0L,
            totalBytes = totalBytes,
            startedAtMs = System.currentTimeMillis()
        )
    }

    fun addWorkerProgress(workerId: Int, direction: TransferDirection, deltaBytes: Long) {
        if (deltaBytes <= 0L) return
        when (direction) {
            TransferDirection.PULL_TO_PC -> {
                windowSent.addAndGet(deltaBytes)
                totalSent.addAndGet(deltaBytes)
            }
            TransferDirection.PUSH_TO_PHONE -> {
                windowReceived.addAndGet(deltaBytes)
                totalReceived.addAndGet(deltaBytes)
            }
            else -> Unit
        }
        activeWorkers.computeIfPresent(workerId) { _, existing ->
            existing.copy(bytesTransferred = existing.bytesTransferred + deltaBytes)
        }
    }

    fun finishWorkerTransfer(
        workerId: Int,
        direction: TransferDirection,
        summary: String,
        bytes: Long,
        durationMs: Long,
        verifiedXxHash: Boolean,
        filesCount: Int = 1
    ) {
        activeWorkers.remove(workerId)
        if (filesCount > 0 && (direction == TransferDirection.PULL_TO_PC || direction == TransferDirection.PUSH_TO_PHONE)) {
            totalFiles.addAndGet(filesCount.toLong())
        }
        val item = TransferHistoryItem(
            id = historySeq.incrementAndGet(),
            direction = direction,
            summary = summary,
            bytes = bytes,
            durationMs = durationMs.coerceAtLeast(1L),
            verifiedXxHash = verifiedXxHash,
            timestampMs = System.currentTimeMillis()
        )
        _state.update { curr ->
            curr.copy(history = (listOf(item) + curr.history).take(60))
        }
    }

    fun log(level: EngineLogLevel, message: String) {
        val entry = EngineLogEntry(
            id = logSeq.incrementAndGet(),
            timestampMs = System.currentTimeMillis(),
            level = level,
            message = message
        )
        _state.update { curr ->
            curr.copy(logs = (listOf(entry) + curr.logs).take(120))
        }
    }

    fun resetCounters() {
        totalSent.set(0L)
        totalReceived.set(0L)
        totalFiles.set(0L)
        peakSpeed.set(0L)
        _state.update {
            it.copy(
                totalBytesSent = 0L,
                totalBytesReceived = 0L,
                totalFilesTransferred = 0L,
                peakBytesPerSec = 0L,
                history = emptyList()
            )
        }
    }
}
