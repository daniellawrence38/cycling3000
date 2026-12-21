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
 * runs on it. Without a network it does nothing, quietly, and tries again in 5 minutes. Android gives an
 * app in the background no position, so the last one used stands in until there is a new one.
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
    private var lastAt: Pt? = null
    @Volatile private var dueS: Long? = null
    @Volatile private var cleared = false

    /** Makes the next [tick] refresh: after a connect, or when the setting changes. */
    fun reset() {
        dueS = null
        cleared = false
    }

    /** Call every few seconds: refreshes when one is due. */
    suspend fun tick() {
        if (!unit.connected) {
            dueS = null
            return
        }
        val due = dueS
        if (due == null || nowS() >= due) refresh()
    }

    /** Returns true if a forecast (or, switched off, an empty one) was sent. */
    suspend fun refresh(): Boolean = one.withLock {
        val caps = unit.status.value.caps
        if (!unit.connected || caps == null || !caps.wind) return false
        dueS = nowS() + RETRY_S
        try {
            if (!enabled()) {
                if (cleared) return false
                withContext(unitThread) { unit.windSet(windClearPayload()) }
                cleared = true
                return true
            }
            val here = position() ?: lastAt ?: return false
            lastAt = here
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
            dueS = nowS() + REFRESH_S
            true
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            false
        }
    }

    private companion object {
        const val REFRESH_S = 30 * 60L
        const val RETRY_S = 5 * 60L
        const val REUSE_S = 60 * 60L
        const val REUSE_M = 10_000.0
    }
}
