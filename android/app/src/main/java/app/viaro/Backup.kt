package app.viaro

import android.content.Context
import android.content.SharedPreferences
import android.net.Uri
import android.util.Log
import androidx.activity.compose.BackHandler
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.io.IOException
import java.io.InputStream
import java.text.DateFormat
import java.util.Date
import java.util.zip.ZipEntry
import java.util.zip.ZipInputStream
import java.util.zip.ZipOutputStream

/**
 * Everything personal in one zip file: places, trips, flags, corrections, settings and the names of the maps. The key for
 * openstreetmap.org is never in it. The files inside are the app's own, and the places also as KML for other apps.
 */
class Backup(private val app: ViaroApp) {
    data class Found(val made: Long, val places: Int, val trips: Int, val flags: Int, val maps: List<RegionSource>)
    private val files get() = app.filesDir; private val temp get() = File(app.cacheDir, "backup")
    private fun prefs(n: String) = app.getSharedPreferences(n, Context.MODE_PRIVATE)

    fun save(to: Uri): Found { var trips = 0; var flags = 0; val now = System.currentTimeMillis(); val maps = app.regions.all.value.map { it.source }; val places = app.bookmarks.all.value.size
        ZipOutputStream((app.contentResolver.openOutputStream(to, "wt") ?: throw IOException("cannot write the file")).buffered()).use { z ->
            fun put(name: String, b: ByteArray) { z.putNextEntry(ZipEntry(name)); z.write(b); z.closeEntry() }
            put(HEAD, JSONObject().put("format", 1).put("version", BuildConfig.VERSION_NAME).put("made", now).toString().toByteArray())
            put("bookmarks.json", app.bookmarks.json().toByteArray()); put("places.kml", app.bookmarks.kml().toByteArray())
            put("settings.json", pack(prefs("settings")).apply { remove("parked"); remove("parkedAt") }.toString().toByteArray()); put("topics.json", pack(prefs("topics")).toString().toByteArray()); put("corrections.json", (prefs("osm").getString("mine", null) ?: "[]").toByteArray())
            put("maps.json", JSONArray(maps.map { JSONArray(listOf(it.id, it.name, it.url)) }).toString().toByteArray())
            for (d in listOf("trips", "flags", "tours")) for (f in File(files, d).listFiles().orEmpty().sortedBy { it.name }) if (OWN.matches("$d/${f.name}")) { z.putNextEntry(ZipEntry("$d/${f.name}")); f.inputStream().use { it.copyTo(z) }; z.closeEntry(); if (f.name.endsWith(".json")) if (d == "trips") trips++ else if (d == "flags") flags++ } }
        return Found(now, places, trips, flags, maps) }

    /** Unpacks and looks at the whole file before anything on the phone is changed. */
    fun look(from: Uri): Found = look(app.contentResolver.openInputStream(from) ?: throw IOException("cannot open the file"))
    private fun look(s: InputStream): Found { temp.deleteRecursively(); temp.mkdirs(); unpack(s, temp)
        val head = JSONObject(text(HEAD) ?: throw IOException("no backup")); if (head.getInt("format") != 1) throw IOException("made by a newer version")
        fun count(d: String) = File(temp, d).listFiles { f -> f.name.endsWith(".json") }.orEmpty().onEach { JSONObject(it.readText()) }.size
        for (n in listOf("settings.json", "topics.json")) text(n)?.let { JSONObject(it) }
        return Found(head.getLong("made"), JSONArray(text("bookmarks.json") ?: "[]").length(), count("trips"), count("flags"), maps()) }
    private fun text(n: String) = File(temp, n).takeIf { it.exists() }?.readText()
    private fun maps(): List<RegionSource> { val a = JSONArray(text("maps.json") ?: "[]"); return List(a.length()) { a.getJSONArray(it).let { m -> RegionSource(m.getString(0), m.getString(1), m.getString(2)) } }.filter { it.url.startsWith("https://download.geofabrik.de/") && ".." !in it.id } }

    /** Adds what was found by [look]. The app has to start anew after that. */
    fun restore() {
        text("topics.json")?.let { val o = JSONObject(it); val p = prefs("topics"); val e = p.edit(); for (k in listOf("empty", "hidden")) names(o, k)?.let { s -> e.putStringSet(k, p.getStringSet(k, null).orEmpty() + s) }; if (app.bookmarks.all.value.isEmpty()) o.optJSONArray("standard")?.let { s -> e.putString("standard", s.getString(1)) }; e.commit() }
        text("bookmarks.json")?.let { app.bookmarks.merge(it) }
        text("settings.json")?.let { unpack(JSONObject(it), prefs("settings")) }
        text("corrections.json")?.let { t -> val p = prefs("osm"); val old = JSONArray(p.getString("mine", null) ?: "[]"); val l = (0 until old.length()).map { old.getJSONObject(it) }; val known = l.map { it.getLong("set") }.toSet(); val new = JSONArray(t); val all = l + (0 until new.length()).map { new.getJSONObject(it) }.filter { it.getLong("set") !in known }; p.edit().putString("mine", JSONArray(all.sortedByDescending { it.optLong("at") }).toString()).commit() }
        for (d in listOf("trips", "flags", "tours")) for (f in File(temp, d).listFiles().orEmpty()) { val t = File(File(files, d).apply { mkdirs() }, f.name); if (!t.exists()) f.copyTo(t) }
        temp.deleteRecursively()
    }
    fun forget() { temp.deleteRecursively() }

    companion object {
        private const val HEAD = "viaro.json"
        private val OWN = Regex("(trips/\\d{1,18}\\.(log|json))|(flags/\\d{1,18}\\.(json|m4a))|(tours/\\d{1,18}\\.json)"); private val SINGLE = setOf(HEAD, "bookmarks.json", "settings.json", "topics.json", "corrections.json", "maps.json")
        /** Only names that belong to a backup are written, so a strange file cannot put anything elsewhere. */
        fun unpack(s: InputStream, dir: File) { var sum = 0L; val b = ByteArray(65536); var any = false
            ZipInputStream(s.buffered()).use { z -> while (true) { val e = z.nextEntry ?: break; any = true; if (e.name !in SINGLE && !OWN.matches(e.name)) continue; val f = File(dir, e.name); f.parentFile!!.mkdirs()
                f.outputStream().use { o -> while (true) { val n = z.read(b); if (n < 0) break; sum += n; if (sum > 2_000_000_000L) throw IOException("file too big"); o.write(b, 0, n) } } } }
            if (!any) throw IOException("no backup") }
        /** Values with their kind, as Android's settings need it. */
        fun pack(p: SharedPreferences): JSONObject { val o = JSONObject(); for ((k, v) in p.all) when (v) { is Boolean -> o.put(k, JSONArray(listOf("b", v))); is Int -> o.put(k, JSONArray(listOf("i", v))); is Long -> o.put(k, JSONArray(listOf("l", v))); is Float -> o.put(k, JSONArray(listOf("f", v.toDouble()))); is String -> o.put(k, JSONArray(listOf("s", v))); is Set<*> -> o.put(k, JSONArray(listOf("t", JSONArray(v.toList())))) }; return o }
        fun unpack(o: JSONObject, p: SharedPreferences) { val e = p.edit(); for (k in o.keys()) { val a = o.getJSONArray(k); when (a.getString(0)) { "b" -> e.putBoolean(k, a.getBoolean(1)); "i" -> e.putInt(k, a.getInt(1)); "l" -> e.putLong(k, a.getLong(1)); "f" -> e.putFloat(k, a.getDouble(1).toFloat()); "s" -> e.putString(k, a.getString(1)); "t" -> e.putStringSet(k, names(o, k)) } }; e.commit() }
        private fun names(o: JSONObject, k: String): Set<String>? = o.optJSONArray(k)?.optJSONArray(1)?.let { l -> List(l.length()) { l.getString(it) }.toSet() }
    }
}

@Composable fun BackupScreen(app: ViaroApp, onClose: () -> Unit, onRestart: () -> Unit) {
    val b = remember { Backup(app) }; val scope = rememberCoroutineScope(); var said by remember { mutableStateOf("") }; var busy by remember { mutableStateOf(false) }; var found by remember { mutableStateOf<Backup.Found?>(null) }; var maps by remember { mutableStateOf(true) }
    val res = androidx.compose.ui.platform.LocalResources.current; val mine by app.regions.all.collectAsState(); val day = remember { DateFormat.getDateTimeInstance(DateFormat.MEDIUM, DateFormat.SHORT) }
    val save = rememberLauncherForActivityResult(ActivityResultContracts.CreateDocument("application/zip")) { u -> if (u != null) { busy = true; scope.launch { said = withContext(Dispatchers.IO) { try { b.save(u).let { res.getString(R.string.backup_done, it.places, it.trips, it.flags) } } catch (e: Exception) { Log.w("viaro", "backup", e); res.getString(R.string.failed, e.message ?: "") } }; busy = false } } }
    val open = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { u -> if (u != null) { busy = true; said = ""; scope.launch { found = withContext(Dispatchers.IO) { try { b.look(u) } catch (e: Exception) { Log.w("viaro", "backup: ${e.message}"); b.forget(); null } }; if (found == null) said = res.getString(R.string.backup_bad); busy = false } } }
    BackHandler { onClose() }
    Surface(Modifier.fillMaxSize()) { Column(Modifier.safeDrawingPadding()) {
        Row(Modifier.padding(8.dp), verticalAlignment = Alignment.CenterVertically) { IconButton(onClose) { Icon(Icons.back, stringResource(R.string.close)) }; Text(stringResource(R.string.backup), style = MaterialTheme.typography.titleLarge) }
        Column(Modifier.padding(horizontal = 16.dp).verticalScroll(rememberScrollState()), Arrangement.spacedBy(12.dp)) {
            Text(stringResource(R.string.backup_text)); Text(stringResource(R.string.backup_private), style = MaterialTheme.typography.bodySmall)
            Button({ save.launch("viaro-" + java.time.LocalDate.now() + ".zip") }, Modifier.fillMaxWidth(), enabled = !busy) { Text(stringResource(R.string.backup_save)) }
            OutlinedButton({ open.launch(arrayOf("application/zip", "application/octet-stream", "application/x-zip-compressed")) }, Modifier.fillMaxWidth(), enabled = !busy) { Text(stringResource(R.string.backup_load)) }
            if (busy) LinearProgressIndicator(Modifier.fillMaxWidth()); if (said.isNotEmpty()) Text(said) } } }
    found?.let { f -> val new = f.maps.filter { m -> mine.none { it.source.id == m.id } }
        AlertDialog({ found = null; b.forget() }, title = { Text(stringResource(R.string.backup_load)) }, dismissButton = { TextButton({ found = null; b.forget() }) { Text(stringResource(R.string.cancel)) } },
            text = { Column(Modifier.verticalScroll(rememberScrollState()), Arrangement.spacedBy(10.dp)) { Text(stringResource(R.string.backup_found, day.format(Date(f.made)), f.places, f.trips, f.flags)); Text(stringResource(R.string.backup_load_text), style = MaterialTheme.typography.bodySmall)
                if (new.isNotEmpty()) Row(Modifier.clickable { maps = !maps }, verticalAlignment = Alignment.CenterVertically) { Checkbox(maps, { maps = it }); Text(stringResource(R.string.backup_maps, new.joinToString { it.name })) } } },
            confirmButton = { TextButton({ found = null; busy = true; scope.launch { val ok = withContext(Dispatchers.IO) { try { b.restore(); true } catch (e: Exception) { Log.e("viaro", "restore", e); said = res.getString(R.string.failed, e.message ?: ""); false } }; busy = false; if (ok) { if (maps && new.isNotEmpty()) withContext(Dispatchers.IO) { ImportQueue(app).let { q -> new.forEach { q.add(it) } }; ImportStatus.write(app, ImportStatus(ImportStatus.Phase.PAUSED, 0, "", System.currentTimeMillis())) }; onRestart() } } }) { Text(stringResource(R.string.backup_load)) } }) }
}
