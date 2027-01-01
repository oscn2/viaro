package app.viaro

import android.content.Context
import java.io.File
import java.io.IOException
import java.util.Locale

/**
 * The raw data of the maps, kept so that an update only has to fetch the changes of each day. The data itself is never touched:
 * the engine lays the changes over it. Both processes look at the files.
 */
class RawStore(c: Context) {
    private val dir = File(c.filesDir, "base"); private val no = File(c.filesDir, "nobase")
    /** The user wants the data kept. */
    var wanted: Boolean get() = !no.exists(); set(v) { if (v) no.delete() else { no.createNewFile(); dir.deleteRecursively() } }
    fun pbf(s: RegionSource) = File(dir, "${s.file}.osm.pbf")
    fun has(s: RegionSource) = pbf(s).exists()
    private fun folder(s: RegionSource) = File(dir, "${s.file}.osc").apply { mkdirs() }
    /** The changes of the days after the raw data, without a gap. */
    fun changes(s: RegionSource, after: Long): List<File> { val l = ArrayList<File>(); var n = after + 1; while (true) { val f = change(s, n++); if (f.exists()) l.add(f) else return l } }
    fun change(s: RegionSource, n: Long) = File(folder(s), String.format(Locale.ROOT, "%09d.osc.gz", n))
    fun dropChanges(s: RegionSource) { File(dir, "${s.file}.osc").deleteRecursively() }
    fun delete(s: RegionSource) { pbf(s).delete(); dropChanges(s) }
    /** Takes over a finished download, when there is room to keep it. */
    fun keep(s: RegionSource, from: File) { delete(s); dir.mkdirs(); if (!wanted || from.parentFile!!.usableSpace < SPARE || !from.renameTo(pbf(s))) from.delete() }
    /** Gives up kept data, the largest first, until [need] bytes are free. Not that of [but]. */
    fun room(need: Long, but: RegionSource) { for (f in dir.listFiles { f -> f.name.endsWith(".osm.pbf") }.orEmpty().filter { it != pbf(but) }.sortedByDescending { it.length() }) { if (dir.usableSpace >= need) return; f.delete(); File(dir, f.name.removeSuffix(".osm.pbf") + ".osc").deleteRecursively() } }
    val size get() = dir.walk().filter { it.isFile }.sumOf { it.length() }

    companion object {
        /** So much stays free for the rest of the phone. */
        const val SPARE = 3_000_000_000L
        private const val HOST = "https://download.geofabrik.de/"
        /** Number of the last change and the address of the next ones, or null when the file does not say. */
        fun head(info: String): Pair<Long, String>? { val l = info.split('\n'); val n = l[0].toLongOrNull() ?: return null; val u = l.getOrElse(1) { "" }.trimEnd('/'); return if (n < 1 || !u.startsWith(HOST)) null else n to u }
        fun address(u: String, n: Long) = String.format(Locale.ROOT, "%s/%03d/%03d/%03d.osc.gz", u, n / 1_000_000, n / 1000 % 1000, n % 1000)
        fun latest(state: String): Long = Regex("(?m)^sequenceNumber=(\\d+)").find(state)?.groupValues?.get(1)?.toLong() ?: throw IOException("unreadable answer")
        /** Every new map reads all changes again: when they have grown to a fifth of the data, or so many days are missing, the whole file is the better choice. */
        fun tooMany(days: Long, bytes: Long, base: Long) = days > 150 || bytes > base / 5
    }
}
