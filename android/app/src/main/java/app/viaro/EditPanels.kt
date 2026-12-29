package app.viaro

import android.content.Intent
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.io.IOException

@Composable fun SignIn(app: ViaroApp) { val c = LocalContext.current
    Button({ try { c.startActivity(Intent(Intent.ACTION_VIEW, app.edits.signIn())) } catch (_: android.content.ActivityNotFoundException) { app.session.message.value = R.string.osm_no_browser } }) { Text(stringResource(R.string.osm_sign_in)) } }

/** Where the user is: what the server has there. */
private class Found(val task: Task, val all: List<Thing>)
/** A correction ready to be looked at. */
private class Ready(val old: Thing?, val tags: Map<String, String>, val comment: String, val span: Span? = null, val value: String = "")

/** Corrects one thing on OpenStreetMap. [onMark]: the line to show on the map; [onClose] gets a flag when the user would rather write a note. */
@Composable fun EditPanel(app: ViaroApp, t: Task, modifier: Modifier, onTouch: () -> Unit, onMark: (List<DoubleArray>) -> Unit, onClose: (Flag?) -> Unit) {
    val user by app.edits.user.collectAsStateWithLifecycle(); val c = LocalContext.current; val scope = rememberCoroutineScope(); val res = androidx.compose.ui.platform.LocalResources.current
    var found by remember { mutableStateOf<Found?>(null) }; var failed by remember { mutableStateOf(false) }; var again by remember { mutableIntStateOf(0) }
    var pick by remember { mutableStateOf<Thing?>(null) }; var ready by remember { mutableStateOf<Ready?>(null) }; var said by remember { mutableStateOf("") }; var busy by remember { mutableStateOf(false) }; var sent by remember { mutableLongStateOf(0L) }; var unsure by remember { mutableLongStateOf(0L) }
    val road = t.what == "limit" || t.what == "name"; val part = t.what == "limit" && t.span
    var more by remember(found) { mutableStateOf<List<Thing>>(emptyList()) }; val looked = remember(found) { ArrayList<Spot>() }; var span by remember { mutableStateOf<Span?>(null) }; var spanSaid by remember { mutableIntStateOf(0) }; var finding by remember { mutableStateOf(false) }
    LaunchedEffect(found, part, t.a, t.b, again) { span = null; spanSaid = 0; val f = found; val a = t.a; val b = t.b; if (f == null || !part || a == null || b == null || sent > 0) return@LaunchedEffect
        if (metresBetween(a.lat, a.lon, b.lat, b.lon) > 3000) { spanSaid = R.string.edit_far; return@LaunchedEffect }
        finding = true; try { delay(200); more = (more + withContext(Dispatchers.IO) { app.edits.between(a, b, looked) }).distinctBy { it.type to it.id }; span = withContext(Dispatchers.Default) { Cut.span((more + f.all).distinctBy { it.type to it.id }, a, b) }; if (span == null) spanSaid = R.string.edit_no_way }
        catch (e: IOException) { android.util.Log.w("viaro", "osm: ${e.message}"); spanSaid = R.string.edit_no_net } finally { finding = false } }
    val scroll = rememberScrollState(); LaunchedEffect(said, busy) { if (said.isNotEmpty() || busy) scroll.animateScrollTo(0) }  // never a message out of sight
    DisposableEffect(Unit) { onDispose { onMark(emptyList()) } }
    LaunchedEffect(t.lat, t.lon, road, user.isEmpty(), again) {
        if (user.isEmpty() || sent > 0) return@LaunchedEffect
        failed = false; val o = found?.task; val near = o != null && again == 0 && metresBetween(o.lat, o.lon, t.lat, t.lon) < 80 && (!road || o.what == "limit" || o.what == "name")
        if (!near) { found = null; pick = null; delay(250); try { found = Found(t, withContext(Dispatchers.IO) { app.edits.around(t) }) } catch (e: IOException) { android.util.Log.w("viaro", "osm: ${e.message}"); failed = true } }
        again = 0
    }
    // What can be meant, the most likely first.
    val choices = remember(found, t) { val l = found?.all.orEmpty(); if (road) l.filter { it.road }.map { it to it.away(t.lat, t.lon, t.heading) }.filter { it.second < 60 }.sortedBy { it.second }.take(5).map { it.first }
        else l.filter { it.main != null && (it.type == "node" || it.closed) }.map { it to it.away(t.lat, t.lon) }.filter { it.second < 80 && (it.first.name.isNotEmpty() || it.second < 25) }.sortedBy { (x, m) -> if (t.name.isNotEmpty() && x.name == t.name) m - 1000 else m }.take(6).map { it.first } }
    LaunchedEffect(choices, t.what) { pick = if (t.what == "new") null else choices.firstOrNull() }
    LaunchedEffect(pick, road, part, span) { if (sent == 0L) onMark(if (part) span?.line.orEmpty() else pick?.takeIf { road }?.line.orEmpty()) }
    fun note(text: String = "") { val f = app.flags.all.value.firstOrNull { it.id == t.flag } ?: app.flags.set(t.a?.lat ?: t.lat, t.a?.lon ?: t.lon, false); app.flags.change(f.id) { it.copy(text = it.text.ifEmpty { text }, kind = it.kind.ifEmpty { if (t.what == "limit") "limit" else if (t.what == "name") "road" else "place" }) }; onClose(app.flags.all.value.firstOrNull { it.id == f.id }) }
    ElevatedCard(modifier) { Column(Modifier.heightIn(max = 480.dp).verticalScroll(scroll).padding(14.dp), Arrangement.spacedBy(8.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically) { SignText("pencil", stringResource(R.string.edit), Modifier.weight(1f), MaterialTheme.typography.titleMedium); IconButton({ onClose(null) }) { Icon(Icons.close, stringResource(R.string.close)) } }
        if (sent > 0) { SignText("check", stringResource(R.string.edit_sent), lines = 4); OutlinedButton({ try { c.startActivity(Intent(Intent.ACTION_VIEW, app.edits.page(sent))) } catch (_: Exception) {} }) { Text(stringResource(R.string.edit_show)) }; val mine by app.edits.mine.collectAsStateWithLifecycle(); mine.firstOrNull { it.set == sent }?.let { Watch(app, it) }; return@Column }
        if (user.isEmpty()) { Text(stringResource(R.string.osm_text)); SignIn(app); TextButton({ note() }) { Text(stringResource(R.string.edit_note)) }; return@Column }
        Row(Modifier.horizontalScroll(rememberScrollState()), Arrangement.spacedBy(8.dp)) { listOf("limit" to R.string.edit_limit, "name" to R.string.edit_name, "data" to R.string.edit_data, "new" to R.string.edit_new).forEach { (k, r) -> FilterChip(t.what == k, { onTouch(); said = ""; unsure = 0; app.edits.task.value = t.copy(what = k) }, { Text(stringResource(r)) }) } }
        if (busy) LinearProgressIndicator(Modifier.fillMaxWidth())
        if (said.isNotEmpty()) Text(said, color = MaterialTheme.colorScheme.error)
        if (failed) { Text(stringResource(R.string.edit_no_net)); OutlinedButton({ again++ }) { Text(stringResource(R.string.retry)) }; return@Column }
        val f = found; if (f == null) { Text(stringResource(R.string.edit_loading)); LinearProgressIndicator(Modifier.fillMaxWidth()); return@Column }
        if (t.what == "limit") Row(Modifier.horizontalScroll(rememberScrollState()), Arrangement.spacedBy(8.dp)) { FilterChip(!t.span, { onTouch(); said = ""; app.edits.task.value = t.copy(span = false) }, { Text(stringResource(R.string.edit_whole)) })
            FilterChip(t.span, { onTouch(); said = ""; app.edits.task.value = t.copy(span = true, a = t.a ?: if (t.redo > 0) null else Spot(t.lat, t.lon)) }, { Text(stringResource(R.string.edit_from_to)) }) }
        if (t.what == "limit" && t.redo > 0) Text(stringResource(R.string.edit_redo), style = MaterialTheme.typography.bodySmall)
        if (part) { PartLimit(t, span, finding, spanSaid, Edits.miles(f.all), { onTouch(); said = ""; app.edits.task.value = it }, { again++ }, ::note) { onTouch(); said = ""; ready = it }; return@Column }
        Text(stringResource(if (road) R.string.edit_touch_road else if (t.what == "data") R.string.edit_touch_data else R.string.edit_touch_place), style = MaterialTheme.typography.bodySmall)
        val x = pick
        if (t.what != "new") {
            if (x == null) { Text(stringResource(if (road) R.string.edit_no_road else R.string.edit_no_place)); return@Column }
            if (choices.size > 1) Row(Modifier.horizontalScroll(rememberScrollState()), Arrangement.spacedBy(8.dp)) { choices.forEach { o -> FilterChip(o === x, { onTouch(); pick = o; said = "" }, { Text(label(o)) }) } }
            else Text(label(x), style = MaterialTheme.typography.titleMedium)
        }
        val change: (Ready) -> Unit = { onTouch(); said = ""; ready = it }
        key(t.what, x?.id, x?.version) { when (t.what) { "limit" -> Limit(x!!, Edits.miles(f.all), { note() }, change); "name" -> RoadName(x!!, { note() }, change); "data" -> Data(x!!, change); else -> New(f.all, t, change) } }
    } }
    ready?.let { r -> var words by remember(r) { mutableStateOf(r.comment) }; val lines = r.span?.let { s -> s.parts.map { it.way.tags["maxspeed"].orEmpty() }.distinct().filter { it != r.value }.map { Triple("maxspeed", it, r.value) } } ?: Edits.diff(r.old?.tags.orEmpty(), r.tags)
        AlertDialog({ ready = null }, title = { Text(stringResource(R.string.edit_check_title)) }, dismissButton = { TextButton({ ready = null }) { Text(stringResource(R.string.cancel)) } },
            text = { Column(Modifier.verticalScroll(rememberScrollState()), Arrangement.spacedBy(8.dp)) {
                lines.forEach { (k, a, b) -> Column { Text(k, style = MaterialTheme.typography.bodySmall); Text(listOf(a.ifEmpty { "–" }, b.ifEmpty { "–" }).joinToString("  →  "), fontWeight = FontWeight.Bold) } }
                r.span?.let { Text(stringResource(R.string.edit_cut, showMetres(it.metres)), style = MaterialTheme.typography.bodyMedium) }
                Text(stringResource(R.string.edit_check_text, user), style = MaterialTheme.typography.bodyMedium)
                if (app.bookmarks.all.value.any { it.home && metresBetween(it.place.lat, it.place.lon, t.lat, t.lon) < 500 }) Text(stringResource(R.string.flag_home), color = MaterialTheme.colorScheme.error)
                OutlinedTextField(words, { onTouch(); words = it.take(250) }, Modifier.fillMaxWidth(), label = { Text(stringResource(R.string.edit_comment)) }) } },
            confirmButton = { Button({ onTouch(); ready = null; busy = true; said = ""; scope.launch { try { withContext(NonCancellable) {
                val n = withContext(Dispatchers.IO) { app.edits.send(r.span?.let { Change.Stretch(it, r.value) } ?: Change.One(r.old, r.tags, t.lat, t.lon), words.trim(), unsure) }; unsure = 0
                val at = r.old?.let { Cut.point(it, (it.line.size - 1) / 2.0) } ?: r.span?.line?.let { it[it.size / 2] } ?: doubleArrayOf(t.lat, t.lon)
                app.edits.add(Mine(n, System.currentTimeMillis(), if (t.what == "new") "data" else t.what, at[0], at[1], if (r.span != null) t.a else null, if (r.span != null) t.b else null, words.trim(), road)); if (t.redo > 0 && t.redo != n) app.edits.change(t.redo) { it.copy(watch = false) }; sent = n; onMark(emptyList()); if (t.flag > 0) app.flags.change(t.flag) { it.copy(edit = n) } } }
                catch (e: IOException) { android.util.Log.w("viaro", "osm: ${e.message}"); when (e) { is Edits.Unsure -> { unsure = e.set; said = res.getString(R.string.edit_unsure) }; is Edits.Changed -> { said = res.getString(R.string.edit_changed); again++ }
                    is Cut.Tangled -> said = res.getString(R.string.edit_tangled); is Edits.Refused -> said = res.getString(R.string.edit_refused, e.message); is Edits.SignedOut -> {}; else -> said = res.getString(R.string.edit_failed) } }
                finally { busy = false } } }, enabled = words.isNotBlank() && !busy) { Text(stringResource(R.string.flag_send_now)) } }) }
}

@Composable private fun label(x: Thing) = listOf(x.name, x.tags["ref"].orEmpty()).filter { it.isNotEmpty() }.joinToString(" · ").ifEmpty { (x.main?.second ?: x.tags["highway"]).orEmpty().replace('_', ' ') + ", " + stringResource(R.string.edit_unnamed) } + if (x.road) " · " + showMetres(x.metres.coerceAtLeast(10.0)) else ""

/** The number as on the sign. */
@Composable private fun Limit(x: Thing, miles: Boolean, onNote: () -> Unit, onReady: (Ready) -> Unit) {
    val old = x.tags["maxspeed"]
    if (Edits.limit(x.tags, "50") == null) { Text(stringResource(R.string.edit_complex)); Button(onNote) { Text(stringResource(R.string.edit_note)) }; return }
    Text(stringResource(R.string.edit_now, old ?: stringResource(R.string.edit_none)))
    Numbers(miles, { it == old }) { v -> onReady(Ready(x, Edits.limit(x.tags, v)!!, "Speed limit ${old ?: "missing"} -> $v on ${roadName(x)}, seen on the sign")) }
    Text(stringResource(R.string.edit_stretch, showMetres(x.metres)), style = MaterialTheme.typography.bodyMedium)
}
private fun roadName(x: Thing) = x.name.ifEmpty { x.tags["ref"] ?: "a road" }

/** A limit from here to there: begin and end are touched on the map. Without an end only a note can be sent. */
@Composable private fun PartLimit(t: Task, span: Span?, finding: Boolean, said: Int, miles: Boolean, onSet: (Task) -> Unit, onAgain: () -> Unit, onNote: (String) -> Unit, onReady: (Ready) -> Unit) {
    if (t.a == null) { Text(stringResource(R.string.edit_begin)); return }
    if (t.b == null) { Text(stringResource(R.string.edit_end)); Text(stringResource(R.string.edit_end_unknown), style = MaterialTheme.typography.bodySmall) }
    else if (finding) { Text(stringResource(R.string.edit_loading)); LinearProgressIndicator(Modifier.fillMaxWidth()) }
    else if (said != 0) { Text(stringResource(said), color = MaterialTheme.colorScheme.error); if (said == R.string.edit_no_net) OutlinedButton(onAgain) { Text(stringResource(R.string.retry)) } }
    else if (span != null) { Text(stringResource(R.string.edit_part_now, showMetres(span.metres), span.parts.map { it.way.tags["maxspeed"] ?: stringResource(R.string.edit_none) }.distinct().joinToString()), style = MaterialTheme.typography.titleMedium); Text(stringResource(R.string.edit_move_end), style = MaterialTheme.typography.bodySmall) }
    if (span != null && span.parts.any { Edits.limit(it.way.tags, "50") == null }) { Text(stringResource(R.string.edit_complex)); Button({ onNote("") }) { Text(stringResource(R.string.edit_note)) } }
    else if (span != null || t.b == null) Numbers(miles, { v -> span != null && span.parts.all { it.way.tags["maxspeed"] == v } }) { v ->
        if (span == null) onNote("Speed limit $v begins here" + (if (t.heading >= 0 && t.a == Spot(t.lat, t.lon)) " (driving ${listOf("north", "north-east", "east", "south-east", "south", "south-west", "west", "north-west")[Math.round(t.heading / 45).toInt() % 8]})" else "") + ". I have not seen where it ends.")
        else onReady(Ready(null, emptyMap(), "Speed limit ${span.parts.map { it.way.tags["maxspeed"] ?: "missing" }.distinct().filter { it != v }.joinToString("/")} -> $v on ${span.parts.map { roadName(it.way) }.distinct().take(3).joinToString()}, ${Math.round(span.metres)} m, seen on the signs", span, v)) }
    TextButton({ onSet(t.copy(a = null, b = null)) }) { Text(stringResource(R.string.edit_again)) }
}

@Composable private fun Numbers(miles: Boolean, now: (String) -> Boolean, onPick: (String) -> Unit) {
    @OptIn(ExperimentalLayoutApi::class) FlowRow(horizontalArrangement = Arrangement.spacedBy(9.dp), verticalArrangement = Arrangement.spacedBy(9.dp)) {
        (if (miles) (5..80 step 5) else (10..130 step 10)).forEach { n -> val v = if (miles) "$n mph" else "$n"; val same = now(v)
            Box(Modifier.size(52.dp).background(if (same) Color(0xFFDDDDDD) else Color.White, CircleShape).border(5.dp, if (same) Color(0xFF9E9E9E) else Color(0xFFD50000), CircleShape).clickable(!same) { onPick(v) }, Alignment.Center) { Text("$n", color = Color.Black, fontSize = 17.sp, fontWeight = FontWeight.Bold) } } }
}
/** A name belongs to the whole line. */
@Composable private fun Stretch(x: Thing, onNote: () -> Unit) { Text(stringResource(R.string.edit_stretch, showMetres(x.metres)), style = MaterialTheme.typography.bodyMedium); TextButton(onNote) { Text(stringResource(R.string.edit_part)) } }

@Composable private fun RoadName(x: Thing, onNote: () -> Unit, onReady: (Ready) -> Unit) {
    var name by remember { mutableStateOf(x.name) }
    OutlinedTextField(name, { name = it.take(250) }, Modifier.fillMaxWidth(), label = { Text(stringResource(R.string.edit_field_name)) }, singleLine = true); Stretch(x, onNote)
    Button({ onReady(Ready(x, Edits.rename(x.tags, name.trim()), "Road name ${x.name.ifEmpty { "missing" }} -> ${name.trim()}, seen on the sign")) }, Modifier.fillMaxWidth(), enabled = name.isNotBlank() && name.trim() != x.name) { Text(stringResource(R.string.edit_check)) }
}

@Composable private fun Data(x: Thing, onReady: (Ready) -> Unit) {
    val named = x.name.isNotEmpty(); var name by remember { mutableStateOf(x.name) }; val more = rememberMore(x.tags)
    OutlinedTextField(name, { name = it.take(250) }, Modifier.fillMaxWidth(), label = { Text(stringResource(R.string.edit_field_name)) }, singleLine = true); More(more)
    val tags = more.on(if (name.trim() == x.name) x.tags else Edits.rename(x.tags, name.trim()))
    Button({ onReady(Ready(x, tags, "Updated ${Edits.diff(x.tags, tags).joinToString { it.first }} of ${name.trim().ifEmpty { x.main!!.second }}, seen there")) }, Modifier.fillMaxWidth(), enabled = tags != x.tags && (!named || name.isNotBlank()) && more.ok()) { Text(stringResource(R.string.edit_check)) }
}

@Composable private fun New(all: List<Thing>, t: Task, onReady: (Ready) -> Unit) {
    val c = LocalContext.current; var kind by remember { mutableStateOf<Edits.New?>(null) }; var name by remember { mutableStateOf("") }; val more = rememberMore(emptyMap()); val k = kind
    @OptIn(ExperimentalLayoutApi::class) FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) { (if (k == null) Edits.NEW else listOf(k)).forEach { n -> FilterChip(n === k, { kind = if (n === k) null else n }, { Text(Words.kind(c, n.cls)) }, leadingIcon = { Sign(n.cls, 18.dp) }) } }
    if (k == null) return
    val there = all.filter { o -> val m = o.away(t.lat, t.lon); o.tags[k.key] == k.value && m < 60 || name.isNotBlank() && o.main != null && o.name.equals(name.trim(), true) && m < 200 }
    if (there.isNotEmpty()) Text(stringResource(R.string.edit_near, there.take(3).map { o -> label(o) + " (" + showMetres(o.away(t.lat, t.lon)) + ")" }.joinToString()), color = MaterialTheme.colorScheme.error)
    if (k.named) { OutlinedTextField(name, { name = it.take(250) }, Modifier.fillMaxWidth(), label = { Text(stringResource(R.string.edit_field_name)) }, singleLine = true); More(more) }
    Button({ onReady(Ready(null, if (k.named) more.on(mapOf(k.key to k.value, "name" to name.trim())) else mapOf(k.key to k.value), "Added ${k.value.replace('_', ' ')}${if (k.named) " ${name.trim()}" else ""}, seen there")) }, Modifier.fillMaxWidth(), enabled = !k.named || name.isNotBlank() && more.ok()) { Text(stringResource(R.string.edit_check)) }
}

/** Opening hours, phone, website. What was there before in an unusual form may stay so. */
private class Extra(private val old: Map<String, String>) { private val keys = listOf("opening_hours", "phone", "website").map { Edits.key(old, it) }; val v = keys.map { mutableStateOf(old[it].orEmpty()) }
    fun same(i: Int) = v[i].value.trim() == old[keys[i]].orEmpty()
    fun ok(i: Int) = same(i) || when (i) { 0 -> Edits.hoursOk(v[0].value); 1 -> Edits.phoneOk(v[1].value); else -> Edits.webOk(Edits.web(v[2].value)) }
    fun ok() = v.indices.all { ok(it) }
    fun on(t: Map<String, String>) = v.indices.fold(t) { a, i -> if (same(i)) a else Edits.put(a, keys[i], if (i == 2) Edits.web(v[i].value) else v[i].value) } }
@Composable private fun rememberMore(t: Map<String, String>) = remember { Extra(t) }
@Composable private fun More(e: Extra) = listOf(R.string.edit_field_hours to R.string.edit_hours_help, R.string.edit_field_phone to R.string.edit_phone_help, R.string.edit_field_web to R.string.edit_web_help).forEachIndexed { i, (r, h) ->
    OutlinedTextField(e.v[i].value, { e.v[i].value = it.take(250) }, Modifier.fillMaxWidth(), label = { Text(stringResource(r)) }, singleLine = true, isError = !e.ok(i), supportingText = if (e.ok(i)) null else ({ Text(stringResource(h)) })) }
