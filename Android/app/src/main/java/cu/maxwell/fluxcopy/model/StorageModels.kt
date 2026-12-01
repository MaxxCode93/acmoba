package cu.maxwell.fluxcopy.model

data class StorageRootInfo(
    val id: String,
    val label: String,
    val path: String,
    val totalBytes: Long,
    val freeBytes: Long,
    val isRemovable: Boolean
)

data class DeviceMetricsSnapshot(
    val batteryPercent: Int,
    val isCharging: Boolean,
    val batteryTempTenthsC: Int,
    val freeStorageBytes: Long,
    val totalStorageBytes: Long
)

data class StorageBenchmarkResult(
    val writeSpeedMBps: Double,
    val readSpeedMBps: Double,
    val hashSpeedMBps: Double,
    val testSizeMB: Int,
    val bufferSizeKB: Int
)
