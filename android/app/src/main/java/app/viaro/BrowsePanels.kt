package app.viaro

import android.content.Intent
import android.net.Uri
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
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
import androidx.compose.ui.draw.clip
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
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

/** Metres up and down, and what else belongs to it. */
@Composable fun Climb(up: Int, down: Int, more: String = "") = Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(12.dp)) { SignText("up", "$up m"); SignText("down", "$down m"); if (more.isNotEmpty()) Text(more) }

@Composable fun PlaceRow(p: Place, icon: String = p.cls, onClick: () -> Unit) = Row(Modifier.fillMaxWidth().clickable(onClick = onClick).padding(horizontal = 16.dp, vertical = 11.dp), verticalAlignment = Alignment.CenterVertically) {
    Sign(icon, 24.dp, tint = MaterialTheme.colorScheme.onSurfaceVariant); Spacer(Modifier.width(14.dp))
    Column(Modifier.weight(1f)) { Text(p.name.ifEmpty { Words.kind(LocalContext.current, p.cls) }, fontSize = 17.sp, maxLines = 1, overflow = TextOverflow.Ellipsis)
        val sub = listOf(p.city, if (p.about) stringResource(R.string.about_here) else Words.kind(LocalContext.current, p.cls)).filter { it.isNotEmpty() && it != p.name }.joinToString(" · "); if (sub.isNotEmpty()) Text(sub, style = MaterialTheme.typography.bodySmall, maxLines = 1, overflow = TextOverflow.Ellipsis) }
    if (p.metres >= 0) Text(showMetres(p.metres), Modifier.padding(start = 8.dp), style = MaterialTheme.typography.bodyMedium)
}

@Composable fun SearchScreen(app: ViaroApp, centre: () -> Pair<Double, Double>, onClose: () -> Unit, onPlaces: () -> Unit, hint: Int = R.string.search_hint, onRound: (() -> Unit)? = null, onType: () -> Unit = {}, begin: String = "", onPick: (Place) -> Unit) {
    var q by rememberSaveable { mutableStateOf(begin) }; var found by remember { mutableStateOf<List<Place>>(emptyList()) }; var asked by remember { mutableStateOf("") }
    val marks by app.bookmarks.all.collectAsStateWithLifecycle(); val topics by app.bookmarks.topics.collectAsStateWithLifecycle(); val focus = remember { FocusRequester() }; val near = remember { app.locator.fix.value?.let { it.lat to it.lon } ?: centre() }
    LaunchedEffect(Unit) { if (begin.isNotEmpty()) return@LaunchedEffect; delay(80); try { focus.requestFocus() } catch (_: IllegalStateException) {} }
    LaunchedEffect(q) {
        if (q.isBlank()) { found = emptyList(); asked = ""; return@LaunchedEffect }
        delay(90); val text = q  // typing on cancels this
        val all = withContext(Dispatchers.Default) { app.bookmarks.search(text).map { it.place.copy(cls = if (it.home) "home" else "bookmark", metres = metresBetween(near.first, near.second, it.place.lat, it.place.lon)) } +
app.regions.search(text, near.first, near.second) }
        // Places picked before come first, the last one at the top.
        val old = app.settings.recent.filter { r -> all.none { it.near(r) < 40 } && Bookmarks.fits(text, r.name + " " + r.city) }.map { it.copy(metres = metresBetween(near.first, near.second, it.lat, it.lon)) }
        found = (old + all).sortedBy { app.settings.age(it) }
        asked = text
        // A British postcode the map does not have: the open service gets nothing but the postcode.
        if (Online.POSTCODE.matches(text.trim()) && all.none { it.cls == "postcode" && it.name.length > 5 }) { delay(500); val p = withContext(Dispatchers.IO) { try { Online.postcode(text.trim()) } catch (e: Exception) { android.util.Log.w("viaro", "postcode: ${e.message}"); null } }; if (p != null) found = listOf(p.copy(metres = metresBetween(near.first, near.second, p.lat, p.lon))) + found.filter { it.cls != "postcode" } }
    }
    Surface(Modifier.fillMaxSize()) { Column(Modifier.safeDrawingPadding()) {
        OutlinedTextField(q, { q = it; onType() }, Modifier.fillMaxWidth().padding(10.dp).focusRequester(focus), singleLine = true, placeholder = { Text(stringResource(hint)) },
            leadingIcon = { IconButton(onClose) { Icon(Icons.back, stringResource(R.string.close)) } }, trailingIcon = { if (q.isNotEmpty()) IconButton({ q = "" }) { Icon(Icons.close, stringResource(R.string.clear)) } },
            keyboardOptions = KeyboardOptions(imeAction = ImeAction.Search), keyboardActions = KeyboardActions(onSearch = { found.firstOrNull()?.let(onPick) }))
        if (q.isBlank()) {
            @OptIn(ExperimentalLayoutApi::class) FlowRow(Modifier.padding(horizontal = 12.dp), Arrangement.spacedBy(8.dp)) {
                listOf("fuel" to R.string.k_fuel, "parking" to R.string.k_parking, "station" to R.string.k_station, "restaurant" to R.string.k_restaurant, "supermarket" to R.string.k_supermarket, "charging" to R.string.k_charging).forEach { (k, r) -> val t = stringResource(r); AssistChip({ q = t }, { Text(t) }, leadingIcon = { Sign(k, 18.dp) }) }; AssistChip(onPlaces, { Text(stringResource(R.string.my_places)) }, leadingIcon = { Sign("bookmark", 18.dp) }); onRound?.let { AssistChip(it, { Text(stringResource(R.string.round)) }, leadingIcon = { Sign("loop", 18.dp) }) } }
            LazyColumn(Modifier.fillMaxSize()) {
                app.settings.parked?.let { x -> if (hint == R.string.search_hint) item { PlaceRow(x.copy(name = stringResource(R.string.parked), city = whenParked(app.settings.parkedAt), metres = metresBetween(near.first, near.second, x.lat, x.lon)), "car") { onPick(x) } } }
                items(app.settings.recent.take(5)) { p -> PlaceRow(p.copy(metres = metresBetween(near.first, near.second, p.lat, p.lon)), "clock") { onPick(p) } }
                items(app.bookmarks.visible(marks, topics).sortedWith(compareBy({ !it.home }, { app.settings.age(it.place) }))) { b -> PlaceRow(b.place.copy(metres = metresBetween(near.first, near.second, b.place.lat, b.place.lon)), if (b.home) "home" else "bookmark") { onPick(b.place) } }
            }
        } else {
            var far by remember(q) { mutableStateOf<List<Place>?>(null) }; var busy by remember(q) { mutableStateOf(false) }; var failed by remember(q) { mutableStateOf(false) }; val scope = rememberCoroutineScope()
            LazyColumn(Modifier.fillMaxSize()) {
                if (far == null) { if (found.isEmpty() && asked == q) item { Text(stringResource(R.string.nothing_found), Modifier.padding(20.dp)) }; items(found) { p -> PlaceRow(p) { onPick(p) } } }
                else { if (far!!.isEmpty()) item { Text(stringResource(R.string.nothing_found), Modifier.padding(20.dp)) }; items(far!!) { p -> PlaceRow(p.copy(metres = metresBetween(near.first, near.second, p.lat, p.lon)), "world") { onPick(p) } } }
                if (asked == q && far == null) item { Column(Modifier.padding(16.dp)) {
                    OutlinedButton({ busy = true; failed = false; val text = q; scope.launch { val l = withContext(Dispatchers.IO) { try { Online.find(text) } catch (e: Exception) { android.util.Log.w("viaro", "search: ${e.message}"); null } }; busy = false; if (text == q) { if (l == null) failed = true else far = l } } }, enabled = !busy) { Text(stringResource(R.string.search_online)) }
                    Text(stringResource(if (failed) R.string.no_answer else R.string.search_online_text), style = MaterialTheme.typography.bodySmall) } }
            } }
    } }
}

private fun whenParked(at: Long) = android.text.format.DateUtils.formatSameDayTime(at, System.currentTimeMillis(), DateFormat.MEDIUM, DateFormat.SHORT).toString()
private val TOWNS = setOf("city", "town", "village", "suburb", "hamlet", "postcode", "lake")
private val STOPS = setOf("station", "tram", "bus", "ferry")

/** One place: the big button is what one wants most. */
@Composable fun PlacePanel(app: ViaroApp, p: Place, modifier: Modifier = Modifier, onFlag: (Flag) -> Unit) {
    val marks by app.bookmarks.all.collectAsStateWithLifecycle(); val saved = marks.firstOrNull { it.place.near(p) < 15 }; val s = app.session; val c = LocalContext.current; var naming by remember(p) { mutableStateOf(false) }; var moving by remember(p) { mutableStateOf(false) }; var board by remember(p) { mutableStateOf(false) }; val car = p.cls == "parked"
    androidx.activity.compose.BackHandler(board) { board = false }
    val high by produceState<Double?>(null, p) { value = withContext(Dispatchers.IO) { app.relief.height(p.lat, p.lon) } }
    ElevatedCard(modifier) { Column(Modifier.padding(16.dp), Arrangement.spacedBy(8.dp)) {
        Row(verticalAlignment = Alignment.Top) { Column(Modifier.weight(1f)) { Text(if (car) stringResource(R.string.parked) else saved?.place?.name ?: p.name.ifEmpty { Words.kind(c, p.cls) }, style = MaterialTheme.typography.titleLarge, maxLines = 2, overflow = TextOverflow.Ellipsis)
            Text(listOf(if (car) whenParked(app.settings.parkedAt) else p.city, Words.kind(c, p.cls), if (p.metres > 0) showMetres(p.metres) else "").filter { it.isNotEmpty() }.joinToString(" · "), style = MaterialTheme.typography.bodyMedium)
            if (p.about) Text(stringResource(R.string.about_text), style = MaterialTheme.typography.bodySmall) }
            IconButton({ s.browse() }) { Icon(Icons.close, stringResource(R.string.close)) } }
        if (board) { Board(app, p); return@Column }
        high?.let { SignText("peak", stringResource(R.string.height, java.text.NumberFormat.getIntegerInstance().format(it.toInt())), style = MaterialTheme.typography.bodySmall) }
        if (p.hours.isNotEmpty()) SignText("clock", p.hours, style = MaterialTheme.typography.bodySmall, lines = 2)
        val ready = Ways(app, p.lat, p.lon) {}
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
            Button({ if (app.settings.way == 3) s.ride(saved?.place ?: p) else s.plan(listOf(saved?.place ?: p)) }, Modifier.weight(1f).height(54.dp), enabled = ready) { Text(stringResource(listOf(R.string.drive_there, R.string.cycle_there, R.string.walk_there, R.string.ride_there)[app.settings.way]), fontSize = 18.sp) }
            if (!car) FilledTonalIconButton({ if (saved == null) app.bookmarks.add(p) else app.bookmarks.remove(p) }, Modifier.size(54.dp)) { Icon(if (saved != null) Icons.starFull else Icons.star, stringResource(R.string.save), tint = if (saved != null) MaterialTheme.colorScheme.primary else LocalContentColor.current) }
        }
        if (p.cls == "contact") PeopleHere(app, p)
        if (car) TextButton({ app.settings.park(null); s.browse() }) { Text(stringResource(R.string.parked_forget)) }
        else @OptIn(ExperimentalLayoutApi::class) FlowRow { if (p.cls in STOPS) TextButton({ board = true }) { SignText("clock", stringResource(R.string.departures)) }; if (saved != null) TextButton({ moving = true }) { SignText("folder", app.bookmarks.topic(saved)) }; if (saved != null) TextButton({ naming = true }) { Text(stringResource(R.string.rename)) }; if (saved?.home != true) TextButton({ app.bookmarks.setHome(p) }) { Text(stringResource(R.string.set_home)) }
            TextButton({ onFlag(app.flags.set(p.lat, p.lon, false)) }) { SignText("flag", stringResource(R.string.flag)) }; if (app.edits.possible && p.cls != "contact") TextButton({ s.browse(); app.edits.task.value = Task(if (p.cls.isEmpty() || p.cls == "street") "limit" else "data", p.lat, p.lon, name = if (p.cls.isEmpty()) "" else p.name) }) { SignText("pencil", stringResource(R.string.edit)) }; if (p.phone.isNotEmpty()) TextButton({ try { c.startActivity(Intent(Intent.ACTION_DIAL, Uri.parse("tel:" + p.phone.substringBefore(';').trim()))) } catch (_: Exception) {} }) { SignText("phone", stringResource(R.string.call)) }; if (p.cls != "contact" && p.cls !in TOWNS && p.cls !in STOPS && app.settings.showPeople && app.layers.mayPeople) ToContact(app, p) }
    } }
    if (moving && saved != null) AskTopic(app, app.bookmarks.topic(saved), { moving = false }) { app.bookmarks.move(setOf(saved.place), it) }
    if (naming && saved != null) AskName(stringResource(R.string.rename), saved.place.name, { naming = false }) { app.bookmarks.rename(p, it) }
}

/** Car, bicycle or foot. False when the maps lack the paths for that; then it offers to load them. */
@Composable fun Ways(app: ViaroApp, lat: Double, lon: Double, trains: Boolean = true, changed: (Boolean) -> Unit): Boolean {
    val s = app.settings; val maps by app.regions.all.collectAsStateWithLifecycle(); val here = remember(maps, lat, lon) { maps.any { it.paths && Engine.detailed(it.handle, lat, lon) } }
    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) { listOf("car" to R.string.by_car, "bike" to R.string.by_bike, "walk" to R.string.by_foot, "train" to R.string.by_train).take(if (trains) 4 else 3).forEachIndexed { i, (icon, name) -> FilterChip(s.way == i, { if (s.way != i) { s.way = i; changed(i == 0 || i == 3 || here) } }, { Sign(icon, 28.dp, Modifier.padding(horizontal = 0.dp), says = app.getString(name)) }) } }
    if (s.way == 3) { Text(stringResource(R.string.ride_notice), style = MaterialTheme.typography.bodySmall); return true }
    return s.way == 0 || PathsHere(app, lat, lon)
}

/** True when the map there has paths; otherwise it offers to load them. */
@Composable fun PathsHere(app: ViaroApp, lat: Double, lon: Double): Boolean {
    val s = app.settings; val maps by app.regions.all.collectAsStateWithLifecycle(); if (remember(maps, lat, lon) { maps.any { it.paths && Engine.detailed(it.handle, lat, lon) } }) return true
    // Only the map of this place now; the others get their paths with the next update.
    val map = remember(maps, lat, lon) { app.regions.at(lat, lon) }; var asked by remember(map) { mutableIntStateOf(0) }
    val coming by produceState(true, map, asked) { while (true) { value = s.paths && withContext(Dispatchers.IO) { ImportQueue(app).all().any { it.second.id == map?.source?.id } }; delay(2000) } }
    if (map == null) Text(stringResource(R.string.paths_missing), style = MaterialTheme.typography.bodyMedium)
    else if (coming) Text(stringResource(R.string.paths_loading, map.source.name), style = MaterialTheme.typography.bodyMedium)
    else { Text(if (app.raw.has(map.source)) stringResource(R.string.paths_text_kept, map.source.name, android.text.format.Formatter.formatShortFileSize(app, map.size * 4 / 10)) else stringResource(R.string.paths_text, map.source.name, android.text.format.Formatter.formatShortFileSize(app, map.size * 9 / 10), android.text.format.Formatter.formatShortFileSize(app, map.size * 4 / 10)), style = MaterialTheme.typography.bodyMedium)
        FilledTonalButton({ s.paths = true; ImportService.start(app, listOf(map.source)); asked++ }) { Text(stringResource(R.string.paths_load)) } }
    return false
}

@Composable fun PreviewPanel(app: ViaroApp, m: Mode.Preview, modifier: Modifier = Modifier, onStop: (Place?) -> Unit, onAdd: () -> Unit) = ElevatedCard(modifier) { Column(Modifier.padding(16.dp), Arrangement.spacedBy(10.dp)) {
    val s = app.session; val t = m.trip; val draft by s.draft.collectAsStateWithLifecycle()
    val several = m.ways.size > 1 && draft == null  // then the cards say how long and how far
    Row { Column(Modifier.weight(1f)) { Text(if (several) t.targets.last().name else showTime(t.seconds) + "  ·  " + showMetres(t.metres), style = MaterialTheme.typography.headlineSmall, fontWeight = FontWeight.Bold, maxLines = 1, overflow = TextOverflow.Ellipsis)
        Text((if (several) "" else t.targets.last().name + " · ") + stringResource(R.string.arrival, DateFormat.getTimeInstance(DateFormat.SHORT).format(Date(System.currentTimeMillis() + ((t.seconds + t.late) * 1000).toLong()))), maxLines = 1, overflow = TextOverflow.Ellipsis) }
        IconButton({ s.browse() }) { Icon(Icons.close, stringResource(R.string.close)) } }
    if (several) WayCards(m) { s.choose(it) }
    if (t.tour > 0 && t.join > 50) SignText("route", stringResource(R.string.tour_start, showMetres(t.join)))
    // The start button stays in view, however much there is above it.
    Column(Modifier.weight(1f, fill = false).verticalScroll(rememberScrollState()), Arrangement.spacedBy(10.dp)) {
    var stop by remember { mutableStateOf<Place?>(null) }; DisposableEffect(Unit) { onDispose { onStop(null) } }
    m.round?.let { r -> TextButton({ s.round(r.copy(seed = r.seed + 1)) }) { SignText("loop", stringResource(R.string.round_more)) } } ?: StopList(draft ?: t.targets, draft != null, onAdd, { stop = it; onStop(it) }) { s.change(it) }
    if (stop == null) {  // while a stop is being set, the map needs the room
    val troubles by s.troubles.collectAsStateWithLifecycle(); TroubleSummary(s, troubles)
    val pay = t.fees.filter { it.kind < 2 }; if (pay.isNotEmpty()) SignText("coin", pay.map { if (it.kind == 1) it.name else stringResource(R.string.toll) + (if (it.name.isEmpty()) "" else " " + it.name) }.joinToString(" · "), lines = 2)
    for ((kind, sign, text) in listOf(Triple(2, "leaf", R.string.zone_clean), Triple(3, "closed", R.string.zone_permit))) t.fees.filter { it.kind == kind }.takeIf { it.isNotEmpty() }?.let { l -> SignText(sign, stringResource(text, l.take(2).joinToString(" · ") { it.name }), lines = 3) }
    if (t.way != 0 && (t.up > 5 || t.down > 5)) Climb(t.up, t.down)
    val end = t.targets.last(); Ways(app, end.lat, end.lon, t.tour <= 0) { if (!it) s.stopCountdown() else if (m.round != null) s.round(m.round) else if (app.settings.way != 3) s.plan(t.targets) else if (app.settings.transitKnown) s.ride(end) else s.show(end) }
    if (m.countdown == null && t.way == 0) Avoid(app.settings, true) { if (m.round != null) s.round(m.round) else s.plan(t.targets) }
    } }
    Button({ s.start() }, Modifier.fillMaxWidth().height(58.dp), enabled = draft == null) { Text(stringResource(R.string.start) + (m.countdown?.let { "  ($it)" } ?: ""), fontSize = 20.sp) }
    m.countdown?.let { LinearProgressIndicator({ it / Session.COUNTDOWN.toFloat() }, Modifier.fillMaxWidth()) }
} }

/** The ways to choose between, side by side; the grey ones on the map can be touched too. */
@Composable private fun WayCards(m: Mode.Preview, onPick: (Trip) -> Unit) = Row(Modifier.fillMaxWidth().height(IntrinsicSize.Min), Arrangement.spacedBy(8.dp)) { for (t in m.ways) { val on = t === m.trip
    OutlinedCard({ onPick(t) }, Modifier.weight(1f).fillMaxHeight(), colors = CardDefaults.outlinedCardColors(containerColor = if (on) MaterialTheme.colorScheme.primaryContainer else MaterialTheme.colorScheme.surface), border = androidx.compose.foundation.BorderStroke(if (on) 2.dp else 1.dp, if (on) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.outlineVariant)) {
        Column(Modifier.padding(horizontal = 10.dp, vertical = 8.dp)) { Text(showTime(t.seconds + t.late), fontSize = 17.sp, fontWeight = FontWeight.Bold, maxLines = 1); Text(showMetres(t.metres), style = MaterialTheme.typography.bodySmall, maxLines = 1)
            t.mark(m.ways).let { if (it.isNotEmpty()) Text(it, style = MaterialTheme.typography.bodySmall, maxLines = 1, overflow = TextOverflow.Ellipsis) }; if (t.way != 0 && t.up > 5) SignText("up", "${t.up} m", style = MaterialTheme.typography.bodySmall) } } } }

/** [flat]: in one row that can be pushed aside, where room is short. */
@OptIn(ExperimentalLayoutApi::class) @Composable fun Avoid(s: Settings, flat: Boolean = false, changed: () -> Unit) = if (flat) Row(Modifier.horizontalScroll(rememberScrollState()), Arrangement.spacedBy(8.dp)) { AvoidChips(s, changed) } else FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) { AvoidChips(s, changed) }
@Composable private fun AvoidChips(s: Settings, changed: () -> Unit) {
    FilterChip(s.noMotorway, { s.noMotorway = !s.noMotorway; changed() }, { Text(stringResource(R.string.no_motorway)) }); FilterChip(s.noToll, { s.noToll = !s.noToll; changed() }, { Text(stringResource(R.string.no_toll)) })
    FilterChip(s.noFerry, { s.noFerry = !s.noFerry; changed() }, { Text(stringResource(R.string.no_ferry)) }); FilterChip(s.noUnpaved, { s.noUnpaved = !s.noUnpaved; changed() }, { Text(stringResource(R.string.no_unpaved)) })
}

/** Photos taken at one place; a touch opens one in the gallery. */
@Composable fun PhotoPanel(app: ViaroApp, l: List<Photo>, modifier: Modifier = Modifier, onClose: () -> Unit) {
    val c = LocalContext.current; val day = remember { DateFormat.getDateInstance(DateFormat.MEDIUM) }; val px = with(androidx.compose.ui.platform.LocalDensity.current) { 120.dp.roundToPx() }
    ElevatedCard(modifier) { Column(Modifier.padding(16.dp), Arrangement.spacedBy(10.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically) { SignText("camera", androidx.compose.ui.res.pluralStringResource(R.plurals.photos_here, l.size, l.size), Modifier.weight(1f), MaterialTheme.typography.titleLarge, size = 24.dp); IconButton(onClose) { Icon(Icons.close, stringResource(R.string.close)) } }
        androidx.compose.foundation.lazy.LazyRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) { items(l, { it.id }) { p ->
            val pic by produceState<androidx.compose.ui.graphics.ImageBitmap?>(null, p.id) { value = withContext(Dispatchers.IO) { app.layers.small(p, px)?.let { it.asImageBitmap() } } }
            Column(Modifier.width(120.dp).clickable { try { c.startActivity(Intent(Intent.ACTION_VIEW).setDataAndType(p.uri, "image/*").addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)) } catch (_: Exception) {} }) {
                Box(Modifier.size(120.dp).background(MaterialTheme.colorScheme.surfaceContainerHighest, androidx.compose.foundation.shape.RoundedCornerShape(10.dp)), Alignment.Center) { val b = pic; if (b == null) Sign("camera") else androidx.compose.foundation.Image(b, day.format(Date(p.time)), Modifier.fillMaxSize().clip(androidx.compose.foundation.shape.RoundedCornerShape(10.dp)), contentScale = androidx.compose.ui.layout.ContentScale.Crop) }
                Text(day.format(Date(p.time)), style = MaterialTheme.typography.bodySmall, maxLines = 1) } } }
        l.firstOrNull()?.let { p -> val name = stringResource(R.string.photo_of, day.format(Date(p.time))); OutlinedButton({ onClose(); app.session.show(Place(name, p.lat, p.lon)) }) { Text(stringResource(R.string.photo_place)) } }
    } }
}
