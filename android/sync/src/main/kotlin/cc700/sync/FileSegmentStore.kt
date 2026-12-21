package cc700.sync

import cc700.route.Pt
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive
import kotlinx.serialization.json.add
import kotlinx.serialization.json.boolean
import kotlinx.serialization.json.buildJsonArray
import kotlinx.serialization.json.buildJsonObject
import kotlinx.serialization.json.int
import kotlinx.serialization.json.jsonArray
import kotlinx.serialization.json.jsonObject
import kotlinx.serialization.json.jsonPrimitive
import kotlinx.serialization.json.long
import kotlinx.serialization.json.put
import java.io.File
import java.io.FileOutputStream
import java.io.IOException

/**
 * [SegmentStore] in one directory: a JSON file per segment and one for the rides scanned, each written
 * whole and renamed into place. Read once, then served from memory. A file that cannot be read is
 * skipped (and left alone). Plain java.io, so it lives here where it can be tested; :app gives it a
 * directory in its private storage.
 */
class FileSegmentStore(private val dir: File) : SegmentStore {
    private val memory = MemorySegmentStore()

    init {
        dir.mkdirs()
        val files = dir.listFiles { f -> f.name.endsWith(SUFFIX) }.orEmpty()
        for (f in files.sortedBy { it.name }) runCatching { memory.put(decode(f.readText())) }
        runCatching {
            val done = Json.parseToJsonElement(File(dir, PROCESSED).readText()).jsonObject
            for ((ride, offset) in done) memory.setProcessed(ride.toLong(), offset.jsonPrimitive.long)
        }
    }

    override fun all() = memory.all()
    override fun get(key: String) = memory.get(key)

    @Synchronized override fun put(r: SegmentRecord) {
        write(r.key + SUFFIX, encode(r))
        memory.put(r)
    }

    @Synchronized override fun delete(key: String) {
        File(dir, key + SUFFIX).delete()
        memory.delete(key)
    }

    override fun processed() = memory.processed()

    @Synchronized override fun setProcessed(rideId: Long, timeOffsetS: Long) {
        memory.setProcessed(rideId, timeOffsetS)
        write(PROCESSED, buildJsonObject { for ((k, v) in memory.processed()) put(k.toString(), v) }.toString())
    }

    private fun write(name: String, text: String) {
        val tmp = File(dir, "$name.tmp")
        FileOutputStream(tmp).use { it.write(text.toByteArray()); it.fd.sync() }
        if (!tmp.renameTo(File(dir, name))) {
            tmp.delete()
            throw IOException("Could not save $name")
        }
    }

    private fun ints(v: List<Int>) = buildJsonArray { v.forEach { add(it) } }

    private fun encode(r: SegmentRecord): String = buildJsonObject {
        put("key", r.key)
        put("kind", r.kind)
        put("name", r.name)
        put("lat", ints(r.points.map { it.latE7 }))
        put("lon", ints(r.points.map { it.lonE7 }))
        r.elevationsDm?.let { put("ele", ints(it)) }
        put("length", r.lengthM)
        put("ascent", r.ascentM)
        put("avg", r.avgX10)
        put("created", r.createdAt)
        put("rides", buildJsonObject { for ((k, v) in r.rides) put(k.toString(), v) })
        r.bestTimesDs?.let { put("best", ints(it)) }
        put("bestDate", r.bestDate)
        put("bestRide", r.bestRideId)
        put("onUnit", r.keepOnUnit)
        put("deleted", r.deleted)
        r.sentId?.let { put("sent", it) }
    }.toString()

    private fun decode(text: String): SegmentRecord {
        val o = Json.parseToJsonElement(text).jsonObject
        fun p(k: String) = o.getValue(k) as JsonPrimitive
        fun list(k: String) = (o[k] as? JsonArray)?.map { it.jsonPrimitive.int }
        val lat = o.getValue("lat").jsonArray
        val lon = o.getValue("lon").jsonArray
        require(lat.size == lon.size && lat.size >= 2)
        return SegmentRecord(
            key = p("key").content, kind = p("kind").int, name = p("name").content,
            points = lat.indices.map { Pt(lat[it].jsonPrimitive.int, lon[it].jsonPrimitive.int) },
            elevationsDm = list("ele"), lengthM = p("length").int, ascentM = p("ascent").int, avgX10 = p("avg").int,
            createdAt = p("created").long,
            rides = (o.getValue("rides") as JsonObject).entries.associate { it.key.toLong() to it.value.jsonPrimitive.long },
            bestTimesDs = list("best"), bestDate = p("bestDate").long, bestRideId = p("bestRide").long,
            keepOnUnit = p("onUnit").boolean, deleted = p("deleted").boolean,
            sentId = (o["sent"] as? JsonPrimitive)?.content,
        )
    }

    private companion object {
        const val SUFFIX = ".seg.json"
        const val PROCESSED = "rides-scanned.json"
    }
}
