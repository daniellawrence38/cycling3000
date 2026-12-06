package cc700.sync

import cc700.link.LinkTransport
import cc700.testing.FakeUnit
import cc700.upload.IntervalsClient
import cc700.util.ByteBuf
import okhttp3.OkHttpClient
import okhttp3.mockwebserver.MockResponse
import okhttp3.mockwebserver.MockWebServer
import org.junit.jupiter.api.Assertions.assertEquals
import org.junit.jupiter.api.Assertions.assertNotNull
import org.junit.jupiter.api.Assertions.assertNull
import org.junit.jupiter.api.Assertions.assertTrue
import org.junit.jupiter.api.Test
import kotlin.math.roundToInt

class FitParseAndDeleteTest {

    private fun buildRichFit(startUtc: Long): ByteArray {
        val t = startUtc - FIT_EPOCH
        val d = ByteBuf()
        // Def 0: file_id (global 0): type(0,1), time_created(4,4)
        d.u8(0x40).u8(0).u8(0).u16(0).u8(2)
            .u8(0).u8(1).u8(0x00)
            .u8(4).u8(4).u8(0x86)
        d.u8(0x00).u8(4).u32(t)

        // Def 1: record (global 20): timestamp(253,4), lat(0,4), lon(1,4), alt(2,2), hr(3,1), cad(4,1), dist(5,4), spd(6,2), pwr(7,2)
        d.u8(0x41).u8(0).u8(0).u16(20).u8(9)
            .u8(253).u8(4).u8(0x86)
            .u8(0).u8(4).u8(0x85)
            .u8(1).u8(4).u8(0x85)
            .u8(2).u8(2).u8(0x84)
            .u8(3).u8(1).u8(0x02)
            .u8(4).u8(1).u8(0x02)
            .u8(5).u8(4).u8(0x86)
            .u8(6).u8(2).u8(0x84)
            .u8(7).u8(2).u8(0x84)

        val latSemi = ((-31.95) * 2147483648.0 / 180.0).roundToInt()
        val lonSemi = ((115.86) * 2147483648.0 / 180.0).roundToInt()
        // Record 1: alt=20m ((20+500)*5=2600), hr=140, cad=85, dist=0, spd=8000mm/s (28.8 km/h), pwr=210
        d.u8(0x01).u32(t + 1).i32(latSemi).i32(lonSemi).u16(2600).u8(140).u8(85).u32(0).u16(8000).u16(210)
        // Record 2: alt=30m ((30+500)*5=2650), hr=150, cad=95, dist=10000cm, spd=10000mm/s (36.0 km/h), pwr=250
        d.u8(0x01).u32(t + 2).i32(latSemi + 1000).i32(lonSemi + 1000).u16(2650).u8(150).u8(95).u32(10000).u16(10000).u16(250)

        // Def 2: lap (global 19): index(254,2), timer(8,4), dist(9,4), avg_hr(15,1), avg_cad(17,1), avg_pwr(19,2)
        d.u8(0x42).u8(0).u8(0).u16(19).u8(6)
            .u8(254).u8(2).u8(0x84)
            .u8(8).u8(4).u8(0x86)
            .u8(9).u8(4).u8(0x86)
            .u8(15).u8(1).u8(0x02)
            .u8(17).u8(1).u8(0x02)
            .u8(19).u8(2).u8(0x84)
        d.u8(0x02).u16(0).u32(120_000).u32(100_000).u8(145).u8(90).u16(230)

        // Def 3: session (global 18): elapsed(7,4), timer(8,4), dist(9,4), avg_spd(14,2), max_spd(15,2),
        // avg_hr(16,1), max_hr(17,1), avg_cad(18,1), avg_pwr(20,2), max_pwr(21,2), ascent(22,2)
        d.u8(0x43).u8(0).u8(0).u16(18).u8(11)
            .u8(7).u8(4).u8(0x86)
            .u8(8).u8(4).u8(0x86)
            .u8(9).u8(4).u8(0x86)
            .u8(14).u8(2).u8(0x84)
            .u8(15).u8(2).u8(0x84)
            .u8(16).u8(1).u8(0x02)
            .u8(17).u8(1).u8(0x02)
            .u8(18).u8(1).u8(0x02)
            .u8(20).u8(2).u8(0x84)
            .u8(21).u8(2).u8(0x84)
            .u8(22).u8(2).u8(0x84)
        d.u8(0x03).u32(130_000).u32(120_000).u32(100_000).u16(8333).u16(10000).u8(145).u8(150).u8(90).u16(230).u16(250).u16(10)

        val body = d.toByteArray()
        val h = ByteBuf().u8(14).u8(0x20).u16(2132).u32(body.size.toLong()).bytes(".FIT".toByteArray()).toByteArray()
        val head = ByteBuf().bytes(h).u16(fitCrc16(h, 0, 12)).toByteArray()
        val all = head + body
        return all + ByteBuf().u16(fitCrc16(all)).toByteArray()
    }

    @Test
    fun parseFitRideExtractsPointsMetricsStreamsAndLaps() {
        val fit = buildRichFit(1793000000L)
        assertTrue(fitValid(fit))

        val detail = parseFitRide(fit)
        assertEquals(2, detail.points.size)
        assertEquals(-319500000, detail.points[0].latE7)
        assertEquals(1158600000, detail.points[0].lonE7)
        assertEquals(120L, detail.timerS)
        assertEquals(130L, detail.elapsedS)
        assertEquals(1000L, detail.distanceM)
        assertEquals(10, detail.ascentM)
        assertEquals(230, detail.avgPowerW)
        assertEquals(250, detail.maxPowerW)
        assertEquals(145, detail.avgHr)
        assertEquals(150, detail.maxHr)
        assertEquals(90, detail.avgCadence)
        assertEquals(36.0, detail.maxSpeedKmh!!, 0.05)
        assertEquals(listOf(210, 250), detail.powerSeries)
        assertEquals(listOf(140, 150), detail.hrSeries)
        assertEquals(listOf(20.0, 30.0), detail.altitudeSeries)
        assertEquals(1, detail.laps.size)
        assertEquals(230, detail.laps[0].avgPowerW)
        assertEquals(1000L, detail.laps[0].distanceM)
    }

    @Test
    fun fitRemainsLocallyAfterUploadAndCanBeDeletedFromPhoneAndUnit() {
        val server = MockWebServer().apply { start() }
        try {
            val fake = FakeUnit()
            val t0 = 1793000000L
            fake.rides[t0] = FakeUnit.Ride(t0, buildRichFit(t0), 0, 120, 1000)

            val connector = object : Connector {
                override fun scan(timeoutMs: Long) = emptyList<FoundUnit>()
                override fun pair(unit: FoundUnit, passkey: () -> String?): LinkTransport = connect(unit.address)
                override fun connect(address: String): LinkTransport = object : LinkTransport by fake { override fun close() {} }
                override fun forget(address: String) {}
            }
            val session = UnitSession(connector, MemoryPairingStore(PairedUnit("CC700-FAKE", "fake")), nowS = { t0 }, tzMin = { 480 })
            val blobs = MemoryBlobStore()
            val store = MemoryRideStore()
            val sync = RideSync(session, store, blobs) {
                IntervalsClient(OkHttpClient(), { "test-key" }, server.url("/"))
            }

            session.connect()
            assertEquals(1, sync.fetchNew())
            server.enqueue(MockResponse().setBody("[]"))
            server.enqueue(MockResponse().setResponseCode(200).setBody("""{"id":"i1"}"""))
            assertEquals(1, sync.uploadPending().uploaded)

            val rec = sync.rides.value.single()
            assertTrue(sync.hasFit(rec))
            assertNotNull(sync.uploadBytes(rec))

            // Delete from both unit and local history
            session.rideDelete(rec.rideId)
            sync.deleteLocal(rec.rideId)

            assertTrue(sync.rides.value.isEmpty())
            assertNull(blobs.read(rec.fileName))
            assertTrue(fake.rides.isEmpty())
            assertTrue(session.status.value.rides.isEmpty())
        } finally {
            server.shutdown()
        }
    }
}
