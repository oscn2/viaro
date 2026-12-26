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
    companion object {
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
    var ask by remember { mutableStateOf<RegionSource?>(null) }; var size by remember { mutableStateOf(0L) }; var remove by remember { mutableStateOf<RegionSource?>(null) }; var tries by remember { mutableIntStateOf(0) }
    var waiting by remember { mutableStateOf<List<RegionSource>>(emptyList()) }
    LaunchedEffect(tries) { failed = ""; try { list = withContext(Dispatchers.IO) { Catalogue.load(c) } } catch (e: Exception) { failed = e.message ?: "?" } }
    LaunchedEffect(status, ask) { waiting = withContext(Dispatchers.IO) { ImportQueue(c).all().map { it.second } } }
    LaunchedEffect(ask) { size = 0; ask?.let { a -> size = withContext(Dispatchers.IO) { try { Catalogue.size(a.url) } catch (_: Exception) { -1L } } } }
    BackHandler { if (q.isNotEmpty()) q = "" else if (at.isNotEmpty()) at = list?.item(at)?.parent ?: "" else onClose() }
    @Composable fun row(name: String, sub: String, onClick: () -> Unit, end: @Composable () -> Unit) = Row(Modifier.fillMaxWidth().clickable(onClick = onClick).heightIn(min = 54.dp).padding(horizontal = 16.dp, vertical = 6.dp), verticalAlignment = Alignment.CenterVertically) { Column(Modifier.weight(1f)) { Text(name, fontSize = 17.sp, maxLines = 2, overflow = TextOverflow.Ellipsis); if (sub.isNotEmpty()) Text(sub, style = MaterialTheme.typography.bodySmall) }; end() }
    Surface(Modifier.fillMaxSize()) { Column(Modifier.safeDrawingPadding()) {
        Row(Modifier.padding(8.dp), verticalAlignment = Alignment.CenterVertically) { IconButton(onClose) { Icon(Icons.back, stringResource(R.string.close)) }; Text(stringResource(R.string.maps), style = MaterialTheme.typography.titleLarge) }
        LazyColumn(Modifier.fillMaxSize()) {
            item { ImportProgress(status, waiting, Modifier.padding(horizontal = 16.dp, vertical = 6.dp)) { onUpdate(emptyList()) } }
            items(mine, { "m" + it.source.id }) { r -> row(r.source.name, DateFormat.getDateInstance(DateFormat.MEDIUM).format(Date(r.stamp)) + " · " + Formatter.formatShortFileSize(c, r.size), {}) {
                TextButton({ remove = r.source }) { Text(stringResource(R.string.delete)) } } }
            item { if (mine.isNotEmpty()) OutlinedButton({ onUpdate(mine.map { it.source }.filter { it.url.isNotEmpty() }) }, Modifier.padding(horizontal = 16.dp), enabled = status?.running != true) { Text(stringResource(R.string.update_now)) } }
            item { HorizontalDivider(Modifier.padding(vertical = 10.dp)); Text(stringResource(R.string.add_map), Modifier.padding(horizontal = 16.dp), style = MaterialTheme.typography.titleMedium, color = MaterialTheme.colorScheme.primary); Text(stringResource(R.string.add_map_text), Modifier.padding(horizontal = 16.dp, vertical = 4.dp), style = MaterialTheme.typography.bodySmall)
                OutlinedTextField(q, { q = it }, Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 6.dp), singleLine = true, placeholder = { Text(stringResource(R.string.find_region)) }, trailingIcon = { if (q.isNotEmpty()) IconButton({ q = "" }) { Icon(Icons.close, stringResource(R.string.clear)) } }) }
            val l = list
            if (l == null) item { if (failed.isEmpty()) LinearProgressIndicator(Modifier.fillMaxWidth().padding(16.dp)) else Column(Modifier.padding(16.dp)) { Text(stringResource(R.string.failed, failed)); Button({ tries++ }) { Text(stringResource(R.string.retry)) } } }
            else {
                val here = l.item(at)
                if (q.isBlank() && here != null) item { row("‹  " + here.source.name, "", { at = here.parent }) { if (here.parent.isNotEmpty()) FilledTonalButton({ ask = here.source }) { Text(stringResource(R.string.whole)) } } }
                items(if (q.isNotBlank()) l.find(q) else l.children(at), { it.source.id }) { i -> val have = mine.any { it.source.id == i.source.id }; val folder = i.folder
                    row(i.source.name, if (q.isNotBlank()) l.item(i.parent)?.source?.name ?: "" else "", { if (folder) { at = i.source.id; q = "" } else if (!have) ask = i.source }) {
                        if (have) Text("✓", fontSize = 20.sp) else if (waiting.any { it.id == i.source.id }) Text("…", fontSize = 20.sp) else if (!folder) TextButton({ ask = i.source }) { Text(stringResource(R.string.download)) } else Text("›", fontSize = 24.sp) } }
            }
        }
    } }
    ask?.let { a -> AlertDialog({ ask = null }, title = { Text(a.name) }, dismissButton = { TextButton({ ask = null }) { Text(stringResource(R.string.cancel)) } },
        confirmButton = { Button({ onUpdate(listOf(a)); ask = null }, enabled = size > 0 && !tooBig(c, size)) { Text(stringResource(R.string.download)) } },
        text = { Column(verticalArrangement = Arrangement.spacedBy(8.dp)) { if (size == 0L) LinearProgressIndicator(Modifier.fillMaxWidth()) else if (size < 0) Text(stringResource(R.string.traffic_no_net)) else {
            Text((if (tooBig(c, size)) stringResource(R.string.too_big, Formatter.formatShortFileSize(c, size)) else stringResource(R.string.download_size, Formatter.formatShortFileSize(c, size), Formatter.formatShortFileSize(c, size * 4))))
            if (Catalogue.metered(c)) Text(stringResource(R.string.on_mobile)); if (size > 1_300_000_000L) Text(stringResource(R.string.big_region)) } } }) }
    remove?.let { r -> AlertDialog({ remove = null }, title = { Text(r.name) }, dismissButton = { TextButton({ remove = null }) { Text(stringResource(R.string.cancel)) } }, confirmButton = { Button({ remove = null; scope.launch(Dispatchers.IO) { app.regions.delete(r) } }) { Text(stringResource(R.string.delete)) } }, text = { Text(stringResource(R.string.delete_map_text)) }) }
}

/** What is being downloaded or prepared, or why it stopped. */
@Composable fun ImportProgress(s: ImportStatus?, waiting: List<RegionSource>, modifier: Modifier = Modifier, onRetry: () -> Unit) {
    val c = LocalContext.current; val first = waiting.firstOrNull()?.name ?: ""
    if (s?.running == true) Column(modifier) { Text((if (s.message.isEmpty()) "" else s.message + " · ") + stringResource(if (s.phase == ImportStatus.Phase.DOWNLOAD) R.string.downloading else R.string.preparing) + "  ${s.percent} %"); LinearProgressIndicator({ s.percent / 100f }, Modifier.fillMaxWidth().padding(vertical = 6.dp))
        if (waiting.size > 1) Text(stringResource(R.string.waiting, waiting.drop(1).joinToString { it.name }), style = MaterialTheme.typography.bodySmall)
        TextButton({ ImportService.cancel(c) }) { Text(stringResource(R.string.cancel)) } }
    else if (s?.phase == ImportStatus.Phase.FAILED && waiting.isNotEmpty()) Column(modifier) { Text(first + ": " + stringResource(R.string.failed, s.message)); Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) { Button(onRetry) { Text(stringResource(R.string.retry)) }; TextButton({ ImportService.cancel(c) }) { Text(stringResource(R.string.cancel)) } } }
}

/** Preparing a map takes memory of about twice the size of the raw data; Android stops an app that takes too much of the phone. */
private fun tooBig(c: android.content.Context, size: Long): Boolean {
    val m = android.app.ActivityManager.MemoryInfo(); c.getSystemService(android.app.ActivityManager::class.java).getMemoryInfo(m)
    return size * 2.2 > m.totalMem * 0.45
}
