package cu.maxwell.fluxcopy.ui.screens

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
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Speed
import androidx.compose.material.icons.rounded.Tune
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.FilterChip
import androidx.compose.material3.FilterChipDefaults
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import cu.maxwell.fluxcopy.model.BufferProfile
import cu.maxwell.fluxcopy.model.EngineSettings
import cu.maxwell.fluxcopy.ui.SystemStatusUi
import cu.maxwell.fluxcopy.ui.theme.FluxCopyColors
import java.util.Locale
import kotlin.math.roundToInt

@Composable
fun SettingsScreen(
    settings: EngineSettings,
    systemStatus: SystemStatusUi,
    isServerRunning: Boolean,
    onPortChange: (Int) -> Unit,
    onBufferChange: (BufferProfile) -> Unit,
    onMaxWorkersChange: (Int) -> Unit,
    onUpdateSettings: ((EngineSettings) -> EngineSettings) -> Unit,
    onRunBenchmark: () -> Unit
) {
    val scroll = rememberScrollState()
    var portText by remember(settings.port) { mutableStateOf(settings.port.toString()) }
    val selectedProfile = BufferProfile.fromBytes(settings.ioBufferBytes)

    Column(
        modifier = Modifier
            .fillMaxSize()
            .verticalScroll(scroll)
            .padding(16.dp),
        verticalArrangement = Arrangement.spacedBy(14.dp)
    ) {
        Card(
            colors = CardDefaults.cardColors(containerColor = FluxCopyColors.Surface),
            border = BorderStroke(1.dp, FluxCopyColors.Border),
            shape = RoundedCornerShape(16.dp),
            modifier = Modifier.fillMaxWidth()
        ) {
            Column(
                modifier = Modifier.padding(16.dp),
                verticalArrangement = Arrangement.spacedBy(10.dp)
            ) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Icon(
                        Icons.Rounded.Speed,
                        contentDescription = null,
                        tint = FluxCopyColors.CyanPrimary,
                        modifier = Modifier.size(20.dp)
                    )
                    Spacer(Modifier.width(8.dp))
                    Text(
                        text = "Benchmark de almacenamiento local",
                        style = MaterialTheme.typography.titleSmall,
                        fontWeight = FontWeight.Bold
                    )
                }
                Text(
                    text = "Mide el techo real de lectura, escritura y xxHash64 de tu memoria UFS/eMMC usando DirectByteBuffer.",
                    style = MaterialTheme.typography.bodySmall,
                    color = FluxCopyColors.TextSecondary
                )

                systemStatus.lastBenchmark?.let { res ->
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.SpaceBetween
                    ) {
                        BenchMetric("Escritura", res.writeSpeedMBps)
                        BenchMetric("Lectura", res.readSpeedMBps)
                        BenchMetric("Lectura + xxHash", res.hashSpeedMBps)
                    }
                }

                Button(
                    onClick = onRunBenchmark,
                    enabled = !systemStatus.isBenchmarkRunning,
                    colors = ButtonDefaults.buttonColors(
                        containerColor = FluxCopyColors.TealAccent,
                        contentColor = Color(0xFF00201A)
                    ),
                    modifier = Modifier.fillMaxWidth()
                ) {
                    if (systemStatus.isBenchmarkRunning) {
                        CircularProgressIndicator(
                            modifier = Modifier.size(18.dp),
                            strokeWidth = 2.dp,
                            color = Color(0xFF00201A)
                        )
                        Spacer(Modifier.width(8.dp))
                        Text("Midiendo 64 MB...")
                    } else {
                        Text("Ejecutar Benchmark (64 MB)", fontWeight = FontWeight.Bold)
                    }
                }
            }
        }

        Card(
            colors = CardDefaults.cardColors(containerColor = FluxCopyColors.Surface),
            border = BorderStroke(1.dp, FluxCopyColors.Border),
            shape = RoundedCornerShape(16.dp),
            modifier = Modifier.fillMaxWidth()
        ) {
            Column(
                modifier = Modifier.padding(16.dp),
                verticalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Icon(
                        Icons.Rounded.Tune,
                        contentDescription = null,
                        tint = FluxCopyColors.TealAccent,
                        modifier = Modifier.size(18.dp)
                    )
                    Spacer(Modifier.width(8.dp))
                    Text(
                        text = "Motor y Rendimiento I/O",
                        style = MaterialTheme.typography.titleSmall,
                        fontWeight = FontWeight.Bold
                    )
                }

                Text(
                    text = "Tamaño de bloque DirectByteBuffer",
                    style = MaterialTheme.typography.bodySmall,
                    color = FluxCopyColors.TextSecondary
                )

                Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                    BufferProfile.entries.chunked(2).forEach { pair ->
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            horizontalArrangement = Arrangement.spacedBy(8.dp)
                        ) {
                            pair.forEach { profile ->
                                FilterChip(
                                    selected = profile == selectedProfile,
                                    onClick = { onBufferChange(profile) },
                                    label = {
                                        Text(profile.label, fontSize = 11.sp, maxLines = 1)
                                    },
                                    colors = FilterChipDefaults.filterChipColors(
                                        selectedContainerColor = FluxCopyColors.CyanPrimary.copy(alpha = 0.2f),
                                        selectedLabelColor = FluxCopyColors.CyanPrimary
                                    ),
                                    modifier = Modifier.weight(1f)
                                )
                            }
                        }
                    }
                }

                Column {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.SpaceBetween
                    ) {
                        Text("Workers paralelos recomendados", style = MaterialTheme.typography.bodySmall)
                        Text(
                            text = "${settings.maxParallelWorkers} hilos",
                            style = MaterialTheme.typography.bodySmall,
                            fontWeight = FontWeight.Bold,
                            color = FluxCopyColors.CyanPrimary
                        )
                    }
                    Slider(
                        value = settings.maxParallelWorkers.toFloat(),
                        onValueChange = { onMaxWorkersChange(it.roundToInt()) },
                        valueRange = 1f..16f,
                        steps = 14,
                        colors = SliderDefaults.colors(
                            thumbColor = FluxCopyColors.CyanPrimary,
                            activeTrackColor = FluxCopyColors.CyanPrimary
                        )
                    )
                }

                SettingSwitchRow(
                    title = "Pre-asignar tamaño en flash (setLength)",
                    subtitle = "Reduce fragmentación en copias grandes hacia el móvil",
                    checked = settings.preallocateSpace,
                    onCheckedChange = { v -> onUpdateSettings { it.copy(preallocateSpace = v) } }
                )

                SettingSwitchRow(
                    title = "Escribir en .fluxcopy.part y renombrar",
                    subtitle = "Evita archivos corruptos si se desconecta el cable a mitad",
                    checked = settings.useTempPartFiles,
                    onCheckedChange = { v -> onUpdateSettings { it.copy(useTempPartFiles = v) } }
                )

                SettingSwitchRow(
                    title = "Indexar automáticamente en Galería",
                    subtitle = "Notifica a MediaStore por lotes al recibir fotos o videos",
                    checked = settings.autoMediaScan,
                    onCheckedChange = { v -> onUpdateSettings { it.copy(autoMediaScan = v) } }
                )

                SettingSwitchRow(
                    title = "Excluir basura al indexar (.thumbnails/.trashed)",
                    subtitle = "Acelera el escaneo de árboles gigantes",
                    checked = settings.excludeJunkInScan,
                    onCheckedChange = { v -> onUpdateSettings { it.copy(excludeJunkInScan = v) } }
                )
            }
        }

        Card(
            colors = CardDefaults.cardColors(containerColor = FluxCopyColors.Surface),
            border = BorderStroke(1.dp, FluxCopyColors.Border),
            shape = RoundedCornerShape(16.dp),
            modifier = Modifier.fillMaxWidth()
        ) {
            Column(
                modifier = Modifier.padding(16.dp),
                verticalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                Text(
                    text = "Red y Seguridad",
                    style = MaterialTheme.typography.titleSmall,
                    fontWeight = FontWeight.Bold
                )

                OutlinedTextField(
                    value = portText,
                    onValueChange = { raw ->
                        val digits = raw.filter { it.isDigit() }.take(5)
                        portText = digits
                        digits.toIntOrNull()?.let { p ->
                            if (p in 1024..65535) onPortChange(p)
                        }
                    },
                    enabled = !isServerRunning,
                    label = { Text("Puerto TCP FLX1 (detén el motor para cambiar)") },
                    keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Number),
                    singleLine = true,
                    modifier = Modifier.fillMaxWidth()
                )

                SettingSwitchRow(
                    title = "Confiar en Loopback USB (ADB forward)",
                    subtitle = "Permite conectar desde 127.0.0.1 por cable sin pedir PIN",
                    checked = settings.trustLocalhostAdb,
                    onCheckedChange = { v -> onUpdateSettings { it.copy(trustLocalhostAdb = v) } }
                )

                SettingSwitchRow(
                    title = "Exigir PIN en Wi-Fi y USB Tethering",
                    subtitle = "Protege tus archivos cuando compartes red local",
                    checked = settings.requirePinOnNetwork,
                    onCheckedChange = { v -> onUpdateSettings { it.copy(requirePinOnNetwork = v) } }
                )

                SettingSwitchRow(
                    title = "Anunciar por mDNS (_fluxcopy._tcp.)",
                    subtitle = "Permite que el copiador PC encuentre tu teléfono automáticamente",
                    checked = settings.enableNsdDiscovery,
                    onCheckedChange = { v -> onUpdateSettings { it.copy(enableNsdDiscovery = v) } }
                )

                SettingSwitchRow(
                    title = "Mantener WakeLock y WifiLock activos",
                    subtitle = "Evita caídas de velocidad cuando se apaga la pantalla",
                    checked = settings.keepWakeLockWhileRunning,
                    onCheckedChange = { v -> onUpdateSettings { it.copy(keepWakeLockWhileRunning = v) } }
                )
            }
        }
    }
}

@Composable
private fun BenchMetric(label: String, mbps: Double) {
    Column {
        Text(label, style = MaterialTheme.typography.labelSmall, color = FluxCopyColors.TextSecondary)
        Spacer(Modifier.height(2.dp))
        Text(
            text = String.format(Locale.US, "%.1f MB/s", mbps),
            fontWeight = FontWeight.Bold,
            color = FluxCopyColors.CyanPrimary
        )
    }
}

@Composable
private fun SettingSwitchRow(
    title: String,
    subtitle: String,
    checked: Boolean,
    onCheckedChange: (Boolean) -> Unit
) {
    Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.SpaceBetween,
        verticalAlignment = Alignment.CenterVertically
    ) {
        Column(modifier = Modifier.weight(1f).padding(end = 12.dp)) {
            Text(title, style = MaterialTheme.typography.bodySmall, fontWeight = FontWeight.Medium)
            Text(subtitle, style = MaterialTheme.typography.labelSmall, color = FluxCopyColors.TextSecondary)
        }
        Switch(checked = checked, onCheckedChange = onCheckedChange)
    }
}
