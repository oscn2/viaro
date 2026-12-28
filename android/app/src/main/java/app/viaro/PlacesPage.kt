package app.viaro

import androidx.activity.compose.BackHandler
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.TextRange
import androidx.compose.ui.text.input.TextFieldValue
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

/** Asks for a name. */
@Composable fun AskName(title: String, old: String, onClose: () -> Unit, onName: (String) -> Unit) { var t by remember { mutableStateOf(TextFieldValue(old, TextRange(0, old.length))) }; val focus = remember { FocusRequester() }
    LaunchedEffect(Unit) { kotlinx.coroutines.delay(80); try { focus.requestFocus() } catch (_: IllegalStateException) {} }
    AlertDialog(onClose, title = { Text(title) }, text = { OutlinedTextField(t, { t = it }, Modifier.focusRequester(focus), singleLine = true) }, dismissButton = { TextButton(onClose) { Text(stringResource(R.string.cancel)) } },
        confirmButton = { TextButton({ onName(t.text.trim()); onClose() }, enabled = t.text.isNotBlank()) { Text(stringResource(R.string.save)) } }) }

/** Where to put a place: one touch, or a new topic. */
@Composable fun AskTopic(app: ViaroApp, now: String?, onClose: () -> Unit, onPick: (String) -> Unit) {
    val x by app.bookmarks.topics.collectAsStateWithLifecycle(); var new by remember { mutableStateOf(false) }
    if (new) AskName(stringResource(R.string.topic_new), "", onClose, onPick)
    else AlertDialog(onClose, title = { Text(stringResource(R.string.move_to)) }, confirmButton = { TextButton(onClose) { Text(stringResource(R.string.cancel)) } }, text = { LazyColumn {
        items(x.names) { n -> Row(Modifier.fillMaxWidth().clickable { onPick(n); onClose() }.padding(vertical = 13.dp)) { Text(n, Modifier.weight(1f), fontSize = 17.sp); if (n == now) Sign("check") } }
        item { Text("+  " + stringResource(R.string.topic_new), Modifier.fillMaxWidth().clickable { new = true }.padding(vertical = 13.dp), fontSize = 17.sp, color = MaterialTheme.colorScheme.primary) } } })
}

/** All saved places by topic: rename, move, hide on the map. */
@Composable fun PlacesScreen(app: ViaroApp, onClose: () -> Unit, onPick: (Place) -> Unit) {
    val b = app.bookmarks; val marks by b.all.collectAsStateWithLifecycle(); val x by b.topics.collectAsStateWithLifecycle(); val scope = rememberCoroutineScope(); val res = androidx.compose.ui.platform.LocalResources.current
    var at by rememberSaveable { mutableStateOf("") }; var picked by remember(at) { mutableStateOf(emptySet<Place>()) }; var ask by remember { mutableStateOf("") }; var sure by remember(at, picked) { mutableStateOf(false) }; var said by remember { mutableStateOf("") }
    val open = rememberLauncherForActivityResult(ActivityResultContracts.OpenMultipleDocuments()) { l -> scope.launch { said = withContext(Dispatchers.IO) { try { res.getString(R.string.imported, l.sumOf { b.import(it, x.standard) }) } catch (e: Exception) { res.getString(R.string.failed, e.message ?: "") } } } }
    val save = rememberLauncherForActivityResult(ActivityResultContracts.CreateDocument("application/vnd.google-earth.kml+xml")) { u -> if (u != null) scope.launch { said = withContext(Dispatchers.IO) { try { b.export(u); res.getString(R.string.exported) } catch (e: Exception) { res.getString(R.string.failed, e.message ?: "") } } } }
    BackHandler { if (picked.isNotEmpty()) picked = emptySet() else if (at.isNotEmpty()) at = "" else onClose() }
    Surface(Modifier.fillMaxSize()) { Column(Modifier.safeDrawingPadding()) {
        Row(Modifier.padding(8.dp), verticalAlignment = Alignment.CenterVertically) { IconButton({ if (at.isNotEmpty()) at = "" else onClose() }) { Icon(Icons.back, stringResource(R.string.close)) }; Text(at.ifEmpty { stringResource(R.string.my_places) }, Modifier.weight(1f), style = MaterialTheme.typography.titleLarge, maxLines = 1, overflow = TextOverflow.Ellipsis) }
        if (at.isEmpty()) LazyColumn(Modifier.weight(1f)) {
            items(x.names) { n -> val hidden = n in x.hidden
                Row(Modifier.fillMaxWidth().clickable { at = n }.padding(start = 16.dp, end = 12.dp, top = 6.dp, bottom = 6.dp), verticalAlignment = Alignment.CenterVertically) {
                    Column(Modifier.weight(1f)) { Text(n, fontSize = 18.sp, maxLines = 1, overflow = TextOverflow.Ellipsis); val k = marks.count { b.topic(it) == n }
                        Text(listOfNotNull(pluralStringResource(R.plurals.places, k, k), if (n == x.standard) stringResource(R.string.topic_standard) else null, if (hidden) stringResource(R.string.topic_hidden) else null).joinToString(" · "), style = MaterialTheme.typography.bodySmall) }
                    Switch(!hidden, { b.hide(n, !it) }) } }
            item { Text(stringResource(R.string.topic_text), Modifier.padding(16.dp, 8.dp), style = MaterialTheme.typography.bodySmall)
                @OptIn(ExperimentalLayoutApi::class) FlowRow(Modifier.padding(horizontal = 16.dp), Arrangement.spacedBy(8.dp)) { OutlinedButton({ ask = "new" }) { Text(stringResource(R.string.topic_new)) }; OutlinedButton({ open.launch(arrayOf("*/*")) }) { Text(stringResource(R.string.import_places)) }
                    if (marks.isNotEmpty()) OutlinedButton({ save.launch("viaro.kml") }) { Text(stringResource(R.string.export_places)) } }
                if (said.isNotEmpty()) Text(said, Modifier.padding(16.dp)) }
        } else { val l = marks.filter { b.topic(it) == at }.sortedBy { it.place.name.lowercase() }
            Row(Modifier.padding(horizontal = 8.dp)) { TextButton({ ask = "rename" }) { Text(stringResource(R.string.rename)) }; if (at != x.standard) TextButton({ b.standard(at) }) { Text(stringResource(R.string.topic_make_standard)) }
                if (l.isNotEmpty()) TextButton({ picked = if (picked.size == l.size) emptySet() else l.map { it.place }.toSet() }) { Text(stringResource(R.string.pick_all)) } }
            LazyColumn(Modifier.weight(1f)) { items(l) { m -> val on = m.place in picked; Row(Modifier.fillMaxWidth().padding(start = 4.dp), verticalAlignment = Alignment.CenterVertically) { Checkbox(on, { picked = if (on) picked - m.place else picked + m.place }); Box(Modifier.weight(1f)) { PlaceRow(m.place, if (m.home) "home" else "bookmark") { if (picked.isEmpty()) onPick(m.place) else picked = if (on) picked - m.place else picked + m.place } } } } }
            if (picked.isNotEmpty()) Row(Modifier.fillMaxWidth().padding(12.dp), Arrangement.spacedBy(8.dp), Alignment.CenterVertically) { Text("${picked.size}", fontWeight = FontWeight.Bold); Button({ ask = "move" }, Modifier.weight(1f)) { Text(stringResource(R.string.move_to)) }
                TextButton({ if (sure) { b.removeAll(picked); picked = emptySet() } else sure = true }) { Text(stringResource(if (sure) R.string.delete_sure else R.string.delete)) } }
            else if (at != x.standard && l.isEmpty()) OutlinedButton({ b.removeTopic(at); at = "" }, Modifier.padding(16.dp)) { Text(stringResource(R.string.topic_delete)) }
        }
    } }
    when (ask) { "new" -> AskName(stringResource(R.string.topic_new), "", { ask = "" }) { b.addTopic(it) }; "rename" -> AskName(stringResource(R.string.rename), at, { ask = "" }) { b.renameTopic(at, it); at = it }
        "move" -> AskTopic(app, at, { ask = "" }) { b.move(picked, it); picked = emptySet() } }
}
