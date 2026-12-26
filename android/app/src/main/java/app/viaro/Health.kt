package app.viaro

import android.app.ActivityManager
import android.app.ApplicationExitInfo
import android.content.Context
import android.os.Build
import java.io.File
import java.util.Date

/** Notices failed starts and keeps crash reports on the phone. Nothing is ever sent. */
class Health(private val context: Context) {
    private val prefs = context.getSharedPreferences("health", Context.MODE_PRIVATE)
    private val dir = File(context.filesDir, "crashes").apply { mkdirs() }

    /** True after two starts in a row that never got a map on screen. */
    val safeMode: Boolean = prefs.getInt("openStarts", 0) >= 2

    // commit(): the value must be on disk before anything can crash.
    fun startBegins() { prefs.edit().putInt("openStarts", prefs.getInt("openStarts", 0) + 1).commit() }
    fun startWorked() { if (prefs.getInt("openStarts", 0) != 0) prefs.edit().putInt("openStarts", 0).apply() }

    fun install() {
        val next = Thread.getDefaultUncaughtExceptionHandler()
        Thread.setDefaultUncaughtExceptionHandler { t, e ->
            try { save("java", "${t.name}\n${e.stackTraceToString()}") } catch (_: Throwable) {}
            next?.uncaughtException(t, e)
        }
    }

    /** Native crashes and freezes are only known to the system; fetch them at the next start. */
    fun collectSystemReports() {
        if (Build.VERSION.SDK_INT < 30) return
        val seen = prefs.getLong("exitSeen", 0)
        val exits = context.getSystemService(ActivityManager::class.java).getHistoricalProcessExitReasons(null, 0, 10).filter { it.timestamp > seen }
        for (x in exits) {
            val kind = when (x.reason) {
                ApplicationExitInfo.REASON_CRASH_NATIVE -> "native"
                ApplicationExitInfo.REASON_ANR -> "freeze"
                ApplicationExitInfo.REASON_LOW_MEMORY -> "memory"
                else -> continue
            }
            val trace = try { x.traceInputStream?.use { it.readBytes().take(200_000).toByteArray() } } catch (_: Exception) { null }
            save(kind, "${x.processName} ${x.description} pss=${x.pss}KB", trace)
        }
        exits.maxOfOrNull { it.timestamp }?.let { prefs.edit().putLong("exitSeen", it).apply() }
    }

    private fun save(kind: String, text: String, trace: ByteArray? = null) {
        val f = File(dir, "${System.currentTimeMillis()}-$kind.txt")
        f.writeText("Viaro ${BuildConfig.VERSION_NAME}, Android ${Build.VERSION.RELEASE}, ${Build.MANUFACTURER} ${Build.MODEL}, ${Date()}\n$text\n")
        trace?.let { File(dir, f.name + ".trace").writeBytes(it) }
        dir.listFiles()?.sortedByDescending { it.name }?.drop(20)?.forEach { it.delete() }
    }
}
