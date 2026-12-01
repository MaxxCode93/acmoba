package cu.maxwell.fluxcopy.ui

import android.app.Application
import android.content.Context
import android.os.PowerManager
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import cu.maxwell.fluxcopy.FluxCopyApplication
import cu.maxwell.fluxcopy.model.BufferProfile
import cu.maxwell.fluxcopy.model.EngineSettings
import cu.maxwell.fluxcopy.model.NetworkEndpointInfo
import cu.maxwell.fluxcopy.model.ServerTelemetryState
import cu.maxwell.fluxcopy.model.StorageBenchmarkResult
import cu.maxwell.fluxcopy.model.StorageRootInfo
import cu.maxwell.fluxcopy.network.NsdAnnouncer
import cu.maxwell.fluxcopy.service.FluxCopyTransferService
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.launch

data class SystemStatusUi(
    val hasFullStorageAccess: Boolean = false,
    val isBatteryOptimizationIgnored: Boolean = true,
    val storageRoots: List<StorageRootInfo> = emptyList(),
    val localEndpoints: List<NetworkEndpointInfo> = emptyList(),
    val isBenchmarkRunning: Boolean = false,
    val lastBenchmark: StorageBenchmarkResult? = null
)

class FluxCopyViewModel(application: Application) : AndroidViewModel(application) {
    private val app = application as FluxCopyApplication
    private val settingsRepo = app.settingsRepository
    private val storageInspector = app.storageInspector
    private val telemetryTracker = app.telemetryTracker

    val settings: StateFlow<EngineSettings> = settingsRepo.settings
    val telemetry: StateFlow<ServerTelemetryState> = telemetryTracker.state

    private val _systemStatus = MutableStateFlow(SystemStatusUi())
    val systemStatus: StateFlow<SystemStatusUi> = _systemStatus.asStateFlow()

    init {
        refreshSystemStatus()
    }

    fun refreshSystemStatus() {
        val pm = app.getSystemService(Context.POWER_SERVICE) as? PowerManager
        val ignoringBattery = pm?.isIgnoringBatteryOptimizations(app.packageName) ?: true
        val endpoints = NsdAnnouncer.discoverEndpoints()
        _systemStatus.value = _systemStatus.value.copy(
            hasFullStorageAccess = storageInspector.hasFullStorageAccess(),
            isBatteryOptimizationIgnored = ignoringBattery,
            storageRoots = storageInspector.listStorageRoots().take(4),
            localEndpoints = endpoints
        )
        if (telemetry.value.isRunning) {
            FluxCopyTransferService.refreshEndpoints(app)
        }
    }

    fun toggleServer() {
        val curr = telemetry.value
        if (curr.isStarting) return
        if (curr.isRunning) {
            FluxCopyTransferService.stop(app)
        } else {
            FluxCopyTransferService.start(app)
        }
    }

    fun rotatePin() {
        settingsRepo.rotatePin()
    }

    fun updatePort(port: Int) {
        val safePort = port.coerceIn(1024, 65535)
        settingsRepo.update { it.copy(port = safePort) }
    }

    fun setBufferProfile(profile: BufferProfile) {
        settingsRepo.update { it.copy(ioBufferBytes = profile.bytes) }
    }

    fun setMaxWorkers(workers: Int) {
        settingsRepo.update { it.copy(maxParallelWorkers = workers.coerceIn(1, 16)) }
    }

    fun updateSettings(transform: (EngineSettings) -> EngineSettings) {
        settingsRepo.update(transform)
    }

    fun resetTelemetryCounters() {
        telemetryTracker.resetCounters()
    }

    fun runDiskBenchmark() {
        if (_systemStatus.value.isBenchmarkRunning) return
        _systemStatus.value = _systemStatus.value.copy(isBenchmarkRunning = true)
        viewModelScope.launch {
            try {
                val res = storageInspector.runStorageBenchmark(
                    testSizeMB = 64,
                    bufferBytes = settings.value.ioBufferBytes
                )
                _systemStatus.value = _systemStatus.value.copy(
                    isBenchmarkRunning = false,
                    lastBenchmark = res
                )
            } catch (_: Throwable) {
                _systemStatus.value = _systemStatus.value.copy(isBenchmarkRunning = false)
            }
        }
    }
}
