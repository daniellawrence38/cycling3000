package cc700.sync

import cc700.route.Pt
import cc700.route.haversineM
import cc700.wind.OpenMeteoClient
import cc700.wind.WindForecast
import cc700.wind.windClearPayload
import cc700.wind.windPayload
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineDispatcher
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext

/**
 * Keeps the unit's wind forecast fresh (QUESTIONS Q62): on connect and every 30 minutes while connected,
 * also while it records. The position and the forecast are fetched away from [unitThread]; only the send
 * runs on it. Without a position or a network it does nothing, quietly.
 */
class WindSync(
    private val unit: UnitSession,
    private val client: OpenMeteoClient,
    /** Where the phone is, or null (no permission, no fix). Must not ask for permission. */
    private val position: suspend () -> Pt?,
    private val enabled: () -> Boolean,
    private val unitThread: CoroutineDispatcher,
    private val io: CoroutineDispatcher = Dispatchers.IO,
    private val nowS: () -> Long = { System.currentTimeMillis() / 1000 },
) {
    private class Cached(val forecast: WindForecast, val at: Pt, val fetchedS: Long)

    private val one = Mutex()
    private var cached: Cached? = null
    @Volatile private var lastRunS: Long? = null
    @Volatile private var cleared = false

    /** Makes the next [tick] refresh: after a connect, or when the setting changes. */
    fun reset() {
        lastRunS = null
        cleared = false
    }

    /** Call every few seconds: refreshes when one is due. */
    suspend fun tick() {
        if (!unit.connected) {
            lastRunS = null
            return
        }
        val last = lastRunS
        if (last == null || nowS() - last >= REFRESH_S) refresh()
    }

    /** Returns true if a forecast (or, switched off, an empty one) was sent. */
    suspend fun refresh(): Boolean = one.withLock {
        val caps = unit.status.value.caps
        if (!unit.connected || caps == null || !caps.wind) return false
        lastRunS = nowS()
        try {
            if (!enabled()) {
                if (cleared) return false
                withContext(unitThread) { unit.windSet(windClearPayload()) }
                cleared = true
                return true
            }
            val here = position() ?: return false
            val old = cached
            val forecast = if (old != null && nowS() - old.fetchedS < REUSE_S && haversineM(old.at, here) < REUSE_M) {
                old.forecast
            } else {
                val f = withContext(io) { client.fetch(here.latE7, here.lonE7) } ?: return false
                cached = Cached(f, here, nowS())
                f
            }
            val payload = windPayload(forecast, nowS()) ?: return false
            /* Switched off while the forecast was on its way. */
            if (!enabled()) return false
            withContext(unitThread) { unit.windSet(payload) }
            cleared = false
            true
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            false
        }
    }

    private companion object {
        const val REFRESH_S = 30 * 60L
        const val REUSE_S = 60 * 60L
        const val REUSE_M = 10_000.0
    }
}
