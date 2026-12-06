package cc700.app.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Shapes
import androidx.compose.material3.Text
import androidx.compose.material3.Typography
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import cc700.workout.watts

/** Design tokens (spec 12) + extended instrument surface tokens. */
object Tok {
    val bg = Color(0xFF0B0D10)
    val bar = Color(0xFF12161B)
    val panel = Color(0xFF1B2027)
    val panelAlt = Color(0xFF222831)
    val divider = Color(0xFF232830)
    val border = Color(0xFF2C333E)
    val muted = Color(0xFF9AA4B0)
    val text = Color(0xFFF2F5F8)
    val route = Color(0xFF4C9AFF)
    val path = Color(0xFF4FD1C5)
    val zones = listOf(0xFF8E9AA6, 0xFF3B8BEB, 0xFF3DBE6B, 0xFFF2C230, 0xFFF08A24, 0xFFE5484D, 0xFFB46BE8).map { Color(it) }
    val zoneNames = listOf("Recovery", "Endurance", "Tempo", "Threshold", "VO2max", "Anaerobic", "Sprint")
    val ok = Color(0xFF3DBE6B)
    val warn = Color(0xFFF2C230)
    val bad = Color(0xFFE5484D)

    fun zone(z: Int) = zones[(z - 1).coerceIn(0, 6)]
    fun zoneName(z: Int) = zoneNames[(z - 1).coerceIn(0, 6)]
}

data class ZoneRangeInfo(val zone: Int, val name: String, val pctLabel: String, val wattsLabel: String)

/** Power zones Z1-Z7 matching cc700.workout.band boundaries (55, 75, 90, 105, 120, 150 % FTP). */
fun zoneRanges(ftp: Int): List<ZoneRangeInfo> {
    val b1 = watts(ftp, 550)
    val b2 = watts(ftp, 750)
    val b3 = watts(ftp, 900)
    val b4 = watts(ftp, 1050)
    val b5 = watts(ftp, 1200)
    val b6 = watts(ftp, 1500)
    return listOf(
        ZoneRangeInfo(1, Tok.zoneName(1), "< 56%", "≤ $b1 W"),
        ZoneRangeInfo(2, Tok.zoneName(2), "56–75%", "${b1 + 1}–$b2 W"),
        ZoneRangeInfo(3, Tok.zoneName(3), "76–90%", "${b2 + 1}–$b3 W"),
        ZoneRangeInfo(4, Tok.zoneName(4), "91–105%", "${b3 + 1}–$b4 W"),
        ZoneRangeInfo(5, Tok.zoneName(5), "106–120%", "${b4 + 1}–$b5 W"),
        ZoneRangeInfo(6, Tok.zoneName(6), "121–150%", "${b5 + 1}–$b6 W"),
        ZoneRangeInfo(7, Tok.zoneName(7), "> 150%", "> $b6 W"),
    )
}

private val scheme = darkColorScheme(
    primary = Tok.route,
    onPrimary = Tok.bg,
    primaryContainer = Tok.panelAlt,
    onPrimaryContainer = Tok.text,
    secondary = Tok.path,
    onSecondary = Tok.bg,
    background = Tok.bg,
    onBackground = Tok.text,
    surface = Tok.bar,
    onSurface = Tok.text,
    surfaceVariant = Tok.panel,
    onSurfaceVariant = Tok.muted,
    surfaceContainerLowest = Tok.bg,
    surfaceContainerLow = Tok.bar,
    surfaceContainer = Tok.panel,
    surfaceContainerHigh = Tok.panelAlt,
    surfaceContainerHighest = Tok.panelAlt,
    outline = Tok.border,
    outlineVariant = Tok.divider,
    error = Tok.bad,
    onError = Tok.bg,
)

val CcTypography = Typography(
    displaySmall = TextStyle(fontSize = 32.sp, lineHeight = 36.sp, fontWeight = FontWeight.Bold, fontFeatureSettings = "tnum", color = Tok.text),
    headlineSmall = TextStyle(fontSize = 22.sp, lineHeight = 28.sp, fontWeight = FontWeight.Bold, fontFeatureSettings = "tnum", color = Tok.text),
    titleLarge = TextStyle(fontSize = 18.sp, lineHeight = 24.sp, fontWeight = FontWeight.SemiBold, fontFeatureSettings = "tnum", color = Tok.text),
    titleMedium = TextStyle(fontSize = 16.sp, lineHeight = 22.sp, fontWeight = FontWeight.SemiBold, fontFeatureSettings = "tnum", color = Tok.text),
    titleSmall = TextStyle(fontSize = 13.sp, lineHeight = 18.sp, fontWeight = FontWeight.SemiBold, letterSpacing = 0.4.sp, color = Tok.muted),
    bodyLarge = TextStyle(fontSize = 15.sp, lineHeight = 22.sp, fontWeight = FontWeight.Normal, color = Tok.text),
    bodyMedium = TextStyle(fontSize = 14.sp, lineHeight = 20.sp, fontWeight = FontWeight.Normal, color = Tok.text),
    bodySmall = TextStyle(fontSize = 12.sp, lineHeight = 16.sp, fontWeight = FontWeight.Normal, color = Tok.muted),
    labelLarge = TextStyle(fontSize = 14.sp, lineHeight = 18.sp, fontWeight = FontWeight.SemiBold, color = Tok.text),
    labelMedium = TextStyle(fontSize = 12.sp, lineHeight = 16.sp, fontWeight = FontWeight.SemiBold, letterSpacing = 0.5.sp, color = Tok.muted),
    labelSmall = TextStyle(fontSize = 11.sp, lineHeight = 14.sp, fontWeight = FontWeight.SemiBold, letterSpacing = 0.6.sp, color = Tok.muted),
)

val CcShapes = Shapes(
    extraSmall = RoundedCornerShape(6.dp),
    small = RoundedCornerShape(8.dp),
    medium = RoundedCornerShape(14.dp),
    large = RoundedCornerShape(16.dp),
    extraLarge = RoundedCornerShape(20.dp),
)

@Composable
fun CcTheme(content: @Composable () -> Unit) = MaterialTheme(
    colorScheme = scheme,
    typography = CcTypography,
    shapes = CcShapes,
    content = content,
)

/** A status chip: dark text on the colour, and the state is always in the words (spec 12). */
@Composable
fun Chip(text: String, colour: Color, modifier: Modifier = Modifier) {
    Box(
        modifier
            .background(colour, RoundedCornerShape(6.dp))
            .padding(horizontal = 7.dp, vertical = 3.dp)
    ) {
        Text(
            text = text,
            color = Tok.bg,
            fontSize = 11.sp,
            fontWeight = FontWeight.Bold,
            letterSpacing = 0.4.sp,
        )
    }
}

fun hms(s: Long): String = if (s >= 3600) "%d:%02d:%02d".format(s / 3600, s / 60 % 60, s % 60) else "%d:%02d".format(s / 60, s % 60)
fun km(m: Long): String = "%.1f km".format(m / 1000.0)
fun speedKmh(distM: Long, durationS: Long): String = if (durationS <= 0) "--" else "%.1f km/h".format((distM / 1000.0) / (durationS / 3600.0))
