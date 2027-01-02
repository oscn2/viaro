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
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.luminance
import androidx.compose.foundation.border
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextDecoration
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.compose.LocalLifecycleOwner
import androidx.lifecycle.repeatOnLifecycle
import kotlinx.coroutines.delay
import java.util.Calendar
import java.util.Date

@Composable private fun clock(t: Long) = android.text.format.DateFormat.getTimeFormat(LocalContext.current).format(Date(t))

/** Number and kind of a train or bus. */
@Composable private fun Badge(l: Leg) { val back = if (l.color != 0) Color(l.color) else MaterialTheme.colorScheme.secondaryContainer; val ink = if (l.color == 0) MaterialTheme.colorScheme.onSecondaryContainer else if (back.luminance() > .4f) Color.Black else Color.White
    Row(Modifier.clip(RoundedCornerShape(6.dp)).background(back).border(1.dp, ink.copy(alpha = .25f), RoundedCornerShape(6.dp)).padding(horizontal = 6.dp, vertical = 2.dp), Arrangement.spacedBy(4.dp), Alignment.CenterVertically) {
    Sign(l.kind, 16.dp, tint = ink); if (l.line.isNotEmpty()) Text(l.line, color = ink, fontSize = 14.sp, fontWeight = FontWeight.Medium, maxLines = 1, overflow = TextOverflow.Ellipsis, modifier = Modifier.widthIn(max = 130.dp)) } }

/** A time by the timetable and how much later it will be. */
@Composable private fun Moment(h: Halt, strong: Boolean = false) = Row(verticalAlignment = Alignment.CenterVertically) { Text(clock(h.planned), fontWeight = if (strong) FontWeight.Bold else FontWeight.Medium)
    if (h.late != 0) Text(" %+d".format(h.late), color = if (h.late > 0) MaterialTheme.colorScheme.error else MaterialTheme.colorScheme.onSurfaceVariant, fontWeight = FontWeight.Bold) }

/** When it will really be; red when late. Timetable and delay are in the details. */
@Composable private fun Expected(h: Halt) = Text(clock(h.real), fontWeight = FontWeight.Bold, color = if (h.late > 0) MaterialTheme.colorScheme.error else LocalContentColor.current)

/** Trains and buses: the list, or the one chosen. */
@Composable fun RidePanel(app: ViaroApp, m: Mode.Ride, modifier: Modifier = Modifier) = ElevatedCard(modifier) { Column(Modifier.padding(start = 16.dp, end = 16.dp, top = 12.dp, bottom = 12.dp), Arrangement.spacedBy(8.dp)) {
    val s = app.session; val c = LocalContext.current; val high = (LocalConfiguration.current.screenHeightDp * .42f).dp
    Row(verticalAlignment = Alignment.CenterVertically) { if (m.chosen != null && !m.list.isNullOrEmpty()) IconButton({ s.back() }) { Icon(Icons.back, stringResource(R.string.close)) }
        Text(m.place.name, Modifier.weight(1f), style = MaterialTheme.typography.titleMedium, maxLines = 1, overflow = TextOverflow.Ellipsis); m.chosen?.let { x -> IconButton({ shareArrival(c, m.place.name, x.end) }) { Icon(Icons.of("share"), stringResource(R.string.share_arrival)) } }; IconButton({ s.browse() }) { Icon(Icons.close, stringResource(R.string.close)) } }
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
    Text(stringResource(when (who) { "ch" -> R.string.ride_source_ch; "tfl" -> R.string.ride_source_tfl; else -> R.string.ride_source_world }), Modifier.clickable { try { c.startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(when (who) { "ch" -> "https://opentransportdata.swiss"; "tfl" -> "https://tfl.gov.uk/info-for/open-data-users"; else -> "https://transitous.org/sources" }))) } catch (_: Exception) {} }, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant) }

@OptIn(ExperimentalLayoutApi::class) @Composable private fun Short(x: Connection, onClick: () -> Unit) = Column(Modifier.fillMaxWidth().clickable(onClick = onClick).padding(vertical = 9.dp), Arrangement.spacedBy(5.dp)) {
    val first = x.rides.first(); val last = x.rides.last()
    Row(verticalAlignment = Alignment.CenterVertically) { Expected(first.from); Text("  –  "); Expected(last.end); Spacer(Modifier.weight(1f)); Text(showTime((last.end.real - first.from.real) / 1000.0), fontWeight = FontWeight.Medium) }
    FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalArrangement = Arrangement.spacedBy(4.dp)) { x.rides.forEach { Badge(it) } }
    Text(listOf(first.from.name, if (first.from.track.isEmpty()) "" else stringResource(first.from.where, first.from.track), if (x.rides.size == 1) stringResource(R.string.ride_direct) else stringResource(R.string.ride_changes, x.rides.size - 1), if (x.afoot < 60) "" else stringResource(R.string.ride_walk) + " " + showTime(x.afoot), x.fare).filter { it.isNotEmpty() }.joinToString(" · "), style = MaterialTheme.typography.bodySmall, maxLines = 1, overflow = TextOverflow.Ellipsis)
    Trouble(x)
}
@Composable private fun Trouble(x: Connection) { val told = x.rides.firstOrNull { it.alert.isNotEmpty() }; if (told != null) SignText("warning", told.alert.lineSequence().first(), style = MaterialTheme.typography.bodySmall, lines = 2)
    val t = if (x.cancelled) stringResource(R.string.ride_cancelled) else if (x.missed > 0) stringResource(R.string.ride_missed, x.rides[x.missed].from.name) else return
    CompositionLocalProvider(LocalContentColor provides MaterialTheme.colorScheme.error) { SignText("warning", t, lines = 2) } }

@Composable private fun Chosen(app: ViaroApp, m: Mode.Ride, x: Connection, high: androidx.compose.ui.unit.Dp) {
    val s = app.session; val lifecycle = LocalLifecycleOwner.current.lifecycle
    // Delays and platforms anew while one looks at it; the service of volunteers is asked less.
    LaunchedEffect(x.key) { lifecycle.repeatOnLifecycle(Lifecycle.State.STARTED) { while (true) { delay(if (x.source != "world") 60_000 else 180_000); s.refresh() } } }
    var now by remember { mutableLongStateOf(System.currentTimeMillis()) }; LaunchedEffect(Unit) { while (true) { delay(15_000); now = System.currentTimeMillis() } }
    val ask = androidx.activity.compose.rememberLauncherForActivityResult(androidx.activity.result.contract.ActivityResultContracts.RequestPermission()) {}
    fun told() { if (android.os.Build.VERSION.SDK_INT >= 33 && app.checkSelfPermission(android.Manifest.permission.POST_NOTIFICATIONS) != android.content.pm.PackageManager.PERMISSION_GRANTED) ask.launch(android.Manifest.permission.POST_NOTIFICATIONS) }
    x.legs.getOrNull(m.out)?.let { l -> Row(Modifier.fillMaxWidth().clip(RoundedCornerShape(12.dp)).background(Color(0xFFF57C00)).padding(12.dp)) { CompositionLocalProvider(LocalContentColor provides Color.Black) { SignText("bell", stringResource(R.string.ride_out, l.end.name), lines = 2) } } }
    if (m.snag != null) Instead(m, x) { s.take(it) } else Trouble(x)
    // Every ride has a way to its platform, also when changing in the same station; after the last one comes the way to the destination.
    class Way(val before: Int, val ride: Int, val until: Long, val time: Long)
    val ways = ArrayList<Way>(); x.legs.forEachIndexed { i, l -> if (!l.walk) { val w = x.legs.getOrNull(i - 1); ways += Way(i, i, l.from.real, if (w == null) 0 else if (w.walk) w.end.real - w.from.real else l.from.real - w.end.real) } else if (i == x.legs.size - 1) ways += Way(i, -1, l.end.real, l.end.real - l.from.real) }
    val next = if (m.snag?.kind == Snag.Kind.LEFT) null else ways.firstOrNull { it.until > now }
    // The way to the stop starts here, so the paths have to be there.
    val ready = next == null || (if (next.ride < 0) m.place.lat to m.place.lon else x.legs[next.ride].from.let { it.lat to it.lon }).let { (a, b) -> PathsHere(app, a, b) }
    Column(Modifier.heightIn(max = if (m.snag != null) high * .4f else high).verticalScroll(rememberScrollState()), Arrangement.spacedBy(10.dp)) { x.legs.forEachIndexed { i, l ->
        ways.firstOrNull { it.before == i }?.let { w -> Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(10.dp)) { Sign("walk")
            val h = if (w.ride < 0) null else l.from
            Column(Modifier.weight(1f)) { Text(if (h == null) m.place.name.ifEmpty { stringResource(R.string.ride_walk) } else if (h.track.isEmpty()) h.name else h.name + " · " + stringResource(h.where, h.track), maxLines = 1, overflow = TextOverflow.Ellipsis); if (w.time > 0) Text(showTime(w.time / 1000.0), style = MaterialTheme.typography.bodySmall) }
            if (w === next) Button({ if (w.ride >= 0) told(); s.walk(w.ride) }, enabled = ready) { Text(stringResource(R.string.ride_go)) } } }
        if (!l.walk) Ride(l)
    } }
    if (x.rides.last().end.real > now) Row(verticalAlignment = Alignment.CenterVertically) { SignText("bell", stringResource(R.string.ride_guard), Modifier.weight(1f)); Switch(m.guard, { if (it) told(); s.guard(it) }) }
    Source(x.source)
}

/** What went wrong, in one line. */
@Composable private fun words(k: Snag, x: Connection): String { val l = x.legs[k.leg]; val name = l.line.ifEmpty { l.from.name }
    return when (k.kind) { Snag.Kind.LEFT -> stringResource(R.string.ride_left, name); Snag.Kind.LATE -> stringResource(R.string.ride_late, name); Snag.Kind.CANCELLED -> name + ": " + stringResource(R.string.ride_cancelled); Snag.Kind.CHANGE -> stringResource(R.string.ride_missed, l.from.name) } }
/** The next connections when the chosen one no longer works. */
@Composable private fun Instead(m: Mode.Ride, x: Connection, onTake: (Connection) -> Unit) { val k = m.snag ?: return
    CompositionLocalProvider(LocalContentColor provides MaterialTheme.colorScheme.error) { SignText("warning", words(k, x), lines = 2) }
    val l = m.next; if (l == null) { LinearProgressIndicator(Modifier.fillMaxWidth()); return }
    if (l.isEmpty()) { Text(stringResource(R.string.ride_none)); return }
    Text(stringResource(R.string.ride_next), style = MaterialTheme.typography.titleSmall)
    Column(Modifier.clip(RoundedCornerShape(12.dp)).background(MaterialTheme.colorScheme.primaryContainer.copy(alpha = .5f)).heightIn(max = 190.dp).verticalScroll(rememberScrollState()).padding(horizontal = 10.dp)) { l.forEach { Short(it) { onTake(it) } } } }

/** While walking to a stop: what one walks to, how much time is left, and what goes instead when it gets too late. */
@Composable fun RideStrip(s: Session) { val m by s.onRide.collectAsStateWithLifecycle(); val r = m ?: return; val x = r.chosen ?: return; val l = x.legs.getOrNull(r.to) ?: return
    var now by remember { mutableLongStateOf(System.currentTimeMillis()) }; LaunchedEffect(Unit) { while (true) { delay(5000); now = System.currentTimeMillis() } }
    ElevatedCard(Modifier.fillMaxWidth()) { Column(Modifier.padding(horizontal = 14.dp, vertical = 9.dp), Arrangement.spacedBy(6.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) { Badge(l); Expected(l.from); if (l.from.track.isNotEmpty()) Text(stringResource(l.from.where, l.from.track), fontWeight = FontWeight.Bold, maxLines = 1)
            Spacer(Modifier.weight(1f)); if (l.from.real > now) Text(stringResource(R.string.ride_in, showTime((l.from.real - now) / 1000.0)), maxLines = 1) }
        r.snag?.let { k -> CompositionLocalProvider(LocalContentColor provides MaterialTheme.colorScheme.error) { SignText("warning", words(k, x), lines = 2) }
            r.next?.firstOrNull()?.let { n -> val f = n.rides.first { it.from.real > now - 60_000 || it === n.rides.last() }; Button({ s.take(n) }, Modifier.fillMaxWidth()) { Text(stringResource(R.string.ride_take, f.line, clock(f.from.real)), maxLines = 1, overflow = TextOverflow.Ellipsis) } } }
    } } }

@Composable private fun Ride(l: Leg) { var open by remember(l.from.planned, l.line) { mutableStateOf(false) }
    Column(Modifier.fillMaxWidth().clip(RoundedCornerShape(12.dp)).background(MaterialTheme.colorScheme.surfaceVariant.copy(alpha = .5f)).clickable { open = !open }.padding(10.dp), Arrangement.spacedBy(5.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically) { Badge(l); Text(if (l.to.isEmpty()) "" else stringResource(R.string.ride_dir, l.to), Modifier.padding(start = 8.dp).weight(1f), maxLines = 1, overflow = TextOverflow.Ellipsis, style = MaterialTheme.typography.bodyMedium); if (l.alert.isNotEmpty()) Sign("warning", 18.dp); if (l.cancelled) Text(stringResource(R.string.ride_cancelled), color = MaterialTheme.colorScheme.error, fontWeight = FontWeight.Bold) }
        if (open && l.alert.isNotEmpty()) Text(l.alert, style = MaterialTheme.typography.bodySmall)
        Stop(l.from, true, l.cancelled)
        if (open) l.via.forEach { Stop(it, false, l.cancelled) } else if (l.via.isNotEmpty()) SignText("next", stringResource(R.string.ride_stops, l.via.size), style = MaterialTheme.typography.bodySmall, size = 14.dp)
        Stop(l.end, true, l.cancelled)
    } }
@Composable private fun Stop(h: Halt, main: Boolean, off: Boolean) = Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(10.dp)) { Box(Modifier.widthIn(min = 84.dp)) { if (h.planned > 0) Moment(h, main) }
    Text(h.name, Modifier.weight(1f), fontWeight = if (main) FontWeight.Medium else FontWeight.Normal, textDecoration = if (off) TextDecoration.LineThrough else null, maxLines = 1, overflow = TextOverflow.Ellipsis)
    if (main && h.track.isNotEmpty()) Text(stringResource(h.where, h.track), fontWeight = FontWeight.Bold) }

/** What leaves next from a stop, kept up to date while one looks at it. */
@Composable fun Board(app: ViaroApp, p: Place) { var l by remember(p) { mutableStateOf<Pair<List<Departure>, String>?>(null) }; var failed by remember(p) { mutableStateOf(false) }; var round by remember(p) { mutableIntStateOf(0) }; val lifecycle = LocalLifecycleOwner.current.lifecycle
    LaunchedEffect(p, round) { lifecycle.repeatOnLifecycle(Lifecycle.State.STARTED) { while (true) {
        val n = kotlinx.coroutines.withContext(kotlinx.coroutines.Dispatchers.IO) { try { Transit.test = app.settings.transitUrl; Transit.board(p) } catch (e: Exception) { android.util.Log.w("viaro", "departures: ${e.message}"); null } }
        failed = n == null; if (n != null) l = n; delay(if (l?.second == "world") 120_000 else 60_000) } } }
    val b = l; Text(stringResource(R.string.departures), style = MaterialTheme.typography.titleSmall)
    if (b == null) { if (failed) { Text(stringResource(R.string.ride_failed)); FilledTonalButton({ failed = false; round++ }) { Text(stringResource(R.string.again)) } } else LinearProgressIndicator(Modifier.fillMaxWidth()); return }
    if (b.first.isEmpty()) Text(stringResource(R.string.departures_none))
    LazyColumn(Modifier.heightIn(max = (LocalConfiguration.current.screenHeightDp * .42f).dp)) { items(b.first) { d -> Row(Modifier.fillMaxWidth().padding(vertical = 7.dp), Arrangement.spacedBy(10.dp), Alignment.CenterVertically) {
        Box(Modifier.widthIn(min = 76.dp)) { Moment(d.at, true) }; Badge(Leg(d.kind, d.line, "", d.at, d.at, emptyList(), emptyList(), d.cancelled, d.color))
        Text(d.to, Modifier.weight(1f), textDecoration = if (d.cancelled) TextDecoration.LineThrough else null, maxLines = 1, overflow = TextOverflow.Ellipsis)
        if (d.at.track.isNotEmpty()) Text(if (d.kind == "bus" && !d.at.pole) d.at.track else stringResource(d.at.where, d.at.track), style = MaterialTheme.typography.bodySmall, fontWeight = FontWeight.Bold, maxLines = 1) } } }
    Source(b.second) }
