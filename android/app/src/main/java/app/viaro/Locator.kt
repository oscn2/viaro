package app.viaro

import android.Manifest
import android.content.Context
import android.content.pm.PackageManager
import android.location.Location
import android.location.LocationListener
import android.location.LocationManager
import android.os.Bundle
import android.os.Looper
import android.util.Log
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow

/** A position. [time] is seconds since the phone started, never jumping. speed and bearing are < 0 when unknown. */
data class Fix(val lat: Double, val lon: Double, val speed: Double, val bearing: Double, val accuracy: Double, val time: Double)

/** Positions straight from Android, no Google services. Runs while somebody needs it. */
class Locator(private val c: Context) {
    private val lm = c.getSystemService(LocationManager::class.java)
    private val _fix = MutableStateFlow<Fix?>(null)
    val fix: StateFlow<Fix?> = _fix
    private val users = HashSet<String>(); private var running = false; private var lastGps = -1e9
    val allowed get() = c.checkSelfPermission(Manifest.permission.ACCESS_FINE_LOCATION) == PackageManager.PERMISSION_GRANTED
    val switchedOn get() = try { lm.isProviderEnabled(LocationManager.GPS_PROVIDER) } catch (_: Exception) { false }

    // Older Androids call the other methods too; without them the app would crash there.
    private val listener = object : LocationListener {
        override fun onLocationChanged(l: Location) = take(l)
        override fun onProviderEnabled(provider: String) {}
        override fun onProviderDisabled(provider: String) {}
        @Deprecated("needed below Android 10") override fun onStatusChanged(provider: String?, status: Int, extras: Bundle?) {}
    }
    private fun take(l: Location) {
        val t = l.elapsedRealtimeNanos / 1e9
        if (l.provider == LocationManager.GPS_PROVIDER) lastGps = t else if (t - lastGps < 12) return  // rough positions only while there is no GPS
        if (!l.latitude.isFinite() || !l.longitude.isFinite() || kotlin.math.abs(l.latitude) > 85) return
        var v = if (l.hasSpeed()) l.speed.toDouble() else -1.0; var b = if (l.hasBearing()) l.bearing.toDouble() else -1.0; val o = _fix.value
        if ((v < 0 || (b < 0 && v > 2)) && o != null && t - o.time in 0.4..5.0) {  // some receivers leave these out
            val d = metresBetween(o.lat, o.lon, l.latitude, l.longitude); if (v < 0) v = (d / (t - o.time)).let { if (it > 100) -1.0 else it }  // a jump of the receiver is no speed
            if (b < 0) b = if (d > 3) (Math.toDegrees(kotlin.math.atan2((l.longitude - o.lon) * kotlin.math.cos(Math.toRadians(l.latitude)), l.latitude - o.lat)) + 360) % 360 else o.bearing
        }
        _fix.value = Fix(l.latitude, l.longitude, v, b, if (l.hasAccuracy()) l.accuracy.toDouble() else 30.0, t)
    }
    /** Main thread only. */
    fun need(who: String, yes: Boolean) { if (yes) users += who else users -= who; if (users.isEmpty()) stop() else start() }

    private fun start() {
        if (running || !allowed) return
        running = true
        for (p in listOf(LocationManager.GPS_PROVIDER, LocationManager.NETWORK_PROVIDER)) try {
            if (_fix.value == null) lm.getLastKnownLocation(p)?.let { take(it); lastGps = -1e9 }
            lm.requestLocationUpdates(p, if (p == LocationManager.GPS_PROVIDER) 1000L else 5000L, 0f, listener, Looper.getMainLooper())
        } catch (e: SecurityException) { Log.w("viaro", "no permission for $p") } catch (e: IllegalArgumentException) { Log.w("viaro", "no provider $p") }
    }
    private fun stop() { if (running) { running = false; lm.removeUpdates(listener) } }
}
