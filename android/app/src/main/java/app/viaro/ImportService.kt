package app.viaro

import android.app.ActivityManager
import android.app.ApplicationExitInfo
import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.app.job.JobInfo
import android.app.job.JobParameters
import android.app.job.JobScheduler
import android.app.job.JobService
import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.os.Build
import android.os.Handler
import android.os.IBinder
import android.os.Looper
import android.os.PowerManager
import android.os.Process
import android.util.Log
import okhttp3.OkHttpClient
import okhttp3.Request
import java.io.File
import java.io.IOException
import java.io.RandomAccessFile
import java.util.concurrent.CopyOnWriteArrayList
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicBoolean
import kotlin.concurrent.thread

/** What the import process tells the app; exchanged through a small file, so it survives either side dying. */
data class ImportStatus(val phase: Phase, val percent: Int, val message: String, val at: Long) {
    enum class Phase { DOWNLOAD, PROCESS, DONE, FAILED, STOPPED, PAUSED }
    /** Interrupted by Android, a restart or a missing connection, not by the user: goes on by itself. */
    val paused get() = phase == Phase.PAUSED || phase <= Phase.PROCESS && !running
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
 * Downloads raw OSM data and turns it into region files, one after the other. Runs in its own process: if Android kills it
 * or it fails, the map keeps running with the old data. A new file replaces the old one in a single step.
 *
 * What is still to do is in [ImportQueue], on disk. Only the user empties it (cancel) or a finished map leaves it. Everything
 * else that stops the work is a pause: downloads go on where they were, a map that was being prepared starts over.
 */
class Importer private constructor(private val c: ViaroApp) {
    enum class Stop { NO, PAUSE, CANCEL }
    /** One host (service or job) that lets the work run. */
    class Run(val show: (Notification) -> Unit) { @Volatile var stop = Stop.NO }
    private class Paused(val net: Boolean) : Exception()
    private val runs = CopyOnWriteArrayList<Run>(); private val one = Any()
    @Volatile private var run = Run {}; @Volatile private var call: okhttp3.Call? = null
    private val cancelled get() = run.stop != Stop.NO
    val busy get() = runs.isNotEmpty()

    /** Works until the queue is empty or [r] is stopped; [end] gets true when something is left that should go on later. */
    fun start(r: Run, end: (Boolean) -> Unit) { runs.add(r); thread(name = "import") { var left = true
        try { synchronized(one) { run = r; left = if (r.stop == Stop.NO) work() else r.stop == Stop.PAUSE } } catch (e: Throwable) { Log.e("viaro", "import", e) } finally { runs.remove(r); end(left) } } }
    fun stop(r: Run, how: Stop) { r.stop = how; if (run === r) halt() }
    fun cancel() { runs.forEach { it.stop = Stop.CANCEL }; if (busy) halt() else cleared() }
    private fun halt() { call?.cancel(); Engine.cancelImport() }
    private fun cleared() { ImportQueue(c).clear(); File(c.filesDir, "raw").deleteRecursively(); ImportJob.watch(c, false); status(ImportStatus.Phase.STOPPED, 0, "") }

    private fun work(): Boolean {
        val queue = ImportQueue(c); if (queue.all().isEmpty()) { ImportJob.watch(c, false); return false }
        Process.setThreadPriority(Process.THREAD_PRIORITY_BACKGROUND)  // inherited by the engine's workers
        ImportJob.watch(c, true)  // from now on Android starts us again, whatever happens
        val lock = c.getSystemService(PowerManager::class.java).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "viaro:import"); lock.acquire(TimeUnit.HOURS.toMillis(12))
        val failed = LinkedHashMap<String, String>(); var paused = false
        try {
            while (!cancelled) {
                val (job, src) = queue.all().firstOrNull { it.second.id !in failed } ?: break
                now = src.name; c.getSystemService(NotificationManager::class.java).cancel(3)
                try { healed(src); job.delete() } catch (e: InterruptedException) { break } catch (e: Paused) { paused = true; break }
                catch (e: Throwable) { if (cancelled) break; Log.e("viaro", "import ${src.id}", e); failed[src.id] = "${src.name}: ${e.message ?: e.javaClass.simpleName}" }  // the others can still work
            }
            if (run.stop == Stop.CANCEL) { cleared(); return false }
            if (cancelled || paused) { status(ImportStatus.Phase.PAUSED, 0); Log.i("viaro", "import paused"); return true }
            ImportJob.watch(c, false)
            if (failed.isEmpty()) { File(c.filesDir, "raw").deleteRecursively(); status(ImportStatus.Phase.DONE, 100) } else status(ImportStatus.Phase.FAILED, 0, failed.values.first())
            return false
        } finally { lock.release() }
    }

    /** Did Android stop the last attempt for lack of memory? Restarts, updates and the user's own stops do not count. */
    private fun outOfMemory(since: Long): Boolean { if (Build.VERSION.SDK_INT < 30) return true
        val last = c.getSystemService(ActivityManager::class.java).getHistoricalProcessExitReasons(null, 0, 20).firstOrNull { it.processName.endsWith(":import") } ?: return false
        return last.timestamp >= since && last.reason in listOf(ApplicationExitInfo.REASON_LOW_MEMORY, ApplicationExitInfo.REASON_SIGNALED, ApplicationExitInfo.REASON_CRASH_NATIVE, ApplicationExitInfo.REASON_CRASH) }

    /** Damaged changes are fetched again, and if they are still damaged the whole file is loaded. */
    private fun healed(src: RegionSource) { for (i in 0..2) try { prepare(src, c.regions); return } catch (e: IOException) { if (i == 2 || CHANGES !in e.message.orEmpty()) throw e; Log.w("viaro", "${src.id}: ${e.message}"); if (i == 1) RawStore(c).delete(src) } }
    private fun prepare(src: RegionSource, regions: Regions) {
        val raw = File(c.filesDir, "raw").apply { mkdirs() }; val temp = File(c.filesDir, "import-temp")
        try {
            temp.deleteRecursively(); temp.mkdirs()
            val store = RawStore(c); val fresh = File(raw, "${src.file}.osm.pbf"); var days = emptyList<File>()
            if (!fresh.exists() && store.has(src)) { val l = changes(src, store); if (l == null) store.delete(src) else days = l }
            val kept = !fresh.exists() && store.has(src); val pbf = if (kept) store.pbf(src) else fresh
            if (!pbf.exists()) download(src, pbf)
            if (cancelled) throw InterruptedException()
            status(ImportStatus.Phase.PROCESS, 0)
            val paths = File(c.filesDir, "paths").exists(); val need = pbf.length() * (if (paths) 4 else 3)
            store.room(need, src); if (temp.usableSpace < need) throw IOException(c.getString(R.string.no_space, need / 1_000_000_000.0))
            // Android stops an app without a word when memory runs out. Then try once more with less at a time, not for ever.
            val tries = File(raw, "${src.file}.tries"); val before = try { tries.readText().toInt() } catch (_: Exception) { 0 }; val n = if (before > 0 && !outOfMemory(tries.lastModified())) before - 1 else before
            // The download stays: a new try does not have to fetch it again. Older Androids do not tell why they stopped us, so more tries there.
            if (n >= if (Build.VERSION.SDK_INT < 30) 6 else 3) { tries.delete(); throw IOException(c.getString(R.string.no_memory)) }
            tries.writeText("${n + 1}")
            val done = AtomicBoolean(false)
            val ticker = thread(name = "progress") { while (!done.get()) { status(ImportStatus.Phase.PROCESS, Engine.importPercent()); try { Thread.sleep(500) } catch (_: InterruptedException) {} } }
            regions.describe(src, false)
            val ok = try {
                Engine.importRegion(pbf.path, regions.file(src).path, temp.path, if (n > 0) 2 else (Runtime.getRuntime().availableProcessors() - 2).coerceIn(2, 6), paths, days.joinToString("\n") { it.path })
            } catch (e: IOException) { store.dropChanges(src); if (CHANGES !in e.message.orEmpty()) pbf.delete(); throw e }  // damaged download: fetch it again next time
            finally { done.set(true); ticker.interrupt(); ticker.join(); tries.delete() }
            if (!ok) throw InterruptedException()
            regions.describe(src, true); temp.deleteRecursively()
            if (!kept) store.keep(src, pbf) else if (!store.wanted || temp.parentFile!!.usableSpace < RawStore.SPARE / 3) store.delete(src)
        } finally { temp.deleteRecursively(); regions.tidy(src) }
    }

    /** Fetches what has changed since the kept raw data. Null: the whole file has to be loaded. */
    private fun changes(src: RegionSource, store: RawStore): List<File>? {
        status(ImportStatus.Phase.DOWNLOAD, 0); val base = store.pbf(src)
        val (had, folder) = try { RawStore.head(String(Engine.rawInfo(base.path)!!)) } catch (e: IOException) { null } ?: return null
        val last = RawStore.latest(String(small("$folder/state.txt") ?: return null)); val l = store.changes(src, had).toMutableList(); var n = had + l.size + 1; var bytes = l.sumOf { it.length() }; val first = n
        if (RawStore.tooMany(last - had, bytes, base.length())) return null
        while (n <= last) { val b = small(RawStore.address(folder, n)) ?: return null; val f = store.change(src, n); val t = File(f.path + ".part"); t.outputStream().use { it.write(b); it.fd.sync() }; if (!t.renameTo(f)) throw IOException("cannot store the download")
            l.add(f); bytes += b.size; if (RawStore.tooMany(last - had, bytes, base.length())) return null; status(ImportStatus.Phase.DOWNLOAD, ((n - first + 1) * 100 / (last - first + 1)).toInt()); n++ }
        Log.i("viaro", "${src.id}: ${last - first + 1} new changes, ${l.size} in all, ${bytes / 1000} kB"); return l
    }
    /** A small file, or null when the server does not have it. */
    private fun small(url: String): ByteArray? { var tries = 0
        while (true) { if (cancelled) throw InterruptedException()
            try { return Catalogue.http.newCall(Request.Builder().url(url).header("User-Agent", "Viaro/${BuildConfig.VERSION_NAME}").build()).also { call = it; if (cancelled) it.cancel() }.execute().use { r ->
                if (r.code == 404 || r.code == 410) null else if (!r.isSuccessful) throw IOException("server answered ${r.code}") else r.body!!.bytes() } }
            catch (e: IOException) { if (cancelled) throw InterruptedException(); if (++tries > 5) throw Paused(true); Log.w("viaro", "changes: ${e.message}, try $tries"); for (i in 0 until (1 shl tries)) { if (cancelled) throw InterruptedException(); Thread.sleep(1000) } } }
    }

    private fun download(src: RegionSource, target: File) { val url = src.url; val store = RawStore(c)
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
                http.newCall(req.build()).also { call = it; if (cancelled) it.cancel() }.execute().use { r ->
                    if (r.code == 404 && from == 0L) throw Gone()
                    if (r.code == 416 || r.code == 404 || r.code == 410) { part.delete(); memo.delete(); throw IOException("file changed on the server") }
                    if (!r.isSuccessful) throw IOException("server answered ${r.code}")
                    val at = if (r.code == 206) from else 0L
                    val body = r.body ?: throw IOException("empty answer"); val total = at + body.contentLength()
                    val link = r.request.url.toString()
                    store.room((total - at) + total * 3, src); if (part.absoluteFile.parentFile!!.usableSpace < (total - at) + total * 3) throw NoSpace(c.getString(R.string.no_space, total * 4 / 1_000_000_000.0))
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
            } catch (e: NoSpace) { throw e } catch (e: Gone) { throw e }
            catch (e: IOException) {
                if (cancelled) throw InterruptedException()
                if (++tries > 8) throw Paused(true)  // no connection for minutes: later again
                Log.w("viaro", "download: ${e.message}, try $tries")
                for (i in 0 until (1 shl tries).coerceAtMost(60)) { if (cancelled) throw InterruptedException(); Thread.sleep(1000) }
            }
        }
    }
    private class NoSpace(m: String) : IOException(m)
    private class Gone : IOException("not on the server any more")

    private var lastShown = -1
    @Volatile private var now = ""
    private fun status(phase: ImportStatus.Phase, percent: Int, message: String = now) {
        ImportStatus.write(c, ImportStatus(phase, percent, message, System.currentTimeMillis()))
        val key = phase.ordinal * 1000 + percent
        if (key != lastShown && phase <= ImportStatus.Phase.PROCESS) { lastShown = key; run.show(notification(percent, phase == ImportStatus.Phase.DOWNLOAD)) }
    }
    fun notification(percent: Int, downloading: Boolean): Notification {
        c.getSystemService(NotificationManager::class.java).createNotificationChannel(NotificationChannel("import", c.getString(R.string.set_maps), NotificationManager.IMPORTANCE_LOW))
        val open = PendingIntent.getActivity(c, 0, Intent(c, MainActivity::class.java), PendingIntent.FLAG_IMMUTABLE)
        return Notification.Builder(c, "import").setSmallIcon(R.drawable.ic_load).setContentIntent(open).setOngoing(true).setOnlyAlertOnce(true)
            .setContentTitle(c.getString(if (downloading) R.string.downloading else R.string.preparing)).setContentText(now).setProgress(100, percent, false).build()
    }

    fun waiting(): Notification { notification(0, true)  // makes the channel
        return Notification.Builder(c, "import").setSmallIcon(R.drawable.ic_done).setAutoCancel(true).setContentTitle(c.getString(R.string.paused, ImportQueue(c).all().size)).setContentText(c.getString(R.string.tap_go_on))
            .setContentIntent(PendingIntent.getActivity(c, 0, Intent(c, MainActivity::class.java), PendingIntent.FLAG_IMMUTABLE)).build() }

    companion object {
        /** In what the engine says about them. */
        private const val CHANGES = "change file"
        @Volatile private var me: Importer? = null
        /** Only for the import process. */
        fun of(c: Context) = me ?: synchronized(this) { me ?: Importer(c.applicationContext as ViaroApp).also { me = it } }
    }
}

/**
 * Lets the work run up to Android 13, and takes the user's cancel. From Android 14 on [ImportJob] does it: such a service may
 * only work six hours a day there.
 */
class ImportService : Service() {
    private var run: Importer.Run? = null
    override fun onBind(intent: Intent?): IBinder? = null
    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        val im = Importer.of(this)
        if (intent?.action == ACTION_CANCEL) { im.cancel(); if (run == null) stopSelf(); return START_NOT_STICKY }
        try { if (Build.VERSION.SDK_INT >= 29) startForeground(1, im.notification(0, true), ServiceInfo.FOREGROUND_SERVICE_TYPE_DATA_SYNC) else startForeground(1, im.notification(0, true)) }
        catch (e: IllegalStateException) { Log.w("viaro", "import service: ${e.message}"); ImportJob.watch(this, true); stopSelf(); return START_NOT_STICKY }
        if (run == null) { val r = Importer.Run { getSystemService(NotificationManager::class.java).notify(1, it) }; run = r; im.start(r) { Handler(Looper.getMainLooper()).post { finish() } } }
        return START_REDELIVER_INTENT
    }
    override fun onTimeout(startId: Int, fgsType: Int) { run?.let { Importer.of(this).stop(it, Importer.Stop.PAUSE) }; finish() }
    private fun finish() { run = null; stopForeground(STOP_FOREGROUND_REMOVE); stopSelf() }

    companion object {
        const val ACTION_CANCEL = "app.viaro.CANCEL"
        /** Adds [l] to what is waiting and goes on with it. Starts at once while the app is in view, otherwise within a quarter of an hour. */
        fun start(c: Context, l: List<RegionSource>) { val q = ImportQueue(c); l.forEach { q.add(it) }; if (q.all().isEmpty()) { ImportStatus.file(c).delete(); return }
            ImportJob.watch(c, true); if (Build.VERSION.SDK_INT >= 34 && ImportJob.now(c)) return
            try { c.startForegroundService(Intent(c, ImportService::class.java)) } catch (e: IllegalStateException) { Log.i("viaro", "import later: ${e.message}") } }  // the app has just left the screen: the watch does it
        fun cancel(c: Context) { c.startService(Intent(c, ImportService::class.java).setAction(ACTION_CANCEL)) }
    }
}

/**
 * NOW: a transfer the user asked for (Android 14 and later). It has no time limit, and Android itself starts it again after a break.
 * WATCH: looks every quarter of an hour, also after a restart of the phone, whether something is left that nobody works on.
 */
class ImportJob : JobService() {
    private val hosted = HashMap<Int, Importer.Run>()
    override fun onStartJob(p: JobParameters): Boolean {
        val im = Importer.of(this); if (p.jobId == WATCH && im.busy) return false
        if (ImportQueue(this).all().isEmpty()) { watch(this, false); return false }
        val id = p.jobId; val r: Importer.Run
        if (id == NOW && Build.VERSION.SDK_INT >= 34) { r = Importer.Run { setNotification(p, 1, it, JOB_END_NOTIFICATION_POLICY_REMOVE) }; setNotification(p, 1, im.notification(0, true), JOB_END_NOTIFICATION_POLICY_REMOVE) } else r = Importer.Run {}
        hosted[id] = r; im.start(r) { left -> Handler(Looper.getMainLooper()).post { if (hosted[id] === r) { hosted.remove(id); jobFinished(p, left && id == NOW) } } }
        return true
    }
    override fun onStopJob(p: JobParameters): Boolean { hosted.remove(p.jobId)?.let { Importer.of(this).stop(it, Importer.Stop.PAUSE)
            // The watch only gets some ten minutes, maybe too little for a large map. Opening the app gives it all the time.
            if (p.jobId == WATCH) getSystemService(NotificationManager::class.java).notify(3, Importer.of(this).waiting()) }; return p.jobId == NOW }

    companion object {
        @Volatile private var asked = 0L
        private const val NOW = 1; private const val WATCH = 2
        private fun jobs(c: Context) = c.getSystemService(JobScheduler::class.java)
        private fun job(c: Context, id: Int) = JobInfo.Builder(id, ComponentName(c, ImportJob::class.java)).setPersisted(true)
        fun watch(c: Context, on: Boolean) { val j = jobs(c); if (!on) j.cancel(WATCH) else if (j.getPendingJob(WATCH) == null) j.schedule(job(c, WATCH).setPeriodic(15 * 60_000L).build()) }
        @androidx.annotation.RequiresApi(34) fun now(c: Context): Boolean { val j = jobs(c); val t = android.os.SystemClock.elapsedRealtime()
            // Asking again would stop a job that works, or one that is just about to start.
            if (j.getPendingJob(NOW) != null && (ImportStatus.read(c)?.running == true || asked > 0 && t - asked < 30_000)) return true; asked = t
            return try { j.schedule(job(c, NOW).setUserInitiated(true).setRequiredNetworkType(JobInfo.NETWORK_TYPE_ANY).setEstimatedNetworkBytes(500_000_000L, 0).setBackoffCriteria(30_000L, JobInfo.BACKOFF_POLICY_LINEAR).build()) == JobScheduler.RESULT_SUCCESS } catch (e: Exception) { Log.w("viaro", "import job: ${e.message}"); false } }
    }
}
