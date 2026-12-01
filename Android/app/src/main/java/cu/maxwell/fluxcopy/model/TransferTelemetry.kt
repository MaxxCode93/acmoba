package cu.maxwell.fluxcopy.model

enum class TransferDirection {
    PULL_TO_PC,
    PUSH_TO_PHONE,
    SCAN,
    HASH
}

data class ActiveWorkerStream(
    val workerId: Int,
    val remoteAddress: String,
    val clientName: String,
    val direction: TransferDirection,
    val fileName: String,
    val bytesTransferred: Long,
    val totalBytes: Long,
    val startedAtMs: Long
) {
    val progress: Float
        get() = if (totalBytes > 0L) (bytesTransferred.toFloat() / totalBytes.toFloat()).coerceIn(0f, 1f) else 0f
}

data class TransferHistoryItem(
    val id: Long,
    val direction: TransferDirection,
    val summary: String,
    val bytes: Long,
    val durationMs: Long,
    val verifiedXxHash: Boolean,
    val timestampMs: Long
) {
    val speedBytesPerSec: Long
        get() = if (durationMs > 0L) (bytes * 1000L) / durationMs else bytes
}

enum class EngineLogLevel {
    INFO,
    SUCCESS,
    WARN,
    ERROR
}

data class EngineLogEntry(
    val id: Long,
    val timestampMs: Long,
    val level: EngineLogLevel,
    val message: String
)

data class NetworkEndpointInfo(
    val label: String,
    val address: String,
    val isUsbTethering: Boolean = false,
    val isLoopbackAdb: Boolean = false
)

enum class EngineLaunchOrigin(val code: Int) {
    NONE(0),
    MANUAL(1),
    PC_AUTO(2)
}

data class ServerTelemetryState(
    val isRunning: Boolean = false,
    val isStarting: Boolean = false,
    val launchOrigin: EngineLaunchOrigin = EngineLaunchOrigin.NONE,
    val port: Int = 39876,
    val activeConnections: Int = 0,
    val activeWorkers: List<ActiveWorkerStream> = emptyList(),
    val currentTxBytesPerSec: Long = 0L,
    val currentRxBytesPerSec: Long = 0L,
    val peakBytesPerSec: Long = 0L,
    val totalBytesSent: Long = 0L,
    val totalBytesReceived: Long = 0L,
    val totalFilesTransferred: Long = 0L,
    val endpoints: List<NetworkEndpointInfo> = emptyList(),
    val nsdRegisteredName: String? = null,
    val history: List<TransferHistoryItem> = emptyList(),
    val logs: List<EngineLogEntry> = emptyList(),
    val lastError: String? = null
) {
    val combinedBytesPerSec: Long
        get() = currentTxBytesPerSec + currentRxBytesPerSec
}
