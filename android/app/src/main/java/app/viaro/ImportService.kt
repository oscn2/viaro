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
import android.os.Process
import android.util.Log
import okhttp3.OkHttpClient
import okhttp3.Request
import java.io.File
import java.io.IOException
import java.io.RandomAccessFile
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicBoolean
import kotlin.concurrent.thread

/** What the import process tells the app; exchanged through a small file, so it survives either side dying. */
data class ImportStatus(val phase: Phase, val percent: Int, val message: String, val at: Long) {
    enum class Phase { DOWNLOAD, PROCESS, DONE, FAILED, STOPPED }
    val running get() = (phase == Phase.DOWNLOAD || phase == Phase.PROCESS) && System.currentTimeMillis() - at < 20_000
    companion object {
        fun file(c: Context) = File(c.filesDir, "import.status")
        fun read(c: Context): ImportStatus? = try {
            val l = file(c).readLines(); ImportStatus(Phase.valueOf(l[0]), l[1].toInt(), l[2], l[3].toLong())
        } catch (_: Exception) { null }
        fun write(c: Context, s: ImportStatus) {
            val t = File(c.filesDir, "import.status.new")
            t.writeText("${s.phase}\n${s.percent}\n${s.message.replace('\n', ' ')}\n${s.at}"); t.renameTo(file(c))
        }
    }
}

/**
 * Downloads raw OSM data and turns it into a region file. Runs in its own process: if Android kills it or it
 * fails, the map keeps running with the old data. The new file replaces the old one in a single step.
 */
class ImportService : Service() {
    private val busy = AtomicBoolean(false)
    @Volatile private var cancelled = false
    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        if (Build.VERSION.SDK_INT >= 29) startForeground(1, notification(0, true), ServiceInfo.FOREGROUND_SERVICE_TYPE_DATA_SYNC)
        else startForeground(1, notification(0, true))
        if (intent?.action == ACTION_CANCEL) {
            cancelled = true; Engine.cancelImport()
            if (!busy.get()) { ImportQueue(this).clear(); ImportStatus.write(this, ImportStatus(ImportStatus.Phase.STOPPED, 0, "", System.currentTimeMillis())); finish() }
            return START_NOT_STICKY
        }
        if (busy.compareAndSet(false, true)) { cancelled = false; thread(name = "import") { work() } }
        return START_REDELIVER_INTENT  // killed: Android starts us again and the download resumes
    }

    override fun onTimeout(startId: Int, fgsType: Int) { cancelled = true; Engine.cancelImport() }

    private fun work() {
        Process.setThreadPriority(Process.THREAD_PRIORITY_BACKGROUND)  // inherited by the engine's workers
        val lock = getSystemService(PowerManager::class.java).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "viaro:import")
        lock.acquire(TimeUnit.HOURS.toMillis(5))
        val regions = (application as ViaroApp).regions; val queue = ImportQueue(this); var failed = false
        try {
            while (!cancelled && !failed) {
                val (job, src) = queue.all().firstOrNull() ?: break
                now = src.name
                try { prepare(src, regions); job.delete() } catch (_: InterruptedException) { break } catch (e: Throwable) { Log.e("viaro", "import failed", e); failed = true; status(ImportStatus.Phase.FAILED, 0, e.message ?: e.javaClass.simpleName) }
            }
            if (cancelled) { queue.clear(); File(filesDir, "raw").deleteRecursively(); status(ImportStatus.Phase.STOPPED, 0) } else if (!failed) { File(filesDir, "raw").deleteRecursively(); status(ImportStatus.Phase.DONE, 100) }
        } finally { lock.release(); busy.set(false); if (!cancelled && !failed && queue.all().isNotEmpty() && busy.compareAndSet(false, true)) thread(name = "import") { work() } else finish() }
    }

    private fun prepare(src: RegionSource, regions: Regions) {
        val raw = File(filesDir, "raw").apply { mkdirs() }; val temp = File(filesDir, "import-temp")
        try {
            temp.deleteRecursively(); temp.mkdirs()
            val pbf = File(raw, "${src.file}.osm.pbf")
            if (!pbf.exists()) download(src.url, pbf)
            if (cancelled) throw InterruptedException()
            status(ImportStatus.Phase.PROCESS, 0)
            val need = pbf.length() * 3
            if (temp.usableSpace < need) throw IOException(getString(R.string.no_space, need / 1_000_000_000.0))
            // Android stops an app without a word when memory runs out. Then try once more with less at a time, not for ever.
            val tries = File(raw, "${src.file}.tries"); val n = try { tries.readText().toInt() } catch (_: Exception) { 0 }
            if (n >= 3) { tries.delete(); pbf.delete(); throw IOException(getString(R.string.no_memory)) }
            tries.writeText("${n + 1}")
            val done = AtomicBoolean(false)
            val ticker = thread(name = "progress") { while (!done.get()) { status(ImportStatus.Phase.PROCESS, Engine.importPercent()); try { Thread.sleep(500) } catch (_: InterruptedException) {} } }
            regions.describe(src, false)
            val ok = try {
                Engine.importRegion(pbf.path, regions.file(src).path, temp.path, if (n > 0) 2 else (Runtime.getRuntime().availableProcessors() - 2).coerceIn(2, 6))
            } catch (e: IOException) { pbf.delete(); throw e }  // damaged download: fetch it again next time
            finally { done.set(true); ticker.interrupt(); ticker.join(); tries.delete() }
            if (!ok) throw InterruptedException()
            regions.describe(src, true); pbf.delete()
        } finally { temp.deleteRecursively(); regions.tidy(src) }
    }

    private fun download(url: String, target: File) {
        status(ImportStatus.Phase.DOWNLOAD, 0)
        val http = OkHttpClient.Builder().readTimeout(30, TimeUnit.SECONDS).build()
        val part = File(target.path + ".part"); val memo = File(target.path + ".url")
        // The note holds the dated address and how much is surely on disk, so even a sudden power cut only costs the last bit.
        fun note(link: String, safe: Long) { val t = File(memo.path + ".new"); t.outputStream().use { it.write("$link\n$safe".toByteArray()); it.fd.sync() }; t.renameTo(memo) }
        fun resume(): Pair<String, Long>? = try { memo.readLines().let { l -> (l[0] to l[1].toLong()).takeIf { l[0].startsWith("https://") && it.second in 1..part.length() } } } catch (_: Exception) { null }
        var tries = 0
        while (true) {
            if (cancelled) throw InterruptedException()
            try {
                // "latest" points to a dated file. Resuming must continue exactly that file.
                val old = resume(); val from = old?.second ?: 0L
                val req = Request.Builder().url(old?.first ?: url).header("User-Agent", "Viaro/${BuildConfig.VERSION_NAME}")
                if (from > 0) req.header("Range", "bytes=$from-")
                http.newCall(req.build()).execute().use { r ->
                    if (r.code == 416 || r.code == 404 || r.code == 410) { part.delete(); memo.delete(); throw IOException("file changed on the server") }
                    if (!r.isSuccessful) throw IOException("server answered ${r.code}")
                    val at = if (r.code == 206) from else 0L
                    val body = r.body ?: throw IOException("empty answer"); val total = at + body.contentLength()
                    val link = r.request.url.toString()
                    if (part.absoluteFile.parentFile!!.usableSpace < (total - at) + total * 3) throw NoSpace(getString(R.string.no_space, total * 4 / 1_000_000_000.0))
                    RandomAccessFile(part, "rw").use { out ->
                        out.setLength(at); out.seek(at)
                        val buf = ByteArray(1 shl 17); var pos = at; var last = 0L; var safe = at; val ins = body.byteStream()
                        while (true) {
                            val n = ins.read(buf); if (n < 0) break
                            out.write(buf, 0, n); pos += n; tries = 0
                            if (cancelled) throw InterruptedException()
                            if (pos - safe > 32L shl 20) { out.fd.sync(); safe = pos; note(link, safe) }
                            val now = System.currentTimeMillis()
                            if (now - last > 500) { last = now; status(ImportStatus.Phase.DOWNLOAD, (pos * 100 / total).toInt()) }
                        }
                        if (pos != total) throw IOException("connection lost")
                        out.fd.sync()
                    }
                }
                if (!part.renameTo(target)) throw IOException("cannot store the download")
                memo.delete(); return
            } catch (e: NoSpace) { throw e }
            catch (e: IOException) {
                if (++tries > 8) throw e
                Log.w("viaro", "download: ${e.message}, try $tries")
                for (i in 0 until (1 shl tries).coerceAtMost(60)) { if (cancelled) throw InterruptedException(); Thread.sleep(1000) }
            }
        }
    }
    private class NoSpace(m: String) : IOException(m)

    private var lastShown = -1
    @Volatile private var now = ""
    private fun status(phase: ImportStatus.Phase, percent: Int, message: String = now) {
        ImportStatus.write(this, ImportStatus(phase, percent, message, System.currentTimeMillis()))
        val key = phase.ordinal * 1000 + percent
        if (key != lastShown && phase <= ImportStatus.Phase.PROCESS) { lastShown = key; getSystemService(NotificationManager::class.java).notify(1, notification(percent, phase == ImportStatus.Phase.DOWNLOAD)) }
    }
    private fun finish() { stopForeground(STOP_FOREGROUND_REMOVE); stopSelf() }

    private fun notification(percent: Int, downloading: Boolean): Notification {
        getSystemService(NotificationManager::class.java).createNotificationChannel(NotificationChannel("import", getString(R.string.map_data), NotificationManager.IMPORTANCE_LOW))
        val open = PendingIntent.getActivity(this, 0, Intent(this, MainActivity::class.java), PendingIntent.FLAG_IMMUTABLE)
        return Notification.Builder(this, "import").setSmallIcon(android.R.drawable.stat_sys_download).setContentIntent(open).setOngoing(true).setOnlyAlertOnce(true)
            .setContentTitle(getString(if (downloading) R.string.downloading else R.string.preparing)).setContentText(now).setProgress(100, percent, false).build()
    }

    companion object {
        const val ACTION_CANCEL = "app.viaro.CANCEL"
        /** An empty list goes on with what is waiting (after an interruption, or an update from a version without a queue). */
        fun start(c: Context, l: List<RegionSource>) { val q = ImportQueue(c); l.forEach { q.add(it) }; if (q.all().isEmpty()) q.add(Regions.switzerland(c)); c.startForegroundService(Intent(c, ImportService::class.java)) }
        fun cancel(c: Context) { c.startForegroundService(Intent(c, ImportService::class.java).setAction(ACTION_CANCEL)) }
    }
}
