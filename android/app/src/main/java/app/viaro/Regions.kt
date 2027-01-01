package app.viaro

import android.content.Context
import android.util.Log
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import java.io.File
import kotlin.concurrent.thread

data class RegionSource(val id: String, val name: String, val url: String) {
    /** Geofabrik's names may contain a slash ("us/california"). */
    val file get() = id.replace('/', '~')
}

/** Where files are and which regions are open. A region changes only after a complete file is in place. */
class Regions(private val context: Context) {
    /** [routable] is false for files of the first test version, which only hold the map. */
    data class Open(val source: RegionSource, val handle: Long, val stamp: Long, val size: Long, val routable: Boolean, val cameras: Boolean, val paths: Boolean, val platforms: Boolean)

    private val prefs = context.getSharedPreferences("regions", Context.MODE_PRIVATE)
    val dir = File(context.filesDir, "regions").apply { mkdirs() }
    private val _all = MutableStateFlow<List<Open>>(emptyList())
    /** Largest first: a larger region knows more ways around. */
    val all: StateFlow<List<Open>> = _all
    @Volatile var world = 0L; private set
    /** True once the files were looked at. */
    val looked = MutableStateFlow(false)
    @Volatile private var warmed = LongArray(0)

    fun file(s: RegionSource) = File(dir, "${s.file}.viaro")
    /** [done] false: known by name, but the file, if there is one, is still the older one. */
    fun describe(s: RegionSource, done: Boolean) { val t = File(dir, "${s.file}.new"); t.writeText("${s.id}\n${s.name}\n${s.url}\n${if (done) RULES else rules(s)}"); t.renameTo(File(dir, "${s.file}.info")) }
    fun rules(s: RegionSource) = try { File(dir, "${s.file}.info").readLines()[3].toInt() } catch (_: Exception) { 0 }
    private fun source(f: File): RegionSource = try { File(dir, f.nameWithoutExtension + ".info").readLines().let { RegionSource(it[0], it[1], it[2]) } } catch (_: Exception) { switzerland(context).takeIf { it.file == f.nameWithoutExtension } ?: RegionSource(f.nameWithoutExtension.replace('~', '/'), f.nameWithoutExtension, "") }

    /** The best region for this place, or null: one that really shows something here before one that only reaches near. */
    fun at(lat: Double, lon: Double): Open? = _all.value.filter { it.routable && Engine.covers(it.handle, lat, lon) }.let { l -> l.firstOrNull { Engine.detailed(it.handle, lat, lon) } ?: l.firstOrNull() }
    /** What all maps know about a text, the best first. */
    fun search(text: String, lat: Double, lon: Double, limit: Int = 20): List<Place> = _all.value.flatMap { r -> try { Place.answers(Engine.find(r.handle, text.toByteArray(), lat, lon, limit), Land.of(r.source.url)) } catch (_: Exception) { emptyList() } }
        .let { l -> if (_all.value.size < 2) l else l.sortedWith(compareBy({ -it.score }, { if (it.score >= 100) it.metres else 0.0 })).distinctBy { Triple(it.name, it.cls, "%.4f %.4f".format(java.util.Locale.ROOT, it.lat, it.lon)) } }
    /** All maps a route may use. */
    fun roads(): LongArray = _all.value.filter { it.routable }.map { it.handle }.toLongArray()
    /** A detailed map is loaded here. */
    fun known(lat: Double, lon: Double) = _all.value.any { Engine.detailed(it.handle, lat, lon) }

    /** Makes the first route there quick. */
    fun prepare() { val l = roads(); if (l.isEmpty() || l.contentEquals(warmed)) return; warmed = l; thread(name = "warm") { try { Engine.warm(l) } catch (e: Exception) { Log.e("viaro", "warm", e) } } }

    /** Opens new regions and newer versions, closes deleted ones. Cheap when nothing changed. Not for the main thread. */
    @Synchronized fun refresh() {
        if (world == 0L) { world(); dir.listFiles { f -> f.name.endsWith(".damaged") }?.forEach { it.delete() } }  // kept by older versions
        val files = dir.listFiles { f -> f.name.endsWith(".viaro") }.orEmpty().associateWith { it.lastModified() }; val old = _all.value; val now = ArrayList<Open>()
        val (known, fresh) = files.toList().partition { (f, stamp) -> prefs.getLong(source(f).file, 0) == stamp }
        for ((f, stamp) in known) { val s = source(f); now.add(old.firstOrNull { it.source.file == s.file && it.stamp == stamp } ?: open(f, s, stamp, false) ?: continue) }
        // A new file is read completely once, which takes seconds: meanwhile the others, or its older version, are shown.
        if (fresh.isNotEmpty() && known.isNotEmpty()) show(now + old.filter { o -> o.source.file in fresh.map { source(it.first).file } && now.none { it.source.file == o.source.file } })
        for ((f, stamp) in fresh) open(f, source(f), stamp, true)?.let { now.add(it) }
        show(now)
    }
    private fun open(f: File, s: RegionSource, stamp: Long, check: Boolean): Open? = try {
        val h = Engine.open(f.path)
        try { if (check) { Engine.verify(h); prefs.edit().putLong(s.file, stamp).apply() } } catch (e: Exception) { Engine.close(h); throw e }
        Open(s, h, stamp, f.length(), Engine.hasRoads(h), Engine.hasCameras(h), Engine.hasPaths(h), Engine.hasPlatforms(h))
    } catch (e: Exception) {
        Log.e("viaro", "region ${s.id} cannot be opened", e)
        // Really broken: offer a new download, do not fail again. Anything else, like too little memory just now, may work the next time.
        if (e.message.orEmpty().let { m -> BROKEN.any { it in m } }) f.delete()
        null
    }
    private fun show(l: List<Open>) {
        val now = l.sortedWith(compareBy({ -it.size }, { it.source.id })); val old = _all.value
        if (now != old) { _all.value = now; old.filter { o -> now.none { it.handle == o.handle } }.forEach { Engine.close(it.handle) }; prepare() }
        looked.value = true
    }
    /** Removes the description of a map that never got finished. */
    fun tidy(s: RegionSource) { if (!file(s).exists()) File(dir, "${s.file}.info").delete() }
    fun delete(s: RegionSource) { RawStore(context).delete(s); file(s).delete(); File(dir, "${s.file}.info").delete(); refresh() }

    /** The built-in world map has to be a real file to be read in place. */
    private fun world() = try {
        val f = File(context.filesDir, "world.viaro"); val size = context.assets.openFd("world.viaro").use { it.length }
        if (f.length() != size || prefs.getInt("world", 0) != BuildConfig.VERSION_CODE) { val t = File(context.filesDir, "world.new"); context.assets.open("world.viaro").use { i -> t.outputStream().use { i.copyTo(it) } }; t.renameTo(f); prefs.edit().putInt("world", BuildConfig.VERSION_CODE).apply() }
        world = Engine.open(f.path)
    } catch (e: Exception) { Log.e("viaro", "world map", e) }

    companion object {
        /** What the engine says about files that will never open. */
        private val BROKEN = listOf("damaged", "not a region file", "another version", "incomplete", "has no tiles")
        /** Raised when newer versions take more out of the raw data: older regions are then renewed like those that are two weeks old. */
        const val RULES = 1
        fun switzerland(c: Context) = RegionSource("switzerland", c.getString(R.string.switzerland), "https://download.geofabrik.de/europe/switzerland-latest.osm.pbf")
    }
}

/** What is still to be downloaded and prepared: one small file each, shared with the import process. */
class ImportQueue(c: Context) {
    private val dir = File(c.filesDir, "queue").apply { mkdirs() }
    fun all(): List<Pair<File, RegionSource>> = dir.listFiles().orEmpty().filter { !it.name.endsWith(".new") }.sortedBy { it.name }.mapNotNull { f -> try { f.readLines().let { f to RegionSource(it[0], it[1], it[2]) } } catch (_: Exception) { null } }
    fun add(s: RegionSource) { if (all().any { it.second.id == s.id }) return; val f = File(dir, "%015d-%s".format(java.util.Locale.ROOT, System.currentTimeMillis(), s.file)); val t = File(f.path + ".new"); t.writeText("${s.id}\n${s.name}\n${s.url}"); t.renameTo(f) }
    fun clear() { dir.listFiles().orEmpty().forEach { it.delete() } }
}
