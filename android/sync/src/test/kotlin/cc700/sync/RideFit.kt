package cc700.sync

import cc700.route.Pt
import cc700.util.ByteBuf
import kotlin.math.cos
import kotlin.math.roundToInt

/** Builds a ride's FIT file as the unit does: one record a second, laps, and a session. */
object RideFit {
    private const val LAT0 = -320000000
    private const val LON0 = 1160000000
    private const val K = 0.0111319491

    /** Metres east and north to a position. */
    fun geo(x: Double, y: Double) =
        Pt(LAT0 + (y / K).roundToInt(), LON0 + (x / K / cos(Math.toRadians(LAT0 / 1e7))).roundToInt())

    class Rec(val t: Long, val pos: Pt?, val altM: Double?, val distM: Double)

    /** Due north at [v] m/s from [fromM] to [toM]; altitude as a function of the distance north. */
    fun north(start: Long, fromM: Double, toM: Double, v: Double = 5.0, alt: (Double) -> Double? = { 20.0 }): List<Rec> =
        (0..((toM - fromM) / v).toInt()).map { i ->
            val y = fromM + i * v
            Rec(start + i, geo(0.0, y), alt(y), i * v)
        }

    /** A 1 km climb of 6 percent starting 400 m north, on the flat before and after. */
    fun hill(y: Double): Double = 20.0 + ((y - 400.0).coerceIn(0.0, 1000.0)) * 0.06

    /** [ascent] null is a ride without a barometer: the session then claims no ascent. */
    fun build(recs: List<Rec>, laps: List<Pair<Long, Long>> = emptyList(), ascent: Int? = 60): ByteArray {
        val d = ByteBuf()
        fun def(local: Int, global: Int, vararg f: Pair<Int, Int>) {
            d.u8(0x40 or local).u8(0).u8(0).u16(global).u8(f.size)
            for ((num, size) in f) d.u8(num).u8(size).u8(0)
        }
        fun ft(t: Long) = t - FIT_EPOCH
        def(0, 0, 4 to 4)
        d.u8(0).u32(ft(recs.first().t))
        def(1, 20, 253 to 4, 0 to 4, 1 to 4, 2 to 2, 5 to 4)
        def(2, 19, 253 to 4, 254 to 2, 2 to 4, 8 to 4)
        def(3, 18, 253 to 4, 22 to 2)
        fun semi(e7: Int) = (e7 / 1e7 * 2147483648.0 / 180.0).roundToInt()
        for (r in recs) {
            d.u8(1).u32(ft(r.t))
            d.i32(r.pos?.let { semi(it.latE7) } ?: 0x7FFFFFFF).i32(r.pos?.let { semi(it.lonE7) } ?: 0x7FFFFFFF)
            d.u16(r.altM?.let { ((it + 500) * 5).roundToInt() } ?: 0xFFFF)
            d.u32((r.distM * 100).toLong())
        }
        laps.forEachIndexed { i, (a, b) -> d.u8(2).u32(ft(b)).u16(i).u32(ft(a)).u32((b - a) * 1000) }
        d.u8(3).u32(ft(recs.last().t)).u16(ascent ?: 0xFFFF)
        val body = d.toByteArray()
        val h = ByteBuf().u8(14).u8(0x20).u16(2132).u32(body.size.toLong()).bytes(".FIT".toByteArray()).toByteArray()
        val all = ByteBuf().bytes(h).u16(fitCrc16(h, 0, 12)).bytes(body).toByteArray()
        return ByteBuf().bytes(all).u16(fitCrc16(all)).toByteArray()
    }
}
