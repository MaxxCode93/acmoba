package cu.maxwell.fluxcopy.model

import android.content.Context
import android.content.SharedPreferences
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import java.security.SecureRandom

enum class BufferProfile(val label: String, val bytes: Int) {
    BALANCED_512K("512 KB (Equilibrado)", 512 * 1024),
    TURBO_1M("1 MB (Recomendado)", 1024 * 1024),
    ULTRA_2M("2 MB (USB 3.x / Wi-Fi 6)", 2 * 1024 * 1024),
    EXTREME_4M("4 MB (Máxima ráfaga)", 4 * 1024 * 1024);

    companion object {
        fun fromBytes(bytes: Int): BufferProfile =
            entries.firstOrNull { it.bytes == bytes } ?: TURBO_1M
    }
}

data class EngineSettings(
    val port: Int = DEFAULT_PORT,
    val sessionPin: String = generatePin(),
    val trustLocalhostAdb: Boolean = true,
    val requirePinOnNetwork: Boolean = true,
    val ioBufferBytes: Int = BufferProfile.TURBO_1M.bytes,
    val maxParallelWorkers: Int = 6,
    val useTempPartFiles: Boolean = true,
    val preallocateSpace: Boolean = true,
    val autoMediaScan: Boolean = true,
    val excludeJunkInScan: Boolean = true,
    val enableNsdDiscovery: Boolean = true,
    val keepWakeLockWhileRunning: Boolean = true
) {
    companion object {
        const val DEFAULT_PORT = 39876
        private val random = SecureRandom()

        fun generatePin(): String {
            val code = random.nextInt(900000) + 100000
            return code.toString()
        }
    }
}

class SettingsRepository(context: Context) {
    private val prefs: SharedPreferences =
        context.applicationContext.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)

    private val _settings = MutableStateFlow(loadFromPrefs())
    val settings: StateFlow<EngineSettings> = _settings.asStateFlow()

    private fun loadFromPrefs(): EngineSettings {
        val savedPin = prefs.getString(KEY_PIN, null) ?: EngineSettings.generatePin().also {
            prefs.edit().putString(KEY_PIN, it).apply()
        }
        var savedPort = prefs.getInt(KEY_PORT, EngineSettings.DEFAULT_PORT).coerceIn(1024, 65535)
        if (!prefs.getBoolean(KEY_PORT_MIGRATED_V2, false)) {
            if (savedPort == 9876) {
                savedPort = EngineSettings.DEFAULT_PORT
                prefs.edit().putInt(KEY_PORT, savedPort).putBoolean(KEY_PORT_MIGRATED_V2, true).apply()
            } else {
                prefs.edit().putBoolean(KEY_PORT_MIGRATED_V2, true).apply()
            }
        }
        return EngineSettings(
            port = savedPort,
            sessionPin = savedPin,
            trustLocalhostAdb = prefs.getBoolean(KEY_TRUST_ADB, true),
            requirePinOnNetwork = prefs.getBoolean(KEY_REQUIRE_PIN_NET, true),
            ioBufferBytes = prefs.getInt(KEY_IO_BUFFER, BufferProfile.TURBO_1M.bytes),
            maxParallelWorkers = prefs.getInt(KEY_MAX_WORKERS, 6).coerceIn(1, 16),
            useTempPartFiles = prefs.getBoolean(KEY_TEMP_PART, true),
            preallocateSpace = prefs.getBoolean(KEY_PREALLOC, true),
            autoMediaScan = prefs.getBoolean(KEY_MEDIA_SCAN, true),
            excludeJunkInScan = prefs.getBoolean(KEY_EXCLUDE_JUNK, true),
            enableNsdDiscovery = prefs.getBoolean(KEY_NSD, true),
            keepWakeLockWhileRunning = prefs.getBoolean(KEY_WAKELOCK, true)
        )
    }

    fun update(transform: (EngineSettings) -> EngineSettings) {
        val updated = transform(_settings.value)
        _settings.value = updated
        prefs.edit()
            .putInt(KEY_PORT, updated.port)
            .putString(KEY_PIN, updated.sessionPin)
            .putBoolean(KEY_TRUST_ADB, updated.trustLocalhostAdb)
            .putBoolean(KEY_REQUIRE_PIN_NET, updated.requirePinOnNetwork)
            .putInt(KEY_IO_BUFFER, updated.ioBufferBytes)
            .putInt(KEY_MAX_WORKERS, updated.maxParallelWorkers)
            .putBoolean(KEY_TEMP_PART, updated.useTempPartFiles)
            .putBoolean(KEY_PREALLOC, updated.preallocateSpace)
            .putBoolean(KEY_MEDIA_SCAN, updated.autoMediaScan)
            .putBoolean(KEY_EXCLUDE_JUNK, updated.excludeJunkInScan)
            .putBoolean(KEY_NSD, updated.enableNsdDiscovery)
            .putBoolean(KEY_WAKELOCK, updated.keepWakeLockWhileRunning)
            .apply()
    }

    fun rotatePin(): String {
        val newPin = EngineSettings.generatePin()
        update { it.copy(sessionPin = newPin) }
        return newPin
    }

    companion object {
        private const val PREFS_NAME = "fluxcopy_prefs"
        private const val KEY_PORT = "port"
        private const val KEY_PORT_MIGRATED_V2 = "port_migrated_39876"
        private const val KEY_PIN = "session_pin"
        private const val KEY_TRUST_ADB = "trust_adb_localhost"
        private const val KEY_REQUIRE_PIN_NET = "require_pin_network"
        private const val KEY_IO_BUFFER = "io_buffer_bytes"
        private const val KEY_MAX_WORKERS = "max_workers"
        private const val KEY_TEMP_PART = "use_temp_part"
        private const val KEY_PREALLOC = "preallocate_space"
        private const val KEY_MEDIA_SCAN = "auto_media_scan"
        private const val KEY_EXCLUDE_JUNK = "exclude_junk"
        private const val KEY_NSD = "enable_nsd"
        private const val KEY_WAKELOCK = "keep_wakelock"
    }
}
