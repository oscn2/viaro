package app.viaro

import android.Manifest
import android.os.Build
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.activity.compose.BackHandler
import androidx.compose.foundation.Image
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.input.pointer.PointerEventPass
import androidx.compose.ui.input.pointer.PointerEventType
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.launch
import androidx.compose.foundation.layout.*
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.lifecycleScope
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.lifecycle.compose.LocalLifecycleOwner
import androidx.lifecycle.repeatOnLifecycle
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.awaitCancellation
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.withContext
import org.maplibre.android.camera.CameraPosition
import org.maplibre.android.camera.CameraUpdateFactory

class MainActivity : ComponentActivity() {
    private val app get() = application as ViaroApp
    private val askLocation = registerForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) { app.locator.need("screen", true); if (app.locator.allowed) app.session.follow.value = true else app.session.message.value = R.string.no_position }
    private var centred = false
    private val imported = kotlinx.coroutines.flow.MutableStateFlow<List<DoubleArray>>(emptyList())
    /** A link was opened, the [n]th: whatever covers the map goes away. [text]: an address the maps do not know, for the search. */
    private data class Asked(val n: Int, val text: String)
    private val linked = kotlinx.coroutines.flow.MutableStateFlow(Asked(0, ""))
    private val askNotifications = registerForActivityResult(ActivityResultContracts.RequestPermission()) { ImportService.start(this, wanted); wanted = emptyList() }

    override fun onCreate(savedInstanceState: Bundle?) {
        if (savedInstanceState == null && !app.health.safeMode) app.health.startBegins()
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        setContent {
            val scheme = if (app.settings.appDark(isSystemInDarkTheme())) darkColorScheme(primary = Color(0xFFFFB068), onPrimary = Color(0xFF3B1D00), primaryContainer = Color(0xFF6B3A00), onPrimaryContainer = Color(0xFFFFDCC0), secondaryContainer = Color(0xFF333B47), onSecondaryContainer = Color(0xFFE6EAF0),
                surface = Color(0xFF1A1F27), surfaceContainerLow = Color(0xFF20262F), surfaceContainer = Color(0xFF20262F), surfaceContainerHigh = Color(0xFF282F3A), surfaceContainerHighest = Color(0xFF303846)) else lightColorScheme(primary = Color(0xFFB85A00), primaryContainer = Color(0xFFFFE2C8), onPrimaryContainer = Color(0xFF5A2B00), secondaryContainer = Color(0xFFE6EAF0), onSecondaryContainer = Color(0xFF1C2430),
                surface = Color(0xFFFFFFFF), surfaceContainerLow = Color(0xFFFDFCFA), surfaceContainer = Color(0xFFF6F4F0), surfaceContainerHigh = Color(0xFFF1EEE9), surfaceContainerHighest = Color(0xFFEAE6E0))
            MaterialTheme(scheme) { Screen() }
        }
        centred = savedInstanceState != null
        if (savedInstanceState == null) { openLink(intent); if (!app.locator.allowed && !app.health.safeMode) askLocation.launch(LOCATION); if (app.locator.allowed && intent?.data == null) app.session.resume() }
    }
    override fun onStart() { super.onStart(); app.session.visible = true; app.locator.need("screen", true) }
    override fun onNewIntent(intent: android.content.Intent) { super.onNewIntent(intent); openLink(intent) }

    /** geo:47.1,8.5?q=47.1,8.5(Name) and google.navigation:q=47.1,8.5 from other apps. */
    private fun openLink(i: android.content.Intent?) {
        @Suppress("DEPRECATION") val f = if (i?.action == android.content.Intent.ACTION_SEND) i.getParcelableExtra(android.content.Intent.EXTRA_STREAM) else i?.data?.takeIf { it.scheme == "content" }
        if (f != null) {  // a file with places
            lifecycleScope.launch { var n = 0; val t = withContext(Dispatchers.IO) { try { n = app.bookmarks.import(f, getString(R.string.my_places)); getString(R.string.imported, n) } catch (e: Exception) { getString(R.string.failed, e.message ?: "") } }
                val tour = withContext(Dispatchers.IO) { try { app.tours.import(f)?.let { it to app.tours.line(it) } } catch (e: Exception) { android.util.Log.w("viaro", "tour: ${e.message}"); null } }  // a GPX file may hold a way, places, or both
                if (tour != null && !app.session.driving) { app.regions.looked.first { it }; linked.value = Asked(linked.value.n + 1, ""); app.session.follow(tour.first.name, tour.second); if (n > 0) android.widget.Toast.makeText(this@MainActivity, t, android.widget.Toast.LENGTH_LONG).show(); return@launch }
                android.widget.Toast.makeText(this@MainActivity, t, android.widget.Toast.LENGTH_LONG).show(); app.bookmarks.all.value.takeLast(200).map { doubleArrayOf(it.place.lat, it.place.lon) }.let { imported.value = it } }
            return
        }
        if (i?.data?.scheme == "app.viaro") { app.edits.signedIn(i.data!!) { ok -> if (ok != null) session().message.value = if (ok) R.string.osm_in else R.string.osm_failed }; return }
        val x = i?.data?.toString()?.let { Addresses.link(it) } ?: return; fun open(p: Place) { linked.value = Asked(linked.value.n + 1, ""); if (app.session.driving) app.session.plan(listOf(p)) else app.session.show(p) }
        if (x.lat != null && x.lon != null) { open(Place(x.name.ifEmpty { getString(R.string.dropped_pin) }, x.lat, x.lon)); return }
        // An address, as the address book sends it: found on the maps of the phone, or the search opens with it.
        lifecycleScope.launch { app.regions.looked.first { it }; val near = app.locator.fix.value?.let { it.lat to it.lon } ?: (46.9 to 8.2)
            val p = withContext(Dispatchers.Default) { Addresses.locate(x.text) { app.regions.search(it, near.first, near.second, 8) } }
            if (p == null) linked.value = Asked(linked.value.n + 1, Addresses.oneLine(x.text)) else open(if (x.name.isEmpty()) p.copy(metres = -1.0) else p.copy(name = x.name, city = Addresses.oneLine(x.text), metres = -1.0)) }
    }
    override fun onStop() { super.onStop(); app.session.visible = false; app.locator.need("screen", false); app.health.startWorked() }  // leaving normally is not a failed start

    /** The app is only a small window above others. */
    private var small by mutableStateOf(false)
    private fun pip() = android.app.PictureInPictureParams.Builder().setAspectRatio(android.util.Rational(16, 9))
    override fun onUserLeaveHint() { super.onUserLeaveHint(); if (Build.VERSION.SDK_INT < 31 && app.session.driving && app.settings.smallWindow) try { enterPictureInPictureMode(pip().build()) } catch (e: RuntimeException) { android.util.Log.w("viaro", "small window: ${e.message}") } }  // switched off in Android, or not there
    override fun onPictureInPictureModeChanged(yes: Boolean, c: android.content.res.Configuration) { super.onPictureInPictureModeChanged(yes, c); small = yes }

    private var wanted: List<RegionSource> = emptyList()
    private fun download(l: List<RegionSource>) {
        if (Build.VERSION.SDK_INT >= 33) { wanted = l; askNotifications.launch(Manifest.permission.POST_NOTIFICATIONS) } else ImportService.start(this, l)
    }

    @Composable private fun Screen() {
        val session = app.session
        val maps by app.regions.all.collectAsStateWithLifecycle(); val looked by app.regions.looked.collectAsStateWithLifecycle(); val mode by session.mode.collectAsStateWithLifecycle(); val nav by session.nav.collectAsStateWithLifecycle(); val fix by app.locator.fix.collectAsStateWithLifecycle()
        val road by session.road.collectAsStateWithLifecycle(); val message by session.message.collectAsStateWithLifecycle(); val following by session.follow.collectAsStateWithLifecycle(); val busy by session.rerouting.collectAsStateWithLifecycle(); val saved by app.bookmarks.all.collectAsStateWithLifecycle(); val topics by app.bookmarks.topics.collectAsStateWithLifecycle(); val marks = remember(saved, topics) { app.bookmarks.visible(saved, topics) }
        var status by remember { mutableStateOf<ImportStatus?>(null) }
        var checked by remember { mutableStateOf(false) }; var interrupted by remember { mutableStateOf(false) }
        var drawn by remember { mutableStateOf(false) }; var shown by remember { mutableStateOf(maps) }
        var back by rememberSaveable { mutableStateOf("") }; var page by rememberSaveable { mutableStateOf("") }  // "", search, settings, along
        val driver = remember { MapDriver(this, session) { app.locator.fix.value } }
        val lifecycle = LocalLifecycleOwner.current.lifecycle; val scope = rememberCoroutineScope()
        LaunchedEffect(Unit) {
            lifecycle.repeatOnLifecycle(Lifecycle.State.STARTED) {
                while (true) {
                    status = withContext(Dispatchers.IO) { if (!app.health.safeMode) app.regions.refresh(); ImportStatus.read(this@MainActivity) }
                    // "running" also depends on the clock, so it has to be asked again each time even if the file did not change
                    interrupted = status?.paused == true
                    checked = true; delay(if (status?.running == true) 600 else 2000)
                }
            }
        }
        // An import that was cut off (killed, power lost) goes on by itself.
        LaunchedEffect(interrupted) { if (interrupted && !app.health.safeMode) ImportService.start(this@MainActivity, emptyList()) }
        LaunchedEffect(maps, checked, app.settings.speedCams, mode is Mode.Driving) { val poor: (Regions.Open) -> Boolean = { app.settings.speedCams && !it.cameras || app.settings.autoUpdate && it.paths && !it.platforms }; val cams = maps.any(poor); if (maps.isNotEmpty() && checked && (app.settings.autoUpdate || cams) && !app.health.safeMode && status?.running != true && status?.phase != ImportStatus.Phase.STOPPED) { delay(if (cams) 5_000 else 60_000); val old = maps.filter { (poor(it) || app.settings.autoUpdate && (app.regions.rules(it.source) < Regions.RULES || System.currentTimeMillis() - it.stamp > (if (RawStore(this@MainActivity).has(it.source)) 14 else 60) * 86_400_000L)) && it.source.url.isNotEmpty() }
            if (!session.driving && old.isNotEmpty() && (app.settings.updateMobile || freeNetwork())) ImportService.start(this@MainActivity, old.map { it.source }) } }
        LaunchedEffect(drawn) { if (drawn) { delay(4000); app.health.startWorked() } }
        LaunchedEffect(drawn, fix != null) { if (drawn && fix != null && !centred) { centred = true; if (mode is Mode.Browse) session.follow.value = true } }

        val trip = (mode as? Mode.Driving)?.trip ?: (mode as? Mode.Preview)?.trip
        var stop by remember { mutableStateOf<Place?>(null) }  // being set: the map shows it from near
        LaunchedEffect(stop) { stop?.let { p -> delay(300); val a = p.area / 111_320.0 * 1.15; if (p.area == 0) driver.goTo(p.lat, p.lon, 15.5) else (a / Math.cos(Math.toRadians(p.lat))).let { b -> driver.showAll(listOf(doubleArrayOf(p.lat - a, p.lon - b), doubleArrayOf(p.lat + a, p.lon + b)), 20) } } }
        LaunchedEffect(trip) { driver.setTrip(trip) }; val ways = (mode as? Mode.Preview)?.ways.orEmpty(); LaunchedEffect(ways, trip) { driver.setOthers(ways.filter { it !== trip }) }
        LaunchedEffect(ways, stop == null) { if (mode is Mode.Preview && trip != null && stop == null) { delay(if (trip.targets.size > 1) 300 else 60); val way = withContext(Dispatchers.Default) { ways.flatMap { it.piece(0.0, it.metres) } }; driver.showAll(way)
            // The panel grows a moment later, with the climb for instance, and would cover the destination.
            var seen = driver.padding; repeat(15) { delay(150); if (!driver.padding.contentEquals(seen) && !session.follow.value) { seen = driver.padding; driver.showAll(way) } } } }
        val camera by session.camera.collectAsStateWithLifecycle(); var wish by remember { mutableStateOf<Wish?>(null) }
        val troubles by session.troubles.collectAsStateWithLifecycle(); LaunchedEffect(troubles, trip, drawn) { driver.setTroubles(troubles) }
        LaunchedEffect(nav, trip) { if (mode is Mode.Driving) driver.setState(nav) }
        val news by imported.collectAsStateWithLifecycle(); LaunchedEffect(news, drawn) { if (drawn && news.isNotEmpty()) { centred = true; driver.showAll(news); imported.value = emptyList() } }
        LaunchedEffect(marks) { driver.setMarks(marks) }; val parked = app.settings.parked; LaunchedEffect(parked) { driver.setParked(parked) }
        val link by linked.collectAsStateWithLifecycle(); var begin by rememberSaveable { mutableStateOf("") }
        // Contacts and photos: looked up again whenever the app comes to the front.
        LaunchedEffect(maps, drawn) { if (drawn && !app.health.safeMode && (app.settings.showPeople || app.settings.showPhotos)) lifecycle.repeatOnLifecycle(Lifecycle.State.STARTED) { app.layers.refresh() } }
        val people by app.layers.people.collectAsStateWithLifecycle(); val photos by app.layers.photos.collectAsStateWithLifecycle(); var photosAt by remember { mutableStateOf<List<Photo>>(emptyList()) }
        // People at the same address share one sign.
        val homes = remember(people) { people.groupBy { "%.5f %.5f".format(java.util.Locale.ROOT, it.lat, it.lon) }.values.map { l -> l[0].copy(name = l.map { it.name }.filter { it.isNotEmpty() }.distinct().let { n -> if (n.size > 3) n.take(3).joinToString() + " +${n.size - 3}" else n.joinToString() }) } }
        LaunchedEffect(homes) { driver.setPeople(withContext(Dispatchers.Default) { MapDriver.points(homes, { it.lat }, { it.lon }) { it.name } }) }
        LaunchedEffect(photos, app.settings.photosOpen) { photosAt = emptyList(); if (!app.settings.photosOpen) driver.setPhotos(null) else driver.setPhotos(withContext(Dispatchers.Default) { MapDriver.points(photos, { it.lat }, { it.lon }) { "${it.id}" } }) }
        val driving0 = mode is Mode.Driving
        val relief by app.relief.version.collectAsStateWithLifecycle(); var hills by remember { mutableIntStateOf(relief) }
        LaunchedEffect(relief) { while (session.driving && hills != relief) delay(2000); hills = relief }  // not in the middle of a trip
        LaunchedEffect(hills, drawn) { driver.setRelief(if (app.health.safeMode) 0 else hills) }
        val flags by app.flags.all.collectAsStateWithLifecycle(); var flagId by rememberSaveable { mutableLongStateOf(0L) }; var flagShort by rememberSaveable { mutableStateOf(false) }; var flagMore by remember { mutableStateOf(false) }  // details open: someone is writing
        val flag = flags.firstOrNull { it.id == flagId }
        var trace by remember { mutableStateOf<Pair<Logged, List<Moment>>?>(null) }
        val task by app.edits.task.collectAsStateWithLifecycle(); var marked by remember { mutableStateOf(Mark()) }  // what is being corrected
        val mine by app.edits.mine.collectAsStateWithLifecycle(); var mineSet by rememberSaveable { mutableLongStateOf(0L) }; val own = mine.firstOrNull { it.set == mineSet }; val passing by app.edits.passing.collectAsStateWithLifecycle()
        LaunchedEffect(drawn) { if (drawn) { delay(6000); app.edits.first() } }
        val rail = (mode as? Mode.Ride)?.chosen; LaunchedEffect(trace, drawn, flag?.way?.size, flagId, driving0, rail?.key, task == null) { val old = if (trace == null && !driving0 && task == null) flag?.way.orEmpty().map { doubleArrayOf(it.lat, it.lon) } else emptyList(); val l = rail?.line ?: trace?.second.orEmpty().map { doubleArrayOf(it.lat, it.lon) }; driver.setTrace(l.ifEmpty { old }); if (l.size > 1) { session.follow.value = false; delay(200); driver.showAll(l) } }
        val busyMark = task != null || own != null
        // Flags are always there; while driving only when something is being corrected, and those already sent only then too.
        val calmFlags = mode is Mode.Driving && !busyMark
        LaunchedEffect(marked, busyMark, flags, flagId, calmFlags) { val m = if (busyMark) marked else Mark(pins = listOfNotNull(flag?.let { Pin("flag", it.lat, it.lon) }))
            driver.setMark(m.copy(pins = (if (calmFlags) emptyList() else flags.filter { f -> (busyMark || !f.done) && m.pins.none { it.kind == "flag" && it.lat == f.lat && it.lon == f.lon } }.map { Pin("other", it.lat, it.lon) }) + m.pins)) }
        LaunchedEffect(marked.see, marked.zoom, drawn) { val l = marked.see; if (l.isNotEmpty() && drawn) { session.follow.value = false; delay(250); if (l.size == 1) driver.goTo(l[0].lat, l[0].lon, marked.zoom) else driver.showAll(l.map { doubleArrayOf(it.lat, it.lon) }, 70) } }  // after the panel has its new height
        LaunchedEffect(link) { if (link.n > 0) { photosAt = emptyList(); flagId = 0; mineSet = 0; app.edits.task.value = null; begin = link.text; page = if (begin.isEmpty()) "" else if (session.driving) "addstop" else "search" } }
        LaunchedEffect(page) { if (page.isEmpty()) begin = "" }
        LaunchedEffect(mode) { if (mode !is Mode.Browse) trace = null }
        LaunchedEffect(flagId, task == null) { val f = app.flags.all.value.firstOrNull { it.id == flagId }; if (f != null && task == null && !session.driving && !flagShort) { trace = null; delay(120); driver.goTo(f.lat, f.lon, 17.0) } }
        val draft by session.draft.collectAsStateWithLifecycle()
        LaunchedEffect(mode, draft) {
            driver.setPins(draft ?: when (val m = mode) { is Mode.Show -> listOf(m.place); is Mode.Calculating -> m.targets; is Mode.Preview -> m.trip.targets; is Mode.Driving -> m.trip.targets; is Mode.Ride -> listOf(m.place); else -> emptyList() })
        }
        LaunchedEffect(mode) {
            (mode as? Mode.Show)?.place?.let { delay(60); driver.goTo(it.lat, it.lon, (driver.map?.cameraPosition?.zoom ?: 15.0).coerceIn(14.5, 17.5)) }
        }
        // Drawing everything anew empties the map for a moment: only when a new or deleted map can be seen.
        LaunchedEffect(maps) { if (!drawn) shown = maps else { val new = maps.filter { it !in shown }; val less = shown.any { o -> maps.none { it.source.id == o.source.id } }
            while (shown != maps) { if (less || lifecycle.currentState.isAtLeast(Lifecycle.State.STARTED) && driver.sees { la, lo -> new.any { Engine.detailed(it.handle, la, lo) } }) shown = maps else delay(700) } } }
        val driving = mode is Mode.Driving
        var gloom by remember { mutableStateOf(false) }
        LaunchedEffect(driving) { if (driving) lifecycle.repeatOnLifecycle(Lifecycle.State.STARTED) { val d = Dusk { gloom = it }; gloom = false; d.start(this@MainActivity); try { awaitCancellation() } finally { d.stop(this@MainActivity) } } }
        LaunchedEffect(nav, driving, gloom) { app.settings.dim = driving && nav?.let { gloom || it.covered || Sun.down(it.lat, it.lon, System.currentTimeMillis()) } == true }
        // Clock and battery above: dark signs on a light map, whatever the phone itself looks like.
        val night = isSystemInDarkTheme(); val above = if (page.isEmpty()) app.settings.mapDark(night) else app.settings.appDark(night)
        LaunchedEffect(above) { androidx.core.view.WindowCompat.getInsetsController(window, window.decorView).let { it.isAppearanceLightStatusBars = !above; it.isAppearanceLightNavigationBars = !above } }
        LaunchedEffect(driving, drawn) { driver.setCalm(driving); driver.map?.uiSettings?.isCompassEnabled = !driving }
        LaunchedEffect(driving) {
            if (Build.VERSION.SDK_INT >= 27) setShowWhenLocked(driving)
            if (driving) { page = ""; window.addFlags(android.view.WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON) } else window.clearFlags(android.view.WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        }
        // Nobody touched anything for 15 s while driving: close menus and follow again.
        LaunchedEffect(driving) { while (true) { delay(1000); if ((driving || (app.locator.fix.value?.speed ?: 0.0) > 4 && mode is Mode.Browse) && android.os.SystemClock.elapsedRealtime() - driver.lastTouch > (if (session.way == 2 || mode is Mode.Ride) 600_000 else if (flagMore || app.edits.task.value != null) 90_000 else 15_000)) { app.edits.task.value = null; if (flagId != 0L && (driving || flagShort)) flagId = 0; if (page == "along" || page == "stops" || driving) page = ""; if (page.isEmpty()) session.follow.value = true } } }
        // Leaving the app during a trip: the next turn stays visible in a small window.
        LaunchedEffect(driving, app.settings.smallWindow) { if (Build.VERSION.SDK_INT >= 31) try { setPictureInPictureParams(pip().setAutoEnterEnabled(driving && app.settings.smallWindow).build()) } catch (e: RuntimeException) { android.util.Log.w("viaro", "small window: ${e.message}") } }
        LaunchedEffect(small, driving) { if (small && !driving) { delay(1200); moveTaskToBack(false) } }
        LaunchedEffect(message) { if (message != null) { delay(6000); session.message.value = null } }
        BackHandler(photosAt.isNotEmpty() || task != null || own != null || flag != null || trace != null || page.isNotEmpty() || (mode !is Mode.Browse && !driving)) { if (page.isNotEmpty()) page = "" else if (photosAt.isNotEmpty()) photosAt = emptyList() else if (task != null) app.edits.task.value = task!!.back() else if (own != null) mineSet = 0 else if (flag != null) flagId = 0 else if (trace != null) trace = null else session.back() }

        var topH by remember { mutableIntStateOf(0) }; var bottomH by remember { mutableIntStateOf(0) }; val wide = LocalConfiguration.current.screenWidthDp > LocalConfiguration.current.screenHeightDp
        val den = LocalDensity.current; val side = with(den) { if (wide) 390.dp.toPx().toDouble() else 0.0 }
        SideEffect { driver.padding = if (small) DoubleArray(4) else if (wide) doubleArrayOf(if (topH + bottomH > 0) side else 0.0, 0.0, 0.0, 0.0) else doubleArrayOf(0.0, topH.toDouble(), 0.0, bottomH.toDouble()) }
        Box(Modifier.fillMaxSize().pointerInput(Unit) { awaitPointerEventScope { while (true) { val e = awaitPointerEvent(PointerEventPass.Initial); driver.touched(); if (e.type == PointerEventType.Press) session.stopCountdown(); if (locked()) unlock(); } } }) {
            MapScreen(if (app.health.safeMode) 0L else if (!looked) null else shown.fold(1L) { a, m -> a * 31 + m.stamp }, app.settings.mapDark(isSystemInDarkTheme()), driver, Modifier.fillMaxSize(), onTap = { p ->
                session.stopCountdown(); if (session.mode.value is Mode.Preview) { driver.otherAt(p)?.let { session.choose(it) }; return@MapScreen }
                app.edits.task.value?.let { app.edits.task.value = it.touched(p.latitude, p.longitude); return@MapScreen }; if (mineSet != 0L) { mineSet = 0; return@MapScreen }
                val m = session.mode.value; if (flagId != 0L && !flagShort) { app.flags.change(flagId) { it.copy(lat = p.latitude, lon = p.longitude) }; return@MapScreen }
                if (m is Mode.Browse || m is Mode.Show) driver.flagAt(flags.filter { !it.done }, p)?.let { session.browse(); flagShort = false; flagId = it.id; return@MapScreen }
                if (m is Mode.Browse || m is Mode.Show) scope.launch { val z = driver.map?.cameraPosition?.zoom ?: 15.0; val reach = 24 * 40_075_000 * Math.cos(Math.toRadians(p.latitude)) / 512 / Math.pow(2.0, z)
                    photosAt = emptyList(); fun off(la: Double, lo: Double) = metresBetween(la, lo, p.latitude, p.longitude)
                    parked?.let { if (off(it.lat, it.lon) < reach) { app.settings.way = 2; session.show(it); return@launch } }
                    val mark = marks.firstOrNull { metresBetween(it.place.lat, it.place.lon, p.latitude, p.longitude) < reach * 1.6 }?.place
                        ?: homes.minByOrNull { off(it.lat, it.lon) }?.takeIf { off(it.lat, it.lon) < reach }?.let { Place(it.name, it.lat, it.lon, it.address, "contact", about = it.about) }
                    if (mark == null && app.settings.photosOpen && photos.isNotEmpty()) { val ids = driver.photosAt(p).toSet(); if (ids.isNotEmpty()) { val l = withContext(Dispatchers.Default) { photos.filter { it.id in ids }.sortedByDescending { it.time } }; if (l.isNotEmpty()) { session.browse(); photosAt = l; return@launch } } }
                    if (mark == null && app.regions.looked.value && !app.health.safeMode && !app.regions.known(p.latitude, p.longitude)) { wish = Wish(p.latitude, p.longitude); return@launch }
                    val f = mark ?: withContext(Dispatchers.Default) { try { app.regions.at(p.latitude, p.longitude)?.let { r -> Engine.describe(r.handle, p.latitude, p.longitude, reach)?.let { Place.of(org.json.JSONObject(String(it))) } } } catch (_: Exception) { null } }
                    if (f != null) session.show(f.copy(metres = -1.0)) else session.browse() }
            }, onHold = { p -> if (app.edits.task.value == null && session.mode.value is Mode.Preview) scope.launch { val n = withContext(Dispatchers.Default) { try { app.regions.at(p.latitude, p.longitude)?.let { r -> Place.answers(Engine.nearest(r.handle, "city,town,village,suburb".toByteArray(), p.latitude, p.longitude, 1)).firstOrNull { it.metres < 4000 }?.name } } catch (_: Exception) { null } }
                    session.addStop(Place(n ?: getString(R.string.dropped_pin), p.latitude, p.longitude, area = 1000)) }
                else if (app.edits.task.value == null && !session.driving && session.mode.value !is Mode.Ride) session.show(Place(getString(R.string.dropped_pin), p.latitude, p.longitude, "%.5f, %.5f".format(java.util.Locale.ROOT, p.latitude, p.longitude))) }, onDrawn = { drawn = true })
            if (small) { (mode as? Mode.Driving)?.let { SmallWindow(it.trip, nav, busy) } ?: Surface(Modifier.fillMaxSize()) {}; return@Box }
            Puck(driver)

            val area = Modifier.safeDrawingPadding().padding(10.dp).then(if (wide) Modifier.width(370.dp) else Modifier.fillMaxWidth())
            // Top: search or the next turn
            Box(Modifier.align(Alignment.TopStart).then(area).onSizeChanged { topH = it.height + 40 }) {
                val m = mode
                if (m is Mode.Driving) Column(verticalArrangement = Arrangement.spacedBy(8.dp)) { TurnPanel(m.trip, nav, busy, Modifier.fillMaxWidth()); camera?.let { CameraBar(it, nav?.at ?: 0.0) }; if (!busy) TroubleBar(troubles, nav?.at ?: 0.0) }
                else if (!app.health.safeMode && task == null && !(wide && m is Mode.Preview)) Surface({ page = "search" }, Modifier.fillMaxWidth().height(54.dp), shape = RoundedCornerShape(27.dp), shadowElevation = 5.dp) { Row(verticalAlignment = Alignment.CenterVertically) {
                    IconButton({ page = "settings" }) { Icon(Icons.menu, stringResource(R.string.settings)) }; Text(stringResource(R.string.search_hint), Modifier.weight(1f), fontSize = 17.sp); Icon(Icons.search, null, Modifier.padding(end = 16.dp)) } }
            }
            // Bottom: what belongs to the current step
            Column(Modifier.align(Alignment.BottomStart).then(area).onSizeChanged { bottomH = it.height + 20 }, Arrangement.spacedBy(8.dp)) {
                Row(Modifier.fillMaxWidth().onSizeChanged { driver.buttons = it.height }, verticalAlignment = Alignment.Bottom) {
                    val onRoad = driving || (fix?.speed ?: 0.0) > 3
                    if (onRoad && session.way != 2 && mode !is Mode.Ride && !(flagMore && WindowInsets.ime.getBottom(androidx.compose.ui.platform.LocalDensity.current) > 0)) SpeedBadge(fix?.speed ?: 0.0, road?.limit ?: 0, driving && nav?.estimated == true)
                    Spacer(Modifier.weight(1f))
                    Column(horizontalAlignment = Alignment.CenterHorizontally, verticalArrangement = Arrangement.spacedBy(8.dp)) {
                        val own0 = if (task == null) null else marked.pins.firstOrNull { it.kind == "flag" }
                        if (own0 != null) FloatingActionButton({ driver.goTo(own0.lat, own0.lon, 17.0) }, containerColor = Color(0xFFF57C00), contentColor = Color.White) { Icon(Icons.flag, stringResource(R.string.edit_to_flag)) }
                        if (onRoad && flag == null && task == null) FloatingActionButton({ session.flag()?.let { flagShort = true; flagId = it.id } }, containerColor = MaterialTheme.colorScheme.secondaryContainer) { Icon(Icons.flag, stringResource(R.string.flag)) }
                        if (!driving && photos.isNotEmpty()) { val open = app.settings.photosOpen; FilledTonalButton({ app.settings.photosOpen = !open }, colors = if (open) ButtonDefaults.buttonColors(containerColor = Color(0xFF00897B), contentColor = Color.White) else ButtonDefaults.filledTonalButtonColors()) { Icon(Icons.of("camera"), stringResource(if (open) R.string.photos_hide else R.string.photos_open)) } }
                        if (!driving) FilledTonalButton({ driver.map?.let { x -> val c = x.cameraPosition; session.follow.value = false; x.animateCamera(CameraUpdateFactory.newCameraPosition(CameraPosition.Builder(c).tilt(if (c.tilt < 20) 55.0 else 0.0).build()), 500) } }) { Text("3D") }
                        if (!following) FloatingActionButton({ if (app.locator.allowed) { if (!app.locator.switchedOn) session.message.value = R.string.no_position; session.follow.value = true } else askLocation.launch(LOCATION) }) { Icon(Icons.here, stringResource(R.string.my_position)) }
                    }
                }
                passing?.let { if (task == null && own == null && flag == null) PassCard(app, it) }
                message?.let { ElevatedCard { Text(stringResource(it), Modifier.padding(14.dp)) } }
                val m = mode
                if (app.health.safeMode) Panel { Text(stringResource(R.string.safe_mode)); Button({ app.health.startWorked(); restart() }) { Text(stringResource(R.string.safe_mode_leave)) } }
                else if (task != null) EditPanel(app, task!!, Modifier.fillMaxWidth(), { driver.touched() }, { marked = it }) { f -> app.edits.task.value = null; if (f != null) { flagShort = false; flagId = f.id } }
                else if (own != null && !driving) MinePanel(app, own, Modifier.fillMaxWidth(), { marked = it }) { mineSet = 0 }
                else if (flag != null) FlagPanel(app, flag, flagShort, driving, Modifier.fillMaxWidth(), { driver.touched(); flagShort = flagShort && driving }, { flagMore = it }, { x -> driver.replay(if (driving) null else x, true) }) { flagId = 0 }
                else if (page == "along" && m is Mode.Driving) AlongPanel(session, Modifier.fillMaxWidth(), { driver.touched() }, flags.count { !it.done }, { page = "flags" }, { page = "stops" }) { page = "" }
                else if (page == "stops" && m is Mode.Driving) StopsPanel(session, m.trip, Modifier.fillMaxWidth(), { driver.touched() }, { page = "addstop" }) { page = "" }
                else when (m) {
                    is Mode.Driving -> { if (m.trip.way == 2) RideStrip(session); TripBar(m.trip, nav, session, app.settings, Modifier.fillMaxWidth(), { driver.touched(); page = "stops" }) { page = "along" } }
                    is Mode.Preview -> PreviewPanel(app, m, Modifier.fillMaxWidth(), { stop = it }) { page = "addstop" }
                    is Mode.Calculating -> Panel { Text(stringResource(R.string.calculating)); LinearProgressIndicator(Modifier.fillMaxWidth()) }
                    is Mode.Ride -> RidePanel(app, m, Modifier.fillMaxWidth())
                    is Mode.Show -> PlacePanel(app, m.place, Modifier.fillMaxWidth()) { f -> session.browse(); flagShort = false; flagId = f.id }
                    Mode.Browse -> if (photosAt.isNotEmpty()) PhotoPanel(app, photosAt, Modifier.fillMaxWidth()) { photosAt = emptyList() } else if (trace != null) trace?.let { (x, l) -> LoggedPanel(app, x, l, Modifier.fillMaxWidth()) { trace = null } } else if (checked && looked && (maps.none { it.routable } || status?.running == true || interrupted || status?.phase == ImportStatus.Phase.FAILED)) DataPanel(status, maps.any { it.routable }, maps.isNotEmpty()) { page = "maps" }
                }
            }
            val missing by session.missing.collectAsStateWithLifecycle(); missing?.let { w -> AskWay(app, w, { session.missing.value = null }) { session.missing.value = null; download(it) } }
            wish?.let { w -> AskHere(app, w, { wish = null }) { wish = null; download(it) } }
            if (page == "search") key(begin) { SearchScreen(app, { driver.map?.cameraPosition?.target?.let { it.latitude to it.longitude } ?: (46.9 to 8.2) }, { page = "" }, { back = ""; page = "places" }, onRound = { page = "round" }, begin = begin) { p -> page = ""; if (p.cls == "parked") app.settings.way = 2; app.settings.visited(p); session.show(p) } }
            if (page == "addstop") key(begin) { SearchScreen(app, { driver.map?.cameraPosition?.target?.let { it.latitude to it.longitude } ?: (46.9 to 8.2) }, { page = "" }, { back = "addstop"; page = "stopplaces" }, R.string.stop_search, null, { driver.touched() }, begin) { p -> page = ""; app.settings.visited(p); session.addStop(p.asStop()) } }
            if (page == "stopplaces") PlacesScreen(app, { page = "addstop" }) { p -> page = ""; app.settings.visited(p); session.addStop(p.asStop()) }
            if (page == "settings") SettingsScreen(app, status, { page = "" }) { back = "settings"; page = it }
            if (page == "backup") BackupScreen(app, { page = "settings" }) { restart() }
            if (page == "flags") FlagsScreen(app, { page = if (driving) "" else back }) { f -> session.browse(); flagShort = false; flagId = f.id; page = "" }
            if (page == "mine") MineScreen(app, { page = "settings" }) { m -> session.browse(); flagId = 0; mineSet = m.set; page = "" }
            if (page == "round") RoundAsk(app) { page = "" }
            if (page == "trips") TripsScreen(app, { page = "settings" }, { t -> scope.launch { val l = withContext(Dispatchers.IO) { try { app.tours.line(t) } catch (e: Exception) { null } }; page = ""; if (l != null) session.follow(t.name, l) } }) { x -> scope.launch { val l = withContext(Dispatchers.IO) { app.trips.moments(x) }; session.browse(); trace = x to l; page = "" } }
            if (page == "places") PlacesScreen(app, { page = back }) { p -> page = ""; app.settings.visited(p); session.show(p) }
            if (page == "maps") MapsScreen(app, status, { page = "settings" }) { download(it) }
        }
    }

    /** The arrow moves with every frame: its place is only read while drawing, so that nothing else is worked out again. */
    @Composable private fun Puck(driver: MapDriver) = Image(arrow, null, Modifier.size(46.dp).graphicsLayer { val k = driver.puck
        if (k == null) alpha = 0f else { translationX = k.x - size.width / 2; translationY = k.y - size.height / 2; rotationX = k.tilt * .8f; rotationZ = k.turn; cameraDistance = 20f } })
    private val arrow by lazy { MapDriver.arrow(this, 46f).asImageBitmap() }
    private fun locked() = session().driving && getSystemService(android.app.KeyguardManager::class.java).isKeyguardLocked
    private fun session() = app.session
    private var asking = 0L
    private fun unlock() { val now = android.os.SystemClock.elapsedRealtime(); if (now - asking > 2000) { asking = now; getSystemService(android.app.KeyguardManager::class.java).requestDismissKeyguard(this, null) } }
    private fun freeNetwork(): Boolean = getSystemService(android.net.ConnectivityManager::class.java).let { m -> m.getNetworkCapabilities(m.activeNetwork)?.hasCapability(android.net.NetworkCapabilities.NET_CAPABILITY_NOT_METERED) == true }

    @Composable private fun Panel(content: @Composable ColumnScope.() -> Unit) =
        ElevatedCard { Column(Modifier.padding(16.dp), Arrangement.spacedBy(10.dp), content = content) }

    @Composable private fun DataPanel(s: ImportStatus?, any: Boolean, old: Boolean, onMaps: () -> Unit) {
        val swiss = Regions.switzerland(this); var waiting by remember { mutableStateOf<List<RegionSource>>(emptyList()) }; LaunchedEffect(s) { waiting = withContext(Dispatchers.IO) { ImportQueue(this@MainActivity).all().map { it.second } } }
        if (s?.running == true || waiting.isNotEmpty()) Panel { ImportProgress(s, waiting) { download(emptyList()) }; if (s?.phase == ImportStatus.Phase.FAILED) OutlinedButton(onMaps) { Text(stringResource(R.string.maps_button)) } }
        else if (!any) Panel {
            Text(stringResource(R.string.no_map_title, swiss.name), style = MaterialTheme.typography.titleMedium)
            Text(stringResource(if (old) R.string.old_map_text else R.string.no_map_text))
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) { Button({ download(listOf(swiss)) }) { Text(stringResource(R.string.download)) }; OutlinedButton(onMaps) { Text(stringResource(R.string.other_map)) } }
        }
    }

    companion object { private val LOCATION = arrayOf(Manifest.permission.ACCESS_FINE_LOCATION, Manifest.permission.ACCESS_COARSE_LOCATION) }

    private fun restart() {
        startActivity(android.content.Intent.makeRestartActivityTask(componentName)); Runtime.getRuntime().exit(0)
    }
}
