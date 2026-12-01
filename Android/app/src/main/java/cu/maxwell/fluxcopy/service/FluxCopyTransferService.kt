package cu.maxwell.fluxcopy.service

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.net.wifi.WifiManager
import android.os.Build
import android.os.IBinder
import android.os.PowerManager
import androidx.core.app.NotificationCompat
import androidx.core.app.ServiceCompat
import cu.maxwell.fluxcopy.FluxCopyApplication
import cu.maxwell.fluxcopy.MainActivity
import cu.maxwell.fluxcopy.R
import cu.maxwell.fluxcopy.model.EngineLaunchOrigin
import cu.maxwell.fluxcopy.model.EngineLogLevel
import cu.maxwell.fluxcopy.model.ServerTelemetryState
import cu.maxwell.fluxcopy.network.FluxCopyTcpServer
import cu.maxwell.fluxcopy.network.NsdAnnouncer
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.collectLatest
import kotlinx.coroutines.launch
import java.util.Locale
import java.util.UUID

class FluxCopyTransferService : Service() {

    private val serviceScope = CoroutineScope(SupervisorJob() + Dispatchers.Main.immediate)
    private var tcpServer: FluxCopyTcpServer? = null
    private var nsdAnnouncer: NsdAnnouncer? = null
    private var wakeLock: PowerManager.WakeLock? = null
    private var wifiLock: WifiManager.WifiLock? = null
    private var telemetryJob: Job? = null

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onCreate() {
        super.onCreate()
        createNotificationChannel()
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        val action = intent?.action
        val hasInternalToken = intent?.getStringExtra(EXTRA_INTERNAL_TOKEN) == PROCESS_TOKEN
        when (action) {
            ACTION_STOP -> {
                if (hasInternalToken) {
                    stopEngine()
                    stopSelf()
                }
                return START_NOT_STICKY
            }
            ACTION_REFRESH_ENDPOINTS -> {
                if (hasInternalToken) {
                    val app = application as FluxCopyApplication
                    app.telemetryTracker.updateEndpoints(NsdAnnouncer.discoverEndpoints())
                }
                return START_NOT_STICKY
            }
            ACTION_REMOTE_START -> {
                startEngine(EngineLaunchOrigin.PC_AUTO)
                return START_NOT_STICKY
            }
            ACTION_START, null -> {
                startEngine(EngineLaunchOrigin.MANUAL)
                return START_NOT_STICKY
            }
            else -> return START_NOT_STICKY
        }
    }

    private fun startEngine(requestedOrigin: EngineLaunchOrigin) {
        val app = application as FluxCopyApplication
        val settings = app.settingsRepository.settings.value

        val initialNotification = buildNotification(app.telemetryTracker.state.value, settings.port)
        try {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                ServiceCompat.startForeground(
                    this,
                    NOTIFICATION_ID,
                    initialNotification,
                    ServiceInfo.FOREGROUND_SERVICE_TYPE_DATA_SYNC
                )
            } else {
                startForeground(NOTIFICATION_ID, initialNotification)
            }
        } catch (ex: Exception) {
            app.telemetryTracker.appendLog(
                EngineLogLevel.WARN,
                "Inicio en primer plano bloqueado por el sistema (${ex.javaClass.simpleName}); esperando fallback"
            )
            stopSelf()
            return
        }

        val existing = tcpServer
        if (existing != null && existing.isActiveOrStarting) {
            if (requestedOrigin == EngineLaunchOrigin.MANUAL) {
                app.telemetryTracker.setLaunchOrigin(EngineLaunchOrigin.MANUAL)
            }
            return
        }

        app.telemetryTracker.setLaunchOrigin(requestedOrigin)

        if (settings.keepWakeLockWhileRunning) {
            acquireLocks()
        }

        val server = FluxCopyTcpServer(
            context = this,
            settingsProvider = { app.settingsRepository.settings.value },
            storageInspector = app.storageInspector,
            telemetry = app.telemetryTracker,
            onRemoteShutdownRequest = { force -> handleRemoteShutdownRequest(force) }
        )
        tcpServer = server

        server.start(
            preferredPort = settings.port,
            onBound = { actualPort ->
                serviceScope.launch {
                    if (settings.enableNsdDiscovery) {
                        val announcer = NsdAnnouncer(this@FluxCopyTransferService, app.telemetryTracker)
                        nsdAnnouncer = announcer
                        announcer.register(actualPort)
                    }
                    observeTelemetryForNotification(app)
                }
            },
            onFatalFailure = {
                serviceScope.launch {
                    stopEnginePreservingError()
                    stopSelf()
                }
            }
        )
    }

    private fun handleRemoteShutdownRequest(force: Boolean): Pair<Boolean, Int> {
        val app = application as FluxCopyApplication
        val state = app.telemetryTracker.state.value
        val origin = state.launchOrigin
        val canStop = force || (origin == EngineLaunchOrigin.PC_AUTO && state.activeWorkers.isEmpty())
        if (canStop) {
            serviceScope.launch {
                delay(150L)
                stopEngine()
                stopSelf()
            }
        }
        return canStop to origin.code
    }

    private fun observeTelemetryForNotification(app: FluxCopyApplication) {
        telemetryJob?.cancel()
        telemetryJob = serviceScope.launch {
            var lastNotifyKey = ""
            app.telemetryTracker.state.collectLatest { state ->
                val text = formatNotificationSummary(state)
                val key = "${state.isRunning}|${state.port}|$text"
                if (key != lastNotifyKey) {
                    lastNotifyKey = key
                    val nm = getSystemService(Context.NOTIFICATION_SERVICE) as NotificationManager
                    nm.notify(NOTIFICATION_ID, buildNotification(state, state.port))
                }
            }
        }
    }

    private fun stopEngine() {
        telemetryJob?.cancel()
        telemetryJob = null
        nsdAnnouncer?.unregister()
        nsdAnnouncer = null
        tcpServer?.stop()
        tcpServer = null
        releaseLocks()
        ServiceCompat.stopForeground(this, ServiceCompat.STOP_FOREGROUND_REMOVE)
    }

    private fun stopEnginePreservingError() {
        telemetryJob?.cancel()
        telemetryJob = null
        nsdAnnouncer?.unregister()
        nsdAnnouncer = null
        tcpServer = null
        releaseLocks()
        ServiceCompat.stopForeground(this, ServiceCompat.STOP_FOREGROUND_REMOVE)
    }

    private fun acquireLocks() {
        val app = application as FluxCopyApplication
        try {
            val pm = getSystemService(Context.POWER_SERVICE) as? PowerManager
            if (pm != null && wakeLock == null) {
                wakeLock = pm.newWakeLock(
                    PowerManager.PARTIAL_WAKE_LOCK,
                    "FluxCopy::TransferWakeLock"
                ).apply {
                    setReferenceCounted(false)
                    acquire(6 * 60 * 60 * 1000L)
                }
            }

            val wm = applicationContext.getSystemService(Context.WIFI_SERVICE) as? WifiManager
            if (wm != null && wifiLock == null) {
                val lockMode = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                    WifiManager.WIFI_MODE_FULL_LOW_LATENCY
                } else {
                    @Suppress("DEPRECATION")
                    WifiManager.WIFI_MODE_FULL_HIGH_PERF
                }
                wifiLock = wm.createWifiLock(lockMode, "FluxCopy::HighPerfWifiLock").apply {
                    setReferenceCounted(false)
                    acquire()
                }
            }
        } catch (t: Throwable) {
            app.telemetryTracker.log(EngineLogLevel.WARN, "No se pudo adquirir WakeLock/WifiLock: ${t.message}")
        }
    }

    private fun releaseLocks() {
        try {
            if (wakeLock?.isHeld == true) wakeLock?.release()
        } catch (_: Throwable) {
        }
        wakeLock = null

        try {
            if (wifiLock?.isHeld == true) wifiLock?.release()
        } catch (_: Throwable) {
        }
        wifiLock = null
    }

    private fun createNotificationChannel() {
        val nm = getSystemService(Context.NOTIFICATION_SERVICE) as NotificationManager
        val channel = NotificationChannel(
            getString(R.string.notification_channel_id),
            getString(R.string.notification_channel_name),
            NotificationManager.IMPORTANCE_LOW
        ).apply {
            description = getString(R.string.notification_channel_desc)
            setShowBadge(false)
        }
        nm.createNotificationChannel(channel)
    }

    private fun buildNotification(state: ServerTelemetryState, port: Int): Notification {
        val openIntent = Intent(this, MainActivity::class.java).apply {
            flags = Intent.FLAG_ACTIVITY_SINGLE_TOP or Intent.FLAG_ACTIVITY_CLEAR_TOP
        }
        val openPending = PendingIntent.getActivity(
            this,
            0,
            openIntent,
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
        )

        val stopIntent = Intent(this, FluxCopyTransferService::class.java).apply {
            action = ACTION_STOP
            putExtra(EXTRA_INTERNAL_TOKEN, PROCESS_TOKEN)
        }
        val stopPending = PendingIntent.getService(
            this,
            1,
            stopIntent,
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
        )

        val originTag = if (state.launchOrigin == EngineLaunchOrigin.PC_AUTO) " (PC)" else ""
        val title = when {
            state.isRunning -> "FluxCopy FLX1 activo · Puerto $port$originTag"
            state.isStarting -> "Iniciando FluxCopy..."
            else -> "FluxCopy"
        }
        val summary = formatNotificationSummary(state)
        return NotificationCompat.Builder(this, getString(R.string.notification_channel_id))
            .setSmallIcon(R.drawable.ic_fluxcopy_mark)
            .setContentTitle(title)
            .setContentText(summary)
            .setOngoing(true)
            .setOnlyAlertOnce(true)
            .setContentIntent(openPending)
            .addAction(0, "Detener", stopPending)
            .build()
    }

    private fun formatNotificationSummary(state: ServerTelemetryState): String {
        if (!state.isRunning) {
            return "Preparando servidor binario FLX1..."
        }
        val workers = state.activeWorkers.size
        val rate = state.combinedBytesPerSec
        return if (workers > 0 || rate > 0L) {
            val mbps = rate / (1024.0 * 1024.0)
            String.format(Locale.US, "%.1f MB/s · %d hilos activos", mbps, workers)
        } else {
            "Listo por USB (ADB) o Wi-Fi · ${state.activeConnections} clientes"
        }
    }

    override fun onDestroy() {
        stopEngine()
        serviceScope.cancel()
        super.onDestroy()
    }

    companion object {
        private const val NOTIFICATION_ID = 9876
        private const val EXTRA_INTERNAL_TOKEN = "internal_token"
        private val PROCESS_TOKEN: String = UUID.randomUUID().toString()

        const val ACTION_START = "cu.maxwell.fluxcopy.action.START"
        const val ACTION_REMOTE_START = "cu.maxwell.fluxcopy.action.REMOTE_START"
        const val ACTION_STOP = "cu.maxwell.fluxcopy.action.STOP"
        const val ACTION_REFRESH_ENDPOINTS = "cu.maxwell.fluxcopy.action.REFRESH_ENDPOINTS"

        fun start(context: Context) {
            val intent = Intent(context, FluxCopyTransferService::class.java).apply {
                action = ACTION_START
                putExtra(EXTRA_INTERNAL_TOKEN, PROCESS_TOKEN)
            }
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                context.startForegroundService(intent)
            } else {
                context.startService(intent)
            }
        }

        fun startRemote(context: Context) {
            val intent = Intent(context, FluxCopyTransferService::class.java).apply {
                action = ACTION_REMOTE_START
            }
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                context.startForegroundService(intent)
            } else {
                context.startService(intent)
            }
        }

        fun stop(context: Context) {
            val intent = Intent(context, FluxCopyTransferService::class.java).apply {
                action = ACTION_STOP
                putExtra(EXTRA_INTERNAL_TOKEN, PROCESS_TOKEN)
            }
            context.startService(intent)
        }

        fun refreshEndpoints(context: Context) {
            val intent = Intent(context, FluxCopyTransferService::class.java).apply {
                action = ACTION_REFRESH_ENDPOINTS
                putExtra(EXTRA_INTERNAL_TOKEN, PROCESS_TOKEN)
            }
            context.startService(intent)
        }
    }
}
