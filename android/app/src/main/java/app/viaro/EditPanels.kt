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
/** What is typed into a form, for the button below it. */
private class Form { var ok by mutableStateOf(false); var make: () -> Ready? = { null }; fun set(yes: Boolean, how: () -> Ready) { ok = yes; make = how } }
/** A correction ready to be looked at. */
private class Ready(val old: Thing?, val tags: Map<String, String>, val comment: String, val span: Span? = null)

/** Corrects one thing on OpenStreetMap, one question at a time; the map shows what is meant all the while. [onClose] gets a flag when the user would rather write a note. */
@Composable fun EditPanel(app: ViaroApp, t: Task, modifier: Modifier, onTouch: () -> Unit, onMark: (Mark) -> Unit, onClose: (Flag?) -> Unit) {
    val user by app.edits.user.collectAsStateWithLifecycle(); val c = LocalContext.current; val scope = rememberCoroutineScope(); val res = androidx.compose.ui.platform.LocalResources.current; val flags by app.flags.all.collectAsStateWithLifecycle()
    var found by remember { mutableStateOf<Found?>(null) }; var failed by remember { mutableStateOf(false) }; var again by remember { mutableIntStateOf(0) }
    var pick by remember { mutableStateOf<Thing?>(null) }; var draft by remember(t.what) { mutableStateOf<Ready?>(null) }; var said by remember { mutableStateOf("") }; var busy by remember { mutableStateOf(false) }; var unsure by remember { mutableLongStateOf(0L) }
    val limit = t.what == "limit"; val road = limit || t.what == "name"; val origin = remember { Spot(t.lat, t.lon) }; val linked = flags.firstOrNull { it.id == t.flag }
    // Begun on the map or from an older correction: the nearest flag is the one meant.
    val flag = linked ?: remember(flags, origin) { flags.map { it to metresBetween(it.lat, it.lon, origin.lat, origin.lon) }.filter { it.second < 500 }.minByOrNull { it.second }?.first }; val a = t.a; val b = t.b
    fun go(x: Task) { onTouch(); said = ""; app.edits.task.value = x }
    LaunchedEffect(t.lat, t.lon, road, user.isEmpty(), again) {
        if (user.isEmpty() || t.sent > 0) return@LaunchedEffect
        failed = false; val o = found?.task; val near = o != null && again == 0 && metresBetween(o.lat, o.lon, t.lat, t.lon) < 80 && (!road || o.what == "limit" || o.what == "name")
        if (!near) { found = null; pick = null; delay(250); try { found = Found(t, withContext(Dispatchers.IO) { app.edits.around(t) }) } catch (e: IOException) { android.util.Log.w("viaro", "osm: ${e.message}"); failed = true } }
        again = 0
    }
    // A limit: the roads around begin and end, and the stretch between them.
    var more by remember(found) { mutableStateOf<List<Thing>>(emptyList()) }; val looked = remember(found) { ArrayList<Spot>().apply { found?.let { add(Spot(it.task.lat, it.task.lon)) } } }; val all = remember(found, more) { (more + found?.all.orEmpty()).distinctBy { it.type to it.id } }
    var span by remember { mutableStateOf<Span?>(null) }; var wrong by remember { mutableIntStateOf(0) }; var finding by remember { mutableStateOf(false) }; var retry by remember { mutableIntStateOf(0) }
    LaunchedEffect(found, limit, a, b, t.step, retry) { if (found == null || !limit || a == null || t.step !in 1..2 && span != null || t.sent > 0) return@LaunchedEffect
        val to = if (t.step == 1) null else b; if (to == null) span = null; wrong = 0; if (to != null && metresBetween(a.lat, a.lon, to.lat, to.lon) > 3000) { span = null; wrong = R.string.edit_far; return@LaunchedEffect }
        finding = true; try { delay(150); more = (more + withContext(Dispatchers.IO) { app.edits.between(a, to ?: a, looked) }).distinctBy { it.type to it.id }; val l = (more + found!!.all).distinctBy { it.type to it.id }
            if (to != null) { span = withContext(Dispatchers.Default) { Cut.span(l, a, to) }; if (span == null) wrong = R.string.edit_no_way } else if (Cut.snap(l, a) == null) wrong = R.string.edit_no_road }
        catch (e: IOException) { android.util.Log.w("viaro", "osm: ${e.message}"); span = null; wrong = R.string.edit_no_net } finally { finding = false } }
    // What can be meant, the most likely first.
    val at = if (limit && a != null) a else Spot(t.lat, t.lon); val heading = if (at == origin) t.heading else -1.0
    val choices = remember(all, t.what, at, heading) { if (road) all.filter { it.road }.map { it to it.away(at.lat, at.lon, heading) }.filter { it.second < 60 }.sortedBy { it.second }.take(5).map { it.first }
        else all.filter { it.main != null && (it.type == "node" || it.closed) }.map { it to it.away(t.lat, t.lon) }.filter { it.second < 80 && (it.first.name.isNotEmpty() || it.second < 25) }.sortedBy { (x, m) -> if (t.name.isNotEmpty() && x.name == t.name) m - 1000 else m }.take(6).map { it.first } }
    LaunchedEffect(choices, t.what) { if (t.sent == 0L) pick = if (t.what == "new") null else choices.firstOrNull() }
    LaunchedEffect(t.what, t.value, a, b, t.whole, draft) { unsure = 0 }

    // ---- the map
    val here = remember(all, a) { a?.let { Cut.snap(all, it) ?: it } }; val there = remember(all, b) { b?.let { Cut.snap(all, it) ?: it } }
    val part = limit && !(t.whole && t.step == 3); val line = if (!road) emptyList() else if (part && t.step >= 2) span?.line.orEmpty() else pick?.line.orEmpty()
    val words = Triple(stringResource(R.string.edit_your_flag), stringResource(R.string.edit_pin_begin), stringResource(R.string.edit_pin_end)); val entered = remember(t.step, t.what) { listOfNotNull(a ?: Spot(t.lat, t.lon), b?.takeIf { t.step == 2 }) }
    val ends = if (!part || t.step == 0) emptyList() else { val s = span?.takeIf { t.step >= 2 }?.line; val x = s?.first()?.let { Spot(it[0], it[1]) } ?: here; val y = s?.last()?.let { Spot(it[0], it[1]) } ?: there; listOfNotNull(x?.let { Pin("begin", it.lat, it.lon, words.second) }, y?.takeIf { t.step >= 2 }?.let { Pin("end", it.lat, it.lon, words.third) }) }
    val mark = Mark(line, listOfNotNull(flag?.let { Pin("flag", it.lat, it.lon, words.first) }) + ends + (if (road) emptyList() else listOf((if (t.what == "data") pick?.line?.first() else null).let { Pin("place", it?.get(0) ?: t.lat, it?.get(1) ?: t.lon) })), if (limit && t.step >= 2) t.value else "", limit && t.step < 2, flag?.way.orEmpty().map { doubleArrayOf(it.lat, it.lon) },
        when { t.step == t.last && line.size > 1 -> line.map { Spot(it[0], it[1]) } + listOfNotNull(flag?.takeIf { f -> line.any { metresBetween(it[0], it[1], f.lat, f.lon) < 1000 } }?.let { Spot(it.lat, it.lon) }); else -> entered + listOfNotNull(flag?.takeIf { f -> entered.all { metresBetween(it.lat, it.lon, f.lat, f.lon) in 15.0..1500.0 } }?.let { Spot(it.lat, it.lon) }) }, if (limit && t.step == 2) 16.2 else 17.0)
    val show = remember(line, pick, a, b, t, flag, here, there, span, words) { mark }; LaunchedEffect(show) { onMark(show) }
    DisposableEffect(Unit) { onDispose { onMark(Mark()) } }

    fun note(text: String = "") { val p = if (limit && a != null) here ?: a else Spot(t.lat, t.lon); val f = linked ?: app.flags.set(p.lat, p.lon, false)
        app.flags.change(f.id) { it.copy(lat = p.lat, lon = p.lon, text = it.text.ifEmpty { text }, kind = it.kind.ifEmpty { if (limit) "limit" else if (t.what == "name") "road" else "place" }) }; onClose(app.flags.all.value.firstOrNull { it.id == f.id }) }
    fun unknown() = note("Speed limit ${t.value} begins here" + (if (t.heading >= 0 && a != null && metresBetween(a.lat, a.lon, origin.lat, origin.lon) < 30) " (driving ${listOf("north", "north-east", "east", "south-east", "south", "south-west", "west", "north-west")[Math.round(t.heading / 45).toInt() % 8]})" else "") + ". I have not seen where it ends.")
    // The correction as it would be sent.
    val x = pick; val parts = if (t.whole) listOfNotNull(x) else span?.parts?.map { it.way }.orEmpty(); val metres = if (t.whole) x?.metres ?: 0.0 else span?.metres ?: 0.0; val olds = parts.map { it.tags["maxspeed"].orEmpty() }.distinct()
    val complex = parts.any { Edits.limit(it.tags, "50") == null }; val same = olds == listOf(t.value)
    val ready = if (!limit) draft else if (parts.isEmpty() || complex || same) null else { val text = "Speed limit ${olds.filter { it != t.value }.joinToString("/") { it.ifEmpty { "missing" } }} -> ${t.value} on ${parts.map(::roadName).distinct().take(3).joinToString()}, ${Math.round(metres)} m, seen on the signs"
        if (t.whole) Ready(x, Edits.limit(x!!.tags, t.value)!!, text) else Ready(null, emptyMap(), text, span) }
    var comment by remember(ready?.comment) { mutableStateOf(ready?.comment.orEmpty()) }; var writing by remember(t.step) { mutableStateOf(false) }
    fun send(r: Ready) { onTouch(); busy = true; said = ""; scope.launch { try { withContext(NonCancellable) {
        val n = withContext(Dispatchers.IO) { app.edits.send(r.span?.let { Change.Stretch(it, t.value) } ?: Change.One(r.old, r.tags, t.lat, t.lon), comment.trim(), unsure) }; unsure = 0
        val mid = r.old?.let { Cut.point(it, (it.line.size - 1) / 2.0) } ?: r.span?.line?.let { it[it.size / 2] } ?: doubleArrayOf(t.lat, t.lon)
        app.edits.add(Mine(n, System.currentTimeMillis(), if (t.what == "new") "data" else t.what, mid[0], mid[1], if (r.span != null) a else null, if (r.span != null) b else null, comment.trim(), road)); if (t.redo > 0 && t.redo != n) app.edits.change(t.redo) { it.copy(watch = false) }
        if (t.flag > 0) app.flags.change(t.flag) { it.copy(edit = n) }; app.edits.task.value = t.copy(sent = n) } }
        catch (e: IOException) { android.util.Log.w("viaro", "osm: ${e.message}"); when (e) { is Edits.Unsure -> { unsure = e.set; said = res.getString(R.string.edit_unsure) }; is Edits.Changed -> { said = res.getString(R.string.edit_changed); span = null; again++; if (!limit) app.edits.task.value = t.copy(step = 1) }
            is Cut.Tangled -> said = res.getString(R.string.edit_tangled); is Edits.Refused -> said = res.getString(R.string.edit_refused, e.message); is Edits.SignedOut -> {}; else -> said = res.getString(R.string.edit_failed) } }
        finally { busy = false } } }

    ElevatedCard(modifier) { Column(Modifier.padding(14.dp), Arrangement.spacedBy(8.dp)) {
        if (t.sent > 0) { Row(verticalAlignment = Alignment.CenterVertically) { SignText("check", stringResource(R.string.edit_sent), Modifier.weight(1f), lines = 4); IconButton({ onClose(null) }) { Icon(Icons.close, stringResource(R.string.close)) } }
            OutlinedButton({ try { c.startActivity(Intent(Intent.ACTION_VIEW, app.edits.page(t.sent))) } catch (_: Exception) {} }) { Text(stringResource(R.string.edit_show)) }; val mine by app.edits.mine.collectAsStateWithLifecycle(); mine.firstOrNull { it.set == t.sent }?.let { Watch(app, it) }; return@Column }
        Row(verticalAlignment = Alignment.CenterVertically) { if (user.isEmpty()) SignText("pencil", stringResource(R.string.edit), Modifier.weight(1f), MaterialTheme.typography.titleMedium)
            else Steps(when (t.what) { "limit" -> listOf(R.string.edit_step_limit, R.string.edit_step_begin, R.string.edit_step_end, R.string.edit_step_check); "name" -> listOf(R.string.edit_step_road, R.string.edit_field_name, R.string.edit_step_check); else -> listOf(R.string.flag_place, R.string.flag_details, R.string.edit_step_check) }, t.step, Modifier.weight(1f)) { if (!busy && !(t.whole && it == 2 && limit)) go(t.copy(step = it)) }
            IconButton({ onClose(null) }) { Icon(Icons.close, stringResource(R.string.close)) } }
        if (user.isEmpty()) { Text(stringResource(R.string.osm_text)); SignIn(app); TextButton({ note() }) { Text(stringResource(R.string.edit_note)) }; return@Column }
        // The question, always at the same place. The hand: the answer is a touch on the map.
        val onMap = if (limit) t.step in 1..2 else t.step == 0
        val ask = stringResource(if (t.step == t.last) R.string.edit_check_title else when (t.what) { "limit" -> listOf(R.string.edit_ask_limit, R.string.edit_ask_begin, R.string.edit_ask_end)[t.step]; "name" -> if (t.step == 0) R.string.edit_ask_road else R.string.edit_ask_name; "data" -> if (t.step == 0) R.string.edit_ask_place else R.string.edit_ask_data; else -> if (t.step == 0) R.string.edit_ask_where else R.string.edit_ask_new })
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) { if (onMap) Sign("touch", 30.dp, tint = MaterialTheme.colorScheme.primary); Text(ask, style = MaterialTheme.typography.titleLarge, fontWeight = FontWeight.Bold) }
        if (busy) LinearProgressIndicator(Modifier.fillMaxWidth()); if (said.isNotEmpty()) Text(said, color = MaterialTheme.colorScheme.error)
        if (t.step == 0) Row(Modifier.horizontalScroll(rememberScrollState()), Arrangement.spacedBy(8.dp)) { listOf("limit" to R.string.edit_limit, "name" to R.string.edit_name, "data" to R.string.edit_data, "new" to R.string.edit_new).forEach { (k, r) -> FilterChip(t.what == k, { go(t.copy(what = k)) }, { Text(stringResource(r)) }) } }
        if (failed) { Text(stringResource(R.string.edit_no_net)); OutlinedButton({ again++ }) { Text(stringResource(R.string.retry)) }; return@Column }
        val f = found; if (f == null) { Text(stringResource(R.string.edit_loading)); LinearProgressIndicator(Modifier.fillMaxWidth()); return@Column }
        val nextButton: @Composable RowScope.(String, Boolean, () -> Unit) -> Unit = { s, on, act -> Button(act, Modifier.weight(1f).height(52.dp), enabled = on && !busy) { Text(s, fontSize = 17.sp) } }
        val backButton: @Composable () -> Unit = { OutlinedButton({ t.back()?.let(::go) }, Modifier.height(52.dp), enabled = !busy) { Text(stringResource(R.string.edit_back)) } }
        val bar: @Composable (@Composable RowScope.() -> Unit) -> Unit = { l -> Row(Modifier.fillMaxWidth(), Arrangement.spacedBy(10.dp)) { l() } }; val next = stringResource(R.string.edit_next); val small = MaterialTheme.typography.bodyMedium

        if (t.step == t.last) { // ---- the preview: the map above shows the same
            Column(Modifier.heightIn(max = 300.dp).verticalScroll(rememberScrollState()), Arrangement.spacedBy(8.dp)) {
                if (limit && finding) { Text(stringResource(R.string.edit_loading)); LinearProgressIndicator(Modifier.fillMaxWidth()) }
                else if (limit && parts.isEmpty()) Text(stringResource(if (wrong != 0) wrong else R.string.edit_no_road), color = MaterialTheme.colorScheme.error)
                else if (limit) { Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) { olds.take(3).forEach { Board(it, true) }; Sign("next"); Board(t.value, false)
                    Column(Modifier.weight(1f).padding(start = 4.dp)) { Text(parts.map { label(it, false) }.distinct().take(3).joinToString(), style = MaterialTheme.typography.titleMedium, maxLines = 2, overflow = androidx.compose.ui.text.style.TextOverflow.Ellipsis); Text(showMetres(metres), style = small) } }
                    Text(stringResource(R.string.edit_only), style = small) }
                else draft?.let { r -> if (r.old != null) Text(label(r.old), style = MaterialTheme.typography.titleMedium); Edits.diff(r.old?.tags.orEmpty(), r.tags).forEach { (k, o, n) -> Column { Text(k, style = MaterialTheme.typography.bodySmall); Text(listOf(o.ifEmpty { "–" }, n.ifEmpty { "–" }).joinToString("  →  "), fontWeight = FontWeight.Bold) } }; if (t.what == "name" && r.old != null) Text(stringResource(R.string.edit_stretch, showMetres(r.old.metres)), style = small) }
                if (limit && complex) { Text(stringResource(R.string.edit_complex), color = MaterialTheme.colorScheme.error); Button({ note() }) { Text(stringResource(R.string.edit_note)) } } else if (limit && same) Text(stringResource(R.string.edit_same), color = MaterialTheme.colorScheme.error)
                if (ready != null) { Text(stringResource(R.string.edit_check_text, user), style = MaterialTheme.typography.bodySmall)
                    if (app.bookmarks.all.value.any { it.home && metresBetween(it.place.lat, it.place.lon, at.lat, at.lon) < 500 }) Text(stringResource(R.string.flag_home), color = MaterialTheme.colorScheme.error)
                    if (writing) OutlinedTextField(comment, { onTouch(); comment = it.take(250) }, Modifier.fillMaxWidth(), label = { Text(stringResource(R.string.edit_comment)) }) else TextButton({ onTouch(); writing = true }, contentPadding = PaddingValues(0.dp)) { SignText("pencil", stringResource(R.string.edit_comment_change)) } } }
            bar { backButton(); nextButton(stringResource(R.string.flag_send_now), ready != null && comment.isNotBlank() && !finding) { ready?.let(::send) } }; return@Column }

        if (limit) when (t.step) {
            0 -> { if (t.redo > 0) Text(stringResource(R.string.edit_redo), style = small) else if (x != null) Text(label(x, false) + " · " + stringResource(R.string.edit_now, x.tags["maxspeed"] ?: stringResource(R.string.edit_none)), style = small)
                Numbers(Edits.miles(f.all), t.value) { v -> go(t.copy(step = 1, value = v, whole = false, a = a ?: if (t.redo > 0) null else Spot(t.lat, t.lon))) } }
            1 -> { Text(stringResource(if (a == null) R.string.edit_help_touch else R.string.edit_help_begin), style = small)
                if (finding) LinearProgressIndicator(Modifier.fillMaxWidth()) else if (wrong != 0) Wrong(wrong) { retry++ }
                if (x != null && a != null) OutlinedButton({ go(t.copy(step = 3, whole = true)) }, Modifier.fillMaxWidth(), enabled = !finding) { Text(stringResource(R.string.edit_whole, showMetres(x.metres))) }
                bar { backButton(); nextButton(next, a != null && !finding && wrong == 0) { go(t.copy(step = 2, whole = false)) } } }
            else -> { if (finding) { Text(stringResource(R.string.edit_loading)); LinearProgressIndicator(Modifier.fillMaxWidth()) } else if (wrong != 0) Wrong(wrong) { retry++ }
                else span?.let { s -> Text(stringResource(R.string.edit_part_now, showMetres(s.metres)), style = small) } ?: Text(stringResource(R.string.edit_help_end), style = small)
                if (b == null) OutlinedButton({ unknown() }, Modifier.fillMaxWidth()) { Text(stringResource(R.string.edit_end_unknown)) }
                bar { backButton(); nextButton(next, span != null && !finding && wrong == 0) { go(t.copy(step = 3)) } } }
        }
        else if (t.step == 0) {
            if (t.what != "new") { if (x == null) Text(stringResource(if (road) R.string.edit_no_road else R.string.edit_no_place)) else if (choices.size > 1) Row(Modifier.horizontalScroll(rememberScrollState()), Arrangement.spacedBy(8.dp)) { choices.forEach { o -> FilterChip(o === x, { onTouch(); pick = o; said = "" }, { Text(label(o)) }) } } else Text(label(x), style = MaterialTheme.typography.titleMedium) }
            bar { nextButton(next, x != null || t.what == "new") { go(t.copy(step = 1)) } }
        } else if (x == null && t.what != "new") { Text(stringResource(if (road) R.string.edit_no_road else R.string.edit_no_place)); bar { backButton() } }
        else { val form = remember(t.what, x?.id, x?.version) { Form() }; val was = draft?.takeIf { it.old === x }
            Column(Modifier.heightIn(max = 330.dp).verticalScroll(rememberScrollState()), Arrangement.spacedBy(8.dp)) { key(t.what, x?.id, x?.version) { when (t.what) { "name" -> RoadName(x!!, was, { note() }, form); "data" -> Data(x!!, was, form); else -> New(f.all, t, was, form) } } }
            bar { backButton(); nextButton(next, form.ok) { form.make()?.let { draft = it; go(t.copy(step = 2)) } } } }
    } }
}

/** Where one is: done, now, to come. A step that is done can be opened again. */
@Composable private fun Steps(names: List<Int>, now: Int, modifier: Modifier, onStep: (Int) -> Unit) = Row(modifier) { val s = MaterialTheme.colorScheme
    names.forEachIndexed { i, n -> Column(Modifier.weight(1f).clickable(i < now) { onStep(i) }.padding(vertical = 2.dp), horizontalAlignment = Alignment.CenterHorizontally) {
        Box(Modifier.size(28.dp).background(if (i <= now) s.primary else s.surfaceContainerHighest, CircleShape), Alignment.Center) { if (i < now) Sign("check", 18.dp, tint = s.onPrimary) else Text("${i + 1}", color = if (i == now) s.onPrimary else s.onSurfaceVariant, fontWeight = FontWeight.Bold, fontSize = 14.sp) }
        Text(stringResource(n), fontSize = 12.sp, maxLines = 1, fontWeight = if (i == now) FontWeight.Bold else FontWeight.Normal, color = if (i == now) s.primary else s.onSurfaceVariant) } } }
@Composable private fun Wrong(text: Int, onAgain: () -> Unit) { Text(stringResource(text), color = MaterialTheme.colorScheme.error); if (text == R.string.edit_no_net) OutlinedButton(onAgain) { Text(stringResource(R.string.retry)) } }
/** A limit as on the sign; grey: the old one. */
@Composable private fun Board(v: String, old: Boolean) = Box(Modifier.size(if (old) 46.dp else 56.dp).background(Color.White, CircleShape).border(5.dp, if (old) Color(0xFF9E9E9E) else Color(0xFFD50000), CircleShape), Alignment.Center) { Text(v.substringBefore(' ').ifEmpty { "?" }.take(4), color = if (old) Color(0xFF616161) else Color.Black, fontSize = if (old) 14.sp else 18.sp, fontWeight = FontWeight.Bold) }

@Composable private fun label(x: Thing, long: Boolean = true) = listOf(x.name, x.tags["ref"].orEmpty()).filter { it.isNotEmpty() }.joinToString(" · ").ifEmpty { (x.main?.second ?: x.tags["highway"]).orEmpty().replace('_', ' ') + ", " + stringResource(R.string.edit_unnamed) } + if (x.road && long) " · " + showMetres(x.metres.coerceAtLeast(10.0)) else ""

private fun roadName(x: Thing) = x.name.ifEmpty { x.tags["ref"] ?: "a road" }

/** The numbers as on the signs. */
@Composable private fun Numbers(miles: Boolean, now: String, onPick: (String) -> Unit) {
    @OptIn(ExperimentalLayoutApi::class) FlowRow(horizontalArrangement = Arrangement.spacedBy(10.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
        (if (miles) (5..80 step 5) else (10..130 step 10)).forEach { n -> val v = if (miles) "$n mph" else "$n"
            Box(Modifier.size(52.dp).background(if (v == now) Color(0xFFFFD9A8) else Color.White, CircleShape).border(5.dp, Color(0xFFD50000), CircleShape).clickable { onPick(v) }, Alignment.Center) { Text("$n", color = Color.Black, fontSize = 17.sp, fontWeight = FontWeight.Bold) } } }
}
/** A name belongs to the whole line. */
@Composable private fun Stretch(x: Thing, onNote: () -> Unit) { Text(stringResource(R.string.edit_stretch, showMetres(x.metres)), style = MaterialTheme.typography.bodyMedium); TextButton(onNote) { Text(stringResource(R.string.edit_part)) } }

@Composable private fun RoadName(x: Thing, was: Ready?, onNote: () -> Unit, form: Form) {
    var name by remember { mutableStateOf(was?.tags?.get("name") ?: x.name) }
    OutlinedTextField(name, { name = it.take(250) }, Modifier.fillMaxWidth(), label = { Text(stringResource(R.string.edit_field_name)) }, singleLine = true); Stretch(x, onNote)
    SideEffect { form.set(name.isNotBlank() && name.trim() != x.name) { Ready(x, Edits.rename(x.tags, name.trim()), "Road name ${x.name.ifEmpty { "missing" }} -> ${name.trim()}, seen on the sign") } }
}

@Composable private fun Data(x: Thing, was: Ready?, form: Form) {
    val named = x.name.isNotEmpty(); var name by remember { mutableStateOf(was?.tags?.get("name") ?: x.name) }; val more = rememberMore(x.tags, was?.tags)
    OutlinedTextField(name, { name = it.take(250) }, Modifier.fillMaxWidth(), label = { Text(stringResource(R.string.edit_field_name)) }, singleLine = true); More(more)
    val tags = more.on(if (name.trim() == x.name) x.tags else Edits.rename(x.tags, name.trim()))
    SideEffect { form.set(tags != x.tags && (!named || name.isNotBlank()) && more.ok()) { Ready(x, tags, "Updated ${Edits.diff(x.tags, tags).joinToString { it.first }} of ${name.trim().ifEmpty { x.main!!.second }}, seen there") } }
}

@Composable private fun New(all: List<Thing>, t: Task, was: Ready?, form: Form) {
    val c = LocalContext.current; var kind by remember { mutableStateOf(was?.let { w -> Edits.NEW.firstOrNull { w.tags[it.key] == it.value } }) }; var name by remember { mutableStateOf(was?.tags?.get("name").orEmpty()) }; val more = rememberMore(emptyMap(), was?.tags); val k = kind
    @OptIn(ExperimentalLayoutApi::class) FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) { (if (k == null) Edits.NEW else listOf(k)).forEach { n -> FilterChip(n === k, { kind = if (n === k) null else n }, { Text(Words.kind(c, n.cls)) }, leadingIcon = { Sign(n.cls, 18.dp) }) } }
    if (k == null) { SideEffect { form.ok = false }; return }
    val there = all.filter { o -> val m = o.away(t.lat, t.lon); o.tags[k.key] == k.value && m < 60 || name.isNotBlank() && o.main != null && o.name.equals(name.trim(), true) && m < 200 }
    if (there.isNotEmpty()) Text(stringResource(R.string.edit_near, there.take(3).map { o -> label(o) + " (" + showMetres(o.away(t.lat, t.lon)) + ")" }.joinToString()), color = MaterialTheme.colorScheme.error)
    if (k.named) { OutlinedTextField(name, { name = it.take(250) }, Modifier.fillMaxWidth(), label = { Text(stringResource(R.string.edit_field_name)) }, singleLine = true); More(more) }
    SideEffect { form.set(!k.named || name.isNotBlank() && more.ok()) { Ready(null, if (k.named) more.on(mapOf(k.key to k.value, "name" to name.trim())) else mapOf(k.key to k.value), "Added ${k.value.replace('_', ' ')}${if (k.named) " ${name.trim()}" else ""}, seen there") } }
}

/** Opening hours, phone, website. What was there before in an unusual form may stay so. */
private class Extra(private val old: Map<String, String>, typed: Map<String, String>?) { private val keys = listOf("opening_hours", "phone", "website").map { Edits.key(old, it) }; val v = keys.map { mutableStateOf((typed ?: old)[it].orEmpty()) }
    fun same(i: Int) = v[i].value.trim() == old[keys[i]].orEmpty()
    fun ok(i: Int) = same(i) || when (i) { 0 -> Edits.hoursOk(v[0].value); 1 -> Edits.phoneOk(v[1].value); else -> Edits.webOk(Edits.web(v[2].value)) }
    fun ok() = v.indices.all { ok(it) }
    fun on(t: Map<String, String>) = v.indices.fold(t) { a, i -> if (same(i)) a else Edits.put(a, keys[i], if (i == 2) Edits.web(v[i].value) else v[i].value) } }
@Composable private fun rememberMore(t: Map<String, String>, typed: Map<String, String>?) = remember { Extra(t, typed) }
@Composable private fun More(e: Extra) = listOf(R.string.edit_field_hours to R.string.edit_hours_help, R.string.edit_field_phone to R.string.edit_phone_help, R.string.edit_field_web to R.string.edit_web_help).forEachIndexed { i, (r, h) ->
    OutlinedTextField(e.v[i].value, { e.v[i].value = it.take(250) }, Modifier.fillMaxWidth(), label = { Text(stringResource(r)) }, singleLine = true, isError = !e.ok(i), supportingText = if (e.ok(i)) null else ({ Text(stringResource(h)) })) }
