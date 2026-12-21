package cc700.sync

import cc700.link.Status
import cc700.route.Climb
import cc700.route.ClimbParams
import cc700.route.Pt
import cc700.route.detectClimbs
import cc700.route.haversineM
import cc700.route.smoothProfile
import cc700.segment.Effort
import cc700.segment.Fix
import cc700.segment.MAX_BEST_DS
import cc700.segment.SEGMENT_KIND_CLIMB
import cc700.segment.SEGMENT_KIND_SEGMENT
import cc700.segment.Segment
import cc700.segment.encodeCg1
import cc700.segment.gradientX10
import cc700.segment.matchSegment
import cc700.segment.resampleSegment
import cc700.segment.segmentDistances
import cc700.segment.validSegmentName
import cc700.util.getU16
import cc700.util.getU32
import cc700.util.hex
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import java.util.Locale
import java.util.UUID
import kotlin.math.abs
import kotlin.math.floor
import kotlin.math.max
import kotlin.math.roundToInt

/* The rider's own climbs and segments: read from ride files, matched, stored and mirrored to the unit
 * (docs/PROTOCOL-EXT.md, QUESTIONS Q61). */

// ------------------------------------------------------------------ the track of a ride
/** One FIT record; [timeS] is Unix seconds, and anything the record lacks is null. */
data class TrackSample(val timeS: Long, val latE7: Int?, val lonE7: Int?, val altM: Double?, val distM: Double?)

data class TrackLap(val startS: Long, val endS: Long)

/**
 * [barometric]: the session claims a total ascent. The unit writes one only when its barometer supplied
 * altitude (QUESTIONS Q19); without it the altitude in the records is GNSS altitude or unproven.
 */
class FitTrack(val samples: List<TrackSample>, val laps: List<TrackLap>, val barometric: Boolean)

fun parseFitTrack(b: ByteArray): FitTrack {
    val samples = ArrayList<TrackSample>()
    val laps = ArrayList<TrackLap>()
    var barometric = false
    walkMessages(b) { global, d, dataOff ->
        if (global != 20 && global != 19 && global != 18) return@walkMessages
        var o = dataOff
        var time: Long? = null
        var start: Long? = null
        var lat: Int? = null
        var lon: Int? = null
        var alt: Double? = null
        var dist: Double? = null
        for (i in d.nums.indices) {
            val f = d.nums[i]
            val size = d.sizes[i]
            val u32 = if (size == 4) getU32(b, o).takeIf { it != 0xFFFFFFFFL } else null
            val u16 = if (size == 2) getU16(b, o).takeIf { it != 0xFFFF } else null
            val e7 = u32?.toInt()?.takeIf { it != 0x7FFFFFFF }?.let { (it * 180.0 / 2147483648.0 * 1e7).roundToInt() }
            when {
                f == 253 -> time = u32?.plus(FIT_EPOCH)
                global == 20 && f == 0 -> lat = e7
                global == 20 && f == 1 -> lon = e7
                global == 20 && f == 2 -> alt = u16?.let { it / 5.0 - 500.0 }
                global == 20 && f == 5 -> dist = u32?.let { it / 100.0 }
                global == 19 && f == 2 -> start = u32?.plus(FIT_EPOCH)
                global == 18 && f == 22 -> barometric = u16 != null
            }
            o += size
        }
        val t = time
        val s = start
        if (global == 20 && t != null) {
            val both = lat != null && lon != null
            samples += TrackSample(t, lat.takeIf { both }, lon.takeIf { both }, alt, dist)
        }
        if (global == 19 && t != null && s != null) laps += TrackLap(s, t)
    }
    return FitTrack(samples, laps, barometric)
}

/** The matcher's input: a record without a position is a second without a fix; a pause has no records. */
fun FitTrack.fixes(): List<Fix> = samples.map { Fix(it.timeS * 1000, it.latE7, it.lonE7, it.altM) }

private fun TrackSample.pt() = Pt(latE7!!, lonE7!!)

/**
 * Altitude of each sample with any step in the datum removed. The unit adds its GNSS offset to the
 * barometer 30 s into a ride, which moves every later altitude at once: a change of more than 5 m that is
 * also faster than 3 m/s is no road, so everything before it is moved to match.
 */
private fun levelled(samples: List<TrackSample>): Array<Double?> {
    val alt = Array(samples.size) { samples[it].altM }
    var prev = -1
    var shift = 0.0
    val shifts = DoubleArray(samples.size)
    for (i in samples.indices) {
        val a = samples[i].altM ?: continue
        if (prev >= 0) {
            val step = a - samples[prev].altM!!
            val dt = max(1L, samples[i].timeS - samples[prev].timeS)
            if (abs(step) > 5.0 && abs(step) > 3.0 * dt) shift += step
        }
        shifts[i] = shift
        prev = i
    }
    for (i in alt.indices) alt[i] = alt[i]?.let { it + shift - shifts[i] }
    return alt
}

// ------------------------------------------------------------------ climbs in a ride
private const val PROFILE_STEP_M = 25
private const val MAX_GAP_M = 100.0

/** A climb found in a ride: its shape as a segment would store it, and when it was started. */
class FoundClimb(val climb: Climb, val points: List<Pt>, val elevationsDm: List<Int>, val lengthM: Int, val startS: Long)

/** Linear interpolation of [v] over the non-decreasing [x] at [at], clamped to the ends. */
private fun interpolate(x: DoubleArray, v: DoubleArray, at: Double): Double {
    var i = x.binarySearch(at)
    if (i >= 0) return v[i]
    i = -i - 1
    if (i == 0) return v[0]
    if (i == x.size) return v[v.size - 1]
    val span = x[i] - x[i - 1]
    return v[i - 1] + (v[i] - v[i - 1]) * if (span > 0) (at - x[i - 1]) / span else 0.0
}

/**
 * Climbs ridden in [track]: altitude against distance every 25 m, then the route's own detection. Nothing
 * from a ride without barometric altitude (GNSS altitude wanders enough to invent climbs; a ride
 * recovered after a power cut claims no ascent either, so it is left out too). A climb over a stretch of
 * more than 100 m without position or altitude is dropped.
 */
fun findClimbs(track: FitTrack, params: ClimbParams): List<FoundClimb> {
    if (!track.barometric || track.samples.isEmpty()) return emptyList()
    val s = track.samples
    /* Distance along the ride: the unit's own, else from the positions. */
    val dist = DoubleArray(s.size)
    var here: Pt? = null
    for (i in s.indices) {
        val prev = if (i > 0) dist[i - 1] else 0.0
        val pos = if (s[i].latE7 != null) s[i].pt() else null
        val moved = if (pos != null && here != null) haversineM(here!!, pos) else 0.0
        dist[i] = max(prev, s[i].distM ?: (prev + moved))
        if (pos != null) here = pos
    }
    val alt = levelled(s)
    val withAlt = s.indices.filter { alt[it] != null }
    if (withAlt.size < 2) return emptyList()
    val ax = DoubleArray(withAlt.size) { dist[withAlt[it]] }
    val av = DoubleArray(withAlt.size) { alt[withAlt[it]]!! }
    /* Stretches of the distance axis with no altitude. */
    val holes = (1 until ax.size).filter { ax[it] - ax[it - 1] > MAX_GAP_M }.map { ax[it - 1] to ax[it] }
    val n = floor(ax.last() / PROFILE_STEP_M).toInt() + 1
    val raw = List<Double?>(n) { k ->
        val d = k.toDouble() * PROFILE_STEP_M
        if (holes.any { d > it.first && d < it.second }) null else interpolate(ax, av, d)
    }
    val profile = smoothProfile(raw)
    val px = DoubleArray(n) { it.toDouble() * PROFILE_STEP_M }

    val fixed = s.indices.filter { s[it].latE7 != null }
    if (fixed.size < 2) return emptyList()

    return detectClimbs(profile, PROFILE_STEP_M, params).mapNotNull { c ->
        val from = c.startM.toDouble()
        val to = from + c.lengthM
        if (holes.any { it.first < to && it.second > from }) return@mapNotNull null
        /* The positions from the last at or before the start to the first at or after the end. */
        val i0 = fixed.indexOfLast { dist[it] <= from }.coerceAtLeast(0)
        val i1 = fixed.indexOfFirst { dist[it] >= to }.let { if (it < 0) fixed.size - 1 else it }
        if (i1 <= i0 || dist[fixed[i0]] - from > MAX_GAP_M || to - dist[fixed[i1]] > MAX_GAP_M) return@mapNotNull null
        for (i in i0 + 1..i1) {
            val a = fixed[i - 1]
            val b = fixed[i]
            if (haversineM(s[a].pt(), s[b].pt()) > MAX_GAP_M || dist[b] - dist[a] > MAX_GAP_M + 50) return@mapNotNull null
        }
        fun at(d: Double): Pt {
            var i = i0
            while (i < i1 - 1 && dist[fixed[i + 1]] < d) i++
            val a = fixed[i]
            val b = fixed[i + 1]
            val span = dist[b] - dist[a]
            val f = if (span > 0) ((d - dist[a]) / span).coerceIn(0.0, 1.0) else 0.0
            return Pt((s[a].latE7!! + f * (s[b].latE7!! - s[a].latE7!!)).roundToInt(),
                (s[a].lonE7!! + f * (s[b].lonE7!! - s[a].lonE7!!)).roundToInt())
        }
        val line = ArrayList<Pt>()
        line += at(from)
        for (i in i0..i1) if (dist[fixed[i]] > from && dist[fixed[i]] < to && s[fixed[i]].pt() != line.last()) line += s[fixed[i]].pt()
        line += at(to)
        val r = resampleSegment(line)
        val total = r.atM.last()
        if (total <= 0) return@mapNotNull null
        val ele = r.atM.map { (interpolate(px, profile, from + it / total * c.lengthM) * 10).roundToInt().coerceIn(-32768, 32767) }
        val length = segmentDistances(r.points).last().roundToInt()
        if (length !in 50..65535) return@mapNotNull null
        val started = s[fixed[i0]].timeS
        FoundClimb(c, r.points, ele, length, started)
    }
}

// ------------------------------------------------------------------ storage
data class SegmentRecord(
    /** Local, stable for the life of the segment; the unit's ID changes with each new best. */
    val key: String,
    /** 1 a climb found in rides, 2 a segment the rider saved from a lap. */
    val kind: Int,
    val name: String,
    val points: List<Pt>,
    val elevationsDm: List<Int>?,
    val lengthM: Int,
    val ascentM: Int,
    val avgX10: Int,
    val createdAt: Long,
    /** Rides that covered it: ride ID to the Unix time of the last effort, 0 while the date is unknown. */
    val rides: Map<Long, Long> = emptyMap(),
    val bestTimesDs: List<Int>? = null,
    val bestDate: Long = 0,
    val bestRideId: Long = 0,
    val keepOnUnit: Boolean = true,
    /** A deleted climb is remembered so that the next ride over it does not bring it back. */
    val deleted: Boolean = false,
    /** ID of the object last sent to the unit, to know which one a new version replaces. */
    val sentId: String? = null,
) {
    val bestDs: Int get() = bestTimesDs?.last() ?: 0
    val timesRidden: Int get() = rides.size
    val lastRidden: Long get() = rides.values.maxOrNull() ?: 0

    fun toSegment() = Segment(kind, name, points, lengthM, ascentM, avgX10, elevationsDm, bestTimesDs, bestDate)
}

/** Thread safe. Changes that read before they write hold the store's monitor ([update]). */
interface SegmentStore {
    fun all(): List<SegmentRecord>
    fun get(key: String): SegmentRecord?
    fun put(r: SegmentRecord)
    fun delete(key: String)
    /** Rides already scanned: ride ID to the time correction they were scanned with. */
    fun processed(): Map<Long, Long>
    fun setProcessed(rideId: Long, timeOffsetS: Long)

    fun update(key: String, change: (SegmentRecord) -> SegmentRecord) {
        synchronized(this) { get(key)?.let { put(change(it)) } }
    }
}

class MemorySegmentStore : SegmentStore {
    private val m = LinkedHashMap<String, SegmentRecord>()
    private val done = HashMap<Long, Long>()
    @Synchronized override fun all() = m.values.toList()
    @Synchronized override fun get(key: String) = m[key]
    @Synchronized override fun put(r: SegmentRecord) { m[r.key] = r }
    @Synchronized override fun delete(key: String) { m.remove(key) }
    @Synchronized override fun processed() = HashMap(done)
    @Synchronized override fun setProcessed(rideId: Long, timeOffsetS: Long) { done[rideId] = timeOffsetS }
}

sealed class SaveLap {
    class Ok(val segment: SegmentRecord) : SaveLap()
    class Invalid(val message: String) : SaveLap()
}

/**
 * The segment library. [processRides] and [saveLap] read ride files and take a while: call them off the
 * main and unit threads. Edits are quick and may come while a scan runs.
 */
class SegmentLibrary(
    private val store: SegmentStore,
    /** The rides the phone holds. */
    private val rides: () -> List<RideRecord>,
    /** A ride's FIT file with its date correction applied, or null if the phone does not have it. */
    private val fit: (RideRecord) -> ByteArray?,
    private val climbParams: () -> ClimbParams = { ClimbParams() },
    private val nowS: () -> Long = { System.currentTimeMillis() / 1000 },
) {
    private val _segments = MutableStateFlow(visible())
    val segments: StateFlow<List<SegmentRecord>> = _segments.asStateFlow()
    private val scanning = Any()

    private fun visible() = runCatching {
        store.all().filter { !it.deleted }
            .sortedWith(compareByDescending<SegmentRecord> { it.lastRidden }.thenByDescending { it.createdAt }.thenBy { it.name })
    }.getOrDefault(emptyList())

    private fun publish() { _segments.value = visible() }

    private val RideRecord.dateKnown get() = !(timeUnknown && timeOffsetS == 0L)

    private fun track(r: RideRecord): FitTrack? = runCatching { fit(r)?.let { parseFitTrack(it) } }.getOrNull()

    /**
     * Scans every ride not scanned yet (all of them on the first run): new climbs are added, and each
     * ride is matched against every segment. A ride is scanned once, and again only if its date is
     * corrected afterwards. Returns how many rides were scanned.
     */
    fun processRides(): Int = synchronized(scanning) {
        val done = store.processed()
        val pending = rides().filter { done[it.rideId] != it.timeOffsetS }.sortedBy { it.rideId }
        val created = ArrayList<String>()
        var n = 0
        for (ride in pending) {
            val t = track(ride) ?: continue /* no file yet, or unreadable: try again another time */
            try {
                for (c in findClimbs(t, climbParams())) addClimb(c, ride)?.let { created += it }
                match(ride, t, store.all().filter { !it.deleted }.map { it.key })
                store.setProcessed(ride.rideId, ride.timeOffsetS)
                n++
            } catch (e: IllegalArgumentException) {
                /* This ride's data cannot be used; the others still can. */
                store.setProcessed(ride.rideId, ride.timeOffsetS)
            }
        }
        if (created.isNotEmpty()) scan(created)
        publish()
        n
    }

    /** Matches the segments [keys] against every ride on the phone. */
    private fun scan(keys: List<String>) {
        for (ride in rides().sortedBy { it.rideId }) {
            val t = track(ride) ?: continue
            runCatching { match(ride, t, keys) }
        }
    }

    private fun match(ride: RideRecord, t: FitTrack, keys: List<String>) {
        val fixes = t.fixes()
        for (key in keys) {
            val s = store.get(key) ?: continue
            val efforts = matchSegment(s.points, fixes)
            if (efforts.isNotEmpty()) store.update(key) { record(it, ride, efforts) }
        }
    }

    private fun record(s: SegmentRecord, ride: RideRecord, efforts: List<Effort>): SegmentRecord {
        fun date(ms: Long) = if (ride.dateKnown) ms / 1000 else 0L
        var out = s.copy(rides = s.rides + (ride.rideId to date(efforts.maxOf { it.startMs })))
        val best = efforts.filter { it.durationDs <= MAX_BEST_DS }.minByOrNull { it.durationDs } ?: return out
        /* The same effort seen again only refreshes its date. */
        if (s.bestTimesDs == null || best.durationDs < s.bestDs || (s.bestRideId == ride.rideId && best.durationDs == s.bestDs)) {
            out = out.copy(bestTimesDs = best.pointTimesDs, bestRideId = ride.rideId, bestDate = date(best.startMs))
        }
        return out
    }

    /** Adds the climb, or counts the ride against the one already there. Returns the key of a new one. */
    private fun addClimb(c: FoundClimb, ride: RideRecord): String? = synchronized(store) {
        val all = store.all()
        val date = if (ride.dateKnown) c.startS else 0L
        val same = all.firstOrNull {
            it.kind == SEGMENT_KIND_CLIMB && haversineM(it.points.first(), c.points.first()) <= 150 &&
                haversineM(it.points.last(), c.points.last()) <= 150
        }
        if (same != null) {
            if (!same.deleted) store.put(same.copy(rides = same.rides + (ride.rideId to date)))
            return null
        }
        val base = "Climb %.1f km %.1f%%".format(Locale.ROOT, c.lengthM / 1000.0, c.climb.avgX10 / 10.0)
        val taken = all.filter { !it.deleted }.mapTo(HashSet()) { it.name }
        var name = base
        var i = 2
        while (name in taken) name = "$base ${i++}"
        val r = SegmentRecord(UUID.randomUUID().toString(), SEGMENT_KIND_CLIMB, name, c.points, c.elevationsDm,
            c.lengthM, c.climb.ascentM, c.climb.avgX10, nowS(), rides = mapOf(ride.rideId to date))
        store.put(r)
        r.key
    }

    /** Saves lap [lap] (0 is the first) of [ride] as a segment and looks for it in every ride. */
    fun saveLap(ride: RideRecord, lap: Int, name: String): SaveLap = synchronized(scanning) {
        val n = name.trim()
        if (!validSegmentName(n)) return SaveLap.Invalid(NAME_RULE)
        val t = track(ride) ?: return SaveLap.Invalid("This ride's file is not on the phone.")
        val l = t.laps.getOrNull(lap) ?: return SaveLap.Invalid("That lap is not in the ride file.")
        val alt = levelled(t.samples)
        val inLap = t.samples.indices.filter { t.samples[it].timeS in l.startS..l.endS && t.samples[it].latE7 != null }
        if (inLap.size < 2) return SaveLap.Invalid("This lap has no GPS track.")
        val line = inLap.map { t.samples[it].pt() }
        if (line.zipWithNext().any { (a, b) -> haversineM(a, b) > MAX_GAP_M }) {
            return SaveLap.Invalid("The GPS track has a gap of more than 100 m in this lap.")
        }
        val cum = segmentDistances(line)
        if (cum.last() < 50) return SaveLap.Invalid("A segment must be at least 50 m long.")
        val r = resampleSegment(line)
        val length = segmentDistances(r.points).last().roundToInt()
        if (length !in 50..65535) return SaveLap.Invalid("A segment must be between 50 m and 65 km long.")
        var elevations: List<Int>? = null
        var ascent = 0
        var avg = 0
        if (t.barometric && inLap.all { alt[it] != null }) {
            val av = DoubleArray(inLap.size) { alt[inLap[it]]!! }
            val e = r.atM.map { interpolate(cum, av, it) }
            elevations = e.map { (it * 10).roundToInt().coerceIn(-32768, 32767) }
            val step = cum.last() / floor(cum.last() / PROFILE_STEP_M).coerceAtLeast(1.0)
            val smooth = smoothProfile(List(floor(cum.last() / step).toInt() + 1) { interpolate(cum, av, it * step) })
            ascent = (1 until smooth.size).sumOf { max(0.0, smooth[it] - smooth[it - 1]) }.roundToInt().coerceAtMost(65535)
            avg = gradientX10(e.last() - e.first(), length.toDouble())
        }
        val rec = SegmentRecord(UUID.randomUUID().toString(), SEGMENT_KIND_SEGMENT, n, r.points, elevations, length,
            ascent, avg, nowS())
        store.put(rec)
        scan(listOf(rec.key))
        publish()
        SaveLap.Ok(store.get(rec.key) ?: rec)
    }

    /** False, changing nothing, unless [name] is 1 to 40 printable ASCII characters. */
    fun rename(key: String, name: String): Boolean {
        val n = name.trim()
        if (!validSegmentName(n)) return false
        store.update(key) { it.copy(name = n) }
        publish()
        return true
    }

    fun setOnUnit(key: String, on: Boolean) {
        store.update(key) { it.copy(keepOnUnit = on) }
        publish()
    }

    fun delete(key: String) {
        synchronized(store) {
            val s = store.get(key) ?: return
            if (s.kind == SEGMENT_KIND_CLIMB) store.put(s.copy(deleted = true)) else store.delete(key)
        }
        publish()
    }

    companion object {
        const val NAME_RULE = "Names are 1 to 40 plain letters, digits and punctuation."
    }
}

// ------------------------------------------------------------------ the unit
data class SegmentPass(val sent: Int = 0, val removed: Int = 0, val failed: Int = 0)

/** Makes the unit's segments equal the chosen ones. Run on the unit thread, after rides are fetched. */
class SegmentSync(private val unit: UnitSession, private val store: SegmentStore) {
    /**
     * Does nothing unless the unit knows segments, is connected and is not recording. Never throws: a
     * failure with one segment leaves the others, and anything else leaves ride sync untouched.
     */
    fun sync(): SegmentPass {
        var sent = 0
        var removed = 0
        var failed = 0
        try {
            val st = unit.status.value
            val caps = st.caps
            if (!st.connected || st.recording || caps == null || !caps.segments) return SegmentPass()

            /* Saved segments first, then climbs by when they were last ridden and how often. */
            val chosen = store.all().filter { !it.deleted && it.keepOnUnit }
                .sortedWith(compareByDescending<SegmentRecord> { it.kind == SEGMENT_KIND_SEGMENT }
                    .thenByDescending { it.lastRidden }.thenByDescending { it.timesRidden }.thenByDescending { it.createdAt })
            val want = ArrayList<Triple<SegmentRecord, String, ByteArray>>()
            for (r in chosen) {
                if (want.size >= caps.segMax) break
                val o = runCatching { encodeCg1(r.toSegment()) }.getOrNull()
                if (o == null) failed++ else want += Triple(r, o.id.hex(), o.bytes)
            }

            val there = LinkedHashMap<String, ByteArray>()
            for (o in unit.segmentList()) there[o.id.hex()] = o.id
            val wantIds = want.mapTo(HashSet()) { it.second }
            for ((r, id, _) in want) if (id in there && r.sentId != id) store.update(r.key) { it.copy(sentId = id) }
            val toSend = want.filter { it.second !in there }
            val stale = there.keys.filter { it !in wantIds }
            /* Old versions of what is about to be sent stay until their successor is there. */
            val old = LinkedHashSet(toSend.mapNotNull { it.first.sentId }.filter { it in stale })

            /* Runs one step; false once there is no point going on. */
            fun attempt(step: () -> Unit): Boolean = try {
                step()
                true
            } catch (e: UnitRefused) {
                failed++
                unit.connected && e.status != Status.BUSY
            }

            fun remove(id: String) {
                unit.segmentDelete(there.getValue(id))
                there.remove(id)
                old.remove(id)
                removed++
            }

            for (id in stale.filter { it !in old }) if (!attempt { remove(id) }) return SegmentPass(sent, removed, failed)

            for ((r, id, bytes) in toSend) {
                val on = attempt {
                    val previous = r.sentId?.takeIf { it in old }
                    fun makeRoom(): Boolean {
                        val victim = previous?.takeIf { it in old } ?: old.firstOrNull() ?: return false
                        remove(victim)
                        return true
                    }
                    if (there.size >= caps.segMax) makeRoom()
                    try {
                        unit.segmentPut(bytes)
                    } catch (e: UnitRefused) {
                        if (e.status != Status.FULL || !makeRoom()) throw e
                        unit.segmentPut(bytes)
                    }
                    there[id] = bytes.copyOfRange(4, 12)
                    sent++
                    store.update(r.key) { it.copy(sentId = id) }
                    if (previous != null && previous in there) remove(previous)
                }
                if (!on) break
            }
        } catch (e: Exception) {
            failed++
        }
        return SegmentPass(sent, removed, failed)
    }
}
