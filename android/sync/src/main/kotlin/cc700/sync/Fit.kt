package cc700.sync

import cc700.route.Pt
import cc700.util.getU16
import cc700.util.getU32
import cc700.util.putU32
import kotlin.math.roundToInt

/** FIT time base: 1989-12-31T00:00:00Z in Unix seconds. */
const val FIT_EPOCH = 631065600L

class FitFormatException(msg: String) : Exception(msg)

private val CRC_TABLE = intArrayOf(
    0x0000, 0xCC01, 0xD801, 0x1400, 0xF001, 0x3C00, 0x2800, 0xE401,
    0xA001, 0x6C00, 0x7800, 0xB401, 0x5000, 0x9C01, 0x8801, 0x4400,
)

/** The FIT CRC-16 (FIT SDK, as `cc_fit_crc16`). */
fun fitCrc16(b: ByteArray, off: Int = 0, len: Int = b.size - off, init: Int = 0): Int {
    var crc = init
    for (i in off until off + len) {
        val byte = b[i].toInt() and 0xFF
        var t = CRC_TABLE[crc and 0xF]
        crc = (crc shr 4) and 0x0FFF
        crc = crc xor t xor CRC_TABLE[byte and 0xF]
        t = CRC_TABLE[crc and 0xF]
        crc = (crc shr 4) and 0x0FFF
        crc = crc xor t xor CRC_TABLE[(byte shr 4) and 0xF]
    }
    return crc
}

internal class Def(val global: Int, val nums: IntArray, val sizes: IntArray, val devBytes: Int) {
    val total = sizes.sum() + devBytes
}

/** End of the data records (header size plus data size); checks the header. */
private fun dataEnd(b: ByteArray): Int {
    if (b.size < 14) throw FitFormatException("too short")
    val hs = b[0].toInt() and 0xFF
    if ((hs != 12 && hs != 14) || String(b, 8, 4, Charsets.US_ASCII) != ".FIT") throw FitFormatException("not a FIT file")
    val end = hs.toLong() + getU32(b, 4)
    if (end + 2 != b.size.toLong()) throw FitFormatException("size does not match the header")
    return end.toInt()
}

internal fun walkMessages(b: ByteArray, visit: (global: Int, def: Def, dataOff: Int) -> Unit) {
    val end = dataEnd(b)
    val defs = arrayOfNulls<Def>(16)
    var off = b[0].toInt() and 0xFF
    while (off < end) {
        val hdr = b[off].toInt() and 0xFF
        if (hdr and 0x80 != 0) throw FitFormatException("compressed timestamp headers are not supported")
        val local = hdr and 0x0F
        if (hdr and 0x40 != 0) {
            if (off + 6 > end) throw FitFormatException("truncated definition")
            if (b[off + 2].toInt() != 0) throw FitFormatException("big-endian messages are not supported")
            val global = getU16(b, off + 3)
            val nf = b[off + 5].toInt() and 0xFF
            var p = off + 6
            if (p + 3 * nf > end) throw FitFormatException("truncated definition")
            val nums = IntArray(nf) { b[p + 3 * it].toInt() and 0xFF }
            val sizes = IntArray(nf) { b[p + 3 * it + 1].toInt() and 0xFF }
            p += 3 * nf
            var dev = 0
            if (hdr and 0x20 != 0) {
                if (p >= end) throw FitFormatException("truncated dev fields")
                val nd = b[p].toInt() and 0xFF
                if (p + 1 + 3 * nd > end) throw FitFormatException("truncated dev fields")
                for (k in 0 until nd) dev += b[p + 1 + 3 * k + 1].toInt() and 0xFF
                p += 1 + 3 * nd
            }
            defs[local] = Def(global, nums, sizes, dev)
            off = p
            continue
        }
        val d = defs[local] ?: throw FitFormatException("data message without a definition")
        if (off + 1 + d.total > end) throw FitFormatException("truncated data message")
        visit(d.global, d, off + 1)
        off += 1 + d.total
    }
}

/**
 * Walks the messages and reports each 4-byte time field: `timestamp` (253) in every message, `start_time`
 * (2) in lap and session, `time_created` (4) in file_id. The same set as the unit's correction (brief 5.6,
 * `cc_fit_shift_times`).
 */
private fun walkTimes(b: ByteArray, visit: (global: Int, field: Int, off: Int) -> Unit) {
    walkMessages(b) { global, d, dataOff ->
        var o = dataOff
        for (i in d.nums.indices) {
            val n = d.nums[i]
            val time = d.sizes[i] == 4 && (n == 253 || ((global == 18 || global == 19) && n == 2) || (global == 0 && n == 4))
            if (time) visit(global, n, o)
            o += d.sizes[i]
        }
    }
}

/** True when the header CRC (if present) and the file CRC are right. */
fun fitValid(b: ByteArray): Boolean = try {
    val end = dataEnd(b)
    val hs = b[0].toInt() and 0xFF
    val hdrOk = hs == 12 || getU16(b, 12) == 0 || getU16(b, 12) == fitCrc16(b, 0, 12)
    hdrOk && getU16(b, end) == fitCrc16(b, 0, end)
} catch (e: FitFormatException) {
    false
}

/** The ride's start in Unix seconds: file_id `time_created`, else the first timestamp. */
fun fitStartUtc(b: ByteArray): Long? {
    var created: Long? = null
    var first: Long? = null
    walkTimes(b) { g, f, o ->
        val v = getU32(b, o)
        if (v != 0xFFFFFFFFL) {
            if (g == 0 && f == 4 && created == null) created = v + FIT_EPOCH
            if (f == 253 && first == null) first = v + FIT_EPOCH
        }
    }
    return created ?: first
}

/**
 * Returns a copy with [offsetS] added to every time field (invalid values left alone) and both CRCs
 * recomputed. Used for a ride flagged "time unknown" once Daniel has entered its date (spec 10.6).
 */
fun shiftFitTimes(src: ByteArray, offsetS: Long): ByteArray {
    val b = src.copyOf()
    walkTimes(b) { _, _, o ->
        val v = getU32(b, o)
        if (v != 0xFFFFFFFFL) putU32(b, o, (v + offsetS) and 0xFFFFFFFFL)
    }
    val end = dataEnd(b)
    if ((b[0].toInt() and 0xFF) == 14) {
        val c = fitCrc16(b, 0, 12)
        b[12] = c.toByte(); b[13] = (c shr 8).toByte()
    }
    val c = fitCrc16(b, 0, end)
    b[end] = c.toByte(); b[end + 1] = (c shr 8).toByte()
    return b
}

/** Counts the time fields (for tests). */
fun fitTimeFields(b: ByteArray): List<Long> {
    val out = ArrayList<Long>()
    walkTimes(b) { _, _, o -> out += getU32(b, o) }
    return out
}

data class FitLap(
    val index: Int,
    val timerS: Long,
    val distanceM: Long,
    val avgPowerW: Int?,
    val avgHr: Int?,
    val avgCadence: Int?,
)

data class FitRideDetail(
    val points: List<Pt>,
    val timerS: Long,
    val elapsedS: Long,
    val distanceM: Long,
    val ascentM: Int?,
    val avgPowerW: Int?,
    val maxPowerW: Int?,
    val avgHr: Int?,
    val maxHr: Int?,
    val avgCadence: Int?,
    val avgSpeedKmh: Double?,
    val maxSpeedKmh: Double?,
    val powerSeries: List<Int?>,
    val hrSeries: List<Int?>,
    val altitudeSeries: List<Double?>,
    val laps: List<FitLap>,
)

private fun downsampleInt(raw: List<Int?>, maxPoints: Int): List<Int?> {
    if (raw.size <= maxPoints || maxPoints <= 0) return raw
    return List(maxPoints) { b ->
        val s = (b.toLong() * raw.size / maxPoints).toInt()
        val e = (((b + 1).toLong() * raw.size / maxPoints).toInt()).coerceAtLeast(s + 1).coerceAtMost(raw.size)
        var sum = 0L; var n = 0
        for (i in s until e) raw[i]?.let { sum += it; n++ }
        if (n > 0) (sum.toDouble() / n).roundToInt() else null
    }
}

private fun downsampleDouble(raw: List<Double?>, maxPoints: Int): List<Double?> {
    if (raw.size <= maxPoints || maxPoints <= 0) return raw
    return List(maxPoints) { b ->
        val s = (b.toLong() * raw.size / maxPoints).toInt()
        val e = (((b + 1).toLong() * raw.size / maxPoints).toInt()).coerceAtLeast(s + 1).coerceAtMost(raw.size)
        var sum = 0.0; var n = 0
        for (i in s until e) raw[i]?.let { sum += it; n++ }
        if (n > 0) sum / n else null
    }
}

/** Parses GPS points, session/lap summaries, and telemetry streams from a FIT activity file. */
fun parseFitRide(b: ByteArray, maxChartPoints: Int = 180): FitRideDetail {
    val points = ArrayList<Pt>()
    val rawPower = ArrayList<Int?>()
    val rawHr = ArrayList<Int?>()
    val rawAlt = ArrayList<Double?>()
    val laps = ArrayList<FitLap>()

    var sElapsedS = 0L; var sTimerS = 0L; var sDistM = 0L
    var sAscentM: Int? = null; var sAvgPwr: Int? = null; var sMaxPwr: Int? = null
    var sAvgHr: Int? = null; var sMaxHr: Int? = null; var sAvgCad: Int? = null
    var sAvgSpdKmh: Double? = null; var sMaxSpdKmh: Double? = null
    var hasSession = false

    var recDistCmMax = 0L
    var pwrSum = 0L; var pwrN = 0; var pwrMax = 0
    var hrSum = 0L; var hrN = 0; var hrMax = 0
    var cadSum = 0L; var cadN = 0
    var spdSumKmh = 0.0; var spdN = 0; var spdMaxKmh = 0.0

    fun u8At(o: Int) = b[o].toInt() and 0xFF
    fun u16At(o: Int) = getU16(b, o)
    fun u32At(o: Int) = getU32(b, o)
    fun s32At(o: Int) = u32At(o).toInt()

    walkMessages(b) { global, d, dataOff ->
        var o = dataOff
        when (global) {
            20 -> {
                var latS: Int? = null; var lonS: Int? = null
                var altM: Double? = null; var hr: Int? = null; var cad: Int? = null
                var spdKmh: Double? = null; var pwr: Int? = null
                for (i in d.nums.indices) {
                    val f = d.nums[i]; val sz = d.sizes[i]
                    when {
                        f == 0 && sz == 4 -> s32At(o).takeIf { it != 0x7FFFFFFF }?.let { latS = it }
                        f == 1 && sz == 4 -> s32At(o).takeIf { it != 0x7FFFFFFF }?.let { lonS = it }
                        f == 2 && sz == 2 -> u16At(o).takeIf { it != 0xFFFF }?.let { altM = it / 5.0 - 500.0 }
                        f == 3 && sz == 1 -> u8At(o).takeIf { it != 0xFF }?.let { hr = it }
                        f == 4 && sz == 1 -> u8At(o).takeIf { it != 0xFF }?.let { cad = it }
                        f == 5 && sz == 4 -> u32At(o).takeIf { it != 0xFFFFFFFFL }?.let { if (it > recDistCmMax) recDistCmMax = it }
                        f == 6 && sz == 2 -> u16At(o).takeIf { it != 0xFFFF }?.let { spdKmh = it * 0.0036 }
                        f == 7 && sz == 2 -> u16At(o).takeIf { it != 0xFFFF }?.let { pwr = it }
                    }
                    o += sz
                }
                if (latS != null && lonS != null) {
                    val latE7 = (latS!! * 180.0 / 2147483648.0 * 1e7).roundToInt()
                    val lonE7 = (lonS!! * 180.0 / 2147483648.0 * 1e7).roundToInt()
                    points += Pt(latE7, lonE7, altM)
                }
                rawPower += pwr
                rawHr += hr
                rawAlt += altM
                pwr?.let { pwrSum += it; pwrN++; if (it > pwrMax) pwrMax = it }
                hr?.let { hrSum += it; hrN++; if (it > hrMax) hrMax = it }
                cad?.let { if (it > 0) { cadSum += it; cadN++ } }
                spdKmh?.let { spdSumKmh += it; spdN++; if (it > spdMaxKmh) spdMaxKmh = it }
            }
            19 -> {
                var idx = laps.size; var tS = 0L; var distM = 0L
                var avgHr: Int? = null; var avgCad: Int? = null; var avgPwr: Int? = null
                for (i in d.nums.indices) {
                    val f = d.nums[i]; val sz = d.sizes[i]
                    when {
                        f == 254 && sz == 2 -> idx = u16At(o)
                        f == 8 && sz == 4 -> u32At(o).takeIf { it != 0xFFFFFFFFL }?.let { tS = it / 1000L }
                        f == 9 && sz == 4 -> u32At(o).takeIf { it != 0xFFFFFFFFL }?.let { distM = it / 100L }
                        f == 15 && sz == 1 -> u8At(o).takeIf { it != 0xFF }?.let { avgHr = it }
                        f == 17 && sz == 1 -> u8At(o).takeIf { it != 0xFF }?.let { avgCad = it }
                        f == 19 && sz == 2 -> u16At(o).takeIf { it != 0xFFFF }?.let { avgPwr = it }
                    }
                    o += sz
                }
                laps += FitLap(idx, tS, distM, avgPwr, avgHr, avgCad)
            }
            18 -> {
                hasSession = true
                for (i in d.nums.indices) {
                    val f = d.nums[i]; val sz = d.sizes[i]
                    when {
                        f == 7 && sz == 4 -> u32At(o).takeIf { it != 0xFFFFFFFFL }?.let { sElapsedS = it / 1000L }
                        f == 8 && sz == 4 -> u32At(o).takeIf { it != 0xFFFFFFFFL }?.let { sTimerS = it / 1000L }
                        f == 9 && sz == 4 -> u32At(o).takeIf { it != 0xFFFFFFFFL }?.let { sDistM = it / 100L }
                        f == 14 && sz == 2 -> u16At(o).takeIf { it != 0xFFFF }?.let { sAvgSpdKmh = it * 0.0036 }
                        f == 15 && sz == 2 -> u16At(o).takeIf { it != 0xFFFF }?.let { sMaxSpdKmh = it * 0.0036 }
                        f == 16 && sz == 1 -> u8At(o).takeIf { it != 0xFF }?.let { sAvgHr = it }
                        f == 17 && sz == 1 -> u8At(o).takeIf { it != 0xFF }?.let { sMaxHr = it }
                        f == 18 && sz == 1 -> u8At(o).takeIf { it != 0xFF }?.let { sAvgCad = it }
                        f == 20 && sz == 2 -> u16At(o).takeIf { it != 0xFFFF }?.let { sAvgPwr = it }
                        f == 21 && sz == 2 -> u16At(o).takeIf { it != 0xFFFF }?.let { sMaxPwr = it }
                        f == 22 && sz == 2 -> u16At(o).takeIf { it != 0xFFFF }?.let { sAscentM = it }
                    }
                    o += sz
                }
            }
        }
    }

    val timerS = if (hasSession && sTimerS > 0) sTimerS else rawPower.size.toLong()
    val elapsedS = if (hasSession && sElapsedS > 0) sElapsedS else timerS
    val distM = if (hasSession && sDistM > 0) sDistM else recDistCmMax / 100L
    val avgPwr = sAvgPwr ?: if (pwrN > 0) (pwrSum.toDouble() / pwrN).roundToInt() else null
    val maxPwr = sMaxPwr ?: if (pwrN > 0) pwrMax else null
    val avgHr = sAvgHr ?: if (hrN > 0) (hrSum.toDouble() / hrN).roundToInt() else null
    val maxHr = sMaxHr ?: if (hrN > 0) hrMax else null
    val avgCad = sAvgCad ?: if (cadN > 0) (cadSum.toDouble() / cadN).roundToInt() else null
    val avgSpd = sAvgSpdKmh ?: if (timerS > 0 && distM > 0) (distM / 1000.0) / (timerS / 3600.0)
                 else if (spdN > 0) spdSumKmh / spdN else null
    val maxSpd = sMaxSpdKmh ?: if (spdN > 0) spdMaxKmh else null

    return FitRideDetail(
        points = points,
        timerS = timerS,
        elapsedS = elapsedS,
        distanceM = distM,
        ascentM = sAscentM,
        avgPowerW = avgPwr,
        maxPowerW = maxPwr,
        avgHr = avgHr,
        maxHr = maxHr,
        avgCadence = avgCad,
        avgSpeedKmh = avgSpd,
        maxSpeedKmh = maxSpd,
        powerSeries = downsampleInt(rawPower, maxChartPoints),
        hrSeries = downsampleInt(rawHr, maxChartPoints),
        altitudeSeries = downsampleDouble(rawAlt, maxChartPoints),
        laps = laps,
    )
}
