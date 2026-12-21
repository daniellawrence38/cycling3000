package cc700.sync

import cc700.link.LinkTransport
import cc700.route.Pt
import cc700.testing.FakeUnit
import cc700.util.ByteReader
import cc700.wind.OpenMeteoClient
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.runBlocking
import okhttp3.OkHttpClient
import okhttp3.mockwebserver.MockResponse
import okhttp3.mockwebserver.MockWebServer
import org.junit.jupiter.api.AfterEach
import org.junit.jupiter.api.Assertions.assertEquals
import org.junit.jupiter.api.Assertions.assertTrue
import org.junit.jupiter.api.Test

class WindSyncTest {
    private val t0 = 1793001600L
    private var now = t0
    private var here: Pt? = Pt(-319500000, 1158600000)
    private var on = true
    private val fake = FakeUnit()
    private val server = MockWebServer().apply { start() }
    private val connector = object : Connector {
        override fun scan(timeoutMs: Long) = emptyList<FoundUnit>()
        override fun pair(unit: FoundUnit, passkey: () -> String?): LinkTransport = connect(unit.address)
        override fun connect(address: String): LinkTransport = object : LinkTransport by fake { override fun close() {} }
        override fun forget(address: String) {}
    }
    private val session = UnitSession(connector, MemoryPairingStore(PairedUnit("CC700-FAKE", "fake")), nowS = { now }, tzMin = { 0 })
    private val wind = WindSync(session, OpenMeteoClient(OkHttpClient(), server.url("/v1/forecast")), { here }, { on },
        Dispatchers.Unconfined, Dispatchers.IO) { now }

    @AfterEach fun stop() = server.shutdown()

    private fun forecast() = MockResponse().setBody(
        """{"hourly":{"time":[${(0..47).joinToString(",") { "${t0 + 3600 * it}" }}],
        "wind_speed_10m":[${(0..47).joinToString(",") { "$it" }}],
        "wind_direction_10m":[${(0..47).joinToString(",") { "90" }}],
        "wind_gusts_10m":[${(0..47).joinToString(",") { "50" }}]}}""")

    private fun sentT0() = ByteReader(fake.wind!!).u32()

    @Test fun onConnectEveryHalfHourAndReusedForAnHour() = runBlocking {
        wind.tick() // not connected: nothing
        assertEquals(0, server.requestCount)
        fake.state = 1 // recording: the wind still goes
        session.connect()
        server.enqueue(forecast())
        wind.tick()
        assertEquals(1, server.requestCount)
        assertEquals(t0, sentT0())
        assertEquals(1, fake.windSets)
        wind.tick()
        assertEquals(1, fake.windSets)
        now = t0 + 1800
        wind.tick() // due, the forecast is young: sent again without asking
        assertEquals(2, fake.windSets)
        assertEquals(1, server.requestCount)
        now = t0 + 3600
        server.enqueue(forecast())
        wind.tick() // an hour old: asked again
        assertEquals(2, server.requestCount)
        assertEquals(t0 + 3600, sentT0())
    }

    @Test fun movingTenKilometresFetchesAgain() = runBlocking {
        session.connect()
        server.enqueue(forecast()); server.enqueue(forecast())
        assertTrue(wind.refresh())
        here = Pt(-319500000 + 500_000, 1158600000) // 5.5 km
        assertTrue(wind.refresh())
        assertEquals(1, server.requestCount)
        here = Pt(-319500000 + 1_000_000, 1158600000) // 11 km
        assertTrue(wind.refresh())
        assertEquals(2, server.requestCount)
    }

    @Test fun silentWithoutPositionNetworkOrCapability() = runBlocking {
        session.connect()
        here = null
        assertEquals(false, wind.refresh())
        here = Pt(0, 0)
        server.enqueue(MockResponse().setResponseCode(503))
        assertEquals(false, wind.refresh())
        assertEquals(0, fake.windSets)
        assertTrue(session.connected)
        session.disconnect()
        fake.oldUnit = true
        session.connect()
        assertEquals(false, wind.refresh())
        assertEquals(1, server.requestCount) // nothing is asked for a unit that cannot take it
    }

    @Test fun aFailedTryIsRepeatedInFiveMinutesAndTheLastPositionStandsIn() = runBlocking {
        session.connect()
        here = null
        wind.tick()
        here = Pt(-319500000, 1158600000)
        server.enqueue(forecast())
        now = t0 + 299
        wind.tick() // not due yet
        assertEquals(0, server.requestCount)
        now = t0 + 300
        wind.tick()
        assertEquals(1, fake.windSets)
        here = null // the app went to the background
        server.enqueue(forecast())
        now = t0 + 300 + 3600
        wind.tick()
        assertEquals(2, fake.windSets)
        assertEquals(2, server.requestCount)
    }

    @Test fun switchedOffClearsOnce() = runBlocking {
        session.connect()
        on = false
        assertTrue(wind.refresh())
        assertEquals(0, fake.wind!!.size)
        assertEquals(false, wind.refresh())
        assertEquals(0, server.requestCount)
    }
}
