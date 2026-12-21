package cc700.wind

import cc700.util.ByteBuf
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive
import kotlinx.serialization.json.doubleOrNull
import okhttp3.HttpUrl
import okhttp3.HttpUrl.Companion.toHttpUrl
import okhttp3.OkHttpClient
import okhttp3.Request
import java.io.IOException
import java.util.Locale
import kotlin.math.roundToInt

/** One hour of wind: where it comes from (true degrees) and speeds in 0.1 km/h at 10 m. */
data class WindHour(val fromDeg: Int, val speedX10: Int, val gustX10: Int)

/** Hourly wind keyed by the Unix time of each hour. */
data class WindForecast(val hours: Map<Long, WindHour>)

const val WIND_STEP_MIN = 60
const val WIND_ENTRIES = 24

/**
 * The WIND_SET payload (docs/PROTOCOL-EXT.md): up to 24 consecutive hours starting with the hour that
 * holds [nowS]. The list stops at the first hour the forecast lacks, since entries are placed by their
 * index. Null when the current hour itself is missing.
 */
fun windPayload(f: WindForecast, nowS: Long): ByteArray? {
    val t0 = Math.floorDiv(nowS, 3600L) * 3600L
    val entries = ArrayList<WindHour>(WIND_ENTRIES)
    while (entries.size < WIND_ENTRIES) entries += f.hours[t0 + entries.size * 3600L] ?: break
    if (entries.isEmpty()) return null
    val b = ByteBuf(8 + 6 * entries.size).u32(t0).u16(WIND_STEP_MIN).u8(entries.size)
    for (e in entries) b.u16(e.fromDeg).u16(e.speedX10).u16(e.gustX10)
    return b.toByteArray()
}

/** A WIND_SET payload with no entries: the unit forgets its forecast. */
fun windClearPayload(): ByteArray = ByteBuf().u32(0).u16(0).u8(0).toByteArray()

/** Reads an Open-Meteo forecast answer (unixtime, km/h). Null if it holds nothing usable. */
fun parseOpenMeteo(body: String): WindForecast? {
    val hourly = try {
        (Json.parseToJsonElement(body) as? JsonObject)?.get("hourly") as? JsonObject
    } catch (_: IllegalArgumentException) {
        null /* not JSON (SerializationException is one of these) */
    } ?: return null
    fun column(name: String): List<Double?> =
        (hourly[name] as? JsonArray)?.map { (it as? JsonPrimitive)?.doubleOrNull?.takeIf { v -> v.isFinite() } } ?: emptyList()
    val time = column("time")
    val speed = column("wind_speed_10m")
    val dir = column("wind_direction_10m")
    val gust = column("wind_gusts_10m")
    val hours = HashMap<Long, WindHour>()
    for (i in time.indices) {
        val t = time[i]?.toLong() ?: continue
        val s = speed.getOrNull(i)?.takeIf { it >= 0 } ?: continue
        val d = dir.getOrNull(i) ?: continue
        val g = gust.getOrNull(i)?.takeIf { it >= 0 } ?: s /* no gust figure: the mean wind */
        fun x10(v: Double) = (v * 10).roundToInt().coerceIn(0, 3000)
        hours[t] = WindHour(Math.floorMod(d.roundToInt(), 360), x10(s), x10(g))
    }
    return if (hours.isEmpty()) null else WindForecast(hours)
}

/** A position rounded to 2 decimals of a degree (about 1 km), as sent to the weather service. */
fun roundedDegrees(e7: Int): String = "%.2f".format(Locale.ROOT, Math.round(e7 / 100000.0) / 100.0)

/**
 * Hourly wind from Open-Meteo (https://open-meteo.com): no key, no account, and nothing sent but a
 * position rounded to about 1 km. Written from the documented format; not tried against the live service.
 */
class OpenMeteoClient(
    private val http: OkHttpClient,
    private val base: HttpUrl = "https://api.open-meteo.com/v1/forecast".toHttpUrl(),
) {
    /** Blocking. Null on any network, HTTP or format failure. */
    fun fetch(latE7: Int, lonE7: Int): WindForecast? {
        val url = base.newBuilder()
            .addQueryParameter("latitude", roundedDegrees(latE7))
            .addQueryParameter("longitude", roundedDegrees(lonE7))
            .addEncodedQueryParameter("hourly", "wind_speed_10m,wind_direction_10m,wind_gusts_10m")
            .addQueryParameter("wind_speed_unit", "kmh")
            .addQueryParameter("timeformat", "unixtime")
            .addQueryParameter("forecast_days", "2")
            .build()
        return try {
            http.newCall(Request.Builder().url(url).build()).execute().use { r ->
                if (!r.isSuccessful) null else r.body?.string()?.let(::parseOpenMeteo)
            }
        } catch (_: IOException) {
            null
        }
    }
}
