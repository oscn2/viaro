package app.viaro

import android.content.Context
import android.net.Uri
import android.util.Log
import android.util.Xml
import androidx.compose.foundation.layout.*
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import org.json.JSONArray
import org.json.JSONObject
import org.xmlpull.v1.XmlPullParser
import java.io.File
import java.io.InputStream

/** A planned way from elsewhere, like a GPX file. */
class Tour(val id: Long, val name: String, val metres: Double)

/** Imported tours, one file each, on this phone only. */
class Tours(private val c: Context) {
    private val dir = File(c.filesDir, "tours"); private val _all = MutableStateFlow(load()); /** Newest first. */ val all: StateFlow<List<Tour>> = _all
    private fun load() = dir.listFiles { f -> f.name.endsWith(".json") }.orEmpty().mapNotNull { f -> try { val o = JSONObject(f.readText()); Tour(f.nameWithoutExtension.toLong(), o.getString("name"), o.getDouble("m")) } catch (e: Exception) { Log.w("viaro", "tour ${f.name}: ${e.message}"); null } }.sortedByDescending { it.id }
    /** Reads the way out of a GPX file, or null when there is none in it. Not for the main thread. */
    fun import(uri: Uri): Tour? { val (name, line) = c.contentResolver.openInputStream(uri)?.use { read(it.buffered()) } ?: return null
        _all.value.firstOrNull { it.name == name && it.metres == length(line) }?.let { return it }
        val t = Tour(System.currentTimeMillis(), name.ifEmpty { c.getString(R.string.tour) }, length(line)); dir.mkdirs(); val f = File(dir, "${t.id}.new"); f.writeText(json(t.name, line).put("m", t.metres).toString()); f.renameTo(File(dir, "${t.id}.json")); _all.value = listOf(t) + _all.value; return t }
    fun line(t: Tour): DoubleArray = line(JSONObject(File(dir, "${t.id}.json").readText()))
    fun delete(t: Tour) { File(dir, "${t.id}.json").delete(); _all.value = _all.value.filter { it.id != t.id } }

    companion object {
        fun json(name: String, line: DoubleArray): JSONObject = JSONObject().put("name", name).put("line", JSONArray().apply { line.forEach { put(Math.round(it * 1e6) / 1e6) } })
        fun line(o: JSONObject): DoubleArray = o.getJSONArray("line").let { a -> DoubleArray(a.length()) { a.getDouble(it) } }
        fun length(l: DoubleArray): Double { var m = 0.0; for (i in 2 until l.size - 1 step 2) m += metresBetween(l[i - 2], l[i - 1], l[i], l[i + 1]); return m }
        /** Every [step] metres a place on the line, and its end. */
        fun thin(l: DoubleArray, step: Double): DoubleArray { val o = ArrayList<Double>(); var m = step; for (i in l.indices step 2) { if (i > 0) m += metresBetween(l[i - 2], l[i - 1], l[i], l[i + 1]); if (m >= step || i >= l.size - 2) { m = 0.0; o += l[i]; o += l[i + 1] } }; return o.toDoubleArray() }
        /** Name and line of the longest track, or of a route when there is no track. */
        fun read(s: InputStream, x: XmlPullParser = Xml.newPullParser()): Pair<String, DoubleArray>? { x.setFeature(XmlPullParser.FEATURE_PROCESS_NAMESPACES, true); x.setInput(s, null)
            val tracks = ArrayList<Pair<String, DoubleArray>>(); val routes = ArrayList<Pair<String, DoubleArray>>(); var name = ""; var file = ""; val p = ArrayList<Double>(); val path = ArrayList<String>()
            while (true) when (x.next()) {
                XmlPullParser.END_DOCUMENT -> return (tracks.ifEmpty { routes }).maxByOrNull { length(it.second) }?.let { (n, l) -> n.ifEmpty { file } to l }
                XmlPullParser.START_TAG -> { path += x.name; if (x.name == "trk" || x.name == "rte") { name = ""; p.clear() }
                    if (x.name == "trkpt" || x.name == "rtept") { val a = x.getAttributeValue(null, "lat")?.toDoubleOrNull(); val o = x.getAttributeValue(null, "lon")?.toDoubleOrNull(); if (a != null && o != null && a in -85.0..85.0 && o in -180.0..180.0) { p += a; p += o; if (p.size > 2_000_000) throw java.io.IOException("file too big") } } }
                XmlPullParser.TEXT -> if (path.lastOrNull() == "name") { val t = x.text.trim(); if (t.isNotEmpty()) when (path.getOrNull(path.size - 2)) { "trk", "rte" -> name += t; "metadata", "gpx" -> file += t } }
                XmlPullParser.END_TAG -> { path.removeLastOrNull(); if ((x.name == "trk" || x.name == "rte") && p.size >= 4) (if (x.name == "trk") tracks else routes) += name to p.toDoubleArray() } } }
    }
}

/** How long a round trip should be. */
@Composable fun RoundAsk(app: ViaroApp, onClose: () -> Unit) { val s = app.settings; val way = if (s.way == 3) 2 else s.way; val lengths = listOf(listOf(30, 50, 80, 120, 200), listOf(15, 25, 40, 60, 90), listOf(3, 5, 8, 12, 18))[way]
    var n by remember(way) { mutableIntStateOf(1) }; var flat by remember { mutableStateOf(false) }; val f = app.locator.fix.value; val ready = way == 0 || f == null || app.regions.all.collectAsState().value.any { it.paths && Engine.detailed(it.handle, f.lat, f.lon) }
    val unit = if (Units.miles) 1609.344 else 1000.0
    AlertDialog(onClose, title = { SignText("loop", stringResource(R.string.round), style = MaterialTheme.typography.titleLarge) }, dismissButton = { TextButton(onClose) { Text(stringResource(R.string.cancel)) } },
        confirmButton = { Button({ onClose(); app.session.round(Session.Round(lengths[n] * unit, flat, (System.currentTimeMillis() % 100_000).toInt())) }, enabled = ready) { Text(stringResource(R.string.round_go)) } },
        text = { Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) { listOf("car" to R.string.by_car, "bike" to R.string.by_bike, "walk" to R.string.by_foot).forEachIndexed { i, (icon, name) -> FilterChip(way == i, { s.way = i }, { Sign(icon, 28.dp, says = app.getString(name)) }) } }
            @OptIn(ExperimentalLayoutApi::class) FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) { lengths.forEachIndexed { i, l -> FilterChip(n == i, { n = i }, { Text("$l " + if (Units.miles) "mi" else "km") }) } }
            if (way != 0) FilterChip(flat, { flat = !flat }, { Text(stringResource(R.string.round_flat)) })
            if (!ready && f != null) PathsHere(app, f.lat, f.lon) } }) }
