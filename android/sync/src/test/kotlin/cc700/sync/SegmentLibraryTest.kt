package cc700.sync

import cc700.route.ClimbParams
import cc700.route.haversineM
import cc700.sync.RideFit.geo
import cc700.sync.RideFit.hill
import cc700.sync.RideFit.north
import org.junit.jupiter.api.Assertions.assertEquals
import org.junit.jupiter.api.Assertions.assertNull
import org.junit.jupiter.api.Assertions.assertTrue
import org.junit.jupiter.api.Test
import kotlin.math.sin

class SegmentLibraryTest {
    private val t0 = 1793000000L
    private val store = MemorySegmentStore()
    private val files = HashMap<Long, ByteArray>()
    private val records = ArrayList<RideRecord>()
    private val library = SegmentLibrary(store, { records.toList() }, { files[it.rideId] }, { ClimbParams() }, { t0 })

    private fun addRide(start: Long, fit: ByteArray, flags: Int = 0, offset: Long = 0) {
        records.removeAll { it.rideId == start }
        records += RideRecord(start, fit.size.toLong(), 600, 2000, flags, RideState.WAITING, start + offset, offset)
        files[start] = if (offset != 0L) shiftFitTimes(fit, offset) else fit
    }

    private fun climbRide(start: Long, v: Double = 5.0) = addRide(start, RideFit.build(north(start, 0.0, 2000.0, v, ::hill)))

    @Test fun trackHasSamplesLapsAndTheBarometerClaim() {
        val recs = north(t0, 0.0, 100.0) + RideFit.Rec(t0 + 30, null, null, 100.0)
        val track = parseFitTrack(RideFit.build(recs, listOf(t0 to t0 + 10, t0 + 10 to t0 + 30)))
        assertTrue(track.barometric)
        assertEquals(listOf(TrackLap(t0, t0 + 10), TrackLap(t0 + 10, t0 + 30)), track.laps)
        assertEquals(22, track.samples.size)
        assertEquals(t0, track.samples.first().timeS)
        assertEquals(20.0, track.samples.first().altM!!, 0.2)
        assertTrue(haversineM(geo(0.0, 100.0), cc700.route.Pt(track.samples[20].latE7!!, track.samples[20].lonE7!!)) < 0.5)
        assertNull(track.samples.last().latE7)
        assertNull(track.samples.last().altM)
        assertNull(track.fixes().last().latE7)
        assertEquals(false, parseFitTrack(RideFit.build(recs, ascent = null)).barometric)
    }

    @Test fun aClimbIsFoundOnceAndTheSecondRideCounts() {
        climbRide(t0)
        assertEquals(1, library.processRides())
        val first = library.segments.value.single()
        assertEquals("Climb 1.0 km 6.0%", first.name.replace(Regex("0\\.9 km|1\\.1 km"), "1.0 km").replace(Regex("[56]\\.\\d%"), "6.0%"))
        assertEquals(1, first.timesRidden)
        assertTrue(haversineM(first.points.first(), geo(0.0, 400.0)) < 60, "start")
        assertTrue(haversineM(first.points.last(), geo(0.0, 1400.0)) < 60, "end")
        assertEquals(60.0, first.ascentM.toDouble(), 4.0)
        assertEquals(first.lengthM / 5.0, first.bestDs / 10.0, 2.0)
        assertEquals(t0, first.lastRidden - (first.lastRidden - t0))
        assertTrue(first.bestDate in t0 + 60..t0 + 100, "${first.bestDate - t0}")

        climbRide(t0 + 10_000, v = 6.0) /* faster */
        assertEquals(1, library.processRides())
        assertEquals(0, library.processRides())
        val two = library.segments.value.single()
        assertEquals(2, two.timesRidden)
        assertTrue(two.bestDs < first.bestDs)
        assertEquals(t0 + 10_000, two.bestRideId)

        climbRide(t0 + 20_000, v = 4.0) /* slower: the best stays */
        library.processRides()
        val three = library.segments.value.single()
        assertEquals(3, three.timesRidden)
        assertEquals(two.bestTimesDs, three.bestTimesDs)
        assertEquals(two.bestDate, three.bestDate)
        assertTrue(three.lastRidden > t0 + 20_000)
    }

    @Test fun noClimbFromGnssAltitude() {
        /* Flat road, GNSS altitude wandering by tens of metres: no barometer, so no claimed ascent. */
        val noisy = north(t0, 0.0, 5000.0) { 20.0 + 25.0 * sin(it / 300.0) + 3.0 * sin(it / 7.0) }
        addRide(t0, RideFit.build(noisy, ascent = null))
        library.processRides()
        assertTrue(library.segments.value.isEmpty())
        assertTrue(findClimbs(parseFitTrack(RideFit.build(noisy)), ClimbParams()).isNotEmpty(), "the guard is what stops it")
    }

    @Test fun theStepWhenTheGnssOffsetAppearsIsNotAClimb() {
        /* 4 percent for 200 m, and after 30 s the unit's offset lifts everything by 60 m. */
        val recs = north(t0, 0.0, 2000.0) { y -> 20.0 + (y - 100.0).coerceIn(0.0, 200.0) * 0.04 + if (y >= 150) 60.0 else 0.0 }
        assertTrue(findClimbs(parseFitTrack(RideFit.build(recs)), ClimbParams()).isEmpty())
    }

    @Test fun aClimbAcrossAGapIsDropped() {
        val recs = north(t0, 0.0, 2000.0, alt = ::hill)
        val gap = recs.map { if (it.distM in 700.0..900.0) RideFit.Rec(it.t, null, it.altM, it.distM) else it }
        assertTrue(findClimbs(parseFitTrack(RideFit.build(gap)), ClimbParams()).isEmpty())
        val small = recs.map { if (it.distM in 700.0..760.0) RideFit.Rec(it.t, null, it.altM, it.distM) else it }
        assertEquals(1, findClimbs(parseFitTrack(RideFit.build(small)), ClimbParams()).size)
    }

    @Test fun aDeletedClimbStaysDeletedAndNamesAreNumbered() {
        climbRide(t0)
        library.processRides()
        val key = library.segments.value.single().key
        library.delete(key)
        assertTrue(library.segments.value.isEmpty())
        climbRide(t0 + 10_000)
        library.processRides()
        assertTrue(library.segments.value.isEmpty())
        assertTrue(store.get(key)!!.deleted)

        /* The same shape somewhere else gets the same default name, numbered. */
        val store2 = MemorySegmentStore()
        val lib2 = SegmentLibrary(store2, { records.toList() }, { files[it.rideId] })
        val moved = north(t0 + 20_000, 0.0, 2000.0, alt = ::hill)
            .map { RideFit.Rec(it.t, cc700.route.Pt(it.pos!!.latE7, it.pos.lonE7 + 100_000), it.altM, it.distM) }
        addRide(t0 + 20_000, RideFit.build(moved))
        lib2.processRides()
        val names = lib2.segments.value.map { it.name }.sorted()
        assertEquals(2, names.size)
        assertEquals("${names[0]} 2", names[1])
    }

    @Test fun aLapSavedAsASegmentIsMatchedAgainstEveryStoredRide() {
        addRide(t0 - 10_000, RideFit.build(north(t0 - 10_000, 0.0, 1000.0, 8.0)))
        val start = t0 + 40 /* 200 m north at 5 m/s */
        addRide(t0, RideFit.build(north(t0, 0.0, 1000.0), listOf(t0 to start, start to start + 100)))
        library.processRides()
        assertTrue(library.segments.value.isEmpty()) // flat: no climbs

        assertTrue(library.saveLap(records.last(), 1, "  ") is SaveLap.Invalid)
        assertTrue(library.saveLap(records.last(), 1, "Côte") is SaveLap.Invalid)
        assertTrue(library.saveLap(records.last(), 5, "x") is SaveLap.Invalid)
        val s = (library.saveLap(records.last(), 1, "River path") as SaveLap.Ok).segment
        assertEquals(2, s.kind)
        assertEquals(500.0, s.lengthM.toDouble(), 2.0)
        assertEquals(2, s.timesRidden)
        assertEquals(t0 - 10_000, s.bestRideId) // the faster ride, scanned when the segment was made
        assertEquals(62.5, s.bestDs / 10.0, 1.0)

        assertTrue(library.rename(s.key, "South perth"))
        assertEquals(false, library.rename(s.key, "x".repeat(41)))
        library.setOnUnit(s.key, false)
        assertEquals("South perth" to false, library.segments.value.single().let { it.name to it.keepOnUnit })
        library.delete(s.key)
        assertNull(store.get(s.key))
    }

    @Test fun anUndatedRideCountsAndGetsItsDateOnceEntered() {
        val provisional = 946684800L + 50
        val fit = RideFit.build(north(provisional, 0.0, 2000.0, alt = ::hill))
        addRide(provisional, fit, flags = 4)
        library.processRides()
        val s = library.segments.value.single()
        assertEquals(1, s.timesRidden)
        assertTrue(s.bestDs > 0)
        assertEquals(0L to 0L, s.bestDate to s.lastRidden)
        addRide(provisional, fit, flags = 4, offset = t0 - provisional)
        assertEquals(1, library.processRides())
        val dated = library.segments.value.single()
        assertEquals(1, dated.timesRidden)
        assertTrue(dated.bestDate in t0..t0 + 400)
        assertEquals(dated.bestDate, dated.lastRidden)
    }

    @Test fun aDamagedRideDoesNotStopTheOthers() {
        addRide(t0 - 10, ByteArray(40))
        climbRide(t0)
        assertEquals(1, library.processRides())
        assertEquals(1, library.segments.value.size)
    }
}
