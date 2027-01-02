package app.viaro

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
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
import java.text.DateFormat
import java.util.Date

private val panel = Color(0xFF1C2430)

/** Destinations as they stand on the sign above the road. */
@Composable private fun SignBoard(s: Sign, nr: String, junction: String, dim: Boolean, modifier: Modifier = Modifier) {
    val land = Units.land; val fast = s.motorway || land.aIsMotorway && s.ref.startsWith("A"); val (c, ink) = land.sign(fast, s.trunk); val (tag, tagInk) = land.number(fast, s.trunk)
    Column(modifier.clip(RoundedCornerShape(8.dp)).background(if (dim) c.copy(alpha = .55f) else c).border(1.5.dp, ink.copy(alpha = if (dim) .5f else 1f), RoundedCornerShape(8.dp)).padding(horizontal = 10.dp, vertical = 6.dp)) {
        if (nr.isNotEmpty() || junction.isNotEmpty()) Row(verticalAlignment = Alignment.CenterVertically) {
            if (nr.isNotEmpty()) Text(nr, Modifier.background(ink, RoundedCornerShape(4.dp)).padding(horizontal = 5.dp), color = c, fontSize = 14.sp, fontWeight = FontWeight.Bold)
            Text(junction, Modifier.padding(start = 6.dp), color = ink, fontSize = 14.sp, maxLines = 1, overflow = TextOverflow.Ellipsis)
        }
        Row(verticalAlignment = Alignment.CenterVertically) {
            if (s.ref.isNotEmpty()) Text(s.ref, Modifier.padding(end = 8.dp).background(tag, RoundedCornerShape(3.dp)).padding(horizontal = 5.dp), color = tagInk, fontSize = 15.sp, fontWeight = FontWeight.Bold, maxLines = 1)
            Text(s.to.take(4).joinToString(" · "), color = ink, fontSize = 18.sp, fontWeight = FontWeight.SemiBold, maxLines = 2, overflow = TextOverflow.Ellipsis)
        }
    }
}

/** Next instruction, lanes and signs. */
@Composable fun TurnPanel(t: Trip, n: NavState?, busy: Boolean, modifier: Modifier = Modifier) {
    Column(modifier.clip(RoundedCornerShape(18.dp)).background(panel).padding(12.dp), Arrangement.spacedBy(8.dp)) {
        if (n == null || busy || n.off) { Row(verticalAlignment = Alignment.CenterVertically) { CircularProgressIndicator(Modifier.size(26.dp), color = Color.White, strokeWidth = 3.dp); Text(stringResource(if (busy || n?.off == true) R.string.rerouting else R.string.starting), Modifier.padding(start = 14.dp), color = Color.White, fontSize = 20.sp) }; return@Column }
        val m = t.turns.getOrNull(n.next) ?: return@Column; val h = t.hints.getOrNull(n.hint)
        Row(verticalAlignment = Alignment.CenterVertically) {
            TurnArrow(m, 68.dp, Color.White)
            Column(Modifier.padding(start = 12.dp).weight(1f)) {
                Text(if (n.inLane || n.toNext < 15) stringResource(R.string.now_lane) else showMetres(n.toNext), color = Color.White, fontSize = 32.sp, fontWeight = FontWeight.Bold, maxLines = 1)
                val road = listOf(m.ref, m.name).filter { it.isNotEmpty() }.joinToString("  ")
                val last = m.type == "arrive"; Text(if (last) placeName(t.targetAt(m.at)) else if (road.isEmpty() || m.sign != null && m.sign.to.isNotEmpty()) Words.turn(LocalContext.current, m) else road, color = Color(0xFFD5DCE6), fontSize = 18.sp, maxLines = 2, overflow = TextOverflow.Ellipsis)
            }
        }
        val near = if (m.type.startsWith("exit") || m.type.startsWith("keep")) 3000 else 1200
        if (n.toNext < near && m.sign != null && m.sign.to.isNotEmpty()) SignBoard(m.sign, m.nr, m.junction, false, Modifier.fillMaxWidth())
        val fast = n.cls <= 3
        if (n.toNext < (if (fast) 1500 else 350) && m.lanes.size > 1) Lanes(m.lanes, Color.White, Modifier.align(Alignment.CenterHorizontally))
        else if (h != null && h.lanes.size > 1) Lanes(h.lanes, Color(0xFFBFE3C8), Modifier.align(Alignment.CenterHorizontally))  // stay in these lanes
        val after = t.turns.getOrNull(n.next + 1)
        if (after != null && after.at - m.at < 350 && after.type != "arrive" && after.type != "merge" && n.toNext < 1500) Row(verticalAlignment = Alignment.CenterVertically) { Text(stringResource(R.string.then), color = Color(0xFFD5DCE6), fontSize = 16.sp); Spacer(Modifier.width(8.dp)); TurnArrow(after, 30.dp, Color(0xFFD5DCE6)) }
    }
}

/** All there is room for in the small window above other apps. */
@Composable fun SmallWindow(t: Trip, n: NavState?, busy: Boolean) = Row(Modifier.fillMaxSize().background(panel).padding(horizontal = 10.dp, vertical = 6.dp), verticalAlignment = Alignment.CenterVertically) {
    val m = if (n == null || busy || n.off) null else t.turns.getOrNull(n.next)
    if (m == null || n == null) { Text(stringResource(if (busy || n?.off == true) R.string.rerouting else R.string.starting), color = Color.White, fontSize = 18.sp); return@Row }
    TurnArrow(m, 68.dp, Color.White)
    Column(Modifier.padding(start = 8.dp).weight(1f)) {
        Text(if (n.inLane || n.toNext < 15) stringResource(R.string.now_lane) else showMetres(n.toNext), color = Color.White, fontSize = 30.sp, fontWeight = FontWeight.Bold, maxLines = 1)
        Text(if (m.type == "arrive") placeName(t.targetAt(m.at)) else listOf(m.ref, m.name).filter { it.isNotEmpty() }.joinToString("  ").ifEmpty { Words.turn(LocalContext.current, m) }, color = Color(0xFFD5DCE6), fontSize = 16.sp, maxLines = 2, overflow = TextOverflow.Ellipsis)
        Text(DateFormat.getTimeInstance(DateFormat.SHORT).format(Date(System.currentTimeMillis() + (n.seconds * 1000).toLong())) + " · " + showMetres(n.left), color = Color(0xFFD5DCE6), fontSize = 14.sp, maxLines = 1)
    }
}

/** The speed camera ahead and the limit there. */
@Composable fun CameraBar(x: Cam, at: Double, modifier: Modifier = Modifier) = Row(modifier.fillMaxWidth().clip(RoundedCornerShape(14.dp)).background(Color(0xFFF9A825)).padding(horizontal = 12.dp, vertical = 8.dp), verticalAlignment = Alignment.CenterVertically) {
    Sign("camera", 26.dp, tint = Color.Black); Text(stringResource(R.string.camera), Modifier.padding(start = 10.dp).weight(1f), color = Color.Black, fontSize = 19.sp, fontWeight = FontWeight.SemiBold)
    Text(showMetres((x.at - at).coerceAtLeast(0.0)), color = Color.Black, fontSize = 19.sp, fontWeight = FontWeight.Bold)
    if (x.limit > 0) Box(Modifier.padding(start = 10.dp).size(40.dp).background(Color.White, CircleShape).border(4.dp, Color(0xFFD50000), CircleShape), Alignment.Center) { Text("${Units.limit(x.limit)}", color = Color.Black, fontSize = 15.sp, fontWeight = FontWeight.Bold) }
}

@Composable fun SpeedBadge(speed: Double, limit: Int, blind: Boolean, modifier: Modifier = Modifier) {
    val k = Units.speed(speed); val known = limit in 5..200; val sign = Units.limit(limit); val over = !blind && known && k > sign + (if (Units.miles) 2 else 3)
    Row(modifier, verticalAlignment = Alignment.CenterVertically) {
        Column(Modifier.clip(RoundedCornerShape(14.dp)).background(if (over) Color(0xFFC62828) else panel).padding(horizontal = 12.dp, vertical = 6.dp).widthIn(min = 44.dp), horizontalAlignment = Alignment.CenterHorizontally) {
            Text(if (blind) "–" else "$k", color = Color.White, fontSize = 26.sp, fontWeight = FontWeight.Bold); Text(Units.speedUnit, color = Color.White.copy(alpha = .8f), fontSize = 11.sp)
        }
        if (known) Box(Modifier.padding(start = 6.dp).size(52.dp).background(Color.White, CircleShape).border(6.dp, Color(0xFFD50000), CircleShape), Alignment.Center) { Text("$sign", color = Color.Black, fontSize = if (sign > 99) 17.sp else 20.sp, fontWeight = FontWeight.Bold) }
    }
}

/** Arrival, distance left, and what one can do on the way. */
@Composable fun TripBar(t: Trip, n: NavState?, session: Session, settings: Settings, modifier: Modifier = Modifier, onStops: () -> Unit, onAlong: () -> Unit) {
    val voice = (LocalContext.current.applicationContext as ViaroApp).voice; var sure by remember { mutableStateOf(false) }
    LaunchedEffect(sure) { if (sure) { kotlinx.coroutines.delay(5000); sure = false } }
    ElevatedCard(modifier) { Column(Modifier.padding(horizontal = 14.dp, vertical = 8.dp)) {
        val left = n?.seconds ?: t.seconds; val draft by session.draft.collectAsStateWithLifecycle(); val stops = draft ?: session.remaining(t); val gone by session.skipped.collectAsStateWithLifecycle()
        NextStop(stops, gone, session, onStops)
        Row(verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f)) {
                Text(DateFormat.getTimeInstance(DateFormat.SHORT).format(Date(System.currentTimeMillis() + (left * 1000).toLong())), fontSize = 24.sp, fontWeight = FontWeight.Bold)
                Text(showTime(left) + " · " + showMetres(n?.left ?: t.metres), maxLines = 2)
            }
            Icon(if (settings.voiceOn) Icons.volume else Icons.mute, stringResource(R.string.voice), Modifier.clip(CircleShape).clickable { settings.voiceOn = !settings.voiceOn; if (!settings.voiceOn) voice.stop() }.padding(12.dp).size(26.dp))
            FilledTonalButton(onAlong, contentPadding = PaddingValues(horizontal = 14.dp)) { Text(stringResource(R.string.on_the_way)) }
            Spacer(Modifier.width(8.dp))
            Button({ if (sure) session.end() else sure = true }, colors = ButtonDefaults.buttonColors(containerColor = Color(0xFFC62828), contentColor = Color.White), contentPadding = PaddingValues(horizontal = 14.dp)) { Text(stringResource(if (sure) R.string.end_sure else R.string.end)) }
        }
    } }
}

/** A message with the time of arrival; the user picks the app and the person, and sends it. */
fun shareArrival(c: android.content.Context, name: String, at: Long) { val time = android.text.format.DateFormat.getTimeFormat(c).format(Date(at))
    try { c.startActivity(android.content.Intent.createChooser(android.content.Intent(android.content.Intent.ACTION_SEND).setType("text/plain").putExtra(android.content.Intent.EXTRA_TEXT, if (name.isEmpty()) c.getString(R.string.arrival_text, time) else c.getString(R.string.arrival_text_at, time, name)), null)) } catch (e: Exception) { android.util.Log.w("viaro", "share: ${e.message}") } }

/** Fuel, parking, food ... ahead on the route; one tap adds a stop. */
@Composable fun AlongPanel(session: Session, modifier: Modifier = Modifier, onTouch: () -> Unit, flags: Int, onFlags: () -> Unit, onStops: () -> Unit, onClose: () -> Unit) {
    val kinds = listOf("fuel" to R.string.k_fuel, "charging" to R.string.k_charging, "rest_area,services" to R.string.k_rest, "parking" to R.string.k_parking, "restaurant,fast_food,cafe" to R.string.k_food, "toilets" to R.string.k_toilets, "supermarket" to R.string.k_supermarket)
    var kind by remember { mutableStateOf<String?>(null) }; var found by remember { mutableStateOf<List<Place>?>(null) }; val c = LocalContext.current
    LaunchedEffect(kind) { found = null; kind?.let { found = session.along(it) } }
    ElevatedCard(modifier) { Column(Modifier.padding(12.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically) { Text(stringResource(R.string.on_the_way), Modifier.weight(1f), style = MaterialTheme.typography.titleMedium); IconButton(onClose) { Icon(Icons.close, stringResource(R.string.close)) } }
        // Two equal columns with room between them: to be hit without looking twice.
        if (kind == null) Column(verticalArrangement = Arrangement.spacedBy(10.dp)) { kinds.chunked(2).forEach { two -> Row(Modifier.fillMaxWidth(), Arrangement.spacedBy(10.dp)) { two.forEach { (k, r) -> FilledTonalButton({ onTouch(); kind = k }, Modifier.weight(1f).height(56.dp), contentPadding = PaddingValues(horizontal = 14.dp)) { SignText(k.substringBefore(','), stringResource(r), Modifier.fillMaxWidth(), size = 22.dp) } }; if (two.size == 1) FilledTonalButton({ onTouch(); onStops() }, Modifier.weight(1f).height(56.dp), contentPadding = PaddingValues(horizontal = 14.dp)) { SignText("area", stringResource(R.string.stops), Modifier.fillMaxWidth(), size = 22.dp) } } } }
        if (kind == null) Row(Modifier.padding(top = 10.dp), Arrangement.spacedBy(10.dp)) { FilledTonalButton({ onClose(); session.arrival()?.let { (name, at) -> shareArrival(c, name, at) } }, Modifier.weight(1f).height(56.dp), contentPadding = PaddingValues(horizontal = 14.dp)) { SignText("share", stringResource(R.string.share_arrival), Modifier.fillMaxWidth(), size = 22.dp) }
            if (flags > 0) FilledTonalButton({ onTouch(); onFlags() }, Modifier.weight(1f).height(56.dp), contentPadding = PaddingValues(horizontal = 14.dp)) { SignText("flag", stringResource(R.string.flags) + " ($flags)", Modifier.fillMaxWidth(), size = 22.dp) } else Spacer(Modifier.weight(1f)) }
        if (kind == null) Unit
        else if (found == null) LinearProgressIndicator(Modifier.fillMaxWidth())
        else if (found!!.isEmpty()) Text(stringResource(R.string.nothing_ahead), Modifier.padding(12.dp))
        else LazyColumn(Modifier.heightIn(max = 300.dp)) { items(found!!) { p -> Row(Modifier.fillMaxWidth().clickable { session.addStop(p); onClose() }.padding(vertical = 12.dp), verticalAlignment = Alignment.CenterVertically) {
            Sign(p.cls); Spacer(Modifier.width(12.dp)); Column(Modifier.weight(1f)) { Text(p.name.ifEmpty { Words.kind(LocalContext.current, p.cls) }, maxLines = 1, overflow = TextOverflow.Ellipsis, fontSize = 17.sp); if (p.city.isNotEmpty()) Text(p.city, style = MaterialTheme.typography.bodySmall) }; Text(showMetres(p.ahead), fontWeight = FontWeight.Bold)
        } } }
    } }
}
