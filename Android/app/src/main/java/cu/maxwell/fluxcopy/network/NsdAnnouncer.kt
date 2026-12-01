package cu.maxwell.fluxcopy.network

import android.content.Context
import android.net.nsd.NsdManager
import android.net.nsd.NsdServiceInfo
import android.os.Build
import cu.maxwell.fluxcopy.model.EngineLogLevel
import cu.maxwell.fluxcopy.model.NetworkEndpointInfo
import java.net.Inet4Address
import java.net.NetworkInterface

class NsdAnnouncer(
    context: Context,
    private val telemetry: TelemetryTracker
) {
    private val appContext = context.applicationContext
    private val nsdManager = appContext.getSystemService(Context.NSD_SERVICE) as? NsdManager
    private var registrationListener: NsdManager.RegistrationListener? = null

    fun register(port: Int) {
        unregister()
        val manager = nsdManager ?: return

        val serviceInfo = NsdServiceInfo().apply {
            serviceName = "FluxCopy-${Build.MODEL.replace(" ", "-")}"
            serviceType = "_fluxcopy._tcp."
            setPort(port)
            setAttribute("proto", "FLX1")
            setAttribute("device", "${Build.MANUFACTURER} ${Build.MODEL}".trim())
            setAttribute("sdk", Build.VERSION.SDK_INT.toString())
        }

        val listener = object : NsdManager.RegistrationListener {
            override fun onServiceRegistered(info: NsdServiceInfo) {
                telemetry.setNsdName(info.serviceName)
                telemetry.log(EngineLogLevel.INFO, "mDNS anunciado como '${info.serviceName}._fluxcopy._tcp.'")
            }

            override fun onRegistrationFailed(serviceInfo: NsdServiceInfo, errorCode: Int) {
                telemetry.setNsdName(null)
                telemetry.log(EngineLogLevel.WARN, "No se pudo anunciar mDNS (código $errorCode)")
            }

            override fun onServiceUnregistered(arg0: NsdServiceInfo) {
                telemetry.setNsdName(null)
            }

            override fun onUnregistrationFailed(serviceInfo: NsdServiceInfo, errorCode: Int) {
                telemetry.setNsdName(null)
            }
        }

        registrationListener = listener
        try {
            manager.registerService(serviceInfo, NsdManager.PROTOCOL_DNS_SD, listener)
        } catch (t: Throwable) {
            telemetry.log(EngineLogLevel.WARN, "Error registrando mDNS: ${t.message}")
        }
    }

    fun unregister() {
        val listener = registrationListener ?: return
        registrationListener = null
        try {
            nsdManager?.unregisterService(listener)
        } catch (_: Throwable) {
        }
        telemetry.setNsdName(null)
    }

    companion object {
        fun discoverEndpoints(): List<NetworkEndpointInfo> {
            val result = mutableListOf(
                NetworkEndpointInfo(
                    label = "USB Cable (ADB forward)",
                    address = "127.0.0.1",
                    isLoopbackAdb = true
                )
            )
            try {
                val interfaces = NetworkInterface.getNetworkInterfaces() ?: return result
                for (iface in interfaces) {
                    if (!iface.isUp || iface.isLoopback) continue
                    val name = iface.name.lowercase()
                    val isUsb = name.contains("rndis") || name.contains("usb") || name.contains("ncm")
                    val isWifi = name.contains("wlan") || name.contains("ap") || name.contains("wifi")
                    for (addr in iface.inetAddresses) {
                        if (addr is Inet4Address && !addr.isLoopbackAddress) {
                            val host = addr.hostAddress ?: continue
                            val label = when {
                                isUsb -> "USB Tethering ($name)"
                                isWifi -> "Wi-Fi ($name)"
                                else -> "Red ($name)"
                            }
                            result.add(
                                NetworkEndpointInfo(
                                    label = label,
                                    address = host,
                                    isUsbTethering = isUsb
                                )
                            )
                        }
                    }
                }
            } catch (_: Throwable) {
            }
            return result
        }
    }
}
