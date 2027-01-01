package app.viaro

import android.content.Context
import android.hardware.Sensor
import android.hardware.SensorEvent
import android.hardware.SensorEventListener
import android.hardware.SensorManager
import kotlin.math.asin
import kotlin.math.cos
import kotlin.math.sin

/** Where the sun stands, good to about half a degree: enough to know when it gets dark. */
object Sun {
    /** Degrees above the horizon at [time] in milliseconds. */
    fun height(lat: Double, lon: Double, time: Long): Double {
        val d = time / 86_400_000.0 - 10957.5  // days since noon of 1 January 2000
        fun r(x: Double) = Math.toRadians(x)
        val g = r(357.529 + 0.98560028 * d); val l = r(280.459 + 0.98564736 * d + 1.915 * sin(g) + 0.020 * sin(2 * g)); val e = r(23.439)
        val up = asin(sin(e) * sin(l)); val right = Math.atan2(cos(e) * sin(l), cos(l))
        val turn = r((18.697374558 + 24.06570982441908 * d) % 24 * 15 + lon) - right
        return Math.toDegrees(asin(sin(r(lat)) * sin(up) + cos(r(lat)) * cos(up) * cos(turn)))
    }
    /** About a quarter of an hour after sunset. */
    fun down(lat: Double, lon: Double, time: Long) = height(lat, lon, time) < -2.5
}

/** Says when it has been dark around the phone for some seconds: a car park, a tunnel the map does not know, a black sky. A bridge or a hand is too short. */
class Dusk(private val say: (Boolean) -> Unit) : SensorEventListener {
    private var dark = false; private var since = 0L
    /** [lux]: a lit street at night about 10, a day with clouds over 1000. Between the two limits nothing changes. */
    fun seen(lux: Float, now: Long) { val other = if (dark) lux > 60 else lux < 10; if (!other) { since = 0; return }; if (since == 0L) since = now; if (now - since >= 3000) { dark = !dark; since = 0; say(dark) } }
    private val look by lazy { android.os.Handler(android.os.Looper.getMainLooper()) }; private var last = -1f
    // The sensor only speaks when the light changes, so the time is looked at in between.
    private val again = object : Runnable { override fun run() { if (last >= 0) seen(last, android.os.SystemClock.elapsedRealtime()); look.postDelayed(this, 1000) } }
    override fun onSensorChanged(e: SensorEvent) { last = e.values[0]; seen(last, android.os.SystemClock.elapsedRealtime()) }
    override fun onAccuracyChanged(s: Sensor?, a: Int) {}
    fun start(c: Context) { val m = c.getSystemService(SensorManager::class.java) ?: return; val s = m.getDefaultSensor(Sensor.TYPE_LIGHT) ?: return; m.registerListener(this, s, SensorManager.SENSOR_DELAY_NORMAL); look.postDelayed(again, 1000) }
    fun stop(c: Context) { look.removeCallbacks(again); c.getSystemService(SensorManager::class.java)?.unregisterListener(this) }
}
