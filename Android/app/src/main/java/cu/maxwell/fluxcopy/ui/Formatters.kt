package cu.maxwell.fluxcopy.ui

import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

fun formatBytes(bytes: Long): String {
    if (bytes < 1024L) return "$bytes B"
    val kb = bytes / 1024.0
    if (kb < 1024.0) return String.format(Locale.US, "%.1f KB", kb)
    val mb = kb / 1024.0
    if (mb < 1024.0) return String.format(Locale.US, "%.1f MB", mb)
    val gb = mb / 1024.0
    if (gb < 1024.0) return String.format(Locale.US, "%.2f GB", gb)
    val tb = gb / 1024.0
    return String.format(Locale.US, "%.2f TB", tb)
}

fun formatSpeed(bytesPerSec: Long): String {
    val mbps = bytesPerSec / (1024.0 * 1024.0)
    return if (mbps >= 10.0) {
        String.format(Locale.US, "%.1f MB/s", mbps)
    } else if (bytesPerSec >= 1024L * 100L) {
        String.format(Locale.US, "%.2f MB/s", mbps)
    } else if (bytesPerSec >= 1024L) {
        String.format(Locale.US, "%.0f KB/s", bytesPerSec / 1024.0)
    } else {
        "$bytesPerSec B/s"
    }
}

fun formatTimeShort(timestampMs: Long): String {
    val sdf = SimpleDateFormat("HH:mm:ss", Locale.getDefault())
    return sdf.format(Date(timestampMs))
}
