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
import java.net.InetSocketAddress
import java.net.StandardSocketOptions
import java.nio.channels.AsynchronousCloseException
import java.nio.channels.ServerSocketChannel
import java.util.concurrent.atomic.AtomicInteger

class FluxCopyTcpServer(
    private val context: Context,
    private val settingsProvider: () -> EngineSettings,
    private val storageInspector: StorageInspector,
    private val telemetry: TelemetryTracker
) {
    private val fileEngine = FastFileEngine(storageInspector)
    private val workerSeq = AtomicInteger(0)

    private var serverScope: CoroutineScope? = null
    private var acceptJob: Job? = null
    private var serverChannel: ServerSocketChannel? = null

    @Synchronized
    fun start(port: Int) {
        if (serverChannel != null) return
        telemetry.setStarting(true)

        val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
        serverScope = scope

        acceptJob = scope.launch {
            try {
                val ssc = ServerSocketChannel.open()
                ssc.setOption(StandardSocketOptions.SO_REUSEADDR, true)
                ssc.setOption(StandardSocketOptions.SO_RCVBUF, 2 * 1024 * 1024)
                ssc.bind(InetSocketAddress("0.0.0.0", port), 64)
                serverChannel = ssc

                val endpoints = NsdAnnouncer.discoverEndpoints()
                telemetry.startSampling(scope, port, endpoints)
                telemetry.log(
                    EngineLogLevel.SUCCESS,
                    "Motor FLX1 activo en puerto $port (${endpoints.size} rutas)"
                )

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
                            telemetry = telemetry
                        ).run()
                    }
                }
            } catch (_: AsynchronousCloseException) {
                // Cierre controlado
            } catch (t: Throwable) {
                telemetry.setError("Error iniciando servidor TCP en puerto $port: ${t.message}")
            }
        }
    }

    @Synchronized
    fun stop() {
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
