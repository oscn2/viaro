package app.viaro

import androidx.activity.compose.BackHandler
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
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

/** Short: what is mine, then one line per topic that also says how it is set now. The switches are one touch further. */
@Composable fun SettingsScreen(app: ViaroApp, status: ImportStatus?, onClose: () -> Unit, onPage: (String) -> Unit) {
    val s = app.settings; val c = LocalContext.current; val maps by app.regions.all.collectAsStateWithLifecycle(); var sub by rememberSaveable { mutableStateOf("") }; val scope = rememberCoroutineScope()
    val marks by app.bookmarks.all.collectAsStateWithLifecycle(); val trips by app.trips.all.collectAsStateWithLifecycle(); val flags by app.flags.all.collectAsStateWithLifecycle()
    val user by app.edits.user.collectAsStateWithLifecycle()
    BackHandler { if (sub.isEmpty()) onClose() else sub = "" }
    val on = stringResource(R.string.on); val off = stringResource(R.string.off); fun say(v: Boolean) = if (v) on else off
    val topics = listOf("map" to R.string.map_look, "route" to R.string.set_route, "voice" to R.string.set_voice, "traffic" to R.string.traffic, "flags" to R.string.set_flags, "osm" to R.string.osm_account)
    Surface(Modifier.fillMaxSize()) { Column(Modifier.safeDrawingPadding()) {
        Row(Modifier.padding(8.dp), verticalAlignment = Alignment.CenterVertically) { IconButton({ if (sub.isEmpty()) onClose() else sub = "" }) { Icon(Icons.back, stringResource(R.string.close)) }; Text(stringResource(topics.firstOrNull { it.first == sub }?.second ?: R.string.settings), style = MaterialTheme.typography.titleLarge) }
        @Composable fun row(icon: String, title: String, now: String, onClick: () -> Unit) = Row(Modifier.fillMaxWidth().clickable(onClick = onClick).padding(horizontal = 16.dp, vertical = 11.dp), verticalAlignment = Alignment.CenterVertically) { Sign(icon); Spacer(Modifier.width(18.dp))
            Column(Modifier.weight(1f)) { Text(title, fontSize = 17.sp); if (now.isNotEmpty()) Text(now, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant, maxLines = 1, overflow = TextOverflow.Ellipsis) }; Sign("next", 20.dp) }
        @Composable fun switch(r: Int, v: Boolean, set: (Boolean) -> Unit) = Row(Modifier.fillMaxWidth().clickable { set(!v) }.padding(vertical = 4.dp), verticalAlignment = Alignment.CenterVertically) { Text(stringResource(r), Modifier.weight(1f)); Switch(v, set) }
        @Composable fun small(t: String) = Text(t, style = MaterialTheme.typography.bodySmall)
        key(sub) { Column(Modifier.weight(1f).verticalScroll(rememberScrollState())) {
            if (sub.isEmpty()) {
                if (status?.running == true) Box(Modifier.padding(horizontal = 16.dp)) { ImportProgress(status, emptyList()) {} }
                row("bookmark", stringResource(R.string.my_places), "${marks.size}") { onPage("places") }
                row("route", stringResource(R.string.trips), if (s.logTrips || trips.isNotEmpty()) "${trips.size}" else off) { onPage("trips") }
                row("flag", stringResource(R.string.flags), "${flags.count { !it.done }}") { onPage("flags") }
                if (app.edits.possible && user.isNotEmpty()) { val mine by app.edits.mine.collectAsStateWithLifecycle(); row("pencil", stringResource(R.string.mine), "${mine.size}") { onPage("mine") } }
                HorizontalDivider(Modifier.padding(vertical = 6.dp))
                row("map", stringResource(R.string.set_maps), maps.joinToString { it.source.name }) { onPage("maps") }
                row("peak", stringResource(R.string.map_look), listOfNotNull(R.string.relief.takeIf { s.relief }, R.string.layer_people.takeIf { s.showPeople }, R.string.layer_photos.takeIf { s.showPhotos }).map { stringResource(it) }.joinToString().ifEmpty { off }) { sub = "map" }
                val no = listOf(s.noMotorway to R.string.no_motorway, s.noToll to R.string.no_toll, s.noFerry to R.string.no_ferry, s.noUnpaved to R.string.no_unpaved).filter { it.first }.map { stringResource(it.second) }
                row("road", stringResource(R.string.set_route), no.joinToString()) { sub = "route" }
                row("volume", stringResource(R.string.set_voice), if (s.voiceOn) s.voices.firstOrNull { it.first == s.voice }?.second.orEmpty() else off) { sub = "voice" }
                row("cone", stringResource(R.string.traffic), say(s.traffic)) { sub = "traffic" }
                row("pin", stringResource(R.string.set_flags), stringResource(WAYS[s.flagWay.coerceIn(0, 2)])) { sub = "flags" }
                if (app.edits.possible) row("person", stringResource(R.string.osm_account), user.ifEmpty { off }) { sub = "osm" }
                row("folder", stringResource(R.string.backup), "") { onPage("backup") }
                HorizontalDivider(Modifier.padding(vertical = 6.dp))
                Column(Modifier.padding(horizontal = 16.dp, vertical = 6.dp), Arrangement.spacedBy(6.dp)) { Text(stringResource(R.string.thanks), style = MaterialTheme.typography.bodySmall)
                    OutlinedButton({ try { c.startActivity(android.content.Intent(android.content.Intent.ACTION_VIEW, android.net.Uri.parse("https://supporting.openstreetmap.org/donate/"))) } catch (_: android.content.ActivityNotFoundException) {} }) { Text(stringResource(R.string.donate)) } }
                TextButton({ try { c.startActivity(android.content.Intent(android.content.Intent.ACTION_VIEW, android.net.Uri.parse("https://www.openstreetmap.org/fixthemap"))) } catch (_: android.content.ActivityNotFoundException) {} }, Modifier.padding(horizontal = 4.dp)) { Text(stringResource(R.string.fix_map)) }
                Text("Viaro ${BuildConfig.VERSION_NAME}\n© OpenStreetMap contributors (ODbL)\n© Mapterhorn (mapterhorn.com/attribution)", Modifier.padding(16.dp, 6.dp), style = MaterialTheme.typography.bodySmall)
            } else Column(Modifier.padding(horizontal = 16.dp, vertical = 4.dp), Arrangement.spacedBy(10.dp)) { when (sub) {
                "map" -> { var hills by remember { mutableStateOf(s.relief) }; val loading by app.relief.progress.collectAsStateWithLifecycle(); val wrong by app.relief.wrong.collectAsStateWithLifecycle()
                    switch(R.string.relief, hills) { hills = it; app.relief.switch(it) }; small(stringResource(R.string.relief_text))
                    if (hills) { loading?.let { Text(stringResource(R.string.relief_loading, it)); LinearProgressIndicator({ it / 100f }, Modifier.fillMaxWidth()) }
                        when (val w = wrong) { is Relief.Wrong.Space -> Text(stringResource(R.string.relief_space, android.text.format.Formatter.formatShortFileSize(c, w.needed)), color = MaterialTheme.colorScheme.error); Relief.Wrong.Net -> Text(stringResource(R.string.relief_net)); Relief.Wrong.Wifi -> Text(stringResource(R.string.relief_wifi)); null -> {} } }
                    HorizontalDivider(); Choice(R.string.look_map, s.mapLook, listOf(R.string.look_auto, R.string.look_light, R.string.look_dark)) { s.mapLook = it }; Choice(R.string.look_all, s.look, listOf(R.string.look_auto, R.string.look_light, R.string.look_dark)) { s.look = it }; small(stringResource(R.string.look_text))
                    OwnLayers(app) }
                "route" -> { switch(R.string.small_window, s.smallWindow) { s.smallWindow = it }; small(stringResource(R.string.small_window_text)); HorizontalDivider(); switch(R.string.parked_keep, s.keepParking) { s.keepParking = it; if (!it) s.park(null) }; small(stringResource(R.string.parked_keep_text)); HorizontalDivider(); switch(R.string.paths, s.paths) { s.paths = it }; small(stringResource(R.string.paths_setting)); Text(stringResource(R.string.avoid), style = MaterialTheme.typography.titleMedium); Avoid(s) {}; Text(stringResource(R.string.units), style = MaterialTheme.typography.titleMedium); Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) { UNITS.forEachIndexed { i, r -> FilterChip(s.units == i, { s.units = i }, { Text(stringResource(r)) }) } }; if (s.recent.isNotEmpty()) OutlinedButton({ s.forget() }) { Text(stringResource(R.string.forget_recent)) } }
                "voice" -> { switch(R.string.voice_on, s.voiceOn) { s.voiceOn = it }
                    s.voices.forEach { (id, name) -> Row(Modifier.fillMaxWidth().clickable { s.voice = id; app.voice.sample() }, verticalAlignment = Alignment.CenterVertically) { RadioButton(s.voice == id, { s.voice = id; app.voice.sample() }); Text(id.take(2).uppercase() + " · " + name) } }
                    switch(R.string.speak_names, s.speakNames) { s.speakNames = it }; HorizontalDivider(); switch(R.string.speed_tone, s.speedTone) { s.speedTone = it }
                    switch(R.string.speed_cams, s.speedCams) { s.speedCams = it }; small(stringResource(R.string.speed_cams_text)); if (s.speedCams && maps.any { !it.cameras }) Text(stringResource(R.string.speed_cams_renew), style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.primary) }
                "traffic" -> TrafficSettings(app)
                "osm" -> { small(stringResource(R.string.osm_text)); if (user.isEmpty()) SignIn(app) else { Text(stringResource(R.string.osm_as, user)); OutlinedButton({ app.edits.signOut() }) { Text(stringResource(R.string.osm_out)) } } }
                "flags" -> { Text(stringResource(R.string.flag_way), style = MaterialTheme.typography.titleMedium); small(stringResource(R.string.flag_way_text))
                    WAYS.forEachIndexed { i, r -> Row(Modifier.fillMaxWidth().clickable { s.flagWay = i }, verticalAlignment = Alignment.CenterVertically) { RadioButton(s.flagWay == i, { s.flagWay = i }); Text(stringResource(r)) } } }
            } } } }
    } }
}
@Composable private fun Choice(title: Int, now: Int, l: List<Int>, set: (Int) -> Unit) = Column { Text(stringResource(title), style = MaterialTheme.typography.titleMedium); Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) { l.forEachIndexed { i, r -> FilterChip(now == i, { set(i) }, { Text(stringResource(r)) }) } } }
private val UNITS = listOf(R.string.units_auto, R.string.units_km, R.string.units_miles)
private val WAYS = listOf(R.string.flag_way_off, R.string.flag_way_short, R.string.flag_way_long)

/** On the page with the maps: how they are kept up to date. */
@Composable fun MapUpdates(app: ViaroApp) { val s = app.settings; val c = LocalContext.current; val scope = rememberCoroutineScope()
    @Composable fun switch(r: Int, v: Boolean, set: (Boolean) -> Unit) = Row(Modifier.fillMaxWidth().clickable { set(!v) }.padding(horizontal = 16.dp, vertical = 2.dp), verticalAlignment = Alignment.CenterVertically) { Text(stringResource(r), Modifier.weight(1f)); Switch(v, set) }
    Column { switch(R.string.auto_update, s.autoUpdate) { s.autoUpdate = it }; if (s.autoUpdate) switch(R.string.update_mobile, s.updateMobile) { s.updateMobile = it }
        var keep by remember { mutableStateOf(app.raw.wanted) }; var held by remember { mutableLongStateOf(0L) }; val now by app.regions.all.collectAsStateWithLifecycle(); LaunchedEffect(now, keep) { held = withContext(Dispatchers.IO) { app.raw.size } }
        switch(R.string.small_updates, keep) { keep = it; scope.launch(Dispatchers.IO) { app.raw.wanted = it; held = app.raw.size } }
        Text(stringResource(R.string.small_updates_text) + if (held > 0) "\n" + stringResource(R.string.small_updates_now, android.text.format.Formatter.formatShortFileSize(c, held)) else "", Modifier.padding(horizontal = 16.dp), style = MaterialTheme.typography.bodySmall)
        var old by remember { mutableStateOf(0L) }; LaunchedEffect(Unit) { old = withContext(Dispatchers.IO) { OldApp.maps(app).sumOf { it.length() } } }
        if (old > 0) OutlinedButton({ scope.launch { old = withContext(Dispatchers.IO) { OldApp.deleteMaps(app); OldApp.maps(app).sumOf { it.length() } } } }, Modifier.padding(horizontal = 16.dp)) { Text(stringResource(R.string.delete_old_maps, android.text.format.Formatter.formatShortFileSize(c, old))) } }
}

/** Contacts and photos on the map. The permission is only asked for when one of them is switched on. */
@Composable private fun OwnLayers(app: ViaroApp) { val s = app.settings; val y = app.layers; val c = LocalContext.current; var refused by remember { mutableStateOf("") }
    val people by y.found.collectAsStateWithLifecycle(); val photos by y.photos.collectAsStateWithLifecycle(); val looking by y.looking.collectAsStateWithLifecycle()
    val askPeople = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) { if (y.mayPeople) { s.showPeople = true; y.refresh() } else refused = "people" }
    val askPhotos = rememberLauncherForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) { if (y.mayPhotos) { s.showPhotos = true; y.refresh() } else refused = "photos" }
    @Composable fun part(icon: String, title: Int, text: Int, on: Boolean, id: String, now: String, set: (Boolean) -> Unit) { HorizontalDivider(); Row(Modifier.fillMaxWidth().clickable { refused = ""; set(!on) }.padding(vertical = 4.dp), verticalAlignment = Alignment.CenterVertically) { SignText(icon, stringResource(title), Modifier.weight(1f), size = 22.dp); Switch(on, { refused = ""; set(it) }) }
        Text(stringResource(text), style = MaterialTheme.typography.bodySmall); if (now.isNotEmpty()) Text(now)
        if (refused == id) { Text(stringResource(R.string.layer_refused), color = MaterialTheme.colorScheme.error); OutlinedButton({ try { c.startActivity(android.content.Intent(android.provider.Settings.ACTION_APPLICATION_DETAILS_SETTINGS, android.net.Uri.fromParts("package", c.packageName, null))) } catch (_: Exception) {} }) { Text(stringResource(R.string.layer_allow)) } } }
    part("person", R.string.layer_people, R.string.layer_people_text, s.showPeople && y.mayPeople, "people", people?.takeIf { s.showPeople }?.let { stringResource(R.string.layer_people_now, it.first, it.second) }.orEmpty()) { if (!it) { s.showPeople = false; y.refresh() } else if (y.mayPeople) { s.showPeople = true; y.refresh() } else askPeople.launch(android.Manifest.permission.READ_CONTACTS) }
    part("camera", R.string.layer_photos, R.string.layer_photos_text, s.showPhotos && y.mayPhotos, "photos", if (!s.showPhotos) "" else looking?.let { stringResource(R.string.layer_photos_look, it) } ?: stringResource(R.string.layer_photos_now, photos.size)) { if (!it) { s.showPhotos = false; y.refresh() } else if (y.mayPhotos) { s.showPhotos = true; y.refresh() } else askPhotos.launch(y.askPhotos) }
}
