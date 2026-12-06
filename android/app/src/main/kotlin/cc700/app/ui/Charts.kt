package cc700.app.ui

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.PathEffect
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import cc700.route.Climb
import cc700.route.Pt
import cc700.sync.PreviewStep
import cc700.workout.zoneOfPower
import kotlin.math.cos
import kotlin.math.roundToInt

/**
 * Workout power chart: bar width by duration, height by watts, colour by zone; ramps as slopes.
 * In full mode, includes a dashed FTP reference line, peak watt indicator, and start/end time axis.
 */
@Composable
fun WorkoutChart(
    steps: List<PreviewStep>,
    modifier: Modifier = Modifier.fillMaxWidth(),
    ftp: Int? = null,
    compact: Boolean = false,
) {
    val total = steps.sumOf { it.secs }.coerceAtLeast(1)
    val maxStepW = steps.maxOfOrNull { maxOf(it.lowW, it.highW) } ?: 1
    val refFtp = ftp?.takeIf { it > 0 }
    val top = maxOf(maxStepW, refFtp ?: 0).coerceAtLeast(1) * 1.14f

    if (compact) {
        WorkoutBarsCanvas(steps = steps, total = total, top = top, ftp = null, modifier = modifier.clip(RoundedCornerShape(8.dp)).background(Tok.bg))
        return
    }

    Column(
        modifier = modifier
            .clip(RoundedCornerShape(10.dp))
            .background(Tok.bg)
            .border(1.dp, Tok.divider, RoundedCornerShape(10.dp))
            .padding(horizontal = 10.dp, vertical = 8.dp),
    ) {
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween, verticalAlignment = Alignment.CenterVertically) {
            Text(
                text = refFtp?.let { "FTP $it W" } ?: "WORKOUT PROFILE",
                color = Tok.muted,
                fontSize = 11.sp,
                fontWeight = FontWeight.SemiBold,
            )
            Text(
                text = "Peak $maxStepW W",
                color = Tok.muted,
                fontSize = 11.sp,
                fontWeight = FontWeight.Medium,
            )
        }
        Spacer(Modifier.height(6.dp))
        WorkoutBarsCanvas(
            steps = steps,
            total = total,
            top = top,
            ftp = refFtp,
            modifier = Modifier.fillMaxWidth().height(112.dp),
        )
        Spacer(Modifier.height(4.dp))
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
            Text("0:00", color = Tok.muted, fontSize = 11.sp)
            Text(hms(total.toLong()), color = Tok.muted, fontSize = 11.sp)
        }
    }
}

@Composable
private fun WorkoutBarsCanvas(
    steps: List<PreviewStep>,
    total: Int,
    top: Float,
    ftp: Int?,
    modifier: Modifier,
) {
    Canvas(modifier) {
        if (steps.isEmpty()) return@Canvas
        fun y(watts: Float) = size.height * (1f - (watts / top).coerceIn(0f, 1f))
        val gap = if (size.width > 180f) 1.5.dp.toPx() else 0.75.dp.toPx()
        var x = 0f
        for (s in steps) {
            val rawW = size.width * s.secs / total.toFloat()
            val w = (rawW - gap).coerceAtLeast(1.5f)
            val c = Tok.zone(s.zone)
            if (s.ramp) {
                val p = Path().apply {
                    moveTo(x, size.height)
                    lineTo(x, y(s.lowW.toFloat()))
                    lineTo(x + w, y(s.highW.toFloat()))
                    lineTo(x + w, size.height)
                    close()
                }
                drawPath(p, c)
            } else {
                val mid = (s.lowW + s.highW) / 2f
                val topY = y(mid)
                val radius = minOf(2.dp.toPx(), w / 3f, (size.height - topY) / 2f).coerceAtLeast(0f)
                drawRoundRect(
                    color = c,
                    topLeft = Offset(x, topY),
                    size = Size(w, size.height - topY),
                    cornerRadius = CornerRadius(radius, radius),
                )
            }
            x += rawW
        }
        ftp?.let { f ->
            val fy = y(f.toFloat())
            drawLine(
                color = Tok.text.copy(alpha = 0.55f),
                start = Offset(0f, fy),
                end = Offset(size.width, fy),
                strokeWidth = 1.dp.toPx(),
                pathEffect = PathEffect.dashPathEffect(floatArrayOf(6f, 6f), 0f),
            )
        }
    }
}

/** Proportional zone time bar + legend pills for zones present in the workout. */
@OptIn(ExperimentalLayoutApi::class)
@Composable
fun ZoneDistributionBar(steps: List<PreviewStep>, modifier: Modifier = Modifier) {
    val total = steps.sumOf { it.secs }.coerceAtLeast(1)
    val byZone = (1..7).mapNotNull { z ->
        val secs = steps.filter { it.zone == z }.sumOf { it.secs }
        if (secs > 0) z to secs else null
    }
    if (byZone.isEmpty()) return
    Column(modifier = modifier.fillMaxWidth()) {
        Row(
            Modifier
                .fillMaxWidth()
                .height(8.dp)
                .clip(RoundedCornerShape(999.dp))
                .background(Tok.bg),
            horizontalArrangement = Arrangement.spacedBy(2.dp),
        ) {
            for ((z, secs) in byZone) {
                Box(
                    Modifier
                        .weight(secs.toFloat())
                        .height(8.dp)
                        .background(Tok.zone(z))
                )
            }
        }
        Spacer(Modifier.height(8.dp))
        FlowRow(horizontalArrangement = Arrangement.spacedBy(10.dp), verticalArrangement = Arrangement.spacedBy(4.dp)) {
            for ((z, secs) in byZone) {
                val pct = (secs * 100.0 / total).toInt().coerceAtLeast(1)
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Box(Modifier.size(8.dp).clip(CircleShape).background(Tok.zone(z)))
                    Spacer(Modifier.width(5.dp))
                    Text("Z$z $pct%", color = Tok.muted, fontSize = 11.sp, fontWeight = FontWeight.SemiBold)
                }
            }
        }
    }
}

/** Colour for a climb by average grade (tenths of %). */
fun climbColor(avgX10: Int): Color = when {
    avgX10 >= 80 -> Tok.bad
    avgX10 >= 50 -> Color(0xFFF08A24)
    else -> Tok.warn
}

/** Elevation profile with climb highlights, subtle grid, and axis labels in full mode. */
@Composable
fun ProfileChart(
    profile: DoubleArray,
    step: Int,
    climbs: List<Climb>,
    modifier: Modifier = Modifier.fillMaxWidth(),
    compact: Boolean = false,
) {
    if (profile.size < 2 || step <= 0) {
        Box(
            modifier.clip(RoundedCornerShape(8.dp)).background(Tok.bg),
            contentAlignment = Alignment.Center,
        ) {
            Text("No elevation data", color = Tok.muted, fontSize = 12.sp)
        }
        return
    }
    val lo = profile.min()
    val hi = profile.max().coerceAtLeast(lo + 10.0)
    val totalDistM = (profile.size - 1).toLong() * step

    if (compact) {
        ProfileCanvas(profile, step, climbs, lo, hi, modifier.clip(RoundedCornerShape(8.dp)).background(Tok.bg))
        return
    }

    Column(
        modifier = modifier
            .clip(RoundedCornerShape(10.dp))
            .background(Tok.bg)
            .border(1.dp, Tok.divider, RoundedCornerShape(10.dp))
            .padding(horizontal = 10.dp, vertical = 8.dp),
    ) {
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
            Text("ELEVATION PROFILE", color = Tok.muted, fontSize = 11.sp, fontWeight = FontWeight.SemiBold)
            Text("${lo.toInt()}–${hi.toInt()} m", color = Tok.muted, fontSize = 11.sp, fontWeight = FontWeight.Medium)
        }
        Spacer(Modifier.height(6.dp))
        ProfileCanvas(
            profile = profile,
            step = step,
            climbs = climbs,
            lo = lo,
            hi = hi,
            modifier = Modifier.fillMaxWidth().height(112.dp),
        )
        Spacer(Modifier.height(4.dp))
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
            Text("0 km", color = Tok.muted, fontSize = 11.sp)
            Text(km(totalDistM), color = Tok.muted, fontSize = 11.sp)
        }
    }
}

@Composable
private fun ProfileCanvas(
    profile: DoubleArray,
    step: Int,
    climbs: List<Climb>,
    lo: Double,
    hi: Double,
    modifier: Modifier,
) {
    Canvas(modifier) {
        val dist = (profile.size - 1).toFloat() * step
        fun px(m: Float) = size.width * (m / dist).coerceIn(0f, 1f)
        fun py(e: Double) = (size.height * (1.0 - (e - lo) / (hi - lo) * 0.88 - 0.04)).toFloat()

        // Horizontal grid lines
        for (frac in listOf(0.25f, 0.5f, 0.75f)) {
            val gy = size.height * frac
            drawLine(Tok.divider, Offset(0f, gy), Offset(size.width, gy), strokeWidth = 1.dp.toPx())
        }

        // Base terrain fill & stroke
        val fillPath = Path().apply {
            moveTo(0f, size.height)
            profile.forEachIndexed { i, e -> lineTo(px(i.toFloat() * step), py(e)) }
            lineTo(size.width, size.height)
            close()
        }
        drawPath(fillPath, Tok.route.copy(alpha = 0.22f))

        val linePath = Path().apply {
            profile.forEachIndexed { i, e ->
                val x = px(i.toFloat() * step); val y = py(e)
                if (i == 0) moveTo(x, y) else lineTo(x, y)
            }
        }
        drawPath(linePath, Tok.route, style = Stroke(width = 2.dp.toPx(), cap = StrokeCap.Round, join = StrokeJoin.Round))

        // Climb overlays matching head-unit orange/amber/red styling
        for (c in climbs) {
            val sIdx = (c.startM / step).toInt().coerceIn(0, profile.lastIndex)
            val eIdx = ((c.startM + c.lengthM) / step).toInt().coerceIn(sIdx, profile.lastIndex)
            if (eIdx <= sIdx) continue
            val col = climbColor(c.avgX10)
            val cFill = Path().apply {
                moveTo(px(sIdx.toFloat() * step), size.height)
                for (i in sIdx..eIdx) lineTo(px(i.toFloat() * step), py(profile[i]))
                lineTo(px(eIdx.toFloat() * step), size.height)
                close()
            }
            drawPath(cFill, col.copy(alpha = 0.55f))
            val cLine = Path().apply {
                for (i in sIdx..eIdx) {
                    val x = px(i.toFloat() * step); val y = py(profile[i])
                    if (i == sIdx) moveTo(x, y) else lineTo(x, y)
                }
            }
            drawPath(cLine, col, style = Stroke(width = 2.5.dp.toPx(), cap = StrokeCap.Round, join = StrokeJoin.Round))
        }
    }
}

/** 2D north-up polyline preview of GPS track points (matching CC700 Navigation dark map styling). */
@Composable
fun RouteMapPreview(points: List<Pt>, modifier: Modifier = Modifier.fillMaxWidth().height(150.dp)) {
    Box(
        modifier
            .clip(RoundedCornerShape(10.dp))
            .background(Tok.bg)
            .border(1.dp, Tok.divider, RoundedCornerShape(10.dp))
    ) {
        if (points.size < 2) {
            Text("No track points", color = Tok.muted, fontSize = 12.sp, modifier = Modifier.align(Alignment.Center))
            return@Box
        }
        Canvas(Modifier.fillMaxSize().padding(14.dp)) {
            val midLat = points.sumOf { it.latE7.toLong() } / points.size / 1e7
            val cosLat = cos(Math.toRadians(midLat)).coerceAtLeast(0.1)
            val xs = FloatArray(points.size) { i -> (points[i].lonE7 / 1e7 * cosLat).toFloat() }
            val ys = FloatArray(points.size) { i -> (points[i].latE7 / 1e7).toFloat() }
            val minX = xs.min(); val maxX = xs.max()
            val minY = ys.min(); val maxY = ys.max()
            val spanX = (maxX - minX).coerceAtLeast(1e-5f)
            val spanY = (maxY - minY).coerceAtLeast(1e-5f)
            val scale = minOf(size.width / spanX, size.height / spanY)
            val offX = (size.width - spanX * scale) / 2f
            val offY = (size.height - spanY * scale) / 2f
            fun sx(i: Int) = offX + (xs[i] - minX) * scale
            fun sy(i: Int) = size.height - offY - (ys[i] - minY) * scale

            val path = Path().apply {
                for (i in points.indices) {
                    if (i == 0) moveTo(sx(i), sy(i)) else lineTo(sx(i), sy(i))
                }
            }
            drawPath(path, Tok.route, style = Stroke(width = 2.8.dp.toPx(), cap = StrokeCap.Round, join = StrokeJoin.Round))

            // Start marker (green) & finish marker (white ring)
            val start = Offset(sx(0), sy(0))
            val end = Offset(sx(points.lastIndex), sy(points.lastIndex))
            drawCircle(Tok.ok, radius = 5.dp.toPx(), center = start)
            drawCircle(Tok.bg, radius = 4.dp.toPx(), center = end)
            drawCircle(Tok.text, radius = 4.dp.toPx(), center = end, style = Stroke(width = 2.dp.toPx()))
        }
        Text(
            text = "N ↑",
            color = Tok.muted,
            fontSize = 10.sp,
            fontWeight = FontWeight.Bold,
            modifier = Modifier.align(Alignment.TopEnd).padding(8.dp),
        )
    }
}

/**
 * Time-series chart for recorded ride streams (Power with optional zone colouring + FTP line, Heart Rate,
 * or Elevation). Null samples represent sensor gaps and are skipped cleanly rather than plotted as zero.
 */
@Composable
fun RideStreamChart(
    title: String,
    values: List<Double?>,
    unit: String,
    color: Color,
    referenceValue: Double? = null,
    referenceLabel: String? = null,
    zoneFtp: Int? = null,
    modifier: Modifier = Modifier.fillMaxWidth(),
) {
    val valid = values.filterNotNull()
    if (valid.isEmpty()) return
    val minVal = valid.min()
    val maxVal = valid.max()
    val avgVal = valid.average()
    val lo = if (zoneFtp != null) 0.0 else (minVal - (maxVal - minVal).coerceAtLeast(10.0) * 0.1)
    val hi = maxOf(maxVal, referenceValue ?: Double.NEGATIVE_INFINITY)
        .let { if (zoneFtp != null) maxOf(it * 1.1, 50.0) else maxOf(it + (maxVal - minVal).coerceAtLeast(10.0) * 0.08, lo + 10.0) }

    Column(
        modifier = modifier
            .clip(RoundedCornerShape(10.dp))
            .background(Tok.bg)
            .border(1.dp, Tok.divider, RoundedCornerShape(10.dp))
            .padding(horizontal = 10.dp, vertical = 8.dp),
    ) {
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween, verticalAlignment = Alignment.CenterVertically) {
            Text(title.uppercase(), color = Tok.muted, fontSize = 11.sp, fontWeight = FontWeight.SemiBold)
            val stats = if (zoneFtp == null && unit == "m") {
                "${minVal.roundToInt()}–${maxVal.roundToInt()} $unit"
            } else {
                "Avg ${avgVal.roundToInt()} · Max ${maxVal.roundToInt()} $unit"
            }
            Text(stats, color = Tok.muted, fontSize = 11.sp, fontWeight = FontWeight.Medium)
        }
        Spacer(Modifier.height(6.dp))
        Canvas(Modifier.fillMaxWidth().height(96.dp)) {
            for (frac in listOf(0.25f, 0.5f, 0.75f)) {
                val gy = size.height * frac
                drawLine(Tok.divider, Offset(0f, gy), Offset(size.width, gy), strokeWidth = 1.dp.toPx())
            }
            fun py(v: Double) = (size.height * (1.0 - ((v - lo) / (hi - lo)).coerceIn(0.0, 1.0))).toFloat()

            if (zoneFtp != null && zoneFtp > 0) {
                val stepW = size.width / values.size.coerceAtLeast(1)
                val barW = (stepW - 0.5.dp.toPx()).coerceAtLeast(1f)
                values.forEachIndexed { idx, v ->
                    if (v != null && v > 0.0) {
                        val z = zoneOfPower(v.roundToInt(), zoneFtp)
                        val topY = py(v)
                        drawRect(
                            color = Tok.zone(z),
                            topLeft = Offset(idx * stepW, topY),
                            size = Size(barW, size.height - topY),
                        )
                    }
                }
            } else {
                val n = values.size
                fun px(i: Int) = if (n <= 1) 0f else size.width * i / (n - 1).toFloat()
                var segStart = -1
                fun flushSegment(endIdx: Int) {
                    if (segStart < 0 || endIdx < segStart) return
                    if (segStart == endIdx) {
                        drawCircle(color, radius = 2.dp.toPx(), center = Offset(px(segStart), py(values[segStart]!!)))
                    } else {
                        val fill = Path().apply {
                            moveTo(px(segStart), size.height)
                            for (k in segStart..endIdx) lineTo(px(k), py(values[k]!!))
                            lineTo(px(endIdx), size.height)
                            close()
                        }
                        drawPath(fill, color.copy(alpha = 0.22f))
                        val stroke = Path().apply {
                            for (k in segStart..endIdx) {
                                val x = px(k); val y = py(values[k]!!)
                                if (k == segStart) moveTo(x, y) else lineTo(x, y)
                            }
                        }
                        drawPath(stroke, color, style = Stroke(width = 2.dp.toPx(), cap = StrokeCap.Round, join = StrokeJoin.Round))
                    }
                    segStart = -1
                }
                values.forEachIndexed { idx, v ->
                    if (v != null) {
                        if (segStart < 0) segStart = idx
                    } else {
                        flushSegment(idx - 1)
                    }
                }
                flushSegment(n - 1)
            }

            if (referenceValue != null && referenceValue in lo..hi) {
                val ry = py(referenceValue)
                drawLine(
                    color = Tok.text.copy(alpha = 0.55f),
                    start = Offset(0f, ry),
                    end = Offset(size.width, ry),
                    strokeWidth = 1.dp.toPx(),
                    pathEffect = PathEffect.dashPathEffect(floatArrayOf(6f, 6f), 0f),
                )
            }
        }
        if (referenceLabel != null) {
            Spacer(Modifier.height(4.dp))
            Text(referenceLabel, color = Tok.muted, fontSize = 11.sp)
        }
    }
}
