package app.viaro

import android.content.Context
import android.net.Uri
import android.util.AtomicFile
import android.util.Log
import android.util.Xml
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import org.json.JSONArray
import org.json.JSONObject
import org.xmlpull.v1.XmlPullParser
import java.io.BufferedInputStream
import java.io.File
import java.io.InputStream
import java.util.zip.ZipInputStream

data class Bookmark(val place: Place, val list: String, val home: Boolean = false)

/** Saved places in one small file, replaced as a whole so it is never half written. */
class Bookmarks(private val c: Context) {
    private val file = AtomicFile(File(c.filesDir, "bookmarks.json"))
    private var old: List<Bookmark>? = null  // set by load(), so it must stand before it
    private val _all = MutableStateFlow<List<Bookmark>>(load())
    val all: StateFlow<List<Bookmark>> = _all

    private fun load(): List<Bookmark> = try {
        read(String(file.readFully()))
    } catch (_: java.io.FileNotFoundException) { fromOldApp() }
    catch (e: Exception) { Log.e("viaro", "bookmarks", e); try { file.baseFile.copyTo(File(c.filesDir, "bookmarks.damaged"), true) } catch (_: Exception) {}; emptyList() }

    @Synchronized private fun store(l: List<Bookmark>) {
        val o = file.startWrite(); try { o.write(write(l).toByteArray()); file.finishWrite(o); _all.value = l; _topics.value = topicsNow() } catch (e: Exception) { file.failWrite(o); Log.e("viaro", "bookmarks", e) }
    }
    private fun read(t: String): List<Bookmark> { val a = JSONArray(t); return List(a.length()) { val o = a.getJSONObject(it); Bookmark(Place.of(o), o.optString("list"), o.optBoolean("home")) } }
    private fun write(l: List<Bookmark>): String { val a = JSONArray(); l.forEach { a.put(JSONObject().put("name", it.place.name).put("lat", it.place.lat).put("lon", it.place.lon).put("city", it.place.city).put("cls", it.place.cls).put("list", it.list).put("home", it.home)) }; return a.toString() }
    /** For the backup: as it is stored, and back again without touching what is already here. */
    fun json() = write(_all.value)
    fun merge(t: String) { val now = _all.value; val home = now.any { it.home }; val new = read(t).filter { n -> now.none { it.place.near(n.place) < 5 && it.place.name == n.place.name } }.map { if (home) it.copy(home = false) else it }; if (new.isNotEmpty()) store(now + new) }
    /** First start after the update from the previous Viaro: take its places over. */
    private fun fromOldApp(): List<Bookmark> {
        val l = ArrayList<Bookmark>()
        for (f in OldApp.places(c)) try { f.inputStream().buffered().use { parse(it, f.nameWithoutExtension, l) } } catch (e: Exception) { Log.e("viaro", "old places ${f.name}", e) }
        val home = l.filter { plain(it.place.name) in HOME }.singleOrNull()
        return l.map { if (it === home) it.copy(home = true) else it }.also { if (it.isNotEmpty()) old = it }
    }
    /** Topics the places are sorted into. [names]: the standard one, where new places go, comes first. */
    data class Topics(val names: List<String>, val standard: String, val hidden: Set<String>)
    private val prefs = c.getSharedPreferences("topics", Context.MODE_PRIVATE); private val mine get() = c.getString(R.string.my_places)
    private val _topics = MutableStateFlow(topicsNow()); val topics: StateFlow<Topics> = _topics
    /** Places without a topic belong to the standard one. */
    fun topic(b: Bookmark) = b.list.ifEmpty { _topics.value.standard }
    private fun set(k: String) = prefs.getStringSet(k, null).orEmpty().toSet()
    private fun topicsNow(): Topics { val s = prefs.getString("standard", null) ?: mine; val n = (_all.value.map { it.list } + set("empty")).filter { it.isNotEmpty() && it != s }.distinct().sortedBy { it.lowercase() }; return Topics(listOf(s) + n, s, set("hidden")) }
    fun addTopic(n: String) { prefs.edit().putStringSet("empty", set("empty") + n).apply(); _topics.value = topicsNow() }
    fun removeTopic(n: String) { prefs.edit().putStringSet("empty", set("empty") - n).putStringSet("hidden", set("hidden") - n).apply(); _topics.value = topicsNow() }
    fun hide(n: String, yes: Boolean) { prefs.edit().putStringSet("hidden", if (yes) set("hidden") + n else set("hidden") - n).apply(); _topics.value = topicsNow() }
    /** New places go there from now on. */
    fun standard(n: String) { val old = _topics.value.standard; prefs.edit().putStringSet("empty", set("empty") + old - n).putString("standard", n).apply(); store(_all.value.map { if (it.list.isEmpty()) it.copy(list = old) else it }) }
    /** To a name that exists already: both become one. */
    fun renameTopic(a: String, b: String) { if (a == b || b.isEmpty()) return; val s = _topics.value.standard
        prefs.edit().putStringSet("empty", (set("empty") - a) + b).putStringSet("hidden", if (a in set("hidden") && b !in _topics.value.names) set("hidden") - a + b else set("hidden") - a).apply { if (a == s) putString("standard", b) }.apply()
        store(_all.value.map { if (it.list == a || it.list.isEmpty() && a == s) it.copy(list = b) else it }) }
    /** The topic they came from stays, even when empty now. */
    fun move(l: Set<Place>, to: String) { val from = _all.value.filter { it.place in l }.map { topic(it) }; prefs.edit().putStringSet("empty", set("empty") + from + to).apply(); store(_all.value.map { if (it.place in l) it.copy(list = to) else it }) }
    fun removeAll(l: Set<Place>) = store(_all.value.filter { it.place !in l })
    /** What the map shows. Home always. */
    fun visible(l: List<Bookmark>, t: Topics) = if (t.hidden.isEmpty()) l else l.filter { it.home || it.list.ifEmpty { t.standard } !in t.hidden }

    init { old?.let { store(it) }; old = null }  // after everything store() uses
    fun find(p: Place) = _all.value.firstOrNull { it.place.near(p) < 15 }
    fun add(p: Place) { if (find(p) == null) store(_all.value + Bookmark(p, _topics.value.standard)) }
    fun remove(p: Place) = store(_all.value.filter { it.place.near(p) >= 15 })
    fun rename(p: Place, name: String) = store(_all.value.map { if (it.place.near(p) < 15) it.copy(place = it.place.copy(name = name)) else it })
    fun setHome(p: Place) = store(_all.value.filter { it.place.near(p) >= 15 }.map { it.copy(home = false) } + (find(p) ?: Bookmark(p, "")).copy(home = true))
    val home get() = _all.value.firstOrNull { it.home }

    /** Bookmarks whose name fits, home first. Same rules as the big search: any order, no accents, prefixes. */
    fun search(q: String): List<Bookmark> {
        val w = plain(q).split(' ').filter { it.isNotEmpty() }; if (w.isEmpty()) return emptyList()
        return _all.value.filter { b -> val n = plain(b.place.name + " " + b.place.city).split(' ') + if (b.home) HOME else emptyList(); w.all { x -> n.any { it.startsWith(x) } } }.sortedByDescending { it.home }.take(6)
    }
    /** KML, KMZ or GPX. Returns how many places were new. */
    fun import(uri: Uri, fallback: String): Int {
        val found = ArrayList<Bookmark>()
        c.contentResolver.openInputStream(uri)?.use { raw ->
            val s = BufferedInputStream(raw); s.mark(8); val zip = s.read() == 'P'.code && s.read() == 'K'.code; s.reset()
            if (!zip) parse(s, fallback, found)
            else ZipInputStream(s).let { z -> while (true) { val e = z.nextEntry ?: break; if (e.name.endsWith(".kml", true)) parse(z.readLimited(64 shl 20).inputStream(), fallback, found) } }
        } ?: throw java.io.IOException("cannot open the file")
        val old = _all.value; val fresh = found.filter { n -> old.none { it.place.near(n.place) < 5 && it.place.name == n.place.name } }
        if (fresh.isNotEmpty()) store(old + fresh); return fresh.size
    }
    private fun InputStream.readLimited(max: Int): ByteArray { val o = java.io.ByteArrayOutputStream(); val b = ByteArray(65536); while (true) { val n = read(b); if (n < 0) break; o.write(b, 0, n); if (o.size() > max) throw java.io.IOException("file too big") }; return o.toByteArray() }

    private fun parse(s: InputStream, fallback: String, out: MutableList<Bookmark>) {
        val x = Xml.newPullParser(); x.setFeature(XmlPullParser.FEATURE_PROCESS_NAMESPACES, true); x.setInput(s, null)
        var list = fallback; var name = ""; var inPlace = false; var lat = Double.NaN; var lon = Double.NaN; var tag = ""; var inPoint = false
        while (true) {
            when (x.next()) {
                XmlPullParser.END_DOCUMENT -> return
                XmlPullParser.START_TAG -> { tag = x.name
                    if (tag == "Placemark" || tag == "wpt") { inPlace = true; name = ""; lat = Double.NaN; lon = Double.NaN
                        if (tag == "wpt") { lat = x.getAttributeValue(null, "lat")?.toDoubleOrNull() ?: Double.NaN; lon = x.getAttributeValue(null, "lon")?.toDoubleOrNull() ?: Double.NaN } }
                    if (tag == "Point") inPoint = true }
                XmlPullParser.TEXT -> { val t = x.text.trim(); if (t.isNotEmpty()) when {
                    tag == "name" && inPlace -> name = t
                    tag == "name" -> list = t
                    tag == "coordinates" && inPoint -> t.split(',').let { lon = it[0].trim().toDoubleOrNull() ?: Double.NaN; lat = it.getOrNull(1)?.trim()?.toDoubleOrNull() ?: Double.NaN }
                } }
                XmlPullParser.END_TAG -> { if (x.name == "Point") inPoint = false
                    if (x.name == "Placemark" || x.name == "wpt") { inPlace = false; if (lat.isFinite() && lon.isFinite() && lat in -85.0..85.0 && lon in -180.0..180.0) out += Bookmark(Place(name.ifEmpty { "%.5f, %.5f".format(java.util.Locale.ROOT, lat, lon) }, lat, lon, cls = "bookmark"), list) }
                    tag = "" }
            }
        }
    }
    fun export(uri: Uri) = (c.contentResolver.openOutputStream(uri, "wt") ?: throw java.io.IOException("cannot write the file")).use { it.write(kml().toByteArray()) }
    fun kml(): String {
        fun e(s: String) = s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")
        val b = StringBuilder("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<kml xmlns=\"http://www.opengis.net/kml/2.2\"><Document><name>Viaro</name>\n")
        _all.value.groupBy { topic(it) }.forEach { (l, v) -> b.append("<Folder><name>${e(l)}</name>\n"); v.forEach { b.append("<Placemark><name>${e(it.place.name)}</name><Point><coordinates>${it.place.lon},${it.place.lat}</coordinates></Point></Placemark>\n") }; b.append("</Folder>\n") }
        return b.append("</Document></kml>\n").toString()
    }
    companion object {
        /** Every word of the question begins a word of the name. */
        fun fits(q: String, name: String): Boolean { val n = plain(name).split(' '); return plain(q).split(' ').filter { it.isNotEmpty() }.let { w -> w.isNotEmpty() && w.all { x -> n.any { it.startsWith(x) } } } }
        private fun plain(s: String) = java.text.Normalizer.normalize(s.lowercase(), java.text.Normalizer.Form.NFD).replace(Regex("\\p{M}+"), "").replace(Regex("[^\\p{L}\\p{N}]+"), " ").trim()
        private val HOME = listOf("home", "zuhause", "daheim", "casa", "maison")
    }
}
