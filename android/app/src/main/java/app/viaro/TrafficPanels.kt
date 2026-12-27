package app.viaro

import android.content.Intent
import android.net.Uri
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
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
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import kotlinx.coroutines.launch

/** The next message ahead while driving. A touch shows its full text. */
@Composable fun TroubleBar(l: List<Trouble>, at: Double, modifier: Modifier = Modifier) {
    val x = l.firstOrNull { it.to > at && it.from - at < 20_000 } ?: return; var open by remember(x.id) { mutableStateOf(false) }; val c = LocalContext.current; val red = x.kind in listOf("jam", "closure", "accident", "wrong_way")
    Column(modifier.fillMaxWidth().clip(RoundedCornerShape(14.dp)).background(if (red) Color(0xFFB3261E) else Color(0xFF8A5300)).clickable { open = !open }.padding(horizontal = 12.dp, vertical = 8.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically) { Text(Words.troubleIcon(x.kind), fontSize = 20.sp)
            Text(Words.trouble(c, x.kind) + if (x.lost >= 60) "  +" + (if (x.stated) "" else "~") + showTime(x.lost.toDouble()) else "", Modifier.padding(start = 10.dp).weight(1f), color = Color.White, fontSize = 18.sp, fontWeight = FontWeight.SemiBold, maxLines = 1, overflow = TextOverflow.Ellipsis)
            Text(if (x.from > at) showMetres(x.from - at) else stringResource(R.string.here), color = Color.White, fontSize = 18.sp, fontWeight = FontWeight.Bold) }
        if (open) Text(x.text.ifEmpty { where(x) }, color = Color.White, fontSize = 15.sp)
        else where(x).let { if (it.isNotEmpty()) Text(it, color = Color.White, fontSize = 14.sp, maxLines = 1, overflow = TextOverflow.Ellipsis) }
    }
}
private fun where(x: Trouble) = listOf(x.road, listOf(x.a, x.b).filter { it.isNotEmpty() }.distinct().joinToString(" – ")).filter { it.isNotEmpty() }.joinToString("  ")

@Composable fun TroubleSummary(s: Session, l: List<Trouble>) {
    val gone by s.avoided.collectAsStateWithLifecycle(); val c = LocalContext.current
    if (gone.isNotEmpty()) Text(stringResource(if ("closure" in gone) R.string.avoiding_closure else R.string.avoiding_jam), color = MaterialTheme.colorScheme.primary)
    l.take(3).forEach { Text(Words.troubleIcon(it.kind) + " " + Words.trouble(c, it.kind) + " · " + where(it), maxLines = 1, overflow = TextOverflow.Ellipsis) }
}

@Composable fun TrafficSettings(app: ViaroApp) {
    val s = app.settings; val st by app.traffic.state.collectAsStateWithLifecycle(); var key by remember { mutableStateOf(s.trafficKey) }; val scope = rememberCoroutineScope(); val c = LocalContext.current
    var on by remember { mutableStateOf(s.traffic) }
    Row(Modifier.fillMaxWidth().clickable { on = !on; s.traffic = on }.padding(vertical = 4.dp), verticalAlignment = Alignment.CenterVertically) { Text(stringResource(R.string.traffic_show), Modifier.weight(1f)); Switch(on, { on = it; s.traffic = it }) }
    Text(stringResource(R.string.traffic_open), style = MaterialTheme.typography.bodyMedium)
    Text(stringResource(R.string.traffic_text), style = MaterialTheme.typography.bodyMedium)
    OutlinedButton({ try { c.startActivity(Intent(Intent.ACTION_VIEW, Uri.parse("https://api-manager.opentransportdata.swiss/"))) } catch (_: Exception) {} }) { Text(stringResource(R.string.traffic_get_key)) }
    OutlinedTextField(key, { key = it }, Modifier.fillMaxWidth(), singleLine = true, label = { Text(stringResource(R.string.traffic_key)) }, visualTransformation = PasswordVisualTransformation())
    Row(horizontalArrangement = Arrangement.spacedBy(12.dp), verticalAlignment = Alignment.CenterVertically) {
        Button({ key = key.trim().removePrefix("Bearer ").filter { it > ' ' && it < '\u007f' }; s.trafficKey = key; scope.launch { app.traffic.refresh(true) } }, enabled = key != s.trafficKey || key.isNotEmpty()) { Text(stringResource(R.string.traffic_check)) }
        when (st) { Traffic.State.OK -> R.string.traffic_ok; Traffic.State.KEY -> R.string.traffic_bad_key; Traffic.State.NET -> R.string.traffic_no_net; Traffic.State.LOADING -> R.string.traffic_loading; Traffic.State.OFF -> null }?.let { Text(stringResource(it), Modifier.weight(1f)) }
    }
    Text(stringResource(R.string.traffic_source), style = MaterialTheme.typography.bodySmall)
}
