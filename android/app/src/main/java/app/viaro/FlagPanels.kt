package app.viaro

import android.Manifest
import android.content.Intent
import android.net.Uri
import androidx.activity.compose.BackHandler
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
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

private val kinds = listOf("limit" to R.string.flag_limit, "lanes" to R.string.flag_lanes, "sign" to R.string.flag_sign, "turn" to R.string.flag_turn, "road" to R.string.flag_road, "place" to R.string.flag_place, "other" to R.string.flag_other)
@Composable private fun title(f: Flag) = kinds.firstOrNull { it.first == f.kind }?.let { stringResource(it.second) } ?: stringResource(R.string.flag)

@Composable fun FlagsScreen(app: ViaroApp, onClose: () -> Unit, onPick: (Flag) -> Unit) {
    val l by app.flags.all.collectAsStateWithLifecycle(); BackHandler(onBack = onClose)
    Surface(Modifier.fillMaxSize()) { Column(Modifier.safeDrawingPadding()) {
        Row(Modifier.padding(8.dp), verticalAlignment = Alignment.CenterVertically) { IconButton(onClose) { Icon(Icons.back, stringResource(R.string.close)) }; Text(stringResource(R.string.flags), style = MaterialTheme.typography.titleLarge) }
        Text(stringResource(R.string.flags_text), Modifier.padding(horizontal = 16.dp, vertical = 4.dp), style = MaterialTheme.typography.bodySmall)
        LazyColumn(Modifier.fillMaxSize()) { items(l, { it.id }) { f -> Column(Modifier.fillMaxWidth().clickable { onPick(f) }.padding(horizontal = 16.dp, vertical = 11.dp)) {
            SignText(if (f.done) "check" else "flag", title(f) + if (f.text.isEmpty()) "" else ": " + f.text, style = MaterialTheme.typography.titleMedium)
            Text(listOf(DateFormat.getDateTimeInstance(DateFormat.MEDIUM, DateFormat.SHORT).format(Date(f.id)), f.seen?.road.orEmpty(), if (f.done) stringResource(R.string.flag_sent) else "").filter { it.isNotEmpty() }.joinToString(" · "), style = MaterialTheme.typography.bodyMedium) } } }
    } }
}

/** What Viaro showed at one moment. */
@Composable private fun Shown(s: Seen) = Row(Modifier.fillMaxWidth().clip(RoundedCornerShape(14.dp)).background(Color(0xFF1C2430)).padding(10.dp), verticalAlignment = Alignment.CenterVertically) {
    if (s.turn.isNotEmpty()) { TurnArrow(Maneuver(s.turn, 0.0, 0.0, s.exit, s.angle, "", "", "", "", s.lanes, null, null), 40.dp, Color.White); Text(showMetres(s.ahead.toDouble()), Modifier.padding(start = 8.dp), color = Color.White, fontSize = 18.sp, fontWeight = FontWeight.Bold) }
    Box(Modifier.weight(1f), Alignment.Center) { if (s.lanes.size > 1) Lanes(s.lanes, Color.White) else Text(s.road, color = Color.White, maxLines = 1, overflow = TextOverflow.Ellipsis) }
    Text("${Units.speed(s.kmh / 3.6)} ${Units.speedUnit}", color = Color.White.copy(alpha = .8f), fontSize = 13.sp)
    if (s.limit in 5..200) Box(Modifier.padding(start = 8.dp).size(40.dp).background(Color.White, CircleShape).border(4.dp, Color(0xFFD50000), CircleShape), Alignment.Center) { Text("${Units.limit(s.limit)}", color = Color.Black, fontSize = 15.sp, fontWeight = FontWeight.Bold) }
}

/** One flag. Short right after it was set, so that the map stays free; everything at "Details". [onShow]: the moment to show on the map. */
@Composable fun FlagPanel(app: ViaroApp, f: Flag, short: Boolean, driving: Boolean, modifier: Modifier, onTouch: () -> Unit, onMore: (Boolean) -> Unit, onShow: (Seen?) -> Unit, onClose: () -> Unit) {
    val c = LocalContext.current; val scope = rememberCoroutineScope(); val res = androidx.compose.ui.platform.LocalResources.current; var more by remember(f.id) { mutableStateOf(!short) }; var text by remember(f.id) { mutableStateOf(f.text) }
    var ask by remember(f.id) { mutableStateOf(false) }; var sure by remember(f.id) { mutableStateOf(false) }; var naming by remember(f.id) { mutableStateOf(false) }; var said by remember(f.id) { mutableStateOf("") }; var refused by remember(f.id) { mutableStateOf(false) }; var busy by remember(f.id) { mutableStateOf(false) }
    val rec by app.memo.recording.collectAsStateWithLifecycle(); var heard by remember(f.id) { mutableIntStateOf(0) }; val memo = remember(f.id, rec, heard) { app.flags.memo(f.id).length() > 0 }
    val allow = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) { if (it) app.memo.start(app.flags.memo(f.id)) }
    DisposableEffect(f.id) { onDispose { app.memo.stop(); onShow(null); onMore(false) } }
    LaunchedEffect(more) { onMore(more) }
    LaunchedEffect(rec) { while (rec) { onTouch(); delay(1000) } }  // nothing closes while someone speaks
    ElevatedCard(modifier) { Column(Modifier.heightIn(max = 520.dp).verticalScroll(rememberScrollState()).padding(14.dp), Arrangement.spacedBy(6.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically) { Column(Modifier.weight(1f)) { SignText("flag", title(f), style = MaterialTheme.typography.titleMedium); if (more) Text(DateFormat.getDateTimeInstance(DateFormat.MEDIUM, DateFormat.SHORT).format(Date(f.id)) + (f.seen?.road?.let { if (it.isEmpty()) "" else " · $it" } ?: ""), style = MaterialTheme.typography.bodySmall) }
            FilledTonalIconButton({ onTouch(); if (rec) app.memo.stop() else if (c.checkSelfPermission(Manifest.permission.RECORD_AUDIO) == android.content.pm.PackageManager.PERMISSION_GRANTED) app.memo.start(app.flags.memo(f.id)) else allow.launch(Manifest.permission.RECORD_AUDIO) },
                Modifier.size(50.dp), colors = if (rec) IconButtonDefaults.filledTonalIconButtonColors(containerColor = Color(0xFFC62828), contentColor = Color.White) else IconButtonDefaults.filledTonalIconButtonColors()) { Icon(Icons.mic, stringResource(R.string.flag_speak)) }
            if (memo && !rec) IconButton({ onTouch(); heard++; app.memo.play(app.flags.memo(f.id)) }) { Sign("play") }
            IconButton(onClose) { Icon(Icons.close, stringResource(R.string.close)) } }
        val chips: @Composable () -> Unit = { kinds.forEach { (k, r) -> FilterChip(f.kind == k, { onTouch(); app.flags.change(f.id) { it.copy(kind = if (it.kind == k) "" else k) } }, { Text(stringResource(r)) }) } }
        if (more) Row(Modifier.horizontalScroll(rememberScrollState()), Arrangement.spacedBy(8.dp)) { chips() } else @OptIn(ExperimentalLayoutApi::class) FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) { chips() }
        if (!more) { TextButton({ onTouch(); more = true }) { Text(stringResource(R.string.flag_details)) }; return@Column }
        if (f.way.size > 1) { var at by remember(f.id) { mutableIntStateOf(f.at.coerceAtLeast(0)) }; var runs by remember(f.id) { mutableStateOf(false) }; val i = at.coerceIn(0, f.way.size - 1); val s = f.way[i]
            LaunchedEffect(i, f.id) { onShow(s) }
            LaunchedEffect(runs) { while (runs) { val a = f.way.getOrNull(at); val b = f.way.getOrNull(at + 1); if (a == null || b == null) { runs = false; break }; onTouch(); delay((b.time - a.time).coerceIn(200, 1500)); at++ } }
            Shown(s)
            Row(verticalAlignment = Alignment.CenterVertically) { IconButton({ onTouch(); if (!runs && at >= f.way.size - 1) at = 0; runs = !runs }) { Sign(if (runs) "pause" else "play") }
                Slider(i.toFloat(), { onTouch(); runs = false; at = Math.round(it) }, Modifier.weight(1f), valueRange = 0f..(f.way.size - 1).toFloat()) }
            if (i != f.at) OutlinedButton({ onTouch(); app.flags.change(f.id) { it.copy(lat = s.lat, lon = s.lon, at = i) } }) { Text(stringResource(R.string.flag_here)) } }
        OutlinedTextField(text, { onTouch(); text = it; app.flags.change(f.id) { x -> x.copy(text = it) } }, Modifier.fillMaxWidth(), label = { Text(stringResource(R.string.flag_what)) }, maxLines = 4)
        if (!driving) Text(stringResource(R.string.flag_move), style = MaterialTheme.typography.bodySmall)
        if (said.isNotEmpty()) Text(said, color = MaterialTheme.colorScheme.error)
        if (refused) OutlinedButton({ try { c.startActivity(Intent(Intent.ACTION_VIEW, Uri.parse("${Flags.SHOW}/note/new#map=18/${f.lat}/${f.lon}"))) } catch (_: Exception) {} }) { Text("openstreetmap.org") }
        if (f.note > 0) OutlinedButton({ try { c.startActivity(Intent(Intent.ACTION_VIEW, Uri.parse("${Flags.SHOW}/note/${f.note}"))) } catch (_: Exception) {} }) { SignText("check", stringResource(R.string.flag_show)) }
        if (f.edit > 0) OutlinedButton({ try { c.startActivity(Intent(Intent.ACTION_VIEW, app.edits.page(f.edit))) } catch (_: Exception) {} }) { SignText("check", stringResource(R.string.edit_show)) }
        if (!f.done) Button({ onTouch(); ask = true }, Modifier.fillMaxWidth(), enabled = !busy && (text.isNotBlank() || f.kind.isNotEmpty() && f.kind != "other")) { Text(stringResource(R.string.flag_send)) }
        if (!f.done && app.edits.possible && f.kind !in listOf("lanes", "sign", "turn", "road")) OutlinedButton({ app.edits.task.value = Task(if (f.kind == "place") "new" else "limit", f.lat, f.lon, f.seen?.bearing ?: -1.0, flag = f.id) }, Modifier.fillMaxWidth()) { SignText("pencil", stringResource(R.string.edit_self)) }
        Row { TextButton({ onTouch(); naming = true }) { Text(stringResource(R.string.flag_place_save)) }; TextButton({ if (sure) { onClose(); app.flags.delete(f.id) } else sure = true }) { Text(stringResource(if (sure) R.string.delete_sure else R.string.delete)) } }
    } }
    if (naming) AskName(stringResource(R.string.flag_place_save), text, { naming = false }) { app.bookmarks.add(Place(it, f.lat, f.lon, cls = "bookmark")); said = "" }
    if (ask) { var words by remember { mutableStateOf(app.flags.words(f)) }
        AlertDialog({ ask = false }, title = { Text(stringResource(R.string.flag_send)) }, text = { Column(Modifier.verticalScroll(rememberScrollState()), Arrangement.spacedBy(8.dp)) { Text(stringResource(R.string.flag_public)); if (app.bookmarks.all.value.any { it.home && metresBetween(it.place.lat, it.place.lon, f.lat, f.lon) < 500 }) Text(stringResource(R.string.flag_home), color = MaterialTheme.colorScheme.error); OutlinedTextField(words, { onTouch(); words = it }, Modifier.fillMaxWidth()) } },
            dismissButton = { TextButton({ ask = false }) { Text(stringResource(R.string.cancel)) } },
            confirmButton = { Button({ ask = false; busy = true; said = ""; onTouch(); scope.launch { try { withContext(kotlinx.coroutines.NonCancellable) { val n = withContext(Dispatchers.IO) { app.flags.send(f, words) }; app.flags.change(f.id) { it.copy(note = n) } } } catch (e: java.io.IOException) { android.util.Log.w("viaro", "note: ${e.message}"); said = res.getString(if (e is Flags.Refused) R.string.flag_refused else R.string.flag_failed); refused = e is Flags.Refused } finally { busy = false } } }, enabled = words.isNotBlank()) { Text(stringResource(R.string.flag_send_now)) } }) }
}
