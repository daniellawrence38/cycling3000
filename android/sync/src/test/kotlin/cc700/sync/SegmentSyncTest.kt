package cc700.sync

import cc700.link.LinkTransport
import cc700.segment.decodeCg1
import cc700.sync.RideFit.geo
import cc700.sync.RideFit.north
import cc700.testing.FakeUnit
import org.junit.jupiter.api.Assertions.assertEquals
import org.junit.jupiter.api.Assertions.assertNull
import org.junit.jupiter.api.Assertions.assertTrue
import org.junit.jupiter.api.Test

class SegmentSyncTest {
    private val t0 = 1793000000L
    private val fake = FakeUnit()
    private val store = MemorySegmentStore()
    private var dropSegmentPut = false

    private val connector = object : Connector {
        override fun scan(timeoutMs: Long) = emptyList<FoundUnit>()
        override fun pair(unit: FoundUnit, passkey: () -> String?): LinkTransport = connect(unit.address)
        override fun connect(address: String): LinkTransport = object : LinkTransport by fake {
            override fun send(packet: ByteArray) {
                if (dropSegmentPut && packet[1].toInt() == cc700.link.Op.PUT_BEGIN) throw java.io.IOException("link lost")
                fake.send(packet)
            }
            override fun close() {}
        }
        override fun forget(address: String) {}
    }
    private val session = UnitSession(connector, MemoryPairingStore(PairedUnit("CC700-FAKE", "fake")), nowS = { t0 }, tzMin = { 0 })
    private val sync = SegmentSync(session, store)

    private fun add(name: String, kind: Int = 1, ridden: Long = t0, rides: Int = 1, best: Int? = null, key: String = name) =
        SegmentRecord(key, kind, name, listOf(geo(0.0, 0.0), geo(0.0, 500.0)), null, 500, 0, 0, 0,
            rides = (1..rides).associate { it.toLong() to ridden },
            bestTimesDs = best?.let { listOf(0, it) }).also { store.put(it) }

    private fun onUnit() = fake.segments.values.map { decodeCg1(it).name }.sorted()

    @Test fun firstSyncSendsTheChosenOnesAndNothingTheSecondTime() {
        add("a"); add("b", kind = 2); add("off").also { store.put(it.copy(keepOnUnit = false)) }
        add("gone").also { store.put(it.copy(deleted = true)) }
        session.connect()
        assertEquals(SegmentPass(sent = 2), sync.sync())
        assertEquals(listOf("a", "b"), onUnit())
        assertEquals(listOf("put:b", "put:a"), fake.segmentLog) // saved segments first
        assertEquals(SegmentPass(), sync.sync())
        assertEquals(2, fake.segmentLog.size)
        /* Switched off: removed from the unit. */
        store.update("a") { it.copy(keepOnUnit = false) }
        assertEquals(SegmentPass(removed = 1), sync.sync())
        assertEquals(listOf("b"), onUnit())
    }

    @Test fun aNewBestIsSentBeforeTheOldVersionGoes() {
        add("a", best = 900)
        session.connect(); sync.sync()
        fake.segmentLog.clear()
        store.update("a") { it.copy(bestTimesDs = listOf(0, 850)) }
        assertEquals(SegmentPass(sent = 1, removed = 1), sync.sync())
        assertEquals(listOf("put:a", "del:a"), fake.segmentLog)
        assertEquals(850, decodeCg1(fake.segments.values.single()).bestDs)
    }

    @Test fun aFullUnitIsClearedFirst() {
        fake.segMax = 2
        add("a", best = 900, ridden = t0); add("b", ridden = t0 - 1)
        session.connect(); sync.sync()
        fake.segmentLog.clear()
        store.update("a") { it.copy(bestTimesDs = listOf(0, 850)) }
        assertEquals(SegmentPass(sent = 1, removed = 1), sync.sync())
        assertEquals(listOf("del:a", "put:a"), fake.segmentLog)
    }

    @Test fun aUnitOutOfSpaceIsClearedFirstToo() {
        add("a", best = 900)
        session.connect(); sync.sync()
        fake.segmentLog.clear()
        fake.freeBytes = 0
        store.update("a") { it.copy(bestTimesDs = listOf(0, 850)) }
        /* Room appears once the old version is gone. */
        val pass = SegmentSync(session, store).sync()
        assertEquals(listOf("del:a"), fake.segmentLog)
        assertEquals(1, pass.failed)
        fake.freeBytes = 1 shl 20
        assertEquals(SegmentPass(sent = 1), sync.sync())
    }

    @Test fun overTheLimitTheSavedAndTheRecentWin() {
        fake.segMax = 3
        add("saved old", kind = 2, ridden = t0 - 1000)
        add("recent", ridden = t0)
        add("often", ridden = t0 - 100, rides = 5)
        add("once", ridden = t0 - 100, rides = 1)
        add("stale", ridden = t0 - 500, rides = 9)
        session.connect(); sync.sync()
        assertEquals(listOf("often", "recent", "saved old"), onUnit())
        add("newer", ridden = t0 + 1)
        fake.segmentLog.clear()
        sync.sync()
        assertEquals(listOf("del:often", "put:newer"), fake.segmentLog)
    }

    @Test fun anOlderUnitIsLeftAloneWithoutAnError() {
        fake.oldUnit = true
        add("a")
        val st = session.connect()
        assertNull(st.caps)
        assertNull(st.error)
        assertTrue(st.connected)
        assertEquals(SegmentPass(), sync.sync())
        assertTrue(fake.segmentLog.isEmpty())
        assertTrue(session.connected)
    }

    @Test fun nothingWhileRecording() {
        add("a")
        fake.state = 1
        session.connect()
        assertEquals(SegmentPass(), sync.sync())
        assertTrue(fake.segmentLog.isEmpty())
    }

    @Test fun oneBadSegmentDoesNotBlockTheOthers() {
        add("a", ridden = t0); add("bad", ridden = t0 - 1); add("c", ridden = t0 - 2)
        store.put(add("unsendable", ridden = t0 + 1).copy(lengthM = 10))
        fake.ioErrorNames += "bad"
        session.connect()
        assertEquals(SegmentPass(sent = 2, failed = 2), sync.sync())
        assertEquals(listOf("a", "c"), onUnit())
        assertTrue(session.connected)
    }

    @Test fun rideFetchCarriesOnWhenSegmentSyncFails() {
        val rides = MemoryRideStore()
        val rideSync = RideSync(session, rides, MemoryBlobStore()) { null }
        val broken = object : SegmentStore by store {
            override fun all(): List<SegmentRecord> = throw java.io.IOException("disk")
        }
        val bad = SegmentSync(session, broken)
        fake.rides[t0] = FakeUnit.Ride(t0, RideFit.build(north(t0, 0.0, 100.0)), 0, 20, 100)
        var pass: SegmentPass? = null
        session.onConnected = { rideSync.onConnected(); pass = bad.sync() }
        session.connect()
        assertEquals(1, pass!!.failed)
        assertEquals(1, rides.all().size)
        assertTrue(session.connected)
    }

    @Test fun aLostLinkStopsThePassQuietly() {
        add("a"); add("b")
        session.connect()
        dropSegmentPut = true
        assertEquals(1, sync.sync().failed)
        assertEquals(false, session.connected)
    }
}
