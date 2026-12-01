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
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.ArrowDownward
import androidx.compose.material.icons.rounded.ArrowUpward
import androidx.compose.material.icons.rounded.DeleteSweep
import androidx.compose.material.icons.rounded.History
import androidx.compose.material.icons.rounded.Terminal
import androidx.compose.material.icons.rounded.Verified
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import cu.maxwell.fluxcopy.model.EngineLogLevel
import cu.maxwell.fluxcopy.model.ServerTelemetryState
import cu.maxwell.fluxcopy.model.TransferDirection
import cu.maxwell.fluxcopy.ui.formatBytes
import cu.maxwell.fluxcopy.ui.formatSpeed
import cu.maxwell.fluxcopy.ui.formatTimeShort
import cu.maxwell.fluxcopy.ui.theme.FluxCopyColors

@Composable
fun MonitorScreen(
    telemetry: ServerTelemetryState,
    onResetCounters: () -> Unit
) {
    val scroll = rememberScrollState()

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
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Text(
                        text = "Hilos paralelos activos (${telemetry.activeWorkers.size})",
                        style = MaterialTheme.typography.titleSmall,
                        fontWeight = FontWeight.Bold
                    )
                    IconButton(onClick = onResetCounters, modifier = Modifier.size(30.dp)) {
                        Icon(
                            Icons.Rounded.DeleteSweep,
                            contentDescription = "Limpiar historial",
                            tint = FluxCopyColors.TextSecondary
                        )
                    }
                }

                if (telemetry.activeWorkers.isEmpty()) {
                    Text(
                        text = "Sin transferencias activas en este instante.",
                        style = MaterialTheme.typography.bodySmall,
                        color = FluxCopyColors.TextSecondary
                    )
                } else {
                    telemetry.activeWorkers.forEach { w ->
                        Surface(
                            color = FluxCopyColors.SurfaceElevated,
                            shape = RoundedCornerShape(10.dp),
                            modifier = Modifier.fillMaxWidth()
                        ) {
                            Column(
                                modifier = Modifier.padding(10.dp),
                                verticalArrangement = Arrangement.spacedBy(6.dp)
                            ) {
                                Row(
                                    modifier = Modifier.fillMaxWidth(),
                                    horizontalArrangement = Arrangement.SpaceBetween,
                                    verticalAlignment = Alignment.CenterVertically
                                ) {
                                    Row(
                                        verticalAlignment = Alignment.CenterVertically,
                                        modifier = Modifier.weight(1f)
                                    ) {
                                        Icon(
                                            imageVector = if (w.direction == TransferDirection.PULL_TO_PC) {
                                                Icons.Rounded.ArrowUpward
                                            } else {
                                                Icons.Rounded.ArrowDownward
                                            },
                                            contentDescription = null,
                                            tint = FluxCopyColors.CyanPrimary,
                                            modifier = Modifier.size(16.dp)
                                        )
                                        Spacer(Modifier.width(6.dp))
                                        Text(
                                            text = "#${w.workerId} · ${w.fileName}",
                                            style = MaterialTheme.typography.bodySmall,
                                            fontWeight = FontWeight.Medium,
                                            maxLines = 1,
                                            overflow = TextOverflow.Ellipsis
                                        )
                                    }
                                    Text(
                                        text = if (w.totalBytes > 0L) {
                                            "${formatBytes(w.bytesTransferred)} / ${formatBytes(w.totalBytes)}"
                                        } else {
                                            formatBytes(w.bytesTransferred)
                                        },
                                        style = MaterialTheme.typography.labelSmall,
                                        color = FluxCopyColors.TealAccent
                                    )
                                }
                                if (w.totalBytes > 0L) {
                                    LinearProgressIndicator(
                                        progress = { w.progress },
                                        color = FluxCopyColors.CyanPrimary,
                                        trackColor = FluxCopyColors.Background,
                                        modifier = Modifier
                                            .fillMaxWidth()
                                            .height(5.dp)
                                    )
                                } else {
                                    LinearProgressIndicator(
                                        color = FluxCopyColors.TealAccent,
                                        trackColor = FluxCopyColors.Background,
                                        modifier = Modifier
                                            .fillMaxWidth()
                                            .height(5.dp)
                                    )
                                }
                            }
                        }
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
                verticalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Icon(
                        Icons.Rounded.History,
                        contentDescription = null,
                        tint = FluxCopyColors.TealAccent,
                        modifier = Modifier.size(18.dp)
                    )
                    Spacer(Modifier.width(6.dp))
                    Text(
                        text = "Historial reciente (${telemetry.totalFilesTransferred} archivos)",
                        style = MaterialTheme.typography.titleSmall,
                        fontWeight = FontWeight.Bold
                    )
                }

                if (telemetry.history.isEmpty()) {
                    Text(
                        text = "Aún no hay transferencias completadas.",
                        style = MaterialTheme.typography.bodySmall,
                        color = FluxCopyColors.TextSecondary
                    )
                } else {
                    telemetry.history.take(15).forEach { item ->
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            horizontalArrangement = Arrangement.SpaceBetween,
                            verticalAlignment = Alignment.CenterVertically
                        ) {
                            Row(
                                verticalAlignment = Alignment.CenterVertically,
                                modifier = Modifier.weight(1f)
                            ) {
                                Icon(
                                    imageVector = if (item.direction == TransferDirection.PULL_TO_PC) {
                                        Icons.Rounded.ArrowUpward
                                    } else {
                                        Icons.Rounded.ArrowDownward
                                    },
                                    contentDescription = null,
                                    tint = if (item.direction == TransferDirection.PULL_TO_PC) {
                                        FluxCopyColors.CyanPrimary
                                    } else {
                                        FluxCopyColors.TealAccent
                                    },
                                    modifier = Modifier.size(15.dp)
                                )
                                Spacer(Modifier.width(6.dp))
                                Text(
                                    text = item.summary,
                                    style = MaterialTheme.typography.bodySmall,
                                    maxLines = 1,
                                    overflow = TextOverflow.Ellipsis
                                )
                            }
                            Row(verticalAlignment = Alignment.CenterVertically) {
                                if (item.verifiedXxHash) {
                                    Icon(
                                        Icons.Rounded.Verified,
                                        contentDescription = "xxHash64 OK",
                                        tint = FluxCopyColors.GreenSuccess,
                                        modifier = Modifier.size(14.dp)
                                    )
                                    Spacer(Modifier.width(4.dp))
                                }
                                Text(
                                    text = "${formatBytes(item.bytes)} · ${formatSpeed(item.speedBytesPerSec)}",
                                    style = MaterialTheme.typography.labelSmall,
                                    color = FluxCopyColors.TextSecondary
                                )
                            }
                        }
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
                verticalArrangement = Arrangement.spacedBy(6.dp)
            ) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Icon(
                        Icons.Rounded.Terminal,
                        contentDescription = null,
                        tint = FluxCopyColors.CyanPrimary,
                        modifier = Modifier.size(18.dp)
                    )
                    Spacer(Modifier.width(6.dp))
                    Text(
                        text = "Consola del motor",
                        style = MaterialTheme.typography.titleSmall,
                        fontWeight = FontWeight.Bold
                    )
                }

                if (telemetry.logs.isEmpty()) {
                    Text(
                        text = "Sin eventos registrados.",
                        style = MaterialTheme.typography.bodySmall,
                        color = FluxCopyColors.TextSecondary
                    )
                } else {
                    telemetry.logs.take(30).forEach { log ->
                        val color = when (log.level) {
                            EngineLogLevel.SUCCESS -> FluxCopyColors.GreenSuccess
                            EngineLogLevel.WARN -> FluxCopyColors.AmberWarn
                            EngineLogLevel.ERROR -> FluxCopyColors.RedError
                            EngineLogLevel.INFO -> FluxCopyColors.TextSecondary
                        }
                        Text(
                            text = "[${formatTimeShort(log.timestampMs)}] ${log.message}",
                            fontFamily = FontFamily.Monospace,
                            fontSize = 11.sp,
                            color = color
                        )
                    }
                }
            }
        }
    }
}
