package app.viaro

import androidx.activity.compose.BackHandler
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.clickable
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.text.DateFormat
import java.util.Date

private fun hour(t: Long) = DateFormat.getTimeInstance(DateFormat.SHORT).format(Date(t))
private fun span(ms: Long) = showTime(ms / 1000.0)

@Composable fun TripsScreen(app: ViaroApp, onClose: () -> Unit, onTour: (Tour) -> Unit, onPick: (Logged) -> Unit) {
    val l by app.trips.all.collectAsStateWithLifecycle(); val s = app.settings; BackHandler(onBack = onClose)
    Surface(Modifier.fillMaxSize()) { Column(Modifier.safeDrawingPadding()) {
        Row(Modifier.padding(8.dp), verticalAlignment = Alignment.CenterVertically) { IconButton(onClose) { Icon(Icons.back, stringResource(R.string.close)) }; Text(stringResource(R.string.trips), style = MaterialTheme.typography.titleLarge) }
        val tours by app.tours.all.collectAsStateWithLifecycle(); val scope = rememberCoroutineScope(); var said by remember { mutableStateOf("") }; val res = androidx.compose.ui.platform.LocalResources.current; var gone by remember { mutableStateOf<Tour?>(null) }
        val open = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { u -> if (u != null) scope.launch { said = ""; val t = withContext(Dispatchers.IO) { try { app.tours.import(u) } catch (e: Exception) { android.util.Log.w("viaro", "tour: ${e.message}"); null } }; if (t == null) said = res.getString(R.string.tour_none) else onTour(t) } }
        Row(Modifier.padding(horizontal = 16.dp), verticalAlignment = Alignment.CenterVertically) { Text(stringResource(R.string.tours), Modifier.weight(1f), style = MaterialTheme.typography.titleMedium); OutlinedButton({ open.launch(arrayOf("*/*")) }) { Text(stringResource(R.string.tour_open)) } }
        Text(said.ifEmpty { stringResource(R.string.tours_text) }, Modifier.padding(horizontal = 16.dp, vertical = 4.dp), style = MaterialTheme.typography.bodySmall)
        Column(Modifier.heightIn(max = 260.dp).verticalScroll(rememberScrollState())) { tours.forEach { t -> Row(Modifier.fillMaxWidth().clickable { onTour(t) }.padding(start = 16.dp), verticalAlignment = Alignment.CenterVertically) { Sign("route", 22.dp); Column(Modifier.weight(1f).padding(horizontal = 12.dp)) { Text(t.name, maxLines = 1, overflow = TextOverflow.Ellipsis); Text(showMetres(t.metres), style = MaterialTheme.typography.bodySmall) }
            if (gone === t) TextButton({ app.tours.delete(t); gone = null }) { Text(stringResource(R.string.delete_sure)) } else IconButton({ gone = t }) { Icon(Icons.close, stringResource(R.string.delete)) } } } }
        HorizontalDivider(Modifier.padding(vertical = 8.dp))
        Row(Modifier.fillMaxWidth().clickable { s.logTrips = !s.logTrips }.padding(horizontal = 16.dp, vertical = 4.dp), verticalAlignment = Alignment.CenterVertically) { Text(stringResource(R.string.trips_log), Modifier.weight(1f)); Switch(s.logTrips, { s.logTrips = it }) }
        Text(stringResource(R.string.trips_text), Modifier.padding(horizontal = 16.dp, vertical = 4.dp), style = MaterialTheme.typography.bodySmall)
        if (l.isNotEmpty()) Text(stringResource(R.string.trips_sum, l.size, showMetres(l.sumOf { it.metres }), span(l.sumOf { it.took })), Modifier.padding(16.dp, 8.dp), fontWeight = FontWeight.SemiBold)
        LazyColumn(Modifier.fillMaxSize()) { items(l, { it.id }) { x -> Column(Modifier.fillMaxWidth().clickable { onPick(x) }.padding(horizontal = 16.dp, vertical = 11.dp)) {
            Text(x.name, style = MaterialTheme.typography.titleMedium, maxLines = 1, overflow = TextOverflow.Ellipsis)
            Text("${DateFormat.getDateInstance(DateFormat.MEDIUM).format(Date(x.start))} · ${hour(x.start)}–${hour(x.end)} · ${showMetres(x.metres)} · ${span(x.took)}", style = MaterialTheme.typography.bodyMedium) } } }
    } }
}

/** One trip, below the map that shows its line. */
@Composable fun LoggedPanel(app: ViaroApp, x: Logged, l: List<Moment>, modifier: Modifier, onClose: () -> Unit) = ElevatedCard(modifier) { Column(Modifier.padding(16.dp), Arrangement.spacedBy(8.dp)) {
    val scope = rememberCoroutineScope(); val height = { m: Moment -> app.relief.height(m.lat, m.lon) }; var sure by remember(x) { mutableStateOf(false) }; var said by remember(x) { mutableStateOf("") }; val res = androidx.compose.ui.platform.LocalResources.current
    val save = rememberLauncherForActivityResult(ActivityResultContracts.CreateDocument("application/gpx+xml")) { u -> if (u != null) scope.launch { said = withContext(Dispatchers.IO) { try { app.trips.gpx(x, u, height); res.getString(R.string.exported) } catch (e: Exception) { res.getString(R.string.failed, e.message ?: "") } } } }
    val profile by produceState(DoubleArray(0) to DoubleArray(0), l) { value = withContext(Dispatchers.IO) { TripLog.profile(l, height) } }
    Row { Column(Modifier.weight(1f)) { Text(x.name, style = MaterialTheme.typography.titleLarge, maxLines = 1, overflow = TextOverflow.Ellipsis)
        Text("${DateFormat.getDateInstance(DateFormat.MEDIUM).format(Date(x.start))} · ${hour(x.start)}–${hour(x.end)}", style = MaterialTheme.typography.bodyMedium) }; IconButton(onClose) { Icon(Icons.close, stringResource(R.string.close)) } }
    @Composable fun value(name: Int, v: String) = Column { Text(v, style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.Bold); Text(stringResource(name), style = MaterialTheme.typography.bodySmall) }
    val moving = (x.took - x.standing).coerceAtLeast(1)
    Row(Modifier.fillMaxWidth(), Arrangement.SpaceBetween) { value(R.string.trip_way, showMetres(x.metres)); value(R.string.trip_time, span(x.took)); value(R.string.trip_standing, span(x.standing)) ; value(R.string.trip_average, "${Units.speed(x.metres / moving * 1000)} ${Units.speedUnit}"); value(R.string.trip_top, "${Units.speed(x.top / 3.6)} ${Units.speedUnit}") }
    val (at, h) = profile
    if (h.isNotEmpty()) { val low = h.min(); val high = h.max(); val (up, down) = remember(profile) { TripLog.climb(h) }; val ink = MaterialTheme.colorScheme.primary
        Canvas(Modifier.fillMaxWidth().height(56.dp)) { val top = maxOf(high - low, 60.0); val all = at.last().coerceAtLeast(1.0); val p = Path(); var was = -9f
            for (i in h.indices) { val u = (at[i] / all * size.width).toFloat(); val v = (size.height * (.96 - (h[i] - low) / top * .9)).toFloat(); if (i == 0) p.moveTo(u, v) else if (u - was >= 1f || i == h.size - 1) p.lineTo(u, v) else continue; was = u }
            drawPath(p, ink, style = Stroke(2.dp.toPx())); val f = Path().apply { addPath(p); lineTo(size.width, size.height); lineTo(0f, size.height); close() }; drawPath(f, ink, alpha = .15f); drawLine(ink, Offset(0f, size.height), Offset(size.width, size.height), alpha = .4f) }
        Climb(up, down, "${low.toInt()}–${high.toInt()} m") }
    if (said.isNotEmpty()) Text(said)
    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) { Button({ val p = DoubleArray(l.size * 2) { if (it % 2 == 0) l[it / 2].lat else l[it / 2].lon }; onClose(); app.session.follow(x.name, p) }, enabled = l.size > 5) { Text(stringResource(R.string.tour_follow)) }; OutlinedButton({ save.launch("viaro-${java.time.Instant.ofEpochMilli(x.start).atZone(java.time.ZoneId.systemDefault()).toLocalDateTime().toString().take(16).replace(':', '-')}.gpx") }) { Text(stringResource(R.string.trip_save)) }
        TextButton({ if (sure) { app.trips.delete(x); onClose() } else sure = true }) { Text(stringResource(if (sure) R.string.delete_sure else R.string.delete)) } }
} }
