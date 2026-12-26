package app.viaro

import android.content.Intent
import android.net.Uri
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.text.DateFormat
import java.util.Date

@Composable fun PlaceRow(p: Place, icon: String = Words.icon(p.cls), onClick: () -> Unit) = Row(Modifier.fillMaxWidth().clickable(onClick = onClick).padding(horizontal = 16.dp, vertical = 11.dp), verticalAlignment = Alignment.CenterVertically) {
    Text(icon, Modifier.width(38.dp), fontSize = 21.sp)
    Column(Modifier.weight(1f)) { Text(p.name.ifEmpty { Words.kind(LocalContext.current, p.cls) }, fontSize = 17.sp, maxLines = 1, overflow = TextOverflow.Ellipsis)
        val sub = listOf(p.city, Words.kind(LocalContext.current, p.cls)).filter { it.isNotEmpty() && it != p.name }.joinToString(" · "); if (sub.isNotEmpty()) Text(sub, style = MaterialTheme.typography.bodySmall, maxLines = 1, overflow = TextOverflow.Ellipsis) }
    if (p.metres >= 0) Text(showMetres(p.metres), Modifier.padding(start = 8.dp), style = MaterialTheme.typography.bodyMedium)
}

@Composable fun SearchScreen(app: ViaroApp, centre: () -> Pair<Double, Double>, onClose: () -> Unit, onPick: (Place) -> Unit) {
    var q by rememberSaveable { mutableStateOf("") }; var found by remember { mutableStateOf<List<Place>>(emptyList()) }; var asked by remember { mutableStateOf("") }
    val marks by app.bookmarks.all.collectAsStateWithLifecycle(); val focus = remember { FocusRequester() }; val near = remember { app.locator.fix.value?.let { it.lat to it.lon } ?: centre() }
    LaunchedEffect(Unit) { delay(80); try { focus.requestFocus() } catch (_: IllegalStateException) {} }
    LaunchedEffect(q) {
        if (q.isBlank()) { found = emptyList(); asked = ""; return@LaunchedEffect }
        delay(90); val text = q  // typing on cancels this
        val all = withContext(Dispatchers.Default) { app.bookmarks.search(text).map { it.place.copy(cls = if (it.home) "home" else "bookmark", metres = metresBetween(near.first, near.second, it.place.lat, it.place.lon)) } +
app.regions.all.value.flatMap { r -> try { Place.answers(Engine.find(r.handle, text.toByteArray(), near.first, near.second, 20)) } catch (_: Exception) { emptyList() } }.let { l -> if (app.regions.all.value.size < 2) l else l.sortedWith(compareBy({ -it.score }, { if (it.score >= 100) it.metres else 0.0 })).distinctBy { Triple(it.name, it.cls, "%.4f %.4f".format(java.util.Locale.ROOT, it.lat, it.lon)) } } }
        // Places picked before come first, the last one at the top.
        val old = app.settings.recent.filter { r -> all.none { it.near(r) < 40 } && Bookmarks.fits(text, r.name + " " + r.city) }.map { it.copy(metres = metresBetween(near.first, near.second, it.lat, it.lon)) }
        found = (old + all).sortedBy { app.settings.age(it) }
        asked = text
    }
    Surface(Modifier.fillMaxSize()) { Column(Modifier.safeDrawingPadding()) {
        OutlinedTextField(q, { q = it }, Modifier.fillMaxWidth().padding(10.dp).focusRequester(focus), singleLine = true, placeholder = { Text(stringResource(R.string.search_hint)) },
            leadingIcon = { IconButton(onClose) { Icon(Icons.back, stringResource(R.string.close)) } }, trailingIcon = { if (q.isNotEmpty()) IconButton({ q = "" }) { Icon(Icons.close, stringResource(R.string.clear)) } },
            keyboardOptions = KeyboardOptions(imeAction = ImeAction.Search), keyboardActions = KeyboardActions(onSearch = { found.firstOrNull()?.let(onPick) }))
        if (q.isBlank()) {
            @OptIn(ExperimentalLayoutApi::class) FlowRow(Modifier.padding(horizontal = 12.dp), Arrangement.spacedBy(8.dp)) {
                listOf("fuel" to R.string.k_fuel, "parking" to R.string.k_parking, "station" to R.string.k_station, "restaurant" to R.string.k_restaurant, "supermarket" to R.string.k_supermarket, "charging" to R.string.k_charging).forEach { (k, r) -> val t = stringResource(r); AssistChip({ q = t }, { Text(Words.icon(k) + " " + t) }) } }
            LazyColumn(Modifier.fillMaxSize()) {
                items(app.settings.recent.take(5)) { p -> PlaceRow(p.copy(metres = metresBetween(near.first, near.second, p.lat, p.lon)), "🕘") { onPick(p) } }
                items(marks.sortedWith(compareBy({ !it.home }, { app.settings.age(it.place) }))) { b -> PlaceRow(b.place.copy(metres = metresBetween(near.first, near.second, b.place.lat, b.place.lon)), if (b.home) "🏠" else "⭐") { onPick(b.place) } }
            }
        } else {
            var far by remember(q) { mutableStateOf<List<Place>?>(null) }; var busy by remember(q) { mutableStateOf(false) }; var failed by remember(q) { mutableStateOf(false) }; val scope = rememberCoroutineScope()
            LazyColumn(Modifier.fillMaxSize()) {
                if (far == null) { if (found.isEmpty() && asked == q) item { Text(stringResource(R.string.nothing_found), Modifier.padding(20.dp)) }; items(found) { p -> PlaceRow(p) { onPick(p) } } }
                else { if (far!!.isEmpty()) item { Text(stringResource(R.string.nothing_found), Modifier.padding(20.dp)) }; items(far!!) { p -> PlaceRow(p.copy(metres = metresBetween(near.first, near.second, p.lat, p.lon)), "🌍") { onPick(p) } } }
                if (asked == q && far == null) item { Column(Modifier.padding(16.dp)) {
                    OutlinedButton({ busy = true; failed = false; val text = q; scope.launch { val l = withContext(Dispatchers.IO) { try { Online.find(text) } catch (e: Exception) { android.util.Log.w("viaro", "search: ${e.message}"); null } }; busy = false; if (text == q) { if (l == null) failed = true else far = l } } }, enabled = !busy) { Text(stringResource(R.string.search_online)) }
                    Text(stringResource(if (failed) R.string.no_answer else R.string.search_online_text), style = MaterialTheme.typography.bodySmall) } }
            } }
    } }
}

/** One place: the big button is what one wants most. */
@Composable fun PlacePanel(app: ViaroApp, p: Place, modifier: Modifier = Modifier) {
    val marks by app.bookmarks.all.collectAsStateWithLifecycle(); val saved = marks.firstOrNull { it.place.near(p) < 15 }; val s = app.session; val c = LocalContext.current; var naming by remember(p) { mutableStateOf(false) }; val mine = stringResource(R.string.my_places)
    ElevatedCard(modifier) { Column(Modifier.padding(16.dp), Arrangement.spacedBy(8.dp)) {
        Row(verticalAlignment = Alignment.Top) { Column(Modifier.weight(1f)) { Text(saved?.place?.name ?: p.name.ifEmpty { Words.kind(c, p.cls) }, style = MaterialTheme.typography.titleLarge, maxLines = 2, overflow = TextOverflow.Ellipsis)
            Text(listOf(p.city, Words.kind(c, p.cls), if (p.metres > 0) showMetres(p.metres) else "").filter { it.isNotEmpty() }.joinToString(" · "), style = MaterialTheme.typography.bodyMedium) }
            IconButton({ s.browse() }) { Icon(Icons.close, stringResource(R.string.close)) } }
        if (p.hours.isNotEmpty()) Text("🕒 " + p.hours, style = MaterialTheme.typography.bodySmall, maxLines = 2, overflow = TextOverflow.Ellipsis)
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
            Button({ s.plan(listOf(saved?.place ?: p)) }, Modifier.weight(1f).height(54.dp)) { Text(stringResource(R.string.drive_there), fontSize = 18.sp) }
            FilledTonalIconButton({ if (saved == null) app.bookmarks.add(p, mine) else app.bookmarks.remove(p) }, Modifier.size(54.dp)) { Icon(Icons.star, stringResource(R.string.save), tint = if (saved != null) MaterialTheme.colorScheme.primary else LocalContentColor.current) }
        }
        Row { if (saved != null) TextButton({ naming = true }) { Text(stringResource(R.string.rename)) }; if (saved?.home != true) TextButton({ app.bookmarks.setHome(p) }) { Text(stringResource(R.string.set_home)) }
            if (p.phone.isNotEmpty()) TextButton({ try { c.startActivity(Intent(Intent.ACTION_DIAL, Uri.parse("tel:" + p.phone.substringBefore(';').trim()))) } catch (_: Exception) {} }) { Text(stringResource(R.string.call)) } }
    } }
    if (naming && saved != null) { var t by remember { mutableStateOf(saved.place.name) }
        AlertDialog({ naming = false }, confirmButton = { TextButton({ if (t.isNotBlank()) app.bookmarks.rename(p, t.trim()); naming = false }) { Text(stringResource(R.string.save)) } }, text = { OutlinedTextField(t, { t = it }, singleLine = true) }) }
}

@Composable fun PreviewPanel(app: ViaroApp, m: Mode.Preview, modifier: Modifier = Modifier) = ElevatedCard(modifier) { Column(Modifier.padding(16.dp), Arrangement.spacedBy(10.dp)) {
    val s = app.session; val t = m.trip
    Row { Column(Modifier.weight(1f)) { Text(showTime(t.seconds) + "  ·  " + showMetres(t.metres), style = MaterialTheme.typography.headlineSmall, fontWeight = FontWeight.Bold)
        Text(t.targets.last().name + " · " + stringResource(R.string.arrival, DateFormat.getTimeInstance(DateFormat.SHORT).format(Date(System.currentTimeMillis() + (t.seconds * 1000).toLong()))), maxLines = 1, overflow = TextOverflow.Ellipsis) }
        IconButton({ s.browse() }) { Icon(Icons.close, stringResource(R.string.close)) } }
    val troubles by s.troubles.collectAsStateWithLifecycle(); TroubleSummary(s, troubles)
    if (m.countdown == null) Avoid(app.settings) { s.plan(t.targets) }
    Button({ s.start() }, Modifier.fillMaxWidth().height(58.dp)) { Text(stringResource(R.string.start) + (m.countdown?.let { "  ($it)" } ?: ""), fontSize = 20.sp) }
    m.countdown?.let { LinearProgressIndicator({ it / Session.COUNTDOWN.toFloat() }, Modifier.fillMaxWidth()) }
} }

@OptIn(ExperimentalLayoutApi::class) @Composable fun Avoid(s: Settings, changed: () -> Unit) = FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
    FilterChip(s.noMotorway, { s.noMotorway = !s.noMotorway; changed() }, { Text(stringResource(R.string.no_motorway)) }); FilterChip(s.noToll, { s.noToll = !s.noToll; changed() }, { Text(stringResource(R.string.no_toll)) })
    FilterChip(s.noFerry, { s.noFerry = !s.noFerry; changed() }, { Text(stringResource(R.string.no_ferry)) }); FilterChip(s.noUnpaved, { s.noUnpaved = !s.noUnpaved; changed() }, { Text(stringResource(R.string.no_unpaved)) })
}

@Composable fun SettingsScreen(app: ViaroApp, status: ImportStatus?, onClose: () -> Unit, onMaps: () -> Unit) {
    val s = app.settings; val maps by app.regions.all.collectAsStateWithLifecycle(); val marks by app.bookmarks.all.collectAsStateWithLifecycle(); val scope = rememberCoroutineScope(); var said by remember { mutableStateOf("") }; val c = LocalContext.current; val mine = stringResource(R.string.my_places)
    val res = androidx.compose.ui.platform.LocalResources.current
    val open = rememberLauncherForActivityResult(ActivityResultContracts.OpenMultipleDocuments()) { l -> scope.launch { said = withContext(Dispatchers.IO) { try { res.getString(R.string.imported, l.sumOf { app.bookmarks.import(it, mine) }) } catch (e: Exception) { res.getString(R.string.failed, e.message ?: "") } } } }
    val save = rememberLauncherForActivityResult(ActivityResultContracts.CreateDocument("application/vnd.google-earth.kml+xml")) { u -> if (u != null) scope.launch { said = withContext(Dispatchers.IO) { try { app.bookmarks.export(u); res.getString(R.string.exported) } catch (e: Exception) { res.getString(R.string.failed, e.message ?: "") } } } }
    Surface(Modifier.fillMaxSize()) { Column(Modifier.safeDrawingPadding().verticalScroll(rememberScrollState()).padding(16.dp), Arrangement.spacedBy(10.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically) { IconButton(onClose) { Icon(Icons.back, stringResource(R.string.close)) }; Text(stringResource(R.string.settings), style = MaterialTheme.typography.titleLarge) }
        @Composable fun head(r: Int) { HorizontalDivider(); Text(stringResource(r), style = MaterialTheme.typography.titleMedium, color = MaterialTheme.colorScheme.primary) }
        @Composable fun switch(r: Int, v: Boolean, set: (Boolean) -> Unit) = Row(Modifier.fillMaxWidth().clickable { set(!v) }.padding(vertical = 4.dp), verticalAlignment = Alignment.CenterVertically) { Text(stringResource(r), Modifier.weight(1f)); Switch(v, set) }
        head(R.string.map_data)
        Text(maps.joinToString { it.source.name })
        ImportProgress(status, emptyList()) {}
        OutlinedButton(onMaps) { Text(stringResource(R.string.maps_button)) }
        switch(R.string.auto_update, s.autoUpdate) { s.autoUpdate = it }
        if (s.autoUpdate) switch(R.string.update_mobile, s.updateMobile) { s.updateMobile = it }
        head(R.string.traffic); TrafficSettings(app)
        head(R.string.voice)
        switch(R.string.voice_on, s.voiceOn) { s.voiceOn = it }
        s.voices.forEach { (id, name) -> Row(Modifier.fillMaxWidth().clickable { s.voice = id; app.voice.sample() }, verticalAlignment = Alignment.CenterVertically) { RadioButton(s.voice == id, { s.voice = id; app.voice.sample() }); Text(id.take(2).uppercase() + " · " + name) } }
        switch(R.string.speak_names, s.speakNames) { s.speakNames = it }
        head(R.string.warnings); switch(R.string.speed_tone, s.speedTone) { s.speedTone = it }
        switch(R.string.speed_cams, s.speedCams) { s.speedCams = it }; Text(stringResource(R.string.speed_cams_text), style = MaterialTheme.typography.bodySmall)
        if (s.speedCams && maps.any { !it.cameras }) Text(stringResource(R.string.speed_cams_renew), style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.primary)
        head(R.string.avoid); Avoid(s) {}
        head(R.string.my_places)
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) { OutlinedButton({ open.launch(arrayOf("*/*")) }) { Text(stringResource(R.string.import_places)) }; if (marks.isNotEmpty()) OutlinedButton({ save.launch("viaro.kml") }) { Text(stringResource(R.string.export_places)) } }
        if (said.isNotEmpty()) Text(said)
        if (s.recent.isNotEmpty()) TextButton({ s.forget() }) { Text(stringResource(R.string.forget_recent)) }
        var oldMaps by remember { mutableStateOf(0L) }; LaunchedEffect(Unit) { oldMaps = withContext(Dispatchers.IO) { OldApp.maps(app).sumOf { it.length() } } }
        if (oldMaps > 0) OutlinedButton({ scope.launch { oldMaps = withContext(Dispatchers.IO) { OldApp.deleteMaps(app); OldApp.maps(app).sumOf { it.length() } } } }) { Text(stringResource(R.string.delete_old_maps, android.text.format.Formatter.formatShortFileSize(c, oldMaps))) }
        marks.groupBy { it.list }.forEach { (l, v) -> var sure by remember(l) { mutableStateOf(false) }; Row(verticalAlignment = Alignment.CenterVertically) { Text("${l.ifEmpty { mine }} (${v.size})", Modifier.weight(1f)); TextButton({ if (sure) app.bookmarks.removeList(l) else sure = true }) { Text(stringResource(if (sure) R.string.delete_sure else R.string.delete)) } } }
        HorizontalDivider(); Text("Viaro ${BuildConfig.VERSION_NAME} · © OpenStreetMap contributors (ODbL)", style = MaterialTheme.typography.bodySmall)
    } }
}
