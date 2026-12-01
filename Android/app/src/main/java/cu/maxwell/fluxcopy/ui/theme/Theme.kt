package cu.maxwell.fluxcopy.ui.theme

import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.graphics.Color

object FluxCopyColors {
    val Background = Color(0xFF080C15)
    val Surface = Color(0xFF101726)
    val SurfaceElevated = Color(0xFF192338)
    val Border = Color(0xFF25324C)
    val CyanPrimary = Color(0xFF00E5FF)
    val TealAccent = Color(0xFF64FFDA)
    val AmberWarn = Color(0xFFFFB74D)
    val RedError = Color(0xFFFF5252)
    val GreenSuccess = Color(0xFF00E676)
    val TextPrimary = Color(0xFFF3F6FC)
    val TextSecondary = Color(0xFF94A3B8)
}

private val FluxCopyDarkScheme = darkColorScheme(
    primary = FluxCopyColors.CyanPrimary,
    onPrimary = Color(0xFF001F26),
    secondary = FluxCopyColors.TealAccent,
    onSecondary = Color(0xFF00201A),
    background = FluxCopyColors.Background,
    onBackground = FluxCopyColors.TextPrimary,
    surface = FluxCopyColors.Surface,
    onSurface = FluxCopyColors.TextPrimary,
    surfaceVariant = FluxCopyColors.SurfaceElevated,
    onSurfaceVariant = FluxCopyColors.TextSecondary,
    error = FluxCopyColors.RedError,
    onError = Color.White,
    outline = FluxCopyColors.Border
)

@Composable
fun FluxCopyTheme(content: @Composable () -> Unit) {
    MaterialTheme(
        colorScheme = FluxCopyDarkScheme,
        content = content
    )
}
