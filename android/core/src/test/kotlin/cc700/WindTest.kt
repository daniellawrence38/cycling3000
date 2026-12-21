package cc700

import cc700.util.ByteReader
import cc700.wind.OpenMeteoClient
import cc700.wind.WindForecast
import cc700.wind.WindHour
import cc700.wind.parseOpenMeteo
import cc700.wind.roundedDegrees
import cc700.wind.windClearPayload
import cc700.wind.windPayload
import okhttp3.OkHttpClient
import okhttp3.mockwebserver.MockResponse
import okhttp3.mockwebserver.MockWebServer
import okhttp3.mockwebserver.SocketPolicy
import org.junit.jupiter.api.AfterEach
import org.junit.jupiter.api.Assertions.assertArrayEquals
import org.junit.jupiter.api.Assertions.assertEquals
import org.junit.jupiter.api.Assertions.assertNull
import org.junit.jupiter.api.Test

class WindTest {
    private val server = MockWebServer().apply { start() }
    @AfterEach fun stop() = server.shutdown()

    private val t0 = 1793001600L // on the hour
    private fun body(time: String, speed: String, dir: String, gust: String) =
        """{"latitude":-32.0,"hourly":{"time":[$time],"wind_speed_10m":[$speed],"wind_direction_10m":[$dir],"wind_gusts_10m":[$gust]}}"""

    @Test fun requestCarriesOnlyARoundedPosition() {
        server.enqueue(MockResponse().setBody(body("$t0", "12.34", "359.6", "20")))
        val f = OpenMeteoClient(OkHttpClient(), server.url("/v1/forecast")).fetch(-319523456, 1158612345)
        assertEquals(WindForecast(mapOf(t0 to WindHour(0, 123, 200))), f)
        val req = server.takeRequest()
        assertEquals("/v1/forecast?latitude=-31.95&longitude=115.86&hourly=wind_speed_10m,wind_direction_10m," +
            "wind_gusts_10m&wind_speed_unit=kmh&timeformat=unixtime&forecast_days=2", req.path)
        assertNull(req.getHeader("Authorization"))
        assertNull(req.getHeader("Cookie"))
        assertEquals("GET", req.method)
        assertEquals("-0.01", roundedDegrees(-60000))
        assertEquals("180.00", roundedDegrees(1799999999))
    }

    @Test fun failuresGiveNothing() {
        val c = OpenMeteoClient(OkHttpClient(), server.url("/v1/forecast"))
        server.enqueue(MockResponse().setResponseCode(500).setBody(body("$t0", "1", "2", "3")))
        server.enqueue(MockResponse().setBody("<html>captive portal</html>"))
        server.enqueue(MockResponse().setSocketPolicy(SocketPolicy.DISCONNECT_AT_START))
        repeat(3) { assertNull(c.fetch(0, 0)) }
        for (s in listOf("", "[1,2]", "null", "{}", """{"hourly":5}""", """{"hourly":{"time":"x"}}""", "{\"hourly\":{")) {
            assertNull(parseOpenMeteo(s), s)
        }
    }

    @Test fun nullsAndShortArrays() {
        val times = (0..4).joinToString(",") { "${t0 + 3600 * it}" }
        val f = parseOpenMeteo(body(times, "10,null,12,13", "0,90,180,270,45", "15,16,null"))!!
        assertEquals(setOf(t0, t0 + 7200, t0 + 10800), f.hours.keys)
        assertEquals(WindHour(180, 120, 120), f.hours[t0 + 7200]) // no gust: the mean wind
        assertEquals(WindHour(270, 130, 130), f.hours[t0 + 10800])
    }

    @Test fun payloadStartsAtTheCurrentHourAndStopsAtAHole() {
        val f = WindForecast((0..47).associate { t0 + 3600L * it to WindHour(it, 100 + it, 3000) })
        val r = ByteReader(windPayload(f, t0 + 5 * 3600 + 3599)!!)
        assertEquals(t0 + 5 * 3600, r.u32()); assertEquals(60, r.u16()); assertEquals(24, r.u8())
        assertEquals(listOf(5, 105, 3000), listOf(r.u16(), r.u16(), r.u16()))
        assertEquals(23 * 6, r.remaining)
        val holed = WindForecast(f.hours - (t0 + 2 * 3600))
        assertEquals(2, windPayload(holed, t0)!![6].toInt())
        assertNull(windPayload(holed, t0 + 2 * 3600))
        assertNull(windPayload(f, t0 + 48 * 3600))
        assertArrayEquals(ByteArray(7), windClearPayload())
    }
}
