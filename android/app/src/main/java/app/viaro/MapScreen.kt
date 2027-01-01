package app.viaro

import android.content.Context
import android.os.Bundle
import android.util.Log
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.rememberUpdatedState
import kotlinx.coroutines.launch
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.viewinterop.AndroidView
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleEventObserver
import androidx.lifecycle.compose.LocalLifecycleOwner
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import org.maplibre.android.camera.CameraPosition
import org.maplibre.android.geometry.LatLng
import org.maplibre.android.maps.MapLibreMap
import org.maplibre.android.maps.MapLibreMapOptions
import org.maplibre.android.maps.MapView
import org.maplibre.android.maps.Style

/** The last view of the map, kept across restarts. */
private class CameraMemory(c: Context) {
    private val p = c.getSharedPreferences("camera", Context.MODE_PRIVATE)
    fun load(): CameraPosition = CameraPosition.Builder().target(LatLng(p.getFloat("lat", 46.9f).toDouble(), p.getFloat("lon", 8.2f).toDouble()))
        .zoom(p.getFloat("zoom", 7f).toDouble()).tilt(p.getFloat("tilt", 0f).toDouble()).bearing(p.getFloat("bearing", 0f).toDouble()).build()
    fun save(c: CameraPosition) { val t = c.target ?: return
        p.edit().putFloat("lat", t.latitude.toFloat()).putFloat("lon", t.longitude.toFloat()).putFloat("zoom", c.zoom.toFloat())
            .putFloat("tilt", c.tilt.toFloat()).putFloat("bearing", c.bearing.toFloat()).apply() }
}

@Composable
fun MapScreen(stamp: Long?, dark: Boolean, driver: MapDriver, modifier: Modifier = Modifier, onTap: (LatLng) -> Unit, onHold: (LatLng) -> Unit, onDrawn: () -> Unit) {
    val context = LocalContext.current; val tapped by rememberUpdatedState(onTap); val held by rememberUpdatedState(onHold)  // the map is made once, what a touch means changes
    val lifecycle = LocalLifecycleOwner.current.lifecycle
    val memory = remember { CameraMemory(context) }
    var map by remember { mutableStateOf<MapLibreMap?>(null) }
    val view = remember {
        MapView(context, MapLibreMapOptions.createFromAttributes(context).camera(memory.load()).logoEnabled(false).maxPitchPreference(60.0)).apply {
            onCreate(null as Bundle?); if (android.os.Build.VERSION.SDK_INT >= 26) defaultFocusHighlightEnabled = false  // a grey veil over the map after a key is pressed
            // Says in the log when the map took long to fill.
            addOnDidBecomeIdleListener { val since = MapSource.asked; if (since > 0) { MapSource.asked = 0; Log.i("viaro", "map complete after ${android.os.SystemClock.elapsedRealtime() - since} ms") } }
            getMapAsync { m -> map = m; driver.attach(m, this); m.addOnMapClickListener { tapped(it); true }; m.addOnMapLongClickListener { held(it); true } }
        }
    }
    DisposableEffect(lifecycle, view) {
        // Follow the lifecycle exactly, whatever state it is in when we join or leave.
        val observer = LifecycleEventObserver { _, e ->
            when (e) {
                Lifecycle.Event.ON_START -> view.onStart()
                Lifecycle.Event.ON_RESUME -> { view.onResume(); driver.run(true) }
                Lifecycle.Event.ON_PAUSE -> { map?.let { memory.save(it.cameraPosition) }; driver.run(false); view.onPause() }
                Lifecycle.Event.ON_STOP -> view.onStop()
                else -> {}
            }
        }
        lifecycle.addObserver(observer)
        onDispose {
            lifecycle.removeObserver(observer); driver.detach()
            if (lifecycle.currentState.isAtLeast(Lifecycle.State.RESUMED)) view.onPause()
            if (lifecycle.currentState.isAtLeast(Lifecycle.State.STARTED)) view.onStop()
            view.onDestroy()
        }
    }
    val top = WindowInsets.safeDrawing.getTop(LocalDensity.current); val right = WindowInsets.safeDrawing.getRight(LocalDensity.current, LocalLayoutDirection.current)
    LaunchedEffect(map, top, right) { map?.uiSettings?.setCompassMargins(0, top + 260, right + 24, 0) }
    val wanted by rememberUpdatedState(dark); val later = rememberCoroutineScope()
    LaunchedEffect(dark) { driver.recolour(dark) }
    LaunchedEffect(map, stamp) {
        val dark = wanted
        val m = map ?: return@LaunchedEffect; if (stamp == null) return@LaunchedEffect  // not looked yet which maps there are
        try {
            val icons = withContext(Dispatchers.Default) { PoiIcons.all(context, dark).map { android.util.Pair(it.key, it.value) }.toTypedArray() }
            val style = Style.Builder().fromJson(MapStyle.json(context, dark, stamp))
                .withImage("dot", MapStyle.symbol(context, false), true).withImage("triangle", MapStyle.symbol(context, true), true).withBitmapImages(*icons)
            m.setStyle(style) { driver.styled(it, dark); onDrawn(); if (wanted != dark) later.launch { driver.recolour(wanted) } }
        }
        catch (e: CancellationException) { throw e } catch (e: Exception) { Log.e("viaro", "style", e) }
    }
    AndroidView({ view }, modifier)
}
