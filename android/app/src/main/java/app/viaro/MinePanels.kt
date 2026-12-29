package app.viaro

import android.content.Intent
import androidx.activity.compose.BackHandler
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import java.text.DateFormat
import java.util.Date

@Composable private fun title(m: Mine) = stringResource(when (m.what) { "limit" -> R.string.edit_limit; "name" -> R.string.edit_name; else -> R.string.flag_place }) + if (m.what == "data" || m.value.isEmpty()) "" else ": " + m.value
private fun day(m: Mine) = DateFormat.getDateTimeInstance(DateFormat.MEDIUM, DateFormat.SHORT).format(Date(m.at))

/** What the user corrected on OpenStreetMap, newest first. */
@Composable fun MineScreen(app: ViaroApp, onClose: () -> Unit, onPick: (Mine) -> Unit) {
    val l by app.edits.mine.collectAsStateWithLifecycle(); var busy by remember { mutableStateOf(true) }; var failed by remember { mutableStateOf(false) }; BackHandler(onBack = onClose)
    LaunchedEffect(Unit) { failed = !app.edits.refresh(); busy = false }
    Surface(Modifier.fillMaxSize()) { Column(Modifier.safeDrawingPadding()) {
        Row(Modifier.padding(8.dp), verticalAlignment = Alignment.CenterVertically) { IconButton(onClose) { Icon(Icons.back, stringResource(R.string.close)) }; Text(stringResource(R.string.mine), style = MaterialTheme.typography.titleLarge) }
        if (busy) LinearProgressIndicator(Modifier.fillMaxWidth()); if (failed) Text(stringResource(R.string.edit_no_net), Modifier.padding(horizontal = 16.dp), color = MaterialTheme.colorScheme.error)
        if (l.isEmpty() && !busy) Text(stringResource(R.string.mine_none), Modifier.padding(16.dp))
        LazyColumn(Modifier.fillMaxSize()) { items(l, { it.set }) { m -> Column(Modifier.fillMaxWidth().clickable { onPick(m) }.padding(horizontal = 16.dp, vertical = 11.dp)) {
            SignText(if (m.ok) "check" else "pencil", title(m), style = MaterialTheme.typography.titleMedium); Text(day(m), style = MaterialTheme.typography.bodyMedium); Text(m.text, style = MaterialTheme.typography.bodySmall, maxLines = 2) } } }
    } }
}

@Composable fun Watch(app: ViaroApp, m: Mine) = Row(Modifier.fillMaxWidth().clickable { app.edits.change(m.set) { it.copy(watch = !m.watch, ok = false, asked = 0) } }, verticalAlignment = Alignment.CenterVertically) { Text(stringResource(R.string.mine_watch), Modifier.weight(1f)); Switch(m.watch, { on -> app.edits.change(m.set) { it.copy(watch = on, ok = false, asked = 0) } }) }

/** One correction: how the map has it now, and the way to change it. */
@Composable fun MinePanel(app: ViaroApp, m: Mine, modifier: Modifier, onMark: (Mark) -> Unit, onClose: () -> Unit) {
    val c = LocalContext.current; var look by remember(m.set) { mutableStateOf<Look?>(null) }; var failed by remember(m.set) { mutableStateOf(false) }; var again by remember(m.set) { mutableIntStateOf(0) }
    DisposableEffect(m.set) { onDispose { onMark(Mark()) } }
    LaunchedEffect(m.set, again) { failed = false; onMark(Mark(see = listOf(Spot(m.lat, m.lon)), zoom = 16.5)); try { val l = withContext(Dispatchers.IO) { app.edits.look(m) }; look = l; onMark(if (l.line.size > 1) Mark(l.line, if (m.a != null && m.b != null) l.line.let { x -> listOf(Pin("begin", x.first()[0], x.first()[1]), Pin("end", x.last()[0], x.last()[1])) } else emptyList(), if (l.what == "limit") l.now.singleOrNull().orEmpty() else "", see = l.line.map { Spot(it[0], it[1]) }) else Mark(pins = listOf(Pin("place", l.lat, l.lon)), see = listOf(Spot(l.lat, l.lon)))) } catch (e: Exception) { if (e is kotlinx.coroutines.CancellationException) throw e; android.util.Log.w("viaro", "osm: ${e.message}"); failed = true } }
    ElevatedCard(modifier) { Column(Modifier.padding(14.dp), Arrangement.spacedBy(8.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically) { Column(Modifier.weight(1f)) { SignText("pencil", title(m), style = MaterialTheme.typography.titleMedium); Text(day(m), style = MaterialTheme.typography.bodySmall) }; IconButton(onClose) { Icon(Icons.close, stringResource(R.string.close)) } }
        val l = look
        if (failed) { Text(stringResource(R.string.edit_no_net)); OutlinedButton({ again++ }) { Text(stringResource(R.string.retry)) } } else if (l == null) { Text(stringResource(R.string.edit_loading)); LinearProgressIndicator(Modifier.fillMaxWidth()) }
        else { Text(stringResource(R.string.mine_now, l.now.joinToString().ifEmpty { stringResource(R.string.edit_none) })); if (l.later) Text(stringResource(R.string.mine_later), color = MaterialTheme.colorScheme.error) }
        Watch(app, m)
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) { Button({ if (l != null) { onClose(); app.edits.task.value = Task(l.what, l.lat, l.lon, name = l.name, a = m.a, b = m.b, redo = m.set) } }, enabled = l != null) { SignText("pencil", stringResource(R.string.mine_change)) }
            OutlinedButton({ try { c.startActivity(Intent(Intent.ACTION_VIEW, app.edits.page(m.set))) } catch (_: Exception) {} }) { Text("openstreetmap.org") } }
    } }
}

/** Passing a correction: right or not, one touch. "No" sets a flag, to be looked at later. */
@Composable fun PassCard(app: ViaroApp, m: Mine) = ElevatedCard(Modifier.fillMaxWidth()) { Column(Modifier.padding(14.dp), Arrangement.spacedBy(8.dp)) {
    LaunchedEffect(m.set) { kotlinx.coroutines.delay(90_000); app.edits.passing.value = null }
    Text(stringResource(R.string.mine_right)); SignText("pencil", title(m), style = MaterialTheme.typography.titleMedium)
    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) { Button({ app.edits.change(m.set) { it.copy(ok = true) } }) { Text(stringResource(R.string.yes)) }
        OutlinedButton({ app.edits.passing.value = null; app.session.flag()?.let { f -> app.flags.change(f.id) { it.copy(kind = if (m.what == "limit") "limit" else if (m.what == "name") "road" else "place", text = "My correction here is not right yet.") } } }) { Text(stringResource(R.string.mine_no)) } }
} }
