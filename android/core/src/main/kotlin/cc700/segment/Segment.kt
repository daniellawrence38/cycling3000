package cc700.segment

import cc700.route.Pt
import cc700.util.ByteBuf
import cc700.util.ByteReader
import cc700.util.objectId
import cc700.util.unzigzag
import cc700.util.varint
import cc700.util.zigzag
import kotlin.math.abs
import kotlin.math.cos
import kotlin.math.floor
import kotlin.math.roundToInt
import kotlin.math.roundToLong
import kotlin.math.sqrt

/** The rider's own climbs and segments (docs/PROTOCOL-EXT.md): model, CG1, resampling and matching. */

const val SEGMENT_KIND_CLIMB = 1
const val SEGMENT_KIND_SEGMENT = 2
/** OBJ_* kind of a segment object. */
const val OBJ_KIND_SEGMENT = 3
const val CG1_MAX_BYTES = 4096
const val CG1_MAX_POINTS = 256
const val CG1_MAX_NAME = 40
/** An effort longer than this (6,500 s) is stored without best times. */
const val MAX_BEST_DS = 65000

data class Segment(
    val kind: Int,
    val name: String,
    val points: List<Pt>,
    val lengthM: Int,
    val ascentM: Int,
    val avgX10: Int,
    /** Elevation at each point in decimetres, or null when unknown. */
    val elevationsDm: List<Int>? = null,
    /** Best effort: time from the start at each point in 0.1 s; the last is the best time. */
    val bestTimesDs: List<Int>? = null,
    /** Unix time of the best effort, 0 if none or unknown. */
    val bestDate: Long = 0,
) {
    val bestDs: Int get() = bestTimesDs?.last() ?: 0
}

class SegmentObject(val bytes: ByteArray, val id: ByteArray)

fun validSegmentName(name: String): Boolean = name.length in 1..CG1_MAX_NAME && name.all { it.code in 0x20..0x7E }

private fun coordOk(lat: Long, lon: Long) = lat in -900000000L..900000000L && lon in -1800000000L..1800000000L

private fun checkTimes(t: List<Int>) {
    require(t.first() == 0) { "first time" }
    require(t.zipWithNext().all { (a, b) -> b >= a }) { "times decrease" }
    require(t.last() > 0) { "best time" }
}

/** Encodes a CG1 object. Throws IllegalArgumentException for anything the unit would refuse. */
fun encodeCg1(s: Segment): SegmentObject {
    val n = s.points.size
    require(s.kind == SEGMENT_KIND_CLIMB || s.kind == SEGMENT_KIND_SEGMENT) { "kind" }
    require(n in 2..CG1_MAX_POINTS) { "points" }
    require(s.lengthM in 50..65535) { "length" }
    require(s.ascentM in 0..65535) { "ascent" }
    require(s.avgX10 in -32768..32767) { "gradient" }
    require(s.bestDate in 0..0xFFFFFFFFL) { "date" }
    require(validSegmentName(s.name)) { "name" }
    require(s.points.all { coordOk(it.latE7.toLong(), it.lonE7.toLong()) }) { "coord" }
    s.elevationsDm?.let { e -> require(e.size == n && e.all { it in -32768..32767 }) { "elevations" } }
    s.bestTimesDs?.let { t -> require(t.size == n && t.all { it in 0..65535 }) { "times" }; checkTimes(t) }
    val b = ByteBuf(1024)
    b.u8('C'.code).u8('G'.code).u8(1).u8(0)
    repeat(8) { b.u8(0) }
    val has = (if (s.elevationsDm != null) 1 else 0) or (if (s.bestTimesDs != null) 2 else 0)
    b.u8(s.kind).u8(has).u16(n).u32(s.lengthM.toLong()).u16(s.ascentM).u16(s.avgX10 and 0xFFFF).u32(s.bestDate)
    b.u8(s.name.length).bytes(s.name.toByteArray(Charsets.US_ASCII))
    b.i32(s.points[0].latE7).i32(s.points[0].lonE7)
    for (i in 1 until n) {
        varint(zigzag((s.points[i].latE7 - s.points[i - 1].latE7).toLong()), b)
        varint(zigzag((s.points[i].lonE7 - s.points[i - 1].lonE7).toLong()), b)
    }
    s.elevationsDm?.forEach { b.u16(it and 0xFFFF) }
    s.bestTimesDs?.forEach { b.u16(it) }
    val obj = b.toByteArray()
    require(obj.size <= CG1_MAX_BYTES) { "size" }
    val id = objectId(obj)
    id.copyInto(obj, 4)
    return SegmentObject(obj, id)
}

/** Decodes and validates a CG1 object like the unit. Throws IllegalArgumentException on any failure. */
fun decodeCg1(obj: ByteArray): Segment {
    require(obj.size in 29..CG1_MAX_BYTES) { "size" }
    val r = ByteReader(obj)
    require(r.u8() == 'C'.code && r.u8() == 'G'.code) { "magic" }
    require(r.u8() == 1) { "version" }
    require(r.u8() == 0) { "flags" }
    val id = r.bytes(8)
    val kind = r.u8()
    require(kind == SEGMENT_KIND_CLIMB || kind == SEGMENT_KIND_SEGMENT) { "kind" }
    val has = r.u8()
    require(has and 3.inv() == 0) { "has" }
    val n = r.u16()
    require(n in 2..CG1_MAX_POINTS) { "points" }
    val length = r.u32()
    require(length in 50L..65535L) { "length" }
    val ascent = r.u16()
    val avg = r.i16()
    val date = r.u32()
    val nl = r.u8()
    require(nl in 1..CG1_MAX_NAME) { "name" }
    val name = String(r.bytes(nl), Charsets.ISO_8859_1)
    require(validSegmentName(name)) { "name" }
    var lat = r.i32().toLong()
    var lon = r.i32().toLong()
    require(coordOk(lat, lon)) { "coord" }
    val pts = ArrayList<Pt>(n)
    pts += Pt(lat.toInt(), lon.toInt())
    fun varint(): Long {
        var v = 0L
        var shift = 0
        while (true) {
            require(shift < 35) { "varint" }
            val c = r.u8()
            v = v or ((c and 0x7F).toLong() shl shift)
            if (c and 0x80 == 0) return v
            shift += 7
        }
    }
    repeat(n - 1) {
        lat += unzigzag(varint())
        lon += unzigzag(varint())
        require(coordOk(lat, lon)) { "coord" }
        pts += Pt(lat.toInt(), lon.toInt())
    }
    val ele = if (has and 1 != 0) List(n) { r.i16() } else null
    val times = if (has and 2 != 0) List(n) { r.u16() }.also(::checkTimes) else null
    require(r.remaining == 0) { "trailing" }
    require(objectId(obj).contentEquals(id)) { "id" }
    return Segment(kind, name, pts, length.toInt(), ascent, avg, ele, times, date)
}

// ------------------------------------------------------------------ geometry (PROTOCOL-EXT section 3)
private const val M_PER_E7 = 0.0111319491

/** Metres east and north of [origin]. */
private class Plane(private val origin: Pt) {
    private val kx = M_PER_E7 * cos(Math.toRadians(origin.latE7 / 1e7))
    fun x(lonE7: Int) = (lonE7 - origin.lonE7).toDouble() * kx
    fun y(latE7: Int) = (latE7 - origin.latE7).toDouble() * M_PER_E7
}

/** Distance along [points] to each point, in the matcher's projection about the first point. */
fun segmentDistances(points: List<Pt>): DoubleArray {
    val pl = Plane(points.first())
    val c = DoubleArray(points.size)
    for (i in 1 until points.size) {
        val dx = pl.x(points[i].lonE7) - pl.x(points[i - 1].lonE7)
        val dy = pl.y(points[i].latE7) - pl.y(points[i - 1].latE7)
        c[i] = c[i - 1] + sqrt(dx * dx + dy * dy)
    }
    return c
}

class Resampled(val points: List<Pt>, /** Distance along the original line of each point. */ val atM: DoubleArray)

/**
 * Points evenly spaced along [line]: as many equal intervals of at least 20 m as fit, at most 255, so
 * the spacing is about 20 m, or length / 255 if that is more.
 */
fun resampleSegment(line: List<Pt>): Resampled {
    require(line.size >= 2) { "too few points" }
    val cum = segmentDistances(line)
    val total = cum.last()
    val m = floor(total / 20.0).toInt().coerceIn(1, CG1_MAX_POINTS - 1)
    val pts = ArrayList<Pt>(m + 1)
    val at = DoubleArray(m + 1)
    var j = 0
    for (k in 0..m) {
        val d = if (k == m) total else total * k / m
        while (j < line.size - 2 && cum[j + 1] < d) j++
        val span = cum[j + 1] - cum[j]
        val f = if (span > 0) ((d - cum[j]) / span).coerceIn(0.0, 1.0) else 0.0
        val a = line[j]
        val b = line[j + 1]
        pts += Pt((a.latE7 + f * (b.latE7 - a.latE7)).roundToInt(), (a.lonE7 + f * (b.lonE7 - a.lonE7)).roundToInt())
        at[k] = d
    }
    return Resampled(pts, at)
}

/** One second of a track: time in milliseconds (any epoch) and the position, null if there was no fix. */
data class Fix(val timeMs: Long, val latE7: Int?, val lonE7: Int?, val altM: Double? = null)

/** A completed effort: when it started, how long it took and the time at each segment point. */
data class Effort(val startMs: Long, val durationMs: Long, val pointTimesDs: List<Int>) {
    val durationDs: Int get() = pointTimesDs.last()
}

private class Gate(val x: Double, val y: Double, val dx: Double, val dy: Double) {
    /** Fraction of the step P0 to P1 at which the gate is crossed, or null. */
    fun crossing(x0: Double, y0: Double, x1: Double, y1: Double, headX: Double, headY: Double): Double? {
        val s0 = (x0 - x) * dx + (y0 - y) * dy
        val s1 = (x1 - x) * dx + (y1 - y) * dy
        if (!(s0 < 0 && s1 >= 0)) return null
        val f = -s0 / (s1 - s0)
        val cx = x0 + f * (x1 - x0) - x
        val cy = y0 + f * (y1 - y0) - y
        if (cx * cx + cy * cy > 25.0 * 25.0) return null
        /* Within 60 degrees of the gate's direction, by this step or by the heading: slowly, one step is
           mostly noise. */
        fun along(vx: Double, vy: Double) = (vx != 0.0 || vy != 0.0) && vx * dx + vy * dy >= 0.5 * sqrt(vx * vx + vy * vy)
        return if (along(x1 - x0, y1 - y0) || along(headX, headY)) f else null
    }
}

private fun gate(x: Double, y: Double, dx: Double, dy: Double): Gate {
    val l = sqrt(dx * dx + dy * dy)
    return if (l > 0) Gate(x, y, dx / l, dy / l) else Gate(x, y, 0.0, 0.0)
}

/** Every completed effort on the segment with [points] in [track] (one entry a second, in time order). */
fun matchSegment(points: List<Pt>, track: List<Fix>): List<Effort> {
    if (points.size < 2) return emptyList()
    val plane = Plane(points.first())
    val px = DoubleArray(points.size) { plane.x(points[it].lonE7) }
    val py = DoubleArray(points.size) { plane.y(points[it].latE7) }
    val cum = segmentDistances(points)
    val len = cum.last()
    val last = points.size - 1
    val a = (1..last).firstOrNull { cum[it] >= 20.0 } ?: last
    val b = (last - 1 downTo 0).firstOrNull { len - cum[it] >= 20.0 } ?: 0
    val start = gate(px[0], py[0], px[a] - px[0], py[a] - py[0])
    val end = gate(px[last], py[last], px[last] - px[b], py[last] - py[b])

    val out = ArrayList<Effort>()
    var active = false
    var startT = 0.0
    var pos = 0.0
    var posMax = 0.0
    var lastOnMs = 0L
    var progressM = 0.0
    var progressMs = 0L
    val histT = ArrayList<Double>()
    val histPos = ArrayList<Double>()

    /* The rider's heading, from fixes at least 15 m apart. */
    var headX = 0.0
    var headY = 0.0
    var fromX = 0.0
    var fromY = 0.0

    /* Updates pos to where the rider is within [lo, hi] metres along the line; false if nothing there is
       within 40 m of (x, y). Each piece offers its nearest point; distance, how far that is from the last
       position, and running against the rider's heading all count against it. On a road ridden out and
       back two places are near every fix, and this is what tells them apart. */
    fun locate(x: Double, y: Double, lo: Double, hi: Double): Boolean {
        var best = Double.MAX_VALUE
        var at = 0.0
        for (i in 0 until last) {
            val l = cum[i + 1] - cum[i]
            if (cum[i + 1] < lo || cum[i] > hi || l <= 0) continue
            val sx = px[i + 1] - px[i]
            val sy = py[i + 1] - py[i]
            var f = ((x - px[i]) * sx + (y - py[i]) * sy) / (l * l)
            f = minOf(maxOf(f, 0.0, (lo - cum[i]) / l), 1.0, (hi - cum[i]) / l)
            val ex = px[i] + f * sx - x
            val ey = py[i] + f * sy - y
            val d = sqrt(ex * ex + ey * ey)
            if (d > 40.0) continue
            val here = cum[i] + f * l
            val score = d + abs(here - pos) / 5.0 + if (sx * headX + sy * headY < 0) 20.0 else 0.0
            if (score < best) {
                best = score
                at = here
            }
        }
        if (best == Double.MAX_VALUE) return false
        pos = at
        return true
    }

    fun effort(endT: Double): Effort {
        val dur = ((endT - startT) / 100).roundToInt().coerceAtLeast(1)
        var j = 1
        val times = List(points.size) { i ->
            if (i == 0) 0 else if (i == last) dur else {
                val d = cum[i]
                while (j < histPos.size && histPos[j] < d) j++
                val t = if (j < histPos.size) {
                    val span = histPos[j] - histPos[j - 1]
                    val f = if (span > 0) (d - histPos[j - 1]) / span else 1.0
                    histT[j - 1] + f * (histT[j] - histT[j - 1])
                } else {
                    /* Beyond the furthest position: between it and the finish. */
                    val p = histPos.last()
                    val f = if (len > p) (d - p) / (len - p) else 1.0
                    histT.last() + f * (endT - histT.last())
                }
                ((t - startT) / 100).roundToInt().coerceIn(0, dur)
            }
        }
        return Effort(startT.roundToLong(), (endT - startT).roundToLong(), times)
    }

    var have = false
    var x0 = 0.0
    var y0 = 0.0
    var t0 = 0L
    for (fix in track) {
        val t1 = fix.timeMs
        val lat = fix.latE7
        val lon = fix.lonE7
        if (lat == null || lon == null) {
            if (active && t1 - lastOnMs >= 10_000) active = false
            continue
        }
        val x1 = plane.x(lon)
        val y1 = plane.y(lat)
        if (have && t1 <= t0) continue
        if (!have) {
            fromX = x1
            fromY = y1
        } else if ((x1 - fromX) * (x1 - fromX) + (y1 - fromY) * (y1 - fromY) >= 15.0 * 15.0) {
            headX = x1 - fromX
            headY = y1 - fromY
            fromX = x1
            fromY = y1
        }
        if (have) {
            val dt = t1 - t0
            val gapOk = dt <= 3000
            if (active) {
                val on = locate(x1, y1, pos - 50.0, pos + 150.0 + 30.0 * (dt / 1000.0))
                if (on) {
                    lastOnMs = t1
                    if (pos > posMax) posMax = pos
                    if (posMax >= progressM + 20.0) {
                        progressM = posMax
                        progressMs = t1
                    }
                }
                histT += t1.toDouble()
                histPos += posMax
                val f = if (gapOk) end.crossing(x0, y0, x1, y1, headX, headY) else null
                if (f != null && posMax >= len - 60.0) {
                    out += effort(t0 + f * dt)
                    active = false
                } else if (t1 - lastOnMs >= 10_000 || pos < posMax - 100.0 || t1 - progressMs >= 600_000) {
                    active = false
                }
            }
            if (!active && gapOk) {
                val f = start.crossing(x0, y0, x1, y1, headX, headY)
                if (f != null) {
                    active = true
                    startT = t0 + f * dt
                    pos = 0.0
                    posMax = 0.0
                    progressM = 0.0
                    lastOnMs = t1
                    progressMs = t1
                    histT.clear()
                    histPos.clear()
                    histT += startT
                    histPos += 0.0
                }
            }
        }
        have = true
        x0 = x1
        y0 = y1
        t0 = t1
    }
    return out
}

/** Average gradient in 0.1 %, for a climb or segment of [lengthM] gaining [riseM]. */
fun gradientX10(riseM: Double, lengthM: Double): Int =
    if (abs(lengthM) < 1) 0 else (riseM / lengthM * 1000).roundToInt().coerceIn(-32768, 32767)
