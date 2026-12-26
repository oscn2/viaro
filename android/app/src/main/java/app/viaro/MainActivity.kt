package app.viaro

import android.Manifest
import android.os.Build
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.layout.*
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.lifecycle.compose.LocalLifecycleOwner
import androidx.lifecycle.repeatOnLifecycle
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.withContext
import org.maplibre.android.camera.CameraPosition
import org.maplibre.android.camera.CameraUpdateFactory
import org.maplibre.android.maps.MapLibreMap

class MainActivity : ComponentActivity() {
    private val app get() = application as ViaroApp
    private val askNotifications = registerForActivityResult(ActivityResultContracts.RequestPermission()) { ImportService.start(this) }

    override fun onCreate(savedInstanceState: Bundle?) {
        if (savedInstanceState == null && !app.health.safeMode) app.health.startBegins()
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        setContent {
            val scheme = if (isSystemInDarkTheme()) darkColorScheme(primary = Color(0xFFFFB068)) else lightColorScheme(primary = Color(0xFFB85A00))
            MaterialTheme(scheme) { Screen() }
        }
    }
    override fun onStop() { super.onStop(); app.health.startWorked() }  // leaving normally is not a failed start

    private fun download() {
        if (Build.VERSION.SDK_INT >= 33) askNotifications.launch(Manifest.permission.POST_NOTIFICATIONS) else ImportService.start(this)
    }

    @Composable private fun Screen() {
        val region by app.regions.current.collectAsStateWithLifecycle()
        var status by remember { mutableStateOf<ImportStatus?>(null) }
        var checked by remember { mutableStateOf(false) }
        var map by remember { mutableStateOf<MapLibreMap?>(null) }
        var drawn by remember { mutableStateOf(false) }
        val lifecycle = LocalLifecycleOwner.current.lifecycle
        LaunchedEffect(Unit) {
            lifecycle.repeatOnLifecycle(Lifecycle.State.STARTED) {
                while (true) {
                    status = withContext(Dispatchers.IO) { if (!app.health.safeMode) app.regions.refresh(Regions.SWITZERLAND.id); ImportStatus.read(this@MainActivity) }
                    checked = true; delay(if (status?.running == true) 600 else 2000)
                }
            }
        }
        // An import that was cut off (killed, power lost) goes on by itself.
        val interrupted = status?.let { !it.running && it.phase <= ImportStatus.Phase.PROCESS } == true
        LaunchedEffect(interrupted) { if (interrupted && !app.health.safeMode) ImportService.start(this@MainActivity) }
        LaunchedEffect(drawn) { if (drawn) { delay(4000); app.health.startWorked() } }

        Box(Modifier.fillMaxSize()) {
            MapScreen(region, Modifier.fillMaxSize(), onReady = { map = it }, onDrawn = { drawn = true })
            Column(Modifier.align(Alignment.BottomCenter).safeDrawingPadding().padding(12.dp).padding(bottom = 20.dp).widthIn(max = 420.dp)) {
                if (app.health.safeMode) Panel { Text(stringResource(R.string.safe_mode)); Button({ app.health.startWorked(); restart() }) { Text(stringResource(R.string.safe_mode_leave)) } }
                else if (checked && (region == null || status?.running == true)) DataPanel(status, region != null)
            }
            FilledTonalButton({ map?.let { m ->
                val c = m.cameraPosition; val flat = c.tilt < 20
                m.animateCamera(CameraUpdateFactory.newCameraPosition(CameraPosition.Builder(c).tilt(if (flat) 55.0 else 0.0).build()), 500)
            } }, Modifier.align(Alignment.CenterEnd).safeDrawingPadding().padding(8.dp)) { Text("3D") }
        }
    }

    @Composable private fun Panel(content: @Composable ColumnScope.() -> Unit) =
        ElevatedCard { Column(Modifier.padding(16.dp), Arrangement.spacedBy(10.dp), content = content) }

    @Composable private fun DataPanel(s: ImportStatus?, update: Boolean) = Panel {
        val name = stringResource(Regions.SWITZERLAND.nameRes)
        if (s?.running == true) {
            Text(stringResource(if (s.phase == ImportStatus.Phase.DOWNLOAD) R.string.downloading else R.string.preparing) + "  ${s.percent} %")
            LinearProgressIndicator({ s.percent / 100f }, Modifier.fillMaxWidth())
            TextButton({ ImportService.cancel(this@MainActivity) }) { Text(stringResource(R.string.cancel)) }
        } else if (!update) {
            Text(stringResource(R.string.no_map_title, name), style = MaterialTheme.typography.titleMedium)
            Text(if (s?.phase == ImportStatus.Phase.FAILED) stringResource(R.string.failed, s.message) else stringResource(R.string.no_map_text))
            Button({ download() }) { Text(stringResource(if (s?.phase == ImportStatus.Phase.FAILED) R.string.retry else R.string.download)) }
        }
    }

    private fun restart() {
        startActivity(android.content.Intent.makeRestartActivityTask(componentName)); Runtime.getRuntime().exit(0)
    }
}
