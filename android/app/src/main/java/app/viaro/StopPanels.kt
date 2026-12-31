package app.viaro

import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.collectAsStateWithLifecycle

private val SIZES = listOf(500, 1000, 2000, 3000, 5000, 10_000, 20_000)
@Composable fun placeName(p: Place) = p.name.ifEmpty { Words.kind(LocalContext.current, p.cls) }
@Composable private fun size(m: Int) = if (Units.miles) showMetres(m.toDouble()) else if (m < 1000) "$m m" else "${m / 1000} km"

/** The stops before the destination: come through an area or go right to a place, order, remove. [l] ends with the destination. */
@Composable fun StopList(l: List<Place>, busy: Boolean, onAdd: () -> Unit, onOpen: (Place?) -> Unit = {}, change: (List<Place>) -> Unit) = Column {
    var open by remember { mutableIntStateOf(-1) }; val stops = l.dropLast(1); LaunchedEffect(stops.size) { open = -1 }; LaunchedEffect(open, stops) { onOpen(stops.getOrNull(open)) }
    fun set(i: Int, p: Place) = change(l.toMutableList().also { it[i] = p })
    fun swap(i: Int, k: Int) { change(l.toMutableList().also { val x = it[i]; it[i] = it[k]; it[k] = x }); open = k }
    stops.forEachIndexed { i, p ->
        Row(Modifier.fillMaxWidth().clickable { open = if (open == i) -1 else i }, verticalAlignment = Alignment.CenterVertically) {
            Sign(if (p.area > 0) "area" else "pin", 26.dp, tint = MaterialTheme.colorScheme.primary)
            Column(Modifier.padding(start = 12.dp).weight(1f)) { Text(placeName(p), fontSize = 17.sp, maxLines = 1, overflow = TextOverflow.Ellipsis); Text(if (p.area > 0) stringResource(R.string.stop_area_text, size(p.area)) else stringResource(R.string.stop_exact_text), style = MaterialTheme.typography.bodySmall) }
            Sign("pencil", 20.dp, tint = MaterialTheme.colorScheme.onSurfaceVariant)
            IconButton({ change(l.filterIndexed { k, _ -> k != i }) }) { Icon(Icons.close, stringResource(R.string.stop_remove)) }
        }
        if (open == i) Column(Modifier.padding(start = 38.dp)) {
            Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                FilterChip(p.area > 0, { if (p.area == 0) set(i, p.copy(area = p.asStop().area.coerceAtLeast(1000))) }, { Text(stringResource(R.string.stop_area)) }, leadingIcon = { Sign("area", 18.dp) })
                FilterChip(p.area == 0, { if (p.area > 0) set(i, p.copy(area = 0)) }, { Text(stringResource(R.string.stop_exact)) }, leadingIcon = { Sign("pin", 18.dp) }) }
            Row(verticalAlignment = Alignment.CenterVertically) {
                if (p.area > 0) { val less = SIZES.lastOrNull { it < p.area }; val more = SIZES.firstOrNull { it > p.area }
                    FilledTonalIconButton({ less?.let { set(i, p.copy(area = it)) } }, enabled = less != null) { Icon(Icons.of("minus"), stringResource(R.string.stop_smaller)) }
                    Text(size(p.area), Modifier.widthIn(min = 72.dp).padding(horizontal = 10.dp), fontWeight = FontWeight.Bold, textAlign = androidx.compose.ui.text.style.TextAlign.Center)
                    FilledTonalIconButton({ more?.let { set(i, p.copy(area = it)) } }, enabled = more != null) { Icon(Icons.of("plus"), stringResource(R.string.stop_bigger)) } }
                Spacer(Modifier.weight(1f))
                if (stops.size > 1) { IconButton({ swap(i, i - 1) }, enabled = i > 0) { Icon(Icons.of("up"), stringResource(R.string.stop_earlier)) }; IconButton({ swap(i, i + 1) }, enabled = i < stops.size - 1) { Icon(Icons.of("down"), stringResource(R.string.stop_later)) } }
            }
        }
    }
    Row(verticalAlignment = Alignment.CenterVertically) { TextButton(onAdd, contentPadding = PaddingValues(end = 12.dp)) { SignText("plus", stringResource(R.string.stop_add), size = 22.dp) }; if (busy) CircularProgressIndicator(Modifier.size(20.dp), strokeWidth = 2.dp) }
}

/** While driving: all stops ahead. */
@Composable fun StopsPanel(session: Session, t: Trip, modifier: Modifier = Modifier, onTouch: () -> Unit, onAdd: () -> Unit, onClose: () -> Unit) = ElevatedCard(modifier) { Column(Modifier.padding(12.dp)) {
    val draft by session.draft.collectAsStateWithLifecycle(); val nav by session.nav.collectAsStateWithLifecycle(); val l = draft ?: remember(nav?.stops, nav?.at, t) { session.remaining(t) }
    Row(verticalAlignment = Alignment.CenterVertically) { Text(stringResource(R.string.stops), Modifier.weight(1f), style = MaterialTheme.typography.titleMedium); IconButton(onClose) { Icon(Icons.close, stringResource(R.string.close)) } }
    Column(Modifier.heightIn(max = 340.dp).verticalScroll(rememberScrollState())) { StopList(l, draft != null, { onTouch(); onAdd() }) { onTouch(); session.change(it) } }
} }

/** Above the arrival: where the route comes through next, and one tap to leave it out. */
@Composable fun NextStop(stops: List<Place>, gone: Place?, session: Session, onStops: () -> Unit) {
    if (gone != null) Row(Modifier.fillMaxWidth().padding(bottom = 10.dp), verticalAlignment = Alignment.CenterVertically) { Text(stringResource(R.string.stop_skipped, placeName(gone)), Modifier.weight(1f), maxLines = 1, overflow = TextOverflow.Ellipsis); FilledTonalButton({ session.unskip() }, Modifier.heightIn(min = 48.dp)) { Text(stringResource(R.string.undo)) } }
    else if (stops.size > 1) Row(Modifier.fillMaxWidth().padding(bottom = 10.dp), verticalAlignment = Alignment.CenterVertically) {
        Row(Modifier.weight(1f).clickable(onClick = onStops).heightIn(min = 48.dp), verticalAlignment = Alignment.CenterVertically) { Sign(if (stops[0].area > 0) "area" else "pin", 24.dp, tint = MaterialTheme.colorScheme.primary)
            Text(stringResource(R.string.via, placeName(stops[0])) + if (stops.size > 2) "  +${stops.size - 2}" else "", Modifier.padding(horizontal = 8.dp), fontSize = 17.sp, maxLines = 1, overflow = TextOverflow.Ellipsis) }
        FilledTonalButton({ session.skipStop() }, Modifier.heightIn(min = 48.dp)) { SignText("skip", stringResource(R.string.stop_skip), size = 20.dp) }
    }
}
