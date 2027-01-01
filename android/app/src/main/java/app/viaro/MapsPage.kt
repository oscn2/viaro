package app.viaro

import android.content.Context
import android.net.ConnectivityManager
import android.net.NetworkCapabilities
import android.text.format.Formatter
import androidx.activity.compose.BackHandler
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import okhttp3.OkHttpClient
import okhttp3.Request
import org.json.JSONObject
import java.io.File
import java.text.DateFormat
import java.util.Date
import java.util.Locale
import java.util.concurrent.TimeUnit

/** Geofabrik's list of all regions in the world. */
class Catalogue(private val items: List<Item>) {
    data class Item(val source: RegionSource, val parent: String, val folder: Boolean)
    fun children(id: String) = items.filter { it.parent == id }.sortedBy { it.source.name }
    fun item(id: String) = items.firstOrNull { it.source.id == id }
    fun find(q: String) = items.filter { Bookmarks.fits(q, it.source.name + " " + it.source.id.replace('-', ' ')) }.sortedWith(compareBy({ it.source.name.length }, { it.source.name })).take(60)
    /** What a region is loaded in when it is too large. Empty: no parts, or the list has changed. */
    fun parts(id: String): List<Item> { val ids = COMBINED[id]?.split(' ') ?: return children(id).filter { it.source.id !in COMBINED }; val l = ids.mapNotNull { item(it) }; return if (l.size == ids.size) l else emptyList() }
    companion object {
        /** Regions that are put together from others; Geofabrik's list does not say from which. */
        private val COMBINED = mapOf(
            "dach" to "germany austria switzerland liechtenstein",
            "alps" to "austria switzerland liechtenstein slovenia nord-est nord-ovest bayern rhone-alpes provence-alpes-cote-d-azur franche-comte monaco",
            "britain-and-ireland" to "england scotland wales ireland-and-northern-ireland isle-of-man guernsey-jersey",
            "great-britain" to "england scotland wales",
            "sea" to "thailand vietnam laos cambodia myanmar malaysia-singapore-brunei indonesia philippines",
            "us-pacific" to "us/alaska us/hawaii",
            "us-west" to "us/arizona us/california us/colorado us/idaho us/montana us/nevada us/new-mexico us/oregon us/utah us/washington us/wyoming",
            "us-midwest" to "us/illinois us/indiana us/iowa us/kansas us/michigan us/minnesota us/missouri us/nebraska us/north-dakota us/ohio us/south-dakota us/wisconsin",
            "us-northeast" to "us/connecticut us/maine us/massachusetts us/new-hampshire us/new-jersey us/new-york us/pennsylvania us/rhode-island us/vermont",
            "us-south" to "us/alabama us/arkansas us/delaware us/district-of-columbia us/florida us/georgia us/kentucky us/louisiana us/maryland us/mississippi us/north-carolina us/oklahoma us/south-carolina us/tennessee us/texas us/virginia us/west-virginia",
        )
        fun combined(id: String) = id in COMBINED
        val http by lazy { OkHttpClient.Builder().connectTimeout(10, TimeUnit.SECONDS).readTimeout(30, TimeUnit.SECONDS).build() }
        fun load(c: Context): Catalogue {
            val f = File(c.filesDir, "regions.json")
            if (System.currentTimeMillis() - f.lastModified() > 30 * 86_400_000L) try {
                val t = http.newCall(Request.Builder().url("https://download.geofabrik.de/index-v1-nogeom.json").header("User-Agent", "Viaro/${BuildConfig.VERSION_NAME}").build()).execute().use { if (!it.isSuccessful) throw java.io.IOException("server answered ${it.code}"); it.body!!.string() }
                parse(t); File(f.path + ".new").let { n -> n.writeText(t); n.renameTo(f) }
            } catch (e: Exception) { if (!f.exists()) throw e }
            return parse(f.readText())
        }
        private fun parse(t: String): Catalogue { val a = JSONObject(t).getJSONArray("features"); val l = ArrayList<Item>()
            for (i in 0 until a.length()) { val p = a.getJSONObject(i).getJSONObject("properties"); val url = p.optJSONObject("urls")?.optString("pbf", "") ?: ""; if (!url.startsWith("https://download.geofabrik.de/")) continue
                val iso = p.optJSONArray("iso3166-1:alpha2")?.takeIf { it.length() == 1 }?.optString(0); val own = iso?.let { Locale("", it).displayCountry }?.takeIf { it.isNotEmpty() && it != iso }
                l.add(Item(RegionSource(p.getString("id"), own ?: p.getString("name").replace(Regex("<[^>]*>"), ""), url), if (p.isNull("parent")) "" else p.getString("parent"), false)) }
            val parents = l.mapTo(HashSet()) { it.parent }; if (l.size < 100) throw java.io.IOException("list incomplete"); return Catalogue(l.map { it.copy(folder = it.source.id in parents) }) }
        fun size(url: String): Long = http.newCall(Request.Builder().url(url).head().build()).execute().use { if (it.isSuccessful) it.header("Content-Length")?.toLongOrNull() ?: -1 else -1 }
        fun metered(c: Context) = c.getSystemService(ConnectivityManager::class.java).let { m -> m.getNetworkCapabilities(m.activeNetwork)?.hasCapability(NetworkCapabilities.NET_CAPABILITY_NOT_METERED) != true }
    }
}

@Composable fun MapsScreen(app: ViaroApp, status: ImportStatus?, onClose: () -> Unit, onUpdate: (List<RegionSource>) -> Unit) {
    val mine by app.regions.all.collectAsStateWithLifecycle(); val c = LocalContext.current; val scope = rememberCoroutineScope()
    var list by remember { mutableStateOf<Catalogue?>(null) }; var failed by remember { mutableStateOf("") }; var q by rememberSaveable { mutableStateOf("") }; var at by rememberSaveable { mutableStateOf("") }
    var ask by remember { mutableStateOf<RegionSource?>(null) }; var remove by remember { mutableStateOf<RegionSource?>(null) }; var tries by remember { mutableIntStateOf(0) }
    var waiting by remember { mutableStateOf<List<RegionSource>>(emptyList()) }
    var free by remember { mutableLongStateOf(0L) }; LaunchedEffect(mine, status?.phase) { free = withContext(Dispatchers.IO) { c.filesDir.usableSpace } }
    LaunchedEffect(tries) { failed = ""; try { list = withContext(Dispatchers.IO) { Catalogue.load(c) } } catch (e: Exception) { failed = e.message ?: "?" } }
    LaunchedEffect(status, ask) { waiting = withContext(Dispatchers.IO) { ImportQueue(c).all().map { it.second } } }
    BackHandler { if (q.isNotEmpty()) q = "" else if (at.isNotEmpty()) at = list?.item(at)?.parent ?: "" else onClose() }
    @Composable fun row(name: String, sub: String, onClick: () -> Unit, up: Boolean = false, end: @Composable () -> Unit) = Row(Modifier.fillMaxWidth().clickable(onClick = onClick).heightIn(min = 54.dp).padding(horizontal = 16.dp, vertical = 6.dp), verticalAlignment = Alignment.CenterVertically) { if (up) { Sign("back"); Spacer(Modifier.width(12.dp)) }; Column(Modifier.weight(1f)) { Text(name, fontSize = 17.sp, maxLines = 2, overflow = TextOverflow.Ellipsis); if (sub.isNotEmpty()) Text(sub, style = MaterialTheme.typography.bodySmall) }; end() }
    Surface(Modifier.fillMaxSize()) { Column(Modifier.safeDrawingPadding()) {
        Row(Modifier.padding(8.dp), verticalAlignment = Alignment.CenterVertically) { IconButton(onClose) { Icon(Icons.back, stringResource(R.string.close)) }; Text(stringResource(R.string.maps), style = MaterialTheme.typography.titleLarge) }
        val scroll = androidx.compose.foundation.lazy.rememberLazyListState(); val focus = androidx.compose.ui.platform.LocalFocusManager.current
        LaunchedEffect(status?.running) { if (status?.running == true) { focus.clearFocus(); scroll.scrollToItem(0) } }  // so that the progress is in view
        LaunchedEffect(q) { scroll.scrollToItem(0) }
        OutlinedTextField(q, { q = it }, Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 6.dp), singleLine = true, placeholder = { Text(stringResource(R.string.find_region)) }, trailingIcon = { if (q.isNotEmpty()) IconButton({ q = "" }) { Icon(Icons.close, stringResource(R.string.clear)) } })
        LazyColumn(Modifier.fillMaxSize(), scroll) {
            if (q.isBlank()) {
            item { ImportProgress(status, waiting, Modifier.padding(horizontal = 16.dp, vertical = 6.dp)) { onUpdate(emptyList()) } }
            items(mine, { "m" + it.source.id }) { r -> row(r.source.name, DateFormat.getDateInstance(DateFormat.MEDIUM).format(Date(r.stamp)) + " · " + Formatter.formatShortFileSize(c, r.size), {}) {
                TextButton({ remove = r.source }) { Text(stringResource(R.string.delete)) } } }
            item { Text(stringResource(R.string.space_used, Formatter.formatShortFileSize(c, mine.sumOf { it.size }), Formatter.formatShortFileSize(c, free)), Modifier.padding(horizontal = 16.dp, vertical = 6.dp), style = MaterialTheme.typography.bodyMedium) }
            item { if (mine.isNotEmpty()) OutlinedButton({ onUpdate(mine.map { it.source }.filter { it.url.isNotEmpty() }) }, Modifier.padding(horizontal = 16.dp), enabled = status?.running != true) { Text(stringResource(R.string.update_now)) } }
            item { MapUpdates(app) }
            item { HorizontalDivider(Modifier.padding(vertical = 10.dp)); Text(stringResource(R.string.add_map), Modifier.padding(horizontal = 16.dp), style = MaterialTheme.typography.titleMedium, color = MaterialTheme.colorScheme.primary); Text(stringResource(R.string.add_map_text), Modifier.padding(horizontal = 16.dp, vertical = 4.dp), style = MaterialTheme.typography.bodySmall) }
            }
            val l = list
            if (l == null) item { if (failed.isEmpty()) LinearProgressIndicator(Modifier.fillMaxWidth().padding(16.dp)) else Column(Modifier.padding(16.dp)) { Text(stringResource(R.string.failed, failed)); Button({ tries++ }) { Text(stringResource(R.string.retry)) } } }
            else {
                val here = l.item(at)
                if (q.isBlank() && here != null) item { row(here.source.name, "", { at = here.parent }, true) { if (here.parent.isNotEmpty()) FilledTonalButton({ ask = here.source }) { Text(stringResource(R.string.whole)) } } }
                items(if (q.isNotBlank()) l.find(q) else l.children(at), { it.source.id }) { i -> val have = mine.any { it.source.id == i.source.id }; val folder = i.folder
                    row(i.source.name, if (q.isNotBlank()) l.item(i.parent)?.source?.name ?: "" else "", { if (folder) { at = i.source.id; q = "" } else if (!have) ask = i.source }) {
                        if (have) Sign("check") else if (waiting.any { it.id == i.source.id }) Text("…", fontSize = 20.sp) else if (!folder) TextButton({ ask = i.source }) { Text(stringResource(R.string.download)) } else Sign("next") } }
            }
        }
    } }
    val focus = androidx.compose.ui.platform.LocalFocusManager.current
    ask?.let { a -> AskRegion(app, listOf(a), { ask = null }) { focus.clearFocus(); q = ""; onUpdate(it); ask = null } }
    remove?.let { r -> AlertDialog({ remove = null }, title = { Text(r.name) }, dismissButton = { TextButton({ remove = null }) { Text(stringResource(R.string.cancel)) } }, confirmButton = { Button({ remove = null; scope.launch(Dispatchers.IO) { app.regions.delete(r) } }) { Text(stringResource(R.string.delete)) } }, text = { Text(stringResource(R.string.delete_map_text)) }) }
}

/** What loading [list] one after the other takes. */
private class Plan(val list: List<RegionSource>, val bytes: Long, val largest: Long) {
    /** What stays on the phone: a finished map is about 15 % larger than its raw data, with paths 60 %; and the raw data when it is kept. */
    fun used(paths: Boolean, raw: Boolean) = bytes * ((if (paths) 160 else 115) + if (raw) 100 else 0) / 100
    /** The finished maps, and while one is prepared about four times its raw data, with paths five times. */
    fun space(paths: Boolean) = if (list.size == 1) bytes * (if (paths) 52 else 42) / 10 else bytes * (if (paths) 16 else 12) / 10 + largest * (if (paths) 42 else 32) / 10
}
/** The region itself, or when memory or space is too short to prepare it in one go, its parts. Null: no answer. Not for the main thread. */
private fun planFor(c: Context, a: RegionSource, have: Set<String>): Plan? = try {
    val whole = Catalogue.size(a.url); val one = Plan(listOf(a), whole, whole); val missing = one.space(java.io.File(c.filesDir, "paths").exists()) - c.filesDir.usableSpace; val big = tooBig(c, whole)
    if (whole <= 0) null else if (!big && missing <= 0) one else {
        val all = Catalogue.load(c); val out = ArrayList<Pair<RegionSource, Long>>(); var next = listOf(a); var fits = true
        while (next.isNotEmpty()) {
            val pool = java.util.concurrent.Executors.newFixedThreadPool(6); val below = ArrayList<RegionSource>()
            try { for (x in next) { val parts = all.parts(x.id); if (parts.isEmpty()) { fits = false; continue }
                parts.filter { it.source.id !in have }.map { i -> i to pool.submit(java.util.concurrent.Callable { Catalogue.size(i.source.url) }) }.forEach { (i, f) -> val n = f.get(); if (n <= 0) throw java.io.IOException("no size"); if (tooBig(c, n)) below.add(i.source) else out.add(i.source to n) } } } finally { pool.shutdownNow() }
            next = below
        }
        if (fits && out.isEmpty()) Plan(emptyList(), 0, 0) else if (!fits) { if (big) Plan(emptyList(), whole, whole) else one } else Plan(out.sortedBy { it.first.name }.map { it.first }, out.sumOf { it.second }, out.maxOf { it.second })
    }
} catch (e: Exception) { android.util.Log.w("viaro", "size: ${e.message}"); null }

/** Asks before a download; with several [choices] the first one is chosen until the user takes another. */
@Composable fun AskRegion(app: ViaroApp, choices: List<RegionSource>, onClose: () -> Unit, onLoad: (List<RegionSource>) -> Unit) {
    val c = LocalContext.current; var a by remember(choices) { mutableStateOf(choices[0]) }; var plan by remember { mutableStateOf<Plan?>(null) }; var asked by remember { mutableStateOf(false) }
    val mine by app.regions.all.collectAsStateWithLifecycle(); var free by remember { mutableLongStateOf(Long.MAX_VALUE) }
    val paths = app.settings.paths; LaunchedEffect(a, mine.size, paths) { asked = false; plan = null; plan = withContext(Dispatchers.IO) { planFor(c, a, mine.mapTo(HashSet()) { it.source.id }) }; asked = true }
    LaunchedEffect(mine) { free = withContext(Dispatchers.IO) { c.filesDir.usableSpace } }
    val p = plan; val enough = p == null || p.space(app.settings.paths) <= free; fun size(b: Long) = Formatter.formatShortFileSize(c, b)
    AlertDialog(onClose, title = { Text(if (choices.size == 1) a.name else stringResource(R.string.load_here)) }, dismissButton = { TextButton(onClose) { Text(stringResource(R.string.cancel)) } },
        confirmButton = { Button({ p?.let { onLoad(it.list) } }, enabled = p != null && p.list.isNotEmpty() && enough) { Text(stringResource(R.string.download)) } },
        text = { Column(Modifier.verticalScroll(rememberScrollState()), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            if (choices.size > 1) Column { choices.forEach { x -> Row(Modifier.fillMaxWidth().clickable { a = x }, verticalAlignment = Alignment.CenterVertically) { RadioButton(a.id == x.id, { a = x }); Text(x.name, fontSize = 17.sp) } } }
            if (!asked) LinearProgressIndicator(Modifier.fillMaxWidth()) else if (p == null) Text(stringResource(R.string.no_answer)) else if (p.list.isEmpty()) Text(if (p.bytes == 0L) stringResource(R.string.parts_there) else stringResource(R.string.too_big, size(p.bytes))) else {
                PlanText(p.list.size, size(p.bytes), size(p.used(app.settings.paths, app.raw.wanted)))
                Row(Modifier.fillMaxWidth().clickable { app.settings.paths = !paths }, verticalAlignment = Alignment.CenterVertically) { Text(stringResource(R.string.paths_with), Modifier.weight(1f)); Switch(paths, { app.settings.paths = it }) }
                if (!enough) { Text(stringResource(R.string.space_short, size(p.space(app.settings.paths)), size(p.space(app.settings.paths) - free)), color = MaterialTheme.colorScheme.error); if (mine.isNotEmpty()) { Text(stringResource(R.string.space_delete)); mine.forEach { DeleteRow(app, it) } } }
                if (Catalogue.metered(c)) Text(stringResource(R.string.on_mobile)) } } })
}

/** What happens, and the space it takes. */
@Composable private fun PlanText(maps: Int, load: String, used: String) { Text(stringResource(if (maps > 1) R.string.plan_many else R.string.plan_one, maps)); Text(stringResource(R.string.plan_space, load, used)) }

/** A loaded map with its size; the second touch deletes it. */
@Composable private fun DeleteRow(app: ViaroApp, r: Regions.Open) { var sure by remember(r.source.id) { mutableStateOf(false) }; val scope = rememberCoroutineScope()
    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) { Text(r.source.name + " · " + Formatter.formatShortFileSize(LocalContext.current, r.size), Modifier.weight(1f))
        TextButton({ if (sure) scope.launch(Dispatchers.IO) { app.regions.delete(r.source) } else sure = true }) { Text(stringResource(if (sure) R.string.delete_sure else R.string.delete)) } } }

/** The way needs maps that are not there: offers exactly those, one after the other. */
@Composable fun AskWay(app: ViaroApp, w: Session.Missing, onClose: () -> Unit, onLoad: (List<RegionSource>) -> Unit) {
    val c = LocalContext.current; val mine by app.regions.all.collectAsStateWithLifecycle(); var found by remember(w) { mutableStateOf<List<RegionSource>?>(null) }; var plan by remember(w) { mutableStateOf<Plan?>(null) }
    var failed by remember(w) { mutableStateOf(false) }; var tries by remember(w) { mutableIntStateOf(0) }; var free by remember { mutableLongStateOf(Long.MAX_VALUE) }; val have = mine.mapTo(HashSet()) { it.source.id }
    LaunchedEffect(w, tries) { failed = false; try {
        val waiting = withContext(Dispatchers.IO) { ImportQueue(c).all().map { it.second.id } }
        val need = withContext(Dispatchers.IO) { val p = doubleArrayOf(w.from.lat, w.from.lon) + w.targets.flatMap { listOf(it.lat, it.lon) }; Outlines.along(c, Online.way(p), have) { a, b -> app.regions.known(a, b) } }
        val open = need.filter { it.id !in waiting }
        if (open.isEmpty()) { app.session.message.value = if (need.isEmpty()) R.string.no_route else R.string.already_loading; onClose() } else found = open
    } catch (e: kotlinx.coroutines.CancellationException) { throw e } catch (e: Exception) { android.util.Log.w("viaro", "way: ${e.message}"); failed = true } }
    LaunchedEffect(found, mine.size) { val l = found ?: return@LaunchedEffect; free = withContext(Dispatchers.IO) { c.filesDir.usableSpace }
        val all = withContext(Dispatchers.IO) { l.map { planFor(c, it, have) } }
        if (all.any { it == null }) failed = true else { val p = all.filterNotNull(); plan = if (p.any { it.list.isEmpty() && it.bytes > 0 }) Plan(emptyList(), p.first { it.list.isEmpty() && it.bytes > 0 }.bytes, 0) else Plan(p.flatMap { it.list }.distinctBy { it.id }, p.sumOf { it.bytes }, p.maxOf { it.largest }) } }
    val p = plan; val enough = p == null || p.space(app.settings.paths) <= free; fun size(b: Long) = Formatter.formatShortFileSize(c, b)
    AlertDialog(onClose, title = { Text(stringResource(R.string.way_title)) }, dismissButton = { TextButton(onClose) { Text(stringResource(R.string.cancel)) } },
        confirmButton = { if (failed) Button({ plan = null; found = null; tries++ }) { Text(stringResource(R.string.retry)) } else Button({ p?.let { onLoad(it.list) } }, enabled = p != null && p.list.isNotEmpty() && enough) { Text(stringResource(R.string.download)) } },
        text = { Column(Modifier.verticalScroll(rememberScrollState()), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            if (failed) Text(stringResource(R.string.no_answer)) else if (p == null) { Text(stringResource(R.string.way_looking)); LinearProgressIndicator(Modifier.fillMaxWidth()) }
            else if (p.list.isEmpty()) Text(stringResource(R.string.too_big, size(p.bytes)))
            else { Text(stringResource(R.string.way_needs, w.targets.last().name)); p.list.forEach { Text("• " + it.name) }; PlanText(p.list.size, size(p.bytes), size(p.used(app.settings.paths, app.raw.wanted)))
                if (!enough) { Text(stringResource(R.string.space_short, size(p.space(app.settings.paths)), size(p.space(app.settings.paths) - free)), color = MaterialTheme.colorScheme.error); if (mine.isNotEmpty()) { Text(stringResource(R.string.space_delete)); mine.forEach { DeleteRow(app, it) } } }
                if (Catalogue.metered(c)) Text(stringResource(R.string.on_mobile)); Text(stringResource(R.string.way_after)) } } })
}

/** A place on the map without a detailed map. */
data class Wish(val lat: Double, val lon: Double)
@Composable fun AskHere(app: ViaroApp, w: Wish, onClose: () -> Unit, onLoad: (List<RegionSource>) -> Unit) {
    val c = LocalContext.current; var l by remember(w) { mutableStateOf<List<RegionSource>?>(null) }; var failed by remember(w) { mutableStateOf(false) }; var tries by remember { mutableIntStateOf(0) }
    LaunchedEffect(w, tries) { failed = false; try {
        val waiting = withContext(Dispatchers.IO) { ImportQueue(c).all().map { it.second.id } }; val found = withContext(Dispatchers.IO) { Outlines.at(c, w.lat, w.lon) }
        val mine = app.regions.all.value.map { it.source.id }
        if (found.any { it.id in mine }) onClose()  // an empty corner of a loaded map
        else if (found.isEmpty() || found.any { it.id in waiting }) { app.session.message.value = if (found.isEmpty()) R.string.no_region_here else R.string.already_loading; onClose() } else l = found.take(4)
    } catch (e: kotlinx.coroutines.CancellationException) { throw e } catch (e: Exception) { android.util.Log.w("viaro", "outlines: ${e.message}"); failed = true } }
    val found = l
    if (found != null) AskRegion(app, found, onClose, onLoad)
    else AlertDialog(onClose, title = { Text(stringResource(R.string.load_here)) }, dismissButton = { TextButton(onClose) { Text(stringResource(R.string.cancel)) } }, confirmButton = { if (failed) Button({ tries++ }) { Text(stringResource(R.string.retry)) } },
        text = { if (failed) Text(stringResource(R.string.no_answer)) else Column(verticalArrangement = Arrangement.spacedBy(8.dp)) { Text(stringResource(R.string.looking_here)); LinearProgressIndicator(Modifier.fillMaxWidth()) } })
}

/** What is being downloaded or prepared, or why it stopped. */
@Composable fun ImportProgress(s: ImportStatus?, waiting: List<RegionSource>, modifier: Modifier = Modifier, onRetry: () -> Unit) {
    val c = LocalContext.current
    if (s?.running == true) Column(modifier) { Text((if (s.message.isEmpty()) "" else s.message + " · ") + stringResource(if (s.phase == ImportStatus.Phase.DOWNLOAD) R.string.downloading else R.string.preparing) + "  ${s.percent} %"); LinearProgressIndicator({ s.percent / 100f }, Modifier.fillMaxWidth().padding(vertical = 6.dp))
        if (waiting.size > 1) Text(stringResource(R.string.waiting, waiting.size - 1, waiting[1].name), style = MaterialTheme.typography.bodySmall)
        TextButton({ ImportService.cancel(c) }) { Text(stringResource(R.string.cancel)) } }
    else if (s?.paused == true && waiting.isNotEmpty()) Column(modifier) { Text(stringResource(R.string.paused, waiting.size)); Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) { Button(onRetry) { Text(stringResource(R.string.go_on)) }; TextButton({ ImportService.cancel(c) }) { Text(stringResource(R.string.cancel)) } } }
    else if (s?.phase == ImportStatus.Phase.FAILED && waiting.isNotEmpty()) Column(modifier) { Text(stringResource(R.string.failed, s.message)); Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) { Button(onRetry) { Text(stringResource(R.string.retry)) }; TextButton({ ImportService.cancel(c) }) { Text(stringResource(R.string.cancel)) } } }
}

/** Preparing a map takes memory of about half the size of the raw data (measured: Switzerland 0.4 GB, with paths 0.6 GB, the Alps 1.2 GB); Android stops an app that takes too much of the phone. */
private fun tooBig(c: android.content.Context, size: Long): Boolean {
    val m = android.app.ActivityManager.MemoryInfo(); c.getSystemService(android.app.ActivityManager::class.java).getMemoryInfo(m)
    return size * (if (File(c.filesDir, "paths").exists()) 0.8 else 0.6) + 150_000_000 > m.totalMem * 0.4
}
