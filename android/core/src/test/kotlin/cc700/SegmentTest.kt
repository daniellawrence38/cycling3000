package cc700

import cc700.route.Pt
import cc700.segment.CG1_MAX_POINTS
import cc700.segment.Fix
import cc700.segment.SEGMENT_KIND_CLIMB
import cc700.segment.SEGMENT_KIND_SEGMENT
import cc700.segment.Segment
import cc700.segment.decodeCg1
import cc700.segment.encodeCg1
import cc700.segment.matchSegment
import cc700.segment.resampleSegment
import cc700.segment.segmentDistances
import cc700.util.objectId
import cc700.util.putU32
import org.junit.jupiter.api.Assertions.assertArrayEquals
import org.junit.jupiter.api.Assertions.assertEquals
import org.junit.jupiter.api.Assertions.assertTrue
import org.junit.jupiter.api.Test
import org.junit.jupiter.api.assertThrows
import java.io.File
import kotlin.math.abs
import kotlin.math.cos
import kotlin.math.roundToInt

class SegmentTest {
    // ------------------------------------------------------------ tracks in metres (x east, y north)
    private val lat0 = -320000000
    private val lon0 = 1160000000
    private val k = 0.0111319491

    private fun geo(x: Double, y: Double) =
        Pt(lat0 + (y / k).roundToInt(), lon0 + (x / k / cos(Math.toRadians(lat0 / 1e7))).roundToInt())

    /** One fix a second at [v] m/s along the polyline. */
    private fun ride(v: Double, vararg path: Pair<Double, Double>, t0: Long = 1_000_000): List<Fix> {
        val line = path.map { geo(it.first, it.second) }
        val cum = segmentDistances(line)
        val out = ArrayList<Fix>()
        var j = 0
        var i = 0
        while (i * v <= cum.last()) {
            val d = i * v
            while (j < line.size - 2 && cum[j + 1] < d) j++
            val f = if (cum[j + 1] > cum[j]) (d - cum[j]) / (cum[j + 1] - cum[j]) else 0.0
            out += Fix(t0 + 1000L * i, (line[j].latE7 + f * (line[j + 1].latE7 - line[j].latE7)).roundToInt(),
                (line[j].lonE7 + f * (line[j + 1].lonE7 - line[j].lonE7)).roundToInt())
            i++
        }
        return out
    }

    private val straight = resampleSegment(listOf(geo(0.0, 0.0), geo(0.0, 1200.0))).points
    private val thru = arrayOf(0.0 to -200.0, 0.0 to 1400.0)

    // ------------------------------------------------------------ CG1
    private fun sample(times: List<Int>? = listOf(0, 40, 90), ele: List<Int>? = listOf(100, 120, -5)) = Segment(
        SEGMENT_KIND_CLIMB, "Climb 1.2 km 4.5%", listOf(geo(0.0, 0.0), geo(30.0, 500.0), geo(-20.0, 1200.0)),
        1210, 54, 45, ele, times, if (times == null) 0 else 1793000000L)

    @Test fun codecRoundTrip() {
        for (s in listOf(sample(), sample(null, null), sample(null), sample(ele = null).copy(kind = SEGMENT_KIND_SEGMENT, avgX10 = -37))) {
            val o = encodeCg1(s)
            assertEquals(s, decodeCg1(o.bytes))
            assertArrayEquals(o.id, o.bytes.copyOfRange(4, 12))
            assertArrayEquals(o.id, objectId(o.bytes))
        }
        assertEquals(90, sample().bestDs)
    }

    /** Sets the ID after a change, so that only the change is wrong. */
    private fun resign(b: ByteArray) = b.also { objectId(it).copyInto(it, 4) }
    private fun bytes(f: (ByteArray) -> Unit) = resign(encodeCg1(sample()).bytes.also(f))

    @Test fun decoderRejectsWhatTheUnitRejects() {
        val good = encodeCg1(sample()).bytes
        val nameAt = 29
        val pointAt = nameAt + sample().name.length
        val bad = mapOf(
            "magic" to bytes { it[0] = 'X'.code.toByte() },
            "version" to bytes { it[2] = 2 },
            "flags" to bytes { it[3] = 1 },
            "id" to good.copyOf().also { it[4] = (it[4].toInt() xor 1).toByte() },
            "kind 0" to bytes { it[12] = 0 },
            "kind 3" to bytes { it[12] = 3 },
            "has" to bytes { it[13] = 7 },
            "one point" to bytes { it[14] = 1; it[15] = 0 },
            "too many points" to bytes { it[14] = 1; it[15] = 1 },
            "short" to bytes { putU32(it, 16, 49) },
            "long" to bytes { putU32(it, 16, 65536) },
            "no name" to bytes { it[28] = 0 },
            "long name" to bytes { it[28] = 41 },
            "name characters" to bytes { it[nameAt] = 0x1F },
            "name high byte" to bytes { it[nameAt] = 0xE9.toByte() },
            "latitude" to bytes { putU32(it, pointAt, 900000001L) },
            "longitude" to bytes { putU32(it, pointAt + 4, 1800000001L) },
            "truncated" to resign(good.copyOf(good.size - 1)),
            "trailing" to resign(good.copyOf(good.size + 1)),
            "too big" to resign(good.copyOf(4097)),
            "first time" to bytes { it[it.size - 6] = 1 },
            "times decrease" to bytes { it[it.size - 4] = 91 },
            "zero best" to bytes { for (i in it.size - 6 until it.size) it[i] = 0 },
        )
        for ((what, b) in bad) assertThrows<IllegalArgumentException>(what) { decodeCg1(b) }
    }

    @Test fun encoderRefusesWhatCannotBeDecoded() {
        val s = sample()
        for (b in listOf(s.copy(name = ""), s.copy(name = "x".repeat(41)), s.copy(name = "Côte"), s.copy(lengthM = 49),
            s.copy(lengthM = 65536), s.copy(points = s.points.take(1)), s.copy(elevationsDm = listOf(1, 2)),
            s.copy(bestTimesDs = listOf(0, 90, 40)), s.copy(bestTimesDs = listOf(0, 40, 65536)), s.copy(kind = 0))) {
            assertThrows<IllegalArgumentException>(b.toString()) { encodeCg1(b) }
        }
    }

    // ------------------------------------------------------------ resampling
    @Test fun resamplingSpacesPointsEvenly() {
        for ((length, points) in listOf(1210.0 to 61, 50.0 to 3, 30000.0 to CG1_MAX_POINTS)) {
            val r = resampleSegment(listOf(geo(0.0, 0.0), geo(0.0, length / 3), geo(0.0, length)))
            assertEquals(points, r.points.size, "$length m")
            val cum = segmentDistances(r.points)
            val gaps = (1 until cum.size).map { cum[it] - cum[it - 1] }
            assertEquals(length, cum.last(), 0.1)
            assertTrue(gaps.max() - gaps.min() < 0.05, "uneven: ${gaps.min()} to ${gaps.max()}")
            assertEquals(if (length == 50.0) 25.0 else maxOf(20.0, length / 255), gaps.first(), 1.0)
        }
    }

    // ------------------------------------------------------------ matcher
    @Test fun finishTimeIsInterpolatedBetweenFixes() {
        val e = matchSegment(straight, ride(7.3, *thru)).single()
        assertEquals(1_000_000 + 200_000 / 7.3, e.startMs.toDouble(), 100.0)
        assertEquals(1_200_000 / 7.3, e.durationMs.toDouble(), 100.0)
        assertEquals(straight.size, e.pointTimesDs.size)
        assertEquals(0, e.pointTimesDs.first())
        assertEquals(e.durationDs, e.pointTimesDs.last())
        assertTrue(e.pointTimesDs.zipWithNext().all { (a, b) -> b >= a })
        val half = straight.size / 2
        assertEquals(segmentDistances(straight)[half] / 7.3 * 10, e.pointTimesDs[half].toDouble(), 2.0)
    }

    @Test fun curvedRepeatsAndOutAndBack() {
        val curve = arrayOf(0.0 to 0.0, 0.0 to 400.0, 300.0 to 700.0, 300.0 to 760.0, 0.0 to 1000.0)
        val seg = resampleSegment(curve.map { geo(it.first, it.second) }).points
        assertEquals(1, matchSegment(seg, ride(8.0, 0.0 to -200.0, *curve, -30.0 to 1200.0)).size)
        assertEquals(2, matchSegment(straight, ride(9.0, *thru, 0.0 to -200.0, 0.0 to 1400.0)).size)
        assertEquals(0, matchSegment(straight, ride(9.0, 0.0 to 1400.0, 0.0 to -200.0)).size)
        assertEquals(1, matchSegment(straight, ride(9.0, *thru, 0.0 to -200.0)).size)
    }

    @Test fun besideGapStopDetourAndTurningBack() {
        assertEquals(0, matchSegment(straight, ride(8.0, 45.0 to -200.0, 45.0 to 1400.0)).size)
        val r = ride(8.0, *thru)
        /* The start line is 25 s in: nothing between 21 s and 29 s. */
        assertEquals(0, matchSegment(straight, r.filterIndexed { i, _ -> i !in 21..28 }).size)
        /* A minute standing at 520 m counts. */
        val stopped = r.take(91) + List(60) { r[90].copy(timeMs = r[90].timeMs + 1000L * (it + 1)) } +
            r.drop(91).map { it.copy(timeMs = it.timeMs + 60_000) }
        assertEquals(210_000.0, matchSegment(straight, stopped).single().durationMs.toDouble(), 200.0)
        /* A short way off and back counts; a long way does not. */
        assertEquals(1, matchSegment(straight,
            ride(8.0, 0.0 to -200.0, 0.0 to 500.0, 60.0 to 520.0, 60.0 to 545.0, 0.0 to 565.0, 0.0 to 1400.0)).size)
        assertEquals(0, matchSegment(straight,
            ride(8.0, 0.0 to -200.0, 0.0 to 400.0, 120.0 to 400.0, 120.0 to 700.0, 0.0 to 700.0, 0.0 to 1400.0)).size)
        val back = matchSegment(straight, ride(8.0, 0.0 to -200.0, 0.0 to 700.0, 0.0 to -200.0, 0.0 to 1400.0))
        assertEquals(1, back.size)
        assertEquals(150_000.0, back.single().durationMs.toDouble(), 200.0)
    }

    /** Seconds recorded without a position abandon an effort; seconds not recorded at all (a pause) do not. */
    @Test fun missingFixesAndPauses() {
        val r = ride(8.0, *thru)
        val lost = r.mapIndexed { i, f -> if (i in 80 until 100) f.copy(latE7 = null, lonE7 = null) else f }
        assertEquals(0, matchSegment(straight, lost).size)
        val paused = r.take(91) + r.drop(91).map { it.copy(timeMs = it.timeMs + 90_000) }
        assertEquals(240_000.0, matchSegment(straight, paused).single().durationMs.toDouble(), 200.0)
    }

    // ------------------------------------------------------------ the fixtures shared with the C matcher
    @Test fun sharedFixtures() {
        val dir = File(System.getProperty("cc700.root"), "core/tests/fixtures/segments")
        val files = dir.listFiles { f -> f.name.endsWith(".txt") }?.sortedBy { it.name }.orEmpty()
        assertTrue(files.isNotEmpty(), "no fixtures in $dir")
        val wrong = ArrayList<String>()
        for (f in files) {
            val points = ArrayList<Pt>()
            val track = ArrayList<Fix>()
            val expected = ArrayList<Pair<Long, Long>>()
            for (line in f.readLines()) {
                val p = line.substringBefore('#').trim().split(' ')
                when (p[0]) {
                    "P" -> points += Pt(p[1].toInt(), p[2].toInt())
                    "F" -> track += Fix(p[1].toLong(), p[2].toInt(), p[3].toInt())
                    "N" -> track += Fix(p[1].toLong(), null, null)
                    "E" -> expected += p[1].toLong() to p[2].toLong()
                    "" -> {}
                    else -> error("${f.name}: $line")
                }
            }
            val got = matchSegment(points, track).map { it.startMs to it.durationMs }
            if (got.size != expected.size || got.zip(expected).any { (g, e) ->
                    abs(g.first - e.first) > 200 || abs(g.second - e.second) > 200
                }) wrong += "${f.name}: expected $expected, got $got"
        }
        assertEquals(emptyList<String>(), wrong)
    }
}
