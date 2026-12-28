package app.viaro

import android.app.TimePickerDialog
import android.content.Intent
import android.net.Uri
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextDecoration
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.compose.LocalLifecycleOwner
import androidx.lifecycle.repeatOnLifecycle
import kotlinx.coroutines.delay
import java.util.Calendar
import java.util.Date

@Composable private fun clock(t: Long) = android.text.format.DateFormat.getTimeFormat(LocalContext.current).format(Date(t))

/** Number and kind of a train or bus. */
@Composable private fun Badge(l: Leg) = Row(Modifier.clip(RoundedCornerShape(6.dp)).background(MaterialTheme.colorScheme.secondaryContainer).padding(horizontal = 6.dp, vertical = 2.dp), Arrangement.spacedBy(4.dp), Alignment.CenterVertically) {
    Sign(l.kind, 16.dp, tint = MaterialTheme.colorScheme.onSecondaryContainer); if (l.line.isNotEmpty()) Text(l.line, color = MaterialTheme.colorScheme.onSecondaryContainer, fontSize = 14.sp, fontWeight = FontWeight.Medium, maxLines = 1, overflow = TextOverflow.Ellipsis, modifier = Modifier.widthIn(max = 130.dp)) }

/** A time by the timetable and how much later it will be. */
@Composable private fun Moment(h: Halt, strong: Boolean = false) = Row(verticalAlignment = Alignment.CenterVertically) { Text(clock(h.planned), fontWeight = if (strong) FontWeight.Bold else FontWeight.Medium)
    if (h.late != 0) Text(" %+d".format(h.late), color = if (h.late > 0) MaterialTheme.colorScheme.error else MaterialTheme.colorScheme.onSurfaceVariant, fontWeight = FontWeight.Bold) }

/** When it will really be; red when late. Timetable and delay are in the details. */
@Composable private fun Expected(h: Halt) = Text(clock(h.real), fontWeight = FontWeight.Bold, color = if (h.late > 0) MaterialTheme.colorScheme.error else LocalContentColor.current)

/** Trains and buses: the list, or the one chosen. */
@Composable fun RidePanel(app: ViaroApp, m: Mode.Ride, modifier: Modifier = Modifier) = ElevatedCard(modifier) { Column(Modifier.padding(start = 16.dp, end = 16.dp, top = 12.dp, bottom = 12.dp), Arrangement.spacedBy(8.dp)) {
    val s = app.session; val c = LocalContext.current; val high = (LocalConfiguration.current.screenHeightDp * .42f).dp
    Row(verticalAlignment = Alignment.CenterVertically) { if (m.chosen != null && !m.list.isNullOrEmpty()) IconButton({ s.back() }) { Icon(Icons.back, stringResource(R.string.close)) }
        Text(m.place.name, Modifier.weight(1f), style = MaterialTheme.typography.titleMedium, maxLines = 1, overflow = TextOverflow.Ellipsis); IconButton({ s.browse() }) { Icon(Icons.close, stringResource(R.string.close)) } }
    val x = m.chosen
    if (x != null) Chosen(app, m, x, high)
    else {
        AssistChip({ val now = Calendar.getInstance().apply { m.time?.let { timeInMillis = it } }
            TimePickerDialog(c, { _, h, min -> val t = Calendar.getInstance().apply { set(Calendar.HOUR_OF_DAY, h); set(Calendar.MINUTE, min); set(Calendar.SECOND, 0) }; if (t.timeInMillis < System.currentTimeMillis() - 30 * 60_000) t.add(Calendar.DAY_OF_YEAR, 1); s.ride(m.place, t.timeInMillis) }, now.get(Calendar.HOUR_OF_DAY), now.get(Calendar.MINUTE), android.text.format.DateFormat.is24HourFormat(c)).show() },
            { Text(m.time?.let { stringResource(R.string.ride_from, clock(it)) } ?: stringResource(R.string.ride_now)) }, leadingIcon = { Sign("clock", 18.dp) })
        val l = m.list
        if (l == null) LinearProgressIndicator(Modifier.fillMaxWidth())
        else if (l.isEmpty()) { Text(stringResource(if (m.error) R.string.ride_failed else R.string.ride_none)); FilledTonalButton({ s.ride(m.place, m.time) }) { Text(stringResource(R.string.again)) } }
        else { LazyColumn(Modifier.heightIn(max = high)) { items(l, { it.key }) { Short(it) { s.choose(it) } }
                item { if (m.more) LinearProgressIndicator(Modifier.fillMaxWidth().padding(vertical = 20.dp)) else TextButton({ s.later() }, Modifier.fillMaxWidth()) { Text(stringResource(R.string.ride_later)) } } }
            Source(l.first().source) }
    }
} }

@Composable private fun Source(who: String) { val c = LocalContext.current
    Text(stringResource(if (who == "ch") R.string.ride_source_ch else R.string.ride_source_world), Modifier.clickable { try { c.startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(if (who == "ch") "https://opentransportdata.swiss" else "https://transitous.org/sources"))) } catch (_: Exception) {} }, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant) }

@OptIn(ExperimentalLayoutApi::class) @Composable private fun Short(x: Connection, onClick: () -> Unit) = Column(Modifier.fillMaxWidth().clickable(onClick = onClick).padding(vertical = 9.dp), Arrangement.spacedBy(5.dp)) {
    val first = x.rides.first(); val last = x.rides.last()
    Row(verticalAlignment = Alignment.CenterVertically) { Expected(first.from); Text("  –  "); Expected(last.end); Spacer(Modifier.weight(1f)); Text(showTime((last.end.real - first.from.real) / 1000.0), fontWeight = FontWeight.Medium) }
    FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalArrangement = Arrangement.spacedBy(4.dp)) { x.rides.forEach { Badge(it) } }
    Text(listOf(first.from.name, if (first.from.track.isEmpty()) "" else stringResource(R.string.ride_track, first.from.track), if (x.rides.size == 1) stringResource(R.string.ride_direct) else stringResource(R.string.ride_changes, x.rides.size - 1), if (x.afoot < 60) "" else stringResource(R.string.ride_walk) + " " + showTime(x.afoot)).filter { it.isNotEmpty() }.joinToString(" · "), style = MaterialTheme.typography.bodySmall, maxLines = 1, overflow = TextOverflow.Ellipsis)
    Trouble(x)
}
@Composable private fun Trouble(x: Connection) { val t = if (x.cancelled) stringResource(R.string.ride_cancelled) else if (x.missed > 0) stringResource(R.string.ride_missed, x.rides[x.missed].from.name) else return
    CompositionLocalProvider(LocalContentColor provides MaterialTheme.colorScheme.error) { SignText("warning", t, lines = 2) } }

@Composable private fun Chosen(app: ViaroApp, m: Mode.Ride, x: Connection, high: androidx.compose.ui.unit.Dp) {
    val s = app.session; val lifecycle = LocalLifecycleOwner.current.lifecycle
    // Delays and platforms anew while one looks at it; the service of volunteers is asked less.
    LaunchedEffect(x.key) { lifecycle.repeatOnLifecycle(Lifecycle.State.STARTED) { while (true) { delay(if (x.source == "ch") 60_000 else 180_000); s.refresh() } } }
    var now by remember { mutableLongStateOf(System.currentTimeMillis()) }; LaunchedEffect(Unit) { while (true) { delay(15_000); now = System.currentTimeMillis() } }
    Trouble(x); val walks = x.legs.withIndex().filter { it.value.walk }; val next = walks.firstOrNull { it.value.end.real > now }?.index
    // The way to the stop starts here, so the paths have to be there.
    val ready = next == null || x.legs[next].let { val h = if (next == x.legs.size - 1) Halt("", m.place.lat, m.place.lon, 0, 0) else it.end; PathsHere(app, h.lat, h.lon) }
    Column(Modifier.heightIn(max = high).verticalScroll(rememberScrollState()), Arrangement.spacedBy(10.dp)) { x.legs.forEachIndexed { i, l ->
        if (l.walk) Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(10.dp)) { Sign("walk")
            val goal = if (i == x.legs.size - 1) m.place else Place(l.end.name, l.end.lat, l.end.lon, cls = "station")
            Column(Modifier.weight(1f)) { Text(goal.name.ifEmpty { stringResource(R.string.ride_walk) }, maxLines = 1, overflow = TextOverflow.Ellipsis); Text(showTime((l.end.real - l.from.real) / 1000.0), style = MaterialTheme.typography.bodySmall) }
            if (i == next) Button({ s.walk(goal) }, enabled = ready) { Text(stringResource(R.string.ride_go)) } else if (l.end.real > now) TextButton({ s.walk(goal) }, enabled = ready) { Text(stringResource(R.string.ride_go)) } }
        else Ride(l)
    } }
    Source(x.source)
}

@Composable private fun Ride(l: Leg) { var open by remember(l.from.planned, l.line) { mutableStateOf(false) }
    Column(Modifier.fillMaxWidth().clip(RoundedCornerShape(12.dp)).background(MaterialTheme.colorScheme.surfaceVariant.copy(alpha = .5f)).clickable { open = !open }.padding(10.dp), Arrangement.spacedBy(5.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically) { Badge(l); Text(if (l.to.isEmpty()) "" else stringResource(R.string.ride_dir, l.to), Modifier.padding(start = 8.dp).weight(1f), maxLines = 1, overflow = TextOverflow.Ellipsis, style = MaterialTheme.typography.bodyMedium); if (l.cancelled) Text(stringResource(R.string.ride_cancelled), color = MaterialTheme.colorScheme.error, fontWeight = FontWeight.Bold) }
        Stop(l.from, true, l.cancelled)
        if (open) l.via.forEach { Stop(it, false, l.cancelled) } else if (l.via.isNotEmpty()) SignText("next", stringResource(R.string.ride_stops, l.via.size), style = MaterialTheme.typography.bodySmall, size = 14.dp)
        Stop(l.end, true, l.cancelled)
    } }
@Composable private fun Stop(h: Halt, main: Boolean, off: Boolean) = Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(10.dp)) { Box(Modifier.widthIn(min = 84.dp)) { Moment(h, main) }
    Text(h.name, Modifier.weight(1f), fontWeight = if (main) FontWeight.Medium else FontWeight.Normal, textDecoration = if (off) TextDecoration.LineThrough else null, maxLines = 1, overflow = TextOverflow.Ellipsis)
    if (main && h.track.isNotEmpty()) Text(stringResource(R.string.ride_track, h.track), fontWeight = FontWeight.Bold) }
