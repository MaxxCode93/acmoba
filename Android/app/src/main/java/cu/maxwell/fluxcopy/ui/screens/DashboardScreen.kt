package cu.maxwell.fluxcopy.ui.screens

import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.widget.Toast
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.BatteryChargingFull
import androidx.compose.material.icons.rounded.Bolt
import androidx.compose.material.icons.rounded.ContentCopy
import androidx.compose.material.icons.rounded.FolderOpen
import androidx.compose.material.icons.rounded.PowerSettingsNew
import androidx.compose.material.icons.rounded.Refresh
import androidx.compose.material.icons.rounded.Security
import androidx.compose.material.icons.rounded.Storage
import androidx.compose.material.icons.rounded.Usb
import androidx.compose.material.icons.rounded.WarningAmber
import androidx.compose.material.icons.rounded.Wifi
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import cu.maxwell.fluxcopy.model.EngineSettings
import cu.maxwell.fluxcopy.model.ServerTelemetryState
import cu.maxwell.fluxcopy.ui.SystemStatusUi
import cu.maxwell.fluxcopy.ui.formatBytes
import cu.maxwell.fluxcopy.ui.formatSpeed
import cu.maxwell.fluxcopy.ui.theme.FluxCopyColors

@Composable
fun DashboardScreen(
    settings: EngineSettings,
    telemetry: ServerTelemetryState,
    systemStatus: SystemStatusUi,
    onToggleServer: () -> Unit,
    onRotatePin: () -> Unit,
    onRefreshEndpoints: () -> Unit,
    onRequestStoragePermission: () -> Unit,
    onRequestBatteryExemption: () -> Unit
) {
    val context = LocalContext.current
    val scroll = rememberScrollState()
    val endpoints = if (telemetry.isRunning && telemetry.endpoints.isNotEmpty()) {
        telemetry.endpoints
    } else {
        systemStatus.localEndpoints
    }

    Column(
        modifier = Modifier
            .fillMaxSize()
            .verticalScroll(scroll)
            .padding(16.dp),
        verticalArrangement = Arrangement.spacedBy(14.dp)
    ) {
        if (!systemStatus.hasFullStorageAccess) {
            PermissionBanner(
                icon = Icons.Rounded.WarningAmber,
                tint = FluxCopyColors.AmberWarn,
                title = "Acceso total a archivos requerido",
                description = "Permite acceso directo sin pasar por SAF para alcanzar máxima velocidad UFS y copiar cualquier carpeta.",
                buttonLabel = "Conceder permiso",
                onClick = onRequestStoragePermission
            )
        }

        if (!systemStatus.isBatteryOptimizationIgnored) {
            PermissionBanner(
                icon = Icons.Rounded.BatteryChargingFull,
                tint = FluxCopyColors.CyanPrimary,
                title = "Evitar cortes en copias largas",
                description = "Desactiva la restricción de batería en segundo plano para respaldos masivos de decenas de GB.",
                buttonLabel = "Permitir",
                onClick = onRequestBatteryExemption
            )
        }

        // Tarjeta Principal del Motor
        Card(
            colors = CardDefaults.cardColors(containerColor = FluxCopyColors.Surface),
            border = BorderStroke(
                1.dp,
                if (telemetry.isRunning) FluxCopyColors.CyanPrimary.copy(alpha = 0.6f) else FluxCopyColors.Border
            ),
            shape = RoundedCornerShape(18.dp),
            modifier = Modifier.fillMaxWidth()
        ) {
            Column(
                modifier = Modifier.padding(18.dp),
                verticalArrangement = Arrangement.spacedBy(14.dp)
            ) {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Column {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            Icon(
                                imageVector = Icons.Rounded.Bolt,
                                contentDescription = null,
                                tint = if (telemetry.isRunning) FluxCopyColors.CyanPrimary else FluxCopyColors.TextSecondary,
                                modifier = Modifier.size(22.dp)
                            )
                            Spacer(Modifier.width(6.dp))
                            Text(
                                text = "Motor Binario FLX1",
                                style = MaterialTheme.typography.titleMedium,
                                fontWeight = FontWeight.Bold
                            )
                        }
                        Spacer(Modifier.height(2.dp))
                        Text(
                            text = if (telemetry.isRunning) {
                                "Activo en puerto ${telemetry.port} · ${telemetry.activeConnections} conexiones"
                            } else {
                                "Listo para iniciar (puerto ${settings.port})"
                            },
                            style = MaterialTheme.typography.bodySmall,
                            color = if (telemetry.isRunning) FluxCopyColors.TealAccent else FluxCopyColors.TextSecondary
                        )
                    }

                    Surface(
                        color = if (telemetry.isRunning) {
                            FluxCopyColors.GreenSuccess.copy(alpha = 0.16f)
                        } else {
                            FluxCopyColors.SurfaceElevated
                        },
                        shape = RoundedCornerShape(50)
                    ) {
                        Text(
                            text = if (telemetry.isRunning) "ONLINE" else "IDLE",
                            color = if (telemetry.isRunning) FluxCopyColors.GreenSuccess else FluxCopyColors.TextSecondary,
                            fontSize = 11.sp,
                            fontWeight = FontWeight.Bold,
                            modifier = Modifier.padding(horizontal = 10.dp, vertical = 4.dp)
                        )
                    }
                }

                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(10.dp)
                ) {
                    MetricBox(
                        label = "Velocidad en vivo",
                        value = formatSpeed(telemetry.combinedBytesPerSec),
                        accent = FluxCopyColors.CyanPrimary,
                        modifier = Modifier.weight(1f)
                    )
                    MetricBox(
                        label = "Pico máximo",
                        value = formatSpeed(telemetry.peakBytesPerSec),
                        accent = FluxCopyColors.TealAccent,
                        modifier = Modifier.weight(1f)
                    )
                }

                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(10.dp)
                ) {
                    MetricBox(
                        label = "Enviado (Móvil → PC)",
                        value = formatBytes(telemetry.totalBytesSent),
                        accent = FluxCopyColors.TextPrimary,
                        modifier = Modifier.weight(1f)
                    )
                    MetricBox(
                        label = "Recibido (PC → Móvil)",
                        value = formatBytes(telemetry.totalBytesReceived),
                        accent = FluxCopyColors.TextPrimary,
                        modifier = Modifier.weight(1f)
                    )
                }

                if (telemetry.lastError != null) {
                    Text(
                        text = telemetry.lastError,
                        color = FluxCopyColors.RedError,
                        style = MaterialTheme.typography.bodySmall
                    )
                }

                Button(
                    onClick = onToggleServer,
                    enabled = !telemetry.isStarting,
                    colors = ButtonDefaults.buttonColors(
                        containerColor = if (telemetry.isRunning) FluxCopyColors.RedError else FluxCopyColors.CyanPrimary,
                        contentColor = if (telemetry.isRunning) Color.White else Color(0xFF001F26)
                    ),
                    shape = RoundedCornerShape(14.dp),
                    modifier = Modifier
                        .fillMaxWidth()
                        .height(50.dp)
                ) {
                    Icon(Icons.Rounded.PowerSettingsNew, contentDescription = null)
                    Spacer(Modifier.width(8.dp))
                    Text(
                        text = when {
                            telemetry.isStarting -> "Iniciando FluxCopy..."
                            telemetry.isRunning -> "Detener FluxCopy"
                            else -> "Iniciar FluxCopy"
                        },
                        fontWeight = FontWeight.Bold,
                        fontSize = 15.sp
                    )
                }
            }
        }

        // Tarjeta de Emparejamiento y Rutas USB / Wi-Fi
        Card(
            colors = CardDefaults.cardColors(containerColor = FluxCopyColors.Surface),
            border = BorderStroke(1.dp, FluxCopyColors.Border),
            shape = RoundedCornerShape(18.dp),
            modifier = Modifier.fillMaxWidth()
        ) {
            Column(
                modifier = Modifier.padding(16.dp),
                verticalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Icon(
                            Icons.Rounded.Security,
                            contentDescription = null,
                            tint = FluxCopyColors.TealAccent,
                            modifier = Modifier.size(18.dp)
                        )
                        Spacer(Modifier.width(6.dp))
                        Text(
                            text = "Emparejamiento & Rutas PC",
                            style = MaterialTheme.typography.titleSmall,
                            fontWeight = FontWeight.SemiBold
                        )
                    }
                    IconButton(onClick = onRefreshEndpoints, modifier = Modifier.size(32.dp)) {
                        Icon(
                            Icons.Rounded.Refresh,
                            contentDescription = "Refrescar IPs",
                            tint = FluxCopyColors.TextSecondary
                        )
                    }
                }

                Surface(
                    color = FluxCopyColors.SurfaceElevated,
                    shape = RoundedCornerShape(12.dp),
                    modifier = Modifier.fillMaxWidth()
                ) {
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .padding(horizontal = 14.dp, vertical = 10.dp),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Column {
                            Text(
                                text = "PIN DE RED (Wi-Fi / Tethering)",
                                style = MaterialTheme.typography.labelSmall,
                                color = FluxCopyColors.TextSecondary
                            )
                            Text(
                                text = settings.sessionPin,
                                fontSize = 24.sp,
                                fontWeight = FontWeight.Bold,
                                fontFamily = FontFamily.Monospace,
                                color = FluxCopyColors.CyanPrimary,
                                letterSpacing = 3.sp
                            )
                        }
                        Row {
                            IconButton(onClick = {
                                copyToClipboard(context, "PIN FluxCopy", settings.sessionPin)
                            }) {
                                Icon(Icons.Rounded.ContentCopy, contentDescription = "Copiar PIN")
                            }
                            IconButton(onClick = onRotatePin) {
                                Icon(Icons.Rounded.Refresh, contentDescription = "Rotar PIN")
                            }
                        }
                    }
                }

                val activePort = if (telemetry.isRunning) telemetry.port else settings.port
                val adbCmd = "adb forward tcp:$activePort tcp:$activePort"
                Surface(
                    color = FluxCopyColors.Background,
                    shape = RoundedCornerShape(10.dp),
                    border = BorderStroke(1.dp, FluxCopyColors.Border),
                    modifier = Modifier.fillMaxWidth()
                ) {
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .padding(horizontal = 12.dp, vertical = 8.dp),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Column(modifier = Modifier.weight(1f)) {
                            Text(
                                text = "Túnel USB directo (sin PIN en localhost)",
                                style = MaterialTheme.typography.labelSmall,
                                color = FluxCopyColors.TextSecondary
                            )
                            Text(
                                text = adbCmd,
                                fontFamily = FontFamily.Monospace,
                                fontSize = 12.sp,
                                color = FluxCopyColors.TealAccent
                            )
                        }
                        IconButton(onClick = { copyToClipboard(context, "Comando ADB", adbCmd) }) {
                            Icon(
                                Icons.Rounded.ContentCopy,
                                contentDescription = "Copiar comando ADB",
                                modifier = Modifier.size(18.dp)
                            )
                        }
                    }
                }

                endpoints.forEach { ep ->
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            Icon(
                                imageVector = if (ep.isLoopbackAdb || ep.isUsbTethering) {
                                    Icons.Rounded.Usb
                                } else {
                                    Icons.Rounded.Wifi
                                },
                                contentDescription = null,
                                tint = if (ep.isLoopbackAdb || ep.isUsbTethering) {
                                    FluxCopyColors.CyanPrimary
                                } else {
                                    FluxCopyColors.TextSecondary
                                },
                                modifier = Modifier.size(18.dp)
                            )
                            Spacer(Modifier.width(8.dp))
                            Text(
                                text = ep.label,
                                style = MaterialTheme.typography.bodySmall,
                                color = FluxCopyColors.TextPrimary
                            )
                        }
                        Text(
                            text = "${ep.address}:$activePort",
                            fontFamily = FontFamily.Monospace,
                            fontSize = 12.sp,
                            color = FluxCopyColors.TextSecondary
                        )
                    }
                }

                if (telemetry.nsdRegisteredName != null) {
                    Text(
                        text = "mDNS activo: ${telemetry.nsdRegisteredName}._fluxcopy._tcp.",
                        style = MaterialTheme.typography.labelSmall,
                        color = FluxCopyColors.TealAccent
                    )
                }
            }
        }

        // Volúmenes de almacenamiento
        Card(
            colors = CardDefaults.cardColors(containerColor = FluxCopyColors.Surface),
            border = BorderStroke(1.dp, FluxCopyColors.Border),
            shape = RoundedCornerShape(18.dp),
            modifier = Modifier.fillMaxWidth()
        ) {
            Column(
                modifier = Modifier.padding(16.dp),
                verticalArrangement = Arrangement.spacedBy(10.dp)
            ) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Icon(
                        Icons.Rounded.Storage,
                        contentDescription = null,
                        tint = FluxCopyColors.CyanPrimary,
                        modifier = Modifier.size(18.dp)
                    )
                    Spacer(Modifier.width(6.dp))
                    Text(
                        text = "Volúmenes disponibles",
                        style = MaterialTheme.typography.titleSmall,
                        fontWeight = FontWeight.SemiBold
                    )
                }

                systemStatus.storageRoots.forEach { root ->
                    val used = (root.totalBytes - root.freeBytes).coerceAtLeast(0L)
                    val ratio = if (root.totalBytes > 0L) {
                        (used.toFloat() / root.totalBytes.toFloat()).coerceIn(0f, 1f)
                    } else 0f

                    Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            horizontalArrangement = Arrangement.SpaceBetween
                        ) {
                            Row(verticalAlignment = Alignment.CenterVertically) {
                                Icon(
                                    Icons.Rounded.FolderOpen,
                                    contentDescription = null,
                                    tint = FluxCopyColors.TextSecondary,
                                    modifier = Modifier.size(16.dp)
                                )
                                Spacer(Modifier.width(6.dp))
                                Text(
                                    text = root.label,
                                    style = MaterialTheme.typography.bodySmall,
                                    fontWeight = FontWeight.Medium
                                )
                            }
                            Text(
                                text = "${formatBytes(root.freeBytes)} libres",
                                style = MaterialTheme.typography.labelSmall,
                                color = FluxCopyColors.TealAccent
                            )
                        }
                        LinearProgressIndicator(
                            progress = { ratio },
                            color = FluxCopyColors.CyanPrimary,
                            trackColor = FluxCopyColors.SurfaceElevated,
                            modifier = Modifier
                                .fillMaxWidth()
                                .height(6.dp)
                        )
                    }
                }
            }
        }
    }
}

@Composable
private fun MetricBox(
    label: String,
    value: String,
    accent: Color,
    modifier: Modifier = Modifier
) {
    Surface(
        color = FluxCopyColors.SurfaceElevated,
        shape = RoundedCornerShape(12.dp),
        modifier = modifier
    ) {
        Column(modifier = Modifier.padding(12.dp)) {
            Text(
                text = label,
                style = MaterialTheme.typography.labelSmall,
                color = FluxCopyColors.TextSecondary
            )
            Spacer(Modifier.height(4.dp))
            Text(
                text = value,
                fontSize = 18.sp,
                fontWeight = FontWeight.Bold,
                color = accent
            )
        }
    }
}

@Composable
private fun PermissionBanner(
    icon: androidx.compose.ui.graphics.vector.ImageVector,
    tint: Color,
    title: String,
    description: String,
    buttonLabel: String,
    onClick: () -> Unit
) {
    Card(
        colors = CardDefaults.cardColors(containerColor = tint.copy(alpha = 0.12f)),
        border = BorderStroke(1.dp, tint.copy(alpha = 0.45f)),
        shape = RoundedCornerShape(14.dp),
        modifier = Modifier.fillMaxWidth()
    ) {
        Column(
            modifier = Modifier.padding(14.dp),
            verticalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Icon(icon, contentDescription = null, tint = tint, modifier = Modifier.size(20.dp))
                Spacer(Modifier.width(8.dp))
                Text(
                    text = title,
                    style = MaterialTheme.typography.titleSmall,
                    fontWeight = FontWeight.Bold,
                    color = tint
                )
            }
            Text(
                text = description,
                style = MaterialTheme.typography.bodySmall,
                color = FluxCopyColors.TextPrimary
            )
            OutlinedButton(
                onClick = onClick,
                border = BorderStroke(1.dp, tint),
                colors = ButtonDefaults.outlinedButtonColors(contentColor = tint)
            ) {
                Text(buttonLabel, fontWeight = FontWeight.SemiBold)
            }
        }
    }
}

private fun copyToClipboard(context: Context, label: String, text: String) {
    val cm = context.getSystemService(Context.CLIPBOARD_SERVICE) as? ClipboardManager
    cm?.setPrimaryClip(ClipData.newPlainText(label, text))
    Toast.makeText(context, "$label copiado", Toast.LENGTH_SHORT).show()
}
