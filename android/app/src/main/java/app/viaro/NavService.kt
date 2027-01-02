package app.viaro

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.os.Build
import android.os.IBinder
import android.os.PowerManager
import android.util.Log
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.launch

/** Keeps the trip alive with the screen off or another app in front, and shows the next turn as a notification. */
class NavService : Service() {
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Main.immediate)
    private var lock: PowerManager.WakeLock? = null; private var watching = false
    private val session get() = (application as ViaroApp).session
    override fun onBind(i: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        try {
            if (Build.VERSION.SDK_INT >= 29) startForeground(2, note(getString(R.string.app_name), ""), ServiceInfo.FOREGROUND_SERVICE_TYPE_LOCATION) else startForeground(2, note(getString(R.string.app_name), ""))
        } catch (e: Exception) { Log.w("viaro", "service: ${e.message}"); stopSelf(); return START_NOT_STICKY }  // e.g. permission taken away
        if (intent?.action == END) { if (session.driving) session.end() else session.guard(false); if (session.idle) { stopSelf(); return START_NOT_STICKY } }
        if (intent == null && (!session.resume() || session.idle)) { stopSelf(); return START_NOT_STICKY }  // Android restarted us
        if (lock == null) lock = getSystemService(PowerManager::class.java).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "viaro:trip").apply { setReferenceCounted(false); acquire(12 * 3600_000L) }
        if (!watching) { watching = true; scope.launch {
            combine(session.mode, session.nav, session.seat) { m, n, seat -> if (m !is Mode.Driving) return@combine seat; val t = (m as? Mode.Driving)?.trip; val x = t?.turns?.getOrNull(n?.next ?: -1)
                if (t == null || n == null || x == null) null else Pair(showMetres(n.toNext) + "  " + Words.turn(this@NavService, x), showMetres(n.left) + " · " + showTime(n.seconds)) }
                .distinctUntilChanged().collect { if (it != null) getSystemService(NotificationManager::class.java).notify(2, note(it.first, it.second)) }
        } }
        return START_STICKY
    }
    override fun onDestroy() { scope.cancel(); lock?.release(); super.onDestroy() }

    private fun note(title: String, text: String): Notification {
        getSystemService(NotificationManager::class.java).createNotificationChannel(NotificationChannel("trip", getString(R.string.navigation), NotificationManager.IMPORTANCE_LOW))
        val open = PendingIntent.getActivity(this, 0, Intent(this, MainActivity::class.java), PendingIntent.FLAG_IMMUTABLE)
        val end = PendingIntent.getService(this, 1, Intent(this, NavService::class.java).setAction(END), PendingIntent.FLAG_IMMUTABLE)
        return Notification.Builder(this, "trip").setSmallIcon(R.drawable.ic_nav).setContentIntent(open).setOngoing(true).setOnlyAlertOnce(true).setCategory(Notification.CATEGORY_NAVIGATION).setVisibility(Notification.VISIBILITY_PUBLIC)
            .setContentTitle(title).setContentText(text).addAction(Notification.Action.Builder(null, getString(R.string.end), end).build()).build()
    }
    companion object {
        private const val END = "app.viaro.END"
        fun start(c: Context) = try { c.startForegroundService(Intent(c, NavService::class.java).setAction("go")); Unit } catch (e: Exception) { Log.w("viaro", "service: ${e.message}"); Unit }
        /** Get off at the next stop: shown above everything, and felt in the pocket. */
        fun alert(c: Context, title: String, text: String) { val m = c.getSystemService(NotificationManager::class.java)
            m.createNotificationChannel(NotificationChannel("getoff", c.getString(R.string.ride_guard), NotificationManager.IMPORTANCE_HIGH).apply { enableVibration(false) })
            m.notify(3, Notification.Builder(c, "getoff").setSmallIcon(R.drawable.ic_nav).setContentTitle(title).setContentText(text).setAutoCancel(true).setTimeoutAfter(600_000).setCategory(Notification.CATEGORY_ALARM).setVisibility(Notification.VISIBILITY_PUBLIC).setContentIntent(PendingIntent.getActivity(c, 0, Intent(c, MainActivity::class.java), PendingIntent.FLAG_IMMUTABLE)).build())
            try { c.getSystemService(android.os.Vibrator::class.java).vibrate(android.os.VibrationEffect.createWaveform(longArrayOf(0, 500, 200, 500, 200, 800), -1), android.media.AudioAttributes.Builder().setUsage(android.media.AudioAttributes.USAGE_ALARM).build()) } catch (e: RuntimeException) { Log.w("viaro", "vibrate: ${e.message}") } }
        fun stop(c: Context) { c.stopService(Intent(c, NavService::class.java)) }
    }
}
