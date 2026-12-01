package cu.maxwell.fluxcopy.network

import android.content.Context
import cu.maxwell.fluxcopy.model.EngineLogLevel
import cu.maxwell.fluxcopy.model.EngineSettings
import cu.maxwell.fluxcopy.protocol.ConnectionSession
import cu.maxwell.fluxcopy.storage.FastFileEngine
import cu.maxwell.fluxcopy.storage.StorageInspector
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import java.net.BindException
import java.net.InetSocketAddress
import java.net.StandardSocketOptions
import java.nio.channels.AsynchronousCloseException
import java.nio.channels.ServerSocketChannel
import java.util.concurrent.atomic.AtomicBoolean
import java.util.concurrent.atomic.AtomicInteger

class FluxCopyTcpServer(
    private val context: Context,
    private val settingsProvider: () -> EngineSettings,
    private val storageInspector: StorageInspector,
    private val telemetry: TelemetryTracker,
    private val onRemoteShutdownRequest: (force: Boolean) -> Pair<Boolean, Int> = { false to 0 }
) {
    private val fileEngine = FastFileEngine(storageInspector)
    private val workerSeq = AtomicInteger(0)
    private val activeFlag = AtomicBoolean(false)

    private var serverScope: CoroutineScope? = null
    private var acceptJob: Job? = null
    private var serverChannel: ServerSocketChannel? = null

    val isActiveOrStarting: Boolean
        get() = activeFlag.get()

    @Synchronized
    fun start(
        preferredPort: Int,
        onBound: (actualPort: Int) -> Unit = {},
        onFatalFailure: () -> Unit = {}
    ) {
        if (!activeFlag.compareAndSet(false, true)) {
            return
        }
        telemetry.setStarting(true)

        val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
        serverScope = scope

        acceptJob = scope.launch {
            var boundChannel: ServerSocketChannel? = null
            try {
                val (ssc, actualPort) = bindWithFallback(preferredPort)
                boundChannel = ssc
                serverChannel = ssc

                val endpoints = NsdAnnouncer.discoverEndpoints()
                telemetry.startSampling(scope, actualPort, endpoints)
                telemetry.log(
                    EngineLogLevel.SUCCESS,
                    "Motor FLX1 activo en puerto $actualPort (${endpoints.size} rutas)"
                )
                onBound(actualPort)

                while (isActive && ssc.isOpen) {
                    val client = ssc.accept()
                    try {
                        client.configureBlocking(true)
                        client.setOption(StandardSocketOptions.TCP_NODELAY, true)
                        client.setOption(StandardSocketOptions.SO_KEEPALIVE, true)
                        client.setOption(StandardSocketOptions.SO_RCVBUF, 2 * 1024 * 1024)
                        client.setOption(StandardSocketOptions.SO_SNDBUF, 2 * 1024 * 1024)
                    } catch (_: Throwable) {
                    }

                    val id = workerSeq.incrementAndGet()
                    scope.launch {
                        ConnectionSession(
                            context = context,
                            workerId = id,
                            channel = client,
                            settingsProvider = settingsProvider,
                            storageInspector = storageInspector,
                            fileEngine = fileEngine,
                            telemetry = telemetry,
                            onRemoteShutdownRequest = onRemoteShutdownRequest
                        ).run()
                    }
                }
            } catch (_: AsynchronousCloseException) {
                // Cierre controlado
            } catch (t: Throwable) {
                try {
                    boundChannel?.close()
                } catch (_: Throwable) {
                }
                serverChannel = null
                activeFlag.set(false)
                telemetry.setError("Error iniciando servidor TCP en puerto $preferredPort: ${t.message}")
                onFatalFailure()
            }
        }
    }

    private fun bindWithFallback(preferredPort: Int): Pair<ServerSocketChannel, Int> {
        val candidates = (preferredPort..(preferredPort + 15).coerceAtMost(65535)).toList() + listOf(0)
        var lastError: Throwable? = null

        for (candidate in candidates) {
            val ssc = ServerSocketChannel.open()
            try {
                ssc.setOption(StandardSocketOptions.SO_REUSEADDR, true)
                ssc.socket().reuseAddress = true
                ssc.setOption(StandardSocketOptions.SO_RCVBUF, 2 * 1024 * 1024)
                ssc.bind(InetSocketAddress("0.0.0.0", candidate), 64)
                val actualPort = (ssc.localAddress as InetSocketAddress).port
                if (actualPort != preferredPort) {
                    telemetry.log(
                        EngineLogLevel.WARN,
                        "Puerto $preferredPort ocupado; usando puerto libre $actualPort"
                    )
                }
                return ssc to actualPort
            } catch (be: BindException) {
                lastError = be
                try {
                    ssc.close()
                } catch (_: Throwable) {
                }
            } catch (t: Throwable) {
                try {
                    ssc.close()
                } catch (_: Throwable) {
                }
                throw t
            }
        }
        throw lastError ?: BindException("No hay puertos TCP disponibles")
    }

    @Synchronized
    fun stop() {
        activeFlag.set(false)
        try {
            serverChannel?.close()
        } catch (_: Throwable) {
        }
        serverChannel = null
        acceptJob?.cancel()
        acceptJob = null
        serverScope?.cancel()
        serverScope = null
        telemetry.setStopped()
        telemetry.log(EngineLogLevel.INFO, "Motor FLX1 detenido")
    }
}
