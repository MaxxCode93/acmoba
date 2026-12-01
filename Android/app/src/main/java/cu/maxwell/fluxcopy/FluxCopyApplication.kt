package cu.maxwell.fluxcopy

import android.app.Application
import cu.maxwell.fluxcopy.model.SettingsRepository
import cu.maxwell.fluxcopy.network.TelemetryTracker
import cu.maxwell.fluxcopy.storage.StorageInspector

class FluxCopyApplication : Application() {
    lateinit var settingsRepository: SettingsRepository
        private set
    lateinit var storageInspector: StorageInspector
        private set
    lateinit var telemetryTracker: TelemetryTracker
        private set

    override fun onCreate() {
        super.onCreate()
        settingsRepository = SettingsRepository(this)
        storageInspector = StorageInspector(this)
        telemetryTracker = TelemetryTracker()
    }
}
