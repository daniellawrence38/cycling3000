package cc700.sync

import cc700.segment.resampleSegment
import cc700.segment.segmentDistances
import cc700.route.Pt
import cc700.wind.WindForecast
import cc700.wind.WindHour
import cc700.wind.windPayload
import org.junit.jupiter.api.AfterEach
import org.junit.jupiter.api.Assertions.assertEquals
import org.junit.jupiter.api.Assertions.assertTrue
import org.junit.jupiter.api.Test
import org.junit.jupiter.api.io.TempDir
import java.io.File
import kotlin.math.roundToInt

/**
 * Segments and wind between the app's classes and the real C core in simunit (docs/PROTOCOL-EXT.md): the
 * unit records a ride, the app fetches it and times a segment in it, the unit takes the segment, rides the
 * same road again and announces the same time the app had worked out.
 */
class SimunitSegmentFlowTest {
    private var server: Process? = null

    @AfterEach fun stop() { server?.destroy(); server?.waitFor() }

    /** Rides the route fixture in [root] and returns what simunit logged. */
    private fun ride(root: File, utc: Long): String {
        val p = ProcessBuilder(Sim.exe.path, "--root", root.path, "--port", "0", "--script",
            File(Sim.fixtures, "route_ride.csv").path, "--speed", "0", "--finish", "--exit", "--utc", "$utc")
            .redirectErrorStream(true).start()
        val out = p.inputStream.bufferedReader().readText()
        assertEquals(0, p.waitFor(), out)
        return out
    }

    @Test fun theUnitAndTheAppAgree(@TempDir dir: File) {
        Sim.need()
        val root = File(dir, "CC700")
        assertTrue("segment" !in ride(root, Sim.UTC))
        val port = Sim.freePort()
        server = Sim.serve(root, port)

        val session = UnitSession(SimulatedConnector("127.0.0.1", port),
            MemoryPairingStore(PairedUnit("CC700-SIM", "127.0.0.1:$port")), nowS = { Sim.UTC + 7200 }, tzMin = { 480 })
        val rides = RideSync(session, MemoryRideStore(), MemoryBlobStore()) { null }
        session.onConnected = { rides.onConnected() }
        val end = System.currentTimeMillis() + 10_000
        while (!session.connected && System.currentTimeMillis() < end) { session.connect(); if (!session.connected) Thread.sleep(50) }
        val caps = session.status.value.caps!!
        assertTrue(caps.segments && caps.wind)
        assertEquals(40, caps.segMax)
        assertEquals(1, rides.rides.value.size)

        /* A stretch from 200 m into the ride to 200 m before its end. */
        val track = parseFitTrack(rides.uploadBytes(rides.rides.value.single())!!)
        val all = track.samples.filter { it.latE7 != null }.map { Pt(it.latE7!!, it.lonE7!!) }
        val cum = segmentDistances(all)
        val line = all.filterIndexed { i, _ -> cum[i] >= 200 && cum[i] <= cum.last() - 200 }
        val r = resampleSegment(line)
        val store = MemorySegmentStore()
        store.put(SegmentRecord("k", 2, "Test road", r.points, null, segmentDistances(r.points).last().roundToInt(), 0, 0, 1))
        SegmentLibrary(store, { rides.rides.value }, rides::uploadBytes).processRides()
        val best = store.get("k")!!
        assertEquals(1, best.timesRidden)
        assertTrue(best.bestDs > 0)

        assertEquals(SegmentPass(sent = store.all().size), SegmentSync(session, store).sync())
        val there = session.segmentList().single { it.name == "Test road" }
        assertEquals(best.bestDs, there.c)
        assertEquals(best.lengthM.toLong(), there.a)
        assertEquals(SegmentPass(), SegmentSync(session, store).sync()) // nothing left to do
        session.windSet(windPayload(WindForecast((0L..30L).associate { h ->
            (Sim.UTC / 3600 + h) * 3600 to WindHour(270, 200, 350) }), Sim.UTC)!!)
        session.disconnect()
        stop()

        val log = ride(root, Sim.UTC + 86_400)
        val time = (best.bestDs + 5) / 10
        val done = log.lines().filter { "segment done" in it && "TEST ROAD" in it }
        assertEquals(1, done.size, log)
        /* FIT positions and whole seconds against the live fixes: a second either way. */
        assertTrue((-1..1).any { d -> "%d:%02d".format((time + d) / 60, (time + d) % 60) in done[0] }, "$time s; ${done[0]}")
        assertTrue("Same time" in done[0] || "1 s " in done[0], done[0])
    }
}
