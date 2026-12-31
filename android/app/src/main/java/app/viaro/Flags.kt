package app.viaro

import android.content.Context
import android.media.MediaPlayer
import android.media.MediaRecorder
import android.os.Build
import android.util.Log
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.launch
import okhttp3.MediaType.Companion.toMediaType
import okhttp3.Request
import okhttp3.RequestBody.Companion.toRequestBody
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import kotlin.math.roundToInt
import java.io.IOException

/** One moment around a flag and what Viaro showed then. [turn]: the next instruction, [ahead] metres away; [lanes] as in Maneuver. */
class Seen(val time: Long, val lat: Double, val lon: Double, val bearing: Double, val kmh: Int, val limit: Int, val road: String, val turn: String, val angle: Int, val exit: Int, val ahead: Int, val lanes: IntArray) {
    fun json(): JSONArray = JSONArray().put(time).put(lat).put(lon).put(bearing.toInt()).put(kmh).put(limit).put(road).put(turn).put(angle).put(exit).put(ahead).put(JSONArray(lanes.toList()))
    companion object { fun of(a: JSONArray) = Seen(a.getLong(0), a.getDouble(1), a.getDouble(2), a.getDouble(3), a.getInt(4), a.getInt(5), a.getString(6), a.getString(7), a.getInt(8), a.getInt(9), a.getInt(10), a.getJSONArray(11).let { l -> IntArray(l.length()) { l.getInt(it) } }) }
}
/** A place on the road to look at later. [at]: the moment of [way] it was set at, -1 without a way; the place can be moved. [note]: number of the OpenStreetMap note once sent. */
data class Flag(val id: Long, val lat: Double, val lon: Double, val at: Int, val way: List<Seen>, val kind: String = "", val text: String = "", val note: Long = 0, val edit: Long = 0) {
    /** Sent as a note, or corrected by the user ([edit]: number of the changeset). */
    val done get() = note > 0 || edit > 0
    val seen get() = way.getOrNull(at)
}

/** Flags set on the road. They stay on this phone until the user sends one. All calls on the main thread. */
class Flags(private val c: Context, private val settings: Settings) {
    private val dir = File(c.filesDir, "flags"); private val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO.limitedParallelism(1)); private val main = CoroutineScope(SupervisorJob() + Dispatchers.Main)
    private val _all = MutableStateFlow<List<Flag>>(emptyList()); /** Newest first. */ val all: StateFlow<List<Flag>> = _all
    private val last = ArrayDeque<Seen>()  // the way just driven, only in memory
    private val running = HashSet<Long>()  // flags whose way after them is still being written
    private var loaded = false

    init { scope.launch { val l = dir.listFiles { f -> f.name.endsWith(".json") }.orEmpty().mapNotNull { f -> try { read(JSONObject(f.readText())) } catch (e: Exception) { Log.w("viaro", "flag ${f.name}: ${e.message}"); null } }
        main.launch { _all.value = (_all.value + l).distinctBy { it.id }.sortedByDescending { it.id }; loaded = true } } }
    private fun read(o: JSONObject): Flag { val w = o.getJSONArray("way"); return Flag(o.getLong("id"), o.getDouble("lat"), o.getDouble("lon"), o.getInt("at"), List(w.length()) { Seen.of(w.getJSONArray(it)) }, o.getString("kind"), o.getString("text"), o.getLong("note"), o.optLong("edit")) }
    private fun store(f: Flag) = scope.launch { try { dir.mkdirs(); val o = JSONObject().put("id", f.id).put("lat", f.lat).put("lon", f.lon).put("at", f.at).put("way", JSONArray(f.way.map { it.json() })).put("kind", f.kind).put("text", f.text).put("note", f.note).put("edit", f.edit)
        val t = File(dir, "${f.id}.new"); t.writeText(o.toString()); t.renameTo(File(dir, "${f.id}.json")) } catch (e: IOException) { Log.w("viaro", "flag: ${e.message}") } }

    /** Every moment of driving. At least 20 s and 400 m (or what the settings say) before and after a flag are kept with it. */
    fun at(s: Seen) {
        if (settings.flagWay == 0) { last.clear(); running.clear(); return }
        val b = last.lastOrNull(); if (b != null && s.time - b.time < 900) return
        if (b != null && (s.time - b.time > 240_000 || metresBetween(b.lat, b.lon, s.lat, s.lon) > 2000)) { last.clear(); running.clear() }
        if (b != null && s.kmh < 3 && b.kmh < 3) return  // standing at a light is not a way
        last.addLast(s); while (last.size > 3 && enough(last.subList(1, last.size))) last.removeFirst()
        for (id in running.toList()) { val f = _all.value.firstOrNull { it.id == id }; if (f == null) { running.remove(id); continue }
            val n = f.copy(way = f.way + s); val done = enough(n.way.filter { it.time >= id }) || n.way.size > 400; if (done) running.remove(id); put(n, done || n.way.size % 8 == 0) }
    }
    private fun enough(l: List<Seen>): Boolean { val k = if (settings.flagWay == 2) 3 else 1; if (l.size < 2 || l.last().time - l.first().time < 20_000 * k) return false; var m = 0.0; for (i in 1 until l.size) m += metresBetween(l[i - 1].lat, l[i - 1].lon, l[i].lat, l[i].lon); return m >= 400 * k || l.last().time - l.first().time > 180_000 }
    private fun put(f: Flag, save: Boolean = true) { _all.value = if (_all.value.any { it.id == f.id }) _all.value.map { if (it.id == f.id) f else it } else listOf(f) + _all.value; if (save) store(f) }

    /** Here and now; without a drive only the place. */
    fun set(lat: Double, lon: Double, driving: Boolean): Flag { val now = System.currentTimeMillis(); val w = if (driving && settings.flagWay > 0) last.toList() else emptyList(); val f = Flag(now, lat, lon, w.size - 1, w); if (w.isNotEmpty()) running += now; put(f); return f }
    /** The way may grow while the user types: only what the user changes is replaced. */
    fun change(id: Long, f: (Flag) -> Flag) { _all.value.firstOrNull { it.id == id }?.let { put(f(it)) } }
    fun delete(id: Long) { _all.value = _all.value.filter { it.id != id }; running.remove(id); scope.launch { File(dir, "$id.json").delete(); memo(id).delete() } }
    fun memo(id: Long) = File(dir, "$id.m4a")

    /** What is sent: the user's words, then what Viaro knows. English, so that mappers of any country understand the second part. */
    fun words(f: Flag): String { val s = f.seen; val l = ArrayList<String>()
        l += listOf(KINDS[f.kind].orEmpty(), f.text.trim()).filter { it.isNotEmpty() }.joinToString(": ")
        if (s != null) { val heading = listOf("north", "north-east", "east", "south-east", "south", "south-west", "west", "north-west")[((s.bearing % 360 + 360 + 22.5) / 45).toInt() % 8]
            l += listOfNotNull("Seen on the way " + heading + (if (s.road.isNotEmpty()) " on ${s.road}" else ""), if (f.kind == "limit" || f.kind.isEmpty()) "the map says: " + (if (s.limit in 5..200) "maxspeed " + (if (Units.land.miles) "${(s.limit / 1.609344 / 5).roundToInt() * 5} mph" else "${s.limit}") else "no maxspeed") else null, if (s.lanes.size > 1 && (f.kind == "lanes" || f.kind.isEmpty())) "the map says: turn:lanes ${lanes(s.lanes)}" else null).joinToString("; ") + "." }
        l += "(sent with the navigation app Viaro ${BuildConfig.VERSION_NAME})"; return l.filter { it.isNotEmpty() }.joinToString("\n") }
    /** Puts a note on openstreetmap.org, without an account. Returns its number. */
    fun send(f: Flag, text: String): Long {
        val o = JSONObject().put("lat", Math.round(f.lat * 1e6) / 1e6).put("lon", Math.round(f.lon * 1e6) / 1e6).put("text", text.take(1900))
        Catalogue.http.newCall(Request.Builder().url("$OSM/api/0.6/notes.json").header("User-Agent", "Viaro/${BuildConfig.VERSION_NAME}").post(o.toString().toRequestBody("application/json".toMediaType())).build()).execute().use { r ->
            if (r.code == 403) throw Refused(); if (!r.isSuccessful) throw IOException("server answered ${r.code}"); return try { JSONObject(r.body!!.string()).getJSONObject("properties").getLong("id") } catch (e: org.json.JSONException) { throw IOException("unreadable answer") } }
    }
    /** Here only with an account. */
    class Refused : IOException("account needed here")
    companion object {
        /** The test server while developing: nobody's map gets our tests. */
        val OSM = if (BuildConfig.DEBUG) "https://master.apis.dev.openstreetmap.org" else "https://api.openstreetmap.org"
        val SHOW = if (BuildConfig.DEBUG) OSM else "https://www.openstreetmap.org"
        val KINDS = linkedMapOf("limit" to "Speed limit is wrong", "lanes" to "Lane arrows are wrong", "sign" to "Destination sign is wrong", "turn" to "Turn or one-way is wrong", "road" to "Road is new, closed or gone", "place" to "Place is missing, wrong or gone", "other" to "")
        private val ARROWS = listOf(4 to "sharp_left", 1 to "left", 2 to "slight_left", 256 to "merge_to_left", 8 to "through", 512 to "merge_to_right", 32 to "slight_right", 16 to "right", 64 to "sharp_right", 128 to "reverse")
        /** As OSM writes them: "left|through;right". */
        fun lanes(l: IntArray) = l.joinToString("|") { x -> ARROWS.filter { x and it.first != 0 }.joinToString(";") { it.second }.ifEmpty { "none" } }
    }
}

/** Short spoken memos. */
class Memo(private val c: Context) {
    val recording = MutableStateFlow(false); private var rec: MediaRecorder? = null; private var play: MediaPlayer? = null
    fun start(f: File) { stop(); try { f.parentFile?.mkdirs(); @Suppress("DEPRECATION") val r = if (Build.VERSION.SDK_INT >= 31) MediaRecorder(c) else MediaRecorder(); rec = r
        r.setAudioSource(MediaRecorder.AudioSource.MIC); r.setOutputFormat(MediaRecorder.OutputFormat.MPEG_4); r.setAudioEncoder(MediaRecorder.AudioEncoder.AAC); r.setAudioSamplingRate(22050); r.setAudioEncodingBitRate(48000); r.setMaxDuration(60_000)
        r.setOnInfoListener { _, what, _ -> if (what == MediaRecorder.MEDIA_RECORDER_INFO_MAX_DURATION_REACHED) stop() }; r.setOutputFile(f.path); r.prepare(); r.start(); recording.value = true } catch (e: Exception) { Log.w("viaro", "memo: ${e.message}"); rec?.release(); rec = null; f.delete() } }
    fun stop() { rec?.let { try { it.stop() } catch (_: RuntimeException) {}; it.release() }; rec = null; recording.value = false; play?.release(); play = null }
    fun play(f: File) { stop(); try { play = MediaPlayer().apply { setDataSource(f.path); setOnCompletionListener { it.release(); if (play === it) play = null }; prepare(); start() } } catch (e: Exception) { Log.w("viaro", "memo: ${e.message}"); play?.release(); play = null } }
}
