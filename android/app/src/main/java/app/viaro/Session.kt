package app.viaro

import android.content.Context
import android.os.SystemClock
import android.util.Log
import kotlinx.coroutines.CoroutineExceptionHandler
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

/** What the app is doing right now. */
sealed interface Mode {
    data object Browse : Mode
    data class Show(val place: Place) : Mode
    data class Calculating(val targets: List<Place>) : Mode
    /** [countdown]: seconds until it starts by itself, null when the user stopped that. */
    data class Preview(val trip: Trip, val countdown: Int?, /** all ways to choose between, always in the same order */ val ways: List<Trip> = listOf(trip), /** a round trip somebody asked for */ val round: Session.Round? = null) : Mode
    data class Driving(val trip: Trip) : Mode
    /** Trains and buses to [place]. [list] is null while asking; [chosen] is the connection the user takes. */
    data class Ride(val place: Place, val time: Long?, val list: List<Connection>?, val error: Boolean = false, val more: Boolean = false, val chosen: Connection? = null,
        /** The ride the user walks to, or -1; what is wrong with the connection, and what can be taken instead (null: not asked yet). */
        val to: Int = -1, val snag: Snag? = null, val next: List<Connection>? = null,
        /** Tell when to get off; and the ride to leave at the next stop, or -1. */
        val guard: Boolean = false, val out: Int = -1) : Mode
}
data class Road(val name: String, val ref: String, val limit: Int)

/**
 * The running trip. Belongs to the app, not to a screen: turning the phone, locking it or opening another app
 * changes nothing here. All state is touched on the main thread only; the engine works elsewhere.
 */
class Session(private val app: ViaroApp) {
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Main.immediate + CoroutineExceptionHandler { _, e -> Log.e("viaro", "session", e) })
    private val engine = Dispatchers.Default.limitedParallelism(1)
    private val finder = Dispatchers.Default.limitedParallelism(1)  // looking for a route takes seconds on a slow phone: guidance goes on meanwhile
    private val prefs = app.getSharedPreferences("trip", Context.MODE_PRIVATE)
    private val _mode = MutableStateFlow<Mode>(Mode.Browse); val mode: StateFlow<Mode> = _mode
    private val _nav = MutableStateFlow<NavState?>(null); val nav: StateFlow<NavState?> = _nav
    private val _road = MutableStateFlow<Road?>(null); val road: StateFlow<Road?> = _road
    /** A string resource to show, or null. */
    val message = MutableStateFlow<Int?>(null)
    val rerouting = MutableStateFlow(false)
    private val _troubles = MutableStateFlow<List<Trouble>>(emptyList()); /** Messages on the shown route. */ val troubles: StateFlow<List<Trouble>> = _troubles
    /** Kinds of trouble the shown route goes around, like "closure,jam". */
    /** The speed camera the driver is coming to, or null. */
    val camera = MutableStateFlow<Cam?>(null)
    val avoided = MutableStateFlow("")
    private val warned = HashSet<String>()
    /** 0 car, 1 bicycle, 2 foot, of the trip going on. */
    val way get() = (_mode.value as? Mode.Driving)?.trip?.way ?: 0
    val driving get() = _mode.value is Mode.Driving
    var follow = MutableStateFlow(false)
    private var work: Job? = null; private var clock: Job? = null; private var lastFix = 0.0; private var lastReroute = -100.0; private var spokenReroute = -1000.0; private var fast = 0; private var beeped = false

    init { Units.choose(app.settings.units); scope.launch { val l = app.regions.all.first { it.isNotEmpty() }; if (app.locator.fix.value == null) Units.enter(Land.of(l.first().source.url)) }
        scope.launch { app.locator.fix.collect { if (it != null) onFix(it) } }
        scope.launch { app.traffic.version.collect { if (it > 0) look(true) } }
        scope.launch { _mode.collect { m -> app.traffic.run(m is Mode.Driving || m is Mode.Preview || m is Mode.Calculating); if (m !is Mode.Driving && m !is Mode.Preview) { _troubles.value = emptyList(); avoided.value = ""; warned.clear(); camera.value = null } } } }

    private suspend fun messages(t: Trip, at: Double) = withContext(engine) { try { Trouble.list(Engine.tripTroubles(t.handle, at), java.util.Locale.getDefault().language) } catch (e: Exception) { Log.w("viaro", "traffic: ${e.message}"); "" to emptyList() } }
    /** Worth looking for another route. */
    private fun serious(l: List<Trouble>, at: Double) = l.any { it.fresh && it.from > at + 300 && (it.kind == "closure" || it.lost >= 300) }
    /** Straight from place to place: enough to know the countries before there is a route. */
    private fun sketch(f: Fix, targets: List<Place>): List<DoubleArray> { val l = listOf(doubleArrayOf(f.lat, f.lon)) + targets.map { doubleArrayOf(it.lat, it.lon) }
        return l.zipWithNext().flatMap { (a, b) -> List(11) { i -> doubleArrayOf(a[0] + (b[0] - a[0]) * i / 10, a[1] + (b[1] - a[1]) * i / 10) } } }
    /** Which messages lie ahead on the route. A new closure or long delay leads to a new route. */
    private suspend fun look(news: Boolean) {
        val t = (_mode.value as? Mode.Driving)?.trip ?: (_mode.value as? Mode.Preview)?.trip ?: return; if (t.way != 0) return; val at = _nav.value?.at ?: 0.0
        val (gone, l) = messages(t, at)
        if ((_mode.value as? Mode.Driving)?.trip !== t && (_mode.value as? Mode.Preview)?.trip !== t) return
        _troubles.value = l; avoided.value = gone
        if (news && driving && tour == null && serious(l, at)) { reroute(remaining(t), true); return }
        if (driving && gone.isNotEmpty() && warned.add("avoided $gone ${t.targets.hashCode()}")) { app.voice.avoided(gone); message.value = if ("closure" in gone) R.string.avoiding_closure else R.string.avoiding_jam }
    }
    private fun warn(at: Double) { val x = _troubles.value.firstOrNull { it.to > at && it.from - at < 5500 && warned.add(it.id) } ?: return; app.voice.trouble(x, (x.from - at).coerceAtLeast(0.0)) }

    /** Early enough to react: about 12 seconds ahead, at least 250 m. Spoken once. */
    private fun cameras(t: Trip, s: NavState) {
        val v = app.locator.fix.value?.speed?.coerceAtLeast(0.0) ?: 0.0
        val x = if (app.settings.speedCams && !s.off) t.cams.firstOrNull { it.at > s.at - 5 && it.at - s.at < maxOf(250.0, v * 12) } else null
        camera.value = x; if (x != null && warned.add("camera ${x.id}")) app.voice.camera(x)
    }

    fun show(p: Place) { if (!driving) { drop(); keep(null); lead(null); _mode.value = Mode.Show(p) } }
    fun browse() { if (!driving) { drop(); keep(null); lead(null); _mode.value = Mode.Browse } }
    /** One step back: from a walk to its connection, from there to the list, to the place, to the map. */
    fun back() { if (driving) return; val m = _mode.value; val k = kept
        if (m is Mode.Ride) { if (m.chosen != null && !m.list.isNullOrEmpty()) { work?.cancel(); keep(null); _mode.value = m.copy(chosen = null) } else show(m.place) } else if (k != null && m !is Mode.Show) { drop(); _mode.value = k } else browse() }

    // ---- trains and buses ----
    /** The connection the user is on. It stays while walking to a stop, and when Android removes the app. */
    private var kept: Mode.Ride? = null; private var watch: Job? = null; private var refreshed = 0L; private var lookedFor: Any? = null
    /** The same for the screen while walking. */
    val onRide = MutableStateFlow<Mode.Ride?>(null)
    /** The app is in front. */
    @Volatile var visible = false
    private fun keep(m: Mode.Ride?) { kept = m; onRide.value = m; watchOver(m?.chosen != null && m.guard); if (m?.chosen != null && watch?.isActive != true) watch = scope.launch { delay(1500); while (kept?.chosen != null) { try { alight(); check() } catch (e: java.io.IOException) { Log.w("viaro", "timetable: ${e.message}") }; delay(8000) } }; prefs.edit().apply { if (m?.chosen == null) remove("ride") else putString("ride", org.json.JSONObject().put("place", Place.json(listOf(m.place))).put("way", m.chosen.json()).put("to", m.to).put("guard", m.guard).toString()) }.apply() }
    private fun restore() { val t = prefs.getString("ride", null) ?: return
        try { val o = org.json.JSONObject(t); val c = Connection.of(o.getJSONObject("way")); if (c.end + 30 * 60_000 > System.currentTimeMillis()) keep(Mode.Ride(Place.list(o.getString("place")).first(), null, null, chosen = c, to = o.optInt("to", -1), guard = o.optBoolean("guard"))) else keep(null) } catch (e: Exception) { Log.w("viaro", "ride: ${e.message}"); keep(null) } }
    private suspend fun position(): Fix? { var waited = 0; while (app.locator.fix.value == null && waited++ < 40) { if (waited == 4) message.value = if (app.locator.allowed && app.locator.switchedOn) R.string.waiting_gps else R.string.no_position; delay(500) }; return app.locator.fix.value }
    private suspend fun ask(f: Fix, p: Place, time: Long): List<Connection> = withContext(Dispatchers.IO) { Transit.test = app.settings.transitUrl; val l = Transit.find(f.lat, f.lon, p.lat, p.lon, time); if (l.isNotEmpty()) return@withContext l
        // The middle of an airport or a stadium is on no path: then to the closest station, or the closest stop.
        for (kind in listOf("station", "tram,bus")) { val r = app.regions.at(p.lat, p.lon) ?: break; val s = Place.answers(Engine.nearest(r.handle, kind.toByteArray(), p.lat, p.lon, 1)).firstOrNull { it.metres in 0.0..3000.0 } ?: continue
            val n = Transit.find(f.lat, f.lon, s.lat, s.lon, time); if (n.isNotEmpty()) return@withContext if (p.cls == "airport") n else n.map { it.onFoot(p.lat, p.lon) } }
        l }
    /** Connections to [p] from here, from [time] on or from now on. */
    fun ride(p: Place, time: Long? = null) { if (driving) return; drop(); keep(null); lead(null); app.settings.transitKnown = true; val m = Mode.Ride(p, time, null); _mode.value = m
        work = scope.launch { val f = position(); if (f == null) { _mode.value = Mode.Show(p); message.value = R.string.no_position; return@launch }; message.value = null; app.settings.visited(p)
            _mode.value = try { m.copy(list = ask(f, p, time ?: System.currentTimeMillis())) } catch (e: java.io.IOException) { Log.w("viaro", "timetable: ${e.message}"); m.copy(list = emptyList(), error = true) } catch (e: org.json.JSONException) { Log.w("viaro", "timetable: ${e.message}"); m.copy(list = emptyList(), error = true) } } }
    /** Later connections, added to the list. */
    fun later() { val m = _mode.value as? Mode.Ride ?: return; val l = m.list ?: return; val f = app.locator.fix.value ?: return; if (m.more || l.isEmpty()) return; _mode.value = m.copy(more = true)
        work = scope.launch { val new = try { ask(f, m.place, l.maxOf { it.start } + 60_000) } catch (e: java.io.IOException) { message.value = R.string.ride_failed; emptyList() } catch (e: org.json.JSONException) { message.value = R.string.ride_failed; emptyList() }
            val now = _mode.value as? Mode.Ride ?: return@launch; _mode.value = now.copy(list = (now.list.orEmpty() + new).distinctBy { it.key }.sortedWith(Transit.ORDER), more = false) } }
    fun choose(c: Connection) { val m = _mode.value as? Mode.Ride ?: return; work?.cancel(); val n = m.copy(chosen = c, more = false, to = -1, snag = null, next = null, guard = false, out = -1); keep(n); _mode.value = n }
    // ---- on the train ----
    /** Keeps the app awake during the rides, to say when to get off. */
    private var guarding = false; private val told = HashSet<String>()
    /** Line and where to get off, for the notification. */
    val seat = MutableStateFlow<Pair<String, String>?>(null)
    /** Nothing goes on that needs the service. */
    val idle get() = !guarding && !driving && _mode.value !is Mode.Calculating
    private fun watchOver(yes: Boolean) { if (yes == guarding) return; guarding = yes; if (yes) { app.locator.need("ride", true); if (!driving) NavService.start(app) } else { seat.value = null; app.locator.need("ride", false); if (!driving) NavService.stop(app) } }
    fun guard(yes: Boolean) { val m = kept ?: return; if (m.chosen != null && m.guard != yes) renew(m.copy(guard = yes, out = -1)) }
    private suspend fun alight() { val m = kept ?: return; val c = m.chosen ?: return; if (!m.guard) return; val now = System.currentTimeMillis(); val rides = c.legs.indices.filter { !c.legs[it].walk }; val last = rides.lastOrNull() ?: return; val done = rides.filter { "${c.key} $it" in told }.toSet()
        if (now > c.legs[last].end.real + (if (last in done) 3 else 20) * 60_000L) { guard(false); return }
        val next = rides.firstOrNull { it !in done && c.legs[it].end.real > now - 20 * 60_000 }; val l = next?.let { c.legs[it] }
        seat.value = l?.let { x -> x.line.ifEmpty { x.to } + " → " + x.end.name to app.getString(R.string.ride_off_at, java.text.DateFormat.getTimeInstance(java.text.DateFormat.SHORT).format(java.util.Date(x.end.real))) }
        app.locator.need("ride", l != null && l.end.real - now < 12 * 60_000L)  // on a long ride the receiver rests
        if (!driving && !visible && now - refreshed > (if (c.source != "world") 120_000 else 300_000)) refresh()
        val n = kept ?: return; val x = n.chosen ?: return; if (x.key != c.key) return; val f = app.locator.fix.value; val sure = f != null && SystemClock.elapsedRealtimeNanos() / 1e9 - f.time < 15 && f.accuracy < 150
        val i = x.due(now, f?.lat ?: 0.0, f?.lon ?: 0.0, f?.speed ?: 0.0, sure, done); if (i < 0) { if (n.out >= 0 && now > x.legs[n.out].end.real + 180_000) renew(n.copy(out = -1)); return }
        told += "${c.key} $i"; renew(n.copy(out = i)); val end = x.legs[i].end; val then = x.legs.drop(i + 1).firstOrNull { !it.walk }; Log.i("viaro", "get off, by the ${if (sure) "position" else "clock"}")
        NavService.alert(app, app.getString(R.string.ride_out, end.name), then?.let { t -> listOf(t.line, if (t.from.track.isEmpty()) "" else app.getString(t.from.where, t.from.track), java.text.DateFormat.getTimeInstance(java.text.DateFormat.SHORT).format(java.util.Date(t.from.real))).filter { it.isNotEmpty() }.joinToString(" · ") }.orEmpty())
        app.voice.out(end.name) }
    /** Puts a changed connection where the user sees it. */
    private fun renew(m: Mode.Ride) { keep(m); if (_mode.value is Mode.Ride) _mode.value = m }
    /** New delays and platforms of the chosen connection. */
    suspend fun refresh() { val m = kept ?: return; val c = m.chosen ?: return; val now = System.currentTimeMillis(); if (now > c.end || now < c.start - 2 * 3_600_000L) return; refreshed = now
        val parts = c.parts; val new = parts.mapIndexed { i, x -> if (x.end < now) return@mapIndexed x; val a = x.legs.first().from; val z = if (i == parts.size - 1) m.place else x.legs.last().end.let { Place(it.name, it.lat, it.lon) }
            try { ask(Fix(a.lat, a.lon, 0.0, -1.0, 10.0, 0.0), z, a.planned).firstOrNull { it.key == x.key } } catch (e: java.io.IOException) { null } catch (e: org.json.JSONException) { null } ?: x }
        val n = kept ?: return; if (n.chosen?.key != c.key) return; val x = Connection(new.flatMap { it.legs }, c.source, new.dropLast(1).runningFold(0) { a, p -> a + p.legs.size }.drop(1))
        val old = c.legs.getOrNull(n.to)?.from; val stop = x.legs.getOrNull(n.to)?.from; renew(n.copy(chosen = x, list = n.list?.map { if (it.key == x.key) x else it }))
        if (driving && old != null && stop != null && old.track != stop.track && stop.track.isNotEmpty()) { app.voice.beep(); message.value = R.string.ride_moved; reroute(listOf(stopOf(x, n.to)), true) } }

    /** Where to stand for the ride [i]: the platform itself when the map knows it. */
    private suspend fun stopOf(c: Connection, i: Int): Place { val l = c.legs[i]; val h = l.from; val track = h.track; val name = if (track.isEmpty()) h.name else h.name + " · " + app.getString(h.where, track)
        val at = if (track.isEmpty()) null else withContext(Dispatchers.Default) { app.regions.all.value.firstNotNullOfOrNull { r -> try { Engine.platform(r.handle, h.lat, h.lon, track.toByteArray(), h.uic, l.kind == "train" || l.kind == "metro") } catch (e: java.io.IOException) { null } } }
        Log.i("viaro", "stop ${if (at == null) "station" else "platform"}"); return Place(name, at?.get(0) ?: h.lat, at?.get(1) ?: h.lon, cls = "station") }
    /** Guides on foot to the ride [i] of the chosen connection, or with -1 from the last one to the destination. */
    fun walk(i: Int) { val m = _mode.value as? Mode.Ride ?: return; val c = m.chosen ?: return; app.settings.way = 3; scope.launch { val p = if (i < 0) m.place else stopOf(c, i); if (_mode.value !is Mode.Ride) return@launch; keep((kept ?: m).copy(to = i, guard = i >= 0, out = -1)); plan(listOf(p), true) } }

    /** Looks every few seconds whether the connection still works, and what goes instead. */
    private suspend fun check() { var m = kept ?: return; if (!visible && !driving) return
        if (driving && System.currentTimeMillis() - refreshed > (if (m.chosen?.source != "world") 60_000 else 180_000)) { refresh(); m = kept ?: return }
        val c = m.chosen ?: return; val f = app.locator.fix.value ?: return; val now = System.currentTimeMillis(); val s = _nav.value; val to = if (driving) m.to else -1
        val there = if (driving && s != null && !s.off) now + (s.seconds * 1000).toLong() else 0; val x = c.snag(now, f.lat, f.lon, f.speed, to, there)
        if (x != m.snag) { if (x != null && driving) app.voice.beep(); renew(m.copy(snag = x, next = null)); m = kept ?: return }
        if (x == null) { lookedFor = null; return }; if (m.next != null || lookedFor == c.key to x) return; lookedFor = c.key to x
        // From here when the user is at the stop or on the way to it; else from the stop where the change fails.
        val before = c.legs.take(x.leg).lastOrNull { !it.walk }; val here = before == null || before.end.real < now; val h = c.legs[x.leg].from
        val from = if (here) f else Fix(h.lat, h.lon, 0.0, -1.0, 10.0, 0.0); val time = if (here) now else before!!.end.real + 60_000
        val l = try { ask(from, m.place, time) } catch (e: java.io.IOException) { lookedFor = null; throw e } catch (e: org.json.JSONException) { emptyList() }
        val n = kept ?: return; if (n.snag != x || n.chosen?.key != c.key) return
        renew(n.copy(next = l.filter { o -> !o.cancelled && o.missed < 0 && o.rides.first().from.real >= (if (here) maxOf(time, there) else time) && o.rides.first().let { r -> r.line != c.legs[x.leg].line || r.from.planned != h.planned } }.map { if (here) it else c.join(x.leg, it) }.take(3))) }
    /** Takes another connection instead; someone on foot is led to its first stop at once. */
    fun take(c: Connection) { val m = kept ?: return; val i = c.legs.indexOfFirst { !it.walk && it.from.real > System.currentTimeMillis() - 60_000 }; renew(m.copy(chosen = c, snag = null, next = null, out = -1, to = if (driving) i else -1)); if (driving && i >= 0) scope.launch { reroute(listOf(stopOf(c, i)), true) } }
    private fun drop() { work?.cancel(); (_mode.value as? Mode.Preview)?.ways?.forEach { it.close() } }

    @Volatile private var why = R.string.no_route
    private suspend fun calculate(from: Fix, targets: List<Place>, left: Trip? = null): Trip? = withContext(finder) {
        val p = DoubleArray(2 + targets.size * 2); p[0] = from.lat; p[1] = from.lon; targets.forEachIndexed { i, t -> p[2 + i * 2] = t.lat; p[3 + i * 2] = t.lon }
        val g = tour.takeIf { targets.last().cls == "tour" }; val course = g?.let { Tours.thin(it.line, 1000.0) }
        if (course != null) { if ((course.indices step 2).any { !app.regions.known(course[it], course[it + 1]) }) { why = R.string.no_map_there; return@withContext null }
            if (app.settings.move != 0 && (course.indices step 2).any { i -> app.regions.all.value.none { it.paths && Engine.detailed(it.handle, course[i], course[i + 1]) } }) { why = R.string.paths_missing; return@withContext null } }
        val dark = (p.indices step 2).any { !app.regions.known(p[it], p[it + 1]) }; why = if (dark) R.string.no_map_there else R.string.no_route
        if (dark) return@withContext null  // the engine would take the nearest road it knows, which may be far off
        val way = app.settings.move; if (way != 0) { if ((p.indices step 2).any { i -> app.regions.all.value.none { it.paths && Engine.detailed(it.handle, p[i], p[i + 1]) } }) { why = R.string.paths_missing; return@withContext null }; if (app.settings.relief) try { app.relief.feed(if (course == null) p else doubleArrayOf(from.lat, from.lon) + Tours.thin(g.line, 5000.0)) } catch (e: Exception) { Log.w("viaro", "heights: ${e.message}") } }
        if (g != null) return@withContext try { val avoid = app.settings.avoid; if (g.handle == 0L || g.how != avoid) { val n = Engine.tour(app.regions.roads(), g.line, avoid); if (g.handle != 0L) Engine.closeTour(g.handle); g.handle = n; g.how = avoid }
                val h = Engine.follow(g.handle, p.copyOf(p.size - 2), heading(from), g.done, left?.handle ?: 0); try { Trip(h, targets, way) } catch (e: Exception) { Engine.closeTrip(h); throw e } }
            catch (e: Exception) { Log.w("viaro", "tour: ${e.message}"); null }
        try { val h = Engine.route(app.regions.roads(), p, DoubleArray(targets.size) { targets[it].area.toDouble() }, heading(from), app.settings.avoid, left?.handle ?: 0); try { Trip(h, targets, way) } catch (e: Exception) { Engine.closeTrip(h); throw e } }
        catch (e: Exception) { Log.w("viaro", "route: ${e.message}"); null }
    }
    private fun heading(f: Fix) = if (f.speed > (if (app.settings.move == 0) 2.0 else 1.0)) f.bearing else -1.0
    /** Other ways to the same place. They come a moment after the best one, which does not wait for them. */
    private fun others(t: Trip, f: Fix) { if (t.targets.size != 1 || t.tour > 0) return; val avoid = app.settings.avoid; val turned = heading(f)
        scope.launch { val l = withContext(finder) { if (t !in (_mode.value as? Mode.Preview)?.ways.orEmpty()) return@withContext emptyList()
                try { Engine.otherWays(t.handle, doubleArrayOf(f.lat, f.lon, t.targets[0].lat, t.targets[0].lon), turned, avoid)?.toList().orEmpty().mapNotNull { h -> try { Trip(h, t.targets, t.way) } catch (e: Exception) { Engine.closeTrip(h); null } } } catch (e: java.io.IOException) { Log.w("viaro", "other ways: ${e.message}"); emptyList() } }
            if (l.isEmpty()) return@launch; if (t.way == 0) for (x in l + t) x.late = messages(x, 0.0).second.sumOf { it.lost }
            val m = _mode.value as? Mode.Preview; if (m == null || t !in m.ways) l.forEach { it.close() } else _mode.value = m.copy(ways = listOf(t) + l) } }
    fun choose(t: Trip) { stopCountdown(); val m = _mode.value as? Mode.Preview ?: return; if (t === m.trip || t !in m.ways) return; _troubles.value = emptyList(); avoided.value = ""; _mode.value = m.copy(trip = t); if (t.way == 0) app.traffic.way(t); scope.launch { look(false) } }
    /** A trip for which maps are missing, maybe only on the way. */
    class Missing(val from: Fix, val targets: List<Place>, /** the way itself when it is known */ val line: DoubleArray? = null)
    val missing = MutableStateFlow<Missing?>(null)

    /** Calculates and shows a route; it starts by itself after a countdown. */
    fun plan(targets: List<Place>, atOnce: Boolean = false) {
        val calm = targets.last().cls == "tour"; if (!calm && !driving) lead(null)
        if (driving) { reroute(targets, true); return }
        if (app.settings.way != 3) keep(null)
        drop(); _mode.value = Mode.Calculating(targets)
        work = scope.launch {
            var waited = 0
            while (!app.regions.looked.value && waited++ < 40) delay(250)  // just started: the map is still being opened
            waited = 0
            while (app.locator.fix.value == null && waited++ < 40) { if (waited == 4) message.value = if (app.locator.allowed && app.locator.switchedOn) R.string.waiting_gps else R.string.no_position; delay(500) }
            val f = app.locator.fix.value
            if (f == null) { _mode.value = kept ?: if (calm) Mode.Browse else Mode.Show(targets.last()); message.value = R.string.no_position; return@launch }
            val car = app.settings.move == 0 && !calm; if (car) { app.traffic.way(sketch(f, targets), emptyList(), true); app.traffic.wait(2000) }  // a slow network must not hold up the route
            var t = calculate(f, targets)
            if (t != null && isActive && car) {  // now the countries and motorways are certain
                app.traffic.way(t); val before = app.traffic.version.value; app.traffic.wait(2500)
                if (app.traffic.version.value != before && serious(messages(t, 0.0).second, 0.0)) calculate(f, targets)?.let { t!!.close(); t = it; app.traffic.way(it) }
            }
            if (!isActive) { t?.close(); return@launch }
            val trip = t; if (trip == null) { val line = tour?.line; _mode.value = kept ?: if (calm) Mode.Browse else Mode.Show(targets.last()); if (calm) lead(null); if (why == R.string.paths_missing || calm && why != R.string.no_map_there) message.value = why else missing.value = Missing(f, targets, line?.let { Tours.thin(it, 1000.0) }); return@launch }
            message.value = null; if (kept == null) app.settings.visited(targets.last()); _mode.value = Mode.Preview(trip, if (atOnce || calm) null else COUNTDOWN); if (!atOnce) others(trip, f); look(false); if (calm && !atOnce) return@launch  // planned ahead, often at home
            for (s in (if (atOnce) 0 else COUNTDOWN) downTo 1) { (_mode.value as? Mode.Preview)?.let { _mode.value = it.copy(countdown = s) }; delay(1000) }
            start()
        }
    }
    fun stopCountdown() { val m = _mode.value; if (m is Mode.Preview && m.countdown != null) { work?.cancel(); _mode.value = m.copy(countdown = null) } }

    fun start() {
        val m = _mode.value as? Mode.Preview ?: return
        if (m.round != null) lead(Guided(m.trip.targets.last().name, DoubleArray(m.trip.points * 2) { m.trip.line[it / 2 * 3 + it % 2] }).apply { try { handle = Engine.tourOf(m.trip.handle); how = app.settings.avoid } catch (e: java.io.IOException) { Log.w("viaro", "round: ${e.message}") } })
        m.ways.forEach { if (it !== m.trip) it.close() }; val old = work; begin(m.trip); old?.cancel()
    }
    private fun begin(t: Trip) {
        parking = 0; if (t.way == 0) app.settings.park(null)
        _nav.value = null; rerouting.value = false; follow.value = true; _mode.value = Mode.Driving(t); remember(t.targets); app.trips.begin(t.targets.last().name); scope.launch { look(true) }; lastFix = SystemClock.elapsedRealtimeNanos() / 1e9
        app.locator.need("trip", true); NavService.start(app)
        clock?.cancel(); clock = scope.launch { while (isActive) { delay(500); val now = SystemClock.elapsedRealtimeNanos() / 1e9; if (now - lastFix > 2.2) step { Engine.tripTick(it.handle, now) } } }
        app.locator.fix.value?.let { onFix(it) }
    }
    fun end() {
        val m = _mode.value as? Mode.Driving ?: return
        if (m.trip.way == 0) { target = m.trip.targets.last(); parking = SystemClock.elapsedRealtime(); app.locator.fix.value?.let { park(it) } }
        app.trips.end(); clock?.cancel(); work?.cancel(); _mode.value = kept ?: Mode.Browse; _nav.value = null; rerouting.value = false; draft.value = null; waiting = null; skipped.value = null; remember(emptyList()); lead(null)
        app.locator.need("trip", false); if (!guarding) NavService.stop(app); val t = m.trip; scope.launch(engine) { t.close() }
    }
    private fun remember(l: List<Place>) { if (l.isNotEmpty() && app.settings.way != 0) app.settings.way = app.settings.way  // still on the way like this
        prefs.edit().putString("targets", Place.json(l)).putLong("at", System.currentTimeMillis()).putFloat("done", tour?.done?.toFloat() ?: 0f).apply() }
    /** After Android removed the app during a trip: go on where it was. */
    fun resume(): Boolean {
        if (driving || _mode.value is Mode.Calculating) return true
        val l = try { Place.list(prefs.getString("targets", "[]")!!) } catch (_: Exception) { emptyList() }
        if (_mode.value is Mode.Browse) { restore(); kept?.let { _mode.value = it } }
        if (l.isEmpty() || System.currentTimeMillis() - prefs.getLong("at", 0) > 20 * 60_000L) return kept != null
        if (l.last().cls == "tour") try { val o = org.json.JSONObject(led.readText()); tour = Guided(o.getString("name"), Tours.line(o), prefs.getFloat("done", 0f).toDouble()) } catch (e: Exception) { Log.w("viaro", "tour: ${e.message}"); return kept != null }
        app.locator.need("trip", true); plan(l, true); return true
    }

    // ---- the parked car ----
    private var parking = 0L; private var target: Place? = null
    /** At the end of a trip, and while still looking for a place to park near the destination. */
    private fun park(f: Fix) { if (app.settings.keepParking && target?.let { metresBetween(f.lat, f.lon, it.lat, it.lon) < 1500 } == true) app.settings.park(Place("", f.lat, f.lon, cls = "parked")) }
    /** Name of the destination and when one will be there. */
    fun arrival(): Pair<String, Long>? { val t = (_mode.value as? Mode.Driving)?.trip ?: return null; return t.targets.last().name to System.currentTimeMillis() + ((_nav.value?.seconds ?: t.seconds) * 1000).toLong() }

    private var countryAt = 0L
    /** Miles or kilometres, colours of signs: looked at now and then, so it changes behind a border. */
    private var countryOf: Fix? = null  // far from there, like after a flight: look at once
    private fun country(f: Fix) { val now = SystemClock.elapsedRealtime(); val o = countryOf; if (countryAt > 0 && now - countryAt < 20_000 && o != null && metresBetween(o.lat, o.lon, f.lat, f.lon) < 3000) return; countryAt = now; countryOf = f; scope.launch { val r = withContext(Dispatchers.Default) { app.regions.at(f.lat, f.lon) }; if (countryOf !== f) return@launch; if (r == null) { if (!app.regions.looked.value) countryAt = 0 } else if (r.source.url.isNotEmpty()) Units.enter(Land.of(r.source.url)) } }
    private fun onFix(f: Fix) {
        country(f)
        lastFix = f.time.coerceAtLeast(lastFix); app.edits.pass(f.lat, f.lon)
        if (driving) step { Engine.tripUpdate(it.handle, f.lat, f.lon, f.speed, f.bearing, f.accuracy, f.time) }
        else if (f.speed > 3) scope.launch {
            if (f.speed > 4 && parking > 0 && SystemClock.elapsedRealtime() - parking < 300_000) { parking = SystemClock.elapsedRealtime(); park(f) }
            val r = withContext(engine) { app.regions.at(f.lat, f.lon) } ?: run { _road.value = null; return@launch }; app.regions.prepare()
            val o = withContext(engine) { try { Engine.roadAt(r.handle, f.lat, f.lon, f.bearing)?.let { org.json.JSONObject(String(it)) } } catch (_: Exception) { null } }
            _road.value = o?.let { Road(it.getString("name"), it.getString("ref"), it.getInt("limit")) }; if (!driving) { speed(f.speed, _road.value?.limit ?: 0); val r = _road.value; app.flags.at(Seen(System.currentTimeMillis(), f.lat, f.lon, f.bearing, (f.speed * 3.6).toInt(), r?.limit ?: 0, listOf(r?.ref.orEmpty(), r?.name.orEmpty()).filter { it.isNotEmpty() }.joinToString(" "), "", 0, 0, 0, IntArray(0))) }
        } else if (f.speed in 0.0..1.0) _road.value = null
    }

    private fun step(call: (Trip) -> ByteArray?) {
        val t = (_mode.value as? Mode.Driving)?.trip ?: return
        scope.launch {
            val s = withContext(engine) { try { NavState.of(call(t)) } catch (e: Exception) { Log.w("viaro", "trip: ${e.message}"); null } } ?: return@launch
            if ((_mode.value as? Mode.Driving)?.trip !== t) return@launch  // replaced meanwhile
            tour?.let { if (t.tour > 0 && !s.off && s.at > t.join) it.done = maxOf(it.done, t.base + (s.at - t.join) * (t.tour - t.base) / (t.metres - t.join).coerceAtLeast(1.0)) }
            _nav.value = s; _road.value = Road(s.name, s.ref, s.limit); app.trips.at(s, app.locator.fix.value?.speed ?: 0.0); see(t, s)
            if (!rerouting.value) { s.say.forEach { app.voice.turn(t, it); app.trips.said(s, t, it) }; if (s.say.isEmpty() && (s.next < 0 || s.toNext > 700 || s.toNext < 0)) warn(s.at) }
            cameras(t, s)
            if (!s.estimated) speed(app.locator.fix.value?.speed ?: 0.0, s.limit)
            if (System.currentTimeMillis() - noted > 60_000) { noted = System.currentTimeMillis(); remember(remaining(t)) }
            if (s.done && !arriving) { arriving = true; scope.launch { delay(9000); arriving = false; if ((_mode.value as? Mode.Driving)?.trip === t) end() } }
            else if (s.off && !s.done) reroute(remaining(t), false)
        }
    }
    /** Remembers for a while what is shown, in case the driver sets a flag. */
    private fun see(t: Trip, s: NavState) { val v = app.locator.fix.value?.speed?.coerceAtLeast(0.0) ?: 0.0; val m = if (s.off) null else t.turns.getOrNull(s.next); val h = if (s.off) null else t.hints.getOrNull(s.hint)
        val lanes = if (m != null && m.lanes.size > 1 && s.toNext < (if (s.cls <= 3) 1500 else 350)) m.lanes else h?.lanes ?: IntArray(0)
        app.flags.at(Seen(System.currentTimeMillis(), s.lat, s.lon, s.bearing, (v * 3.6).toInt(), s.limit, listOf(s.ref, s.name).filter { it.isNotEmpty() }.joinToString(" "), m?.type.orEmpty(), m?.angle ?: 0, m?.exit ?: 0, s.toNext.coerceIn(0.0, 1e6).toInt(), lanes)) }
    /** A flag where the car is now, or null without a position. */
    fun flag(): Flag? { val f = app.locator.fix.value; val s = _nav.value; val moving = driving || (f?.speed ?: 0.0) > 3; val x = if (s != null && !s.off) app.flags.set(s.lat, s.lon, moving) else if (f != null) app.flags.set(f.lat, f.lon, moving) else return null; app.voice.beep(); return x }
    private var arriving = false; private var noted = 0L

    private fun reroute(targets: List<Place>, wanted: Boolean) {
        val now = SystemClock.elapsedRealtimeNanos() / 1e9; val f = app.locator.fix.value ?: return
        if (rerouting.value) { if (wanted) waiting = targets; return }; if (!wanted && now - lastReroute < 5) return
        lastReroute = now; rerouting.value = true; _nav.value?.let { app.trips.said(it, if (wanted) "other stops" else "off the route") }
        if (!wanted && now - spokenReroute > 60) { spokenReroute = now; app.voice.rerouting() }
        scope.launch {
            val t = calculate(f, targets, if (wanted) null else (_mode.value as? Mode.Driving)?.trip); rerouting.value = false; val more = waiting; waiting = null
            if (more != null && driving) { t?.close(); reroute(more, true); return@launch }  // the driver changed something meanwhile
            draft.value = null
            val old = (_mode.value as? Mode.Driving)?.trip; if (old == null) { t?.close(); return@launch }
            if (t == null) { if (wanted) message.value = why; return@launch }
            if (t.way == 0) app.traffic.way(t); _mode.value = Mode.Driving(t); _nav.value = null; _troubles.value = emptyList(); scope.launch { look(false) }; remember(targets); if (targets.last() != old.targets.last()) app.trips.call(targets.last().name); withContext(engine) { old.close() }
            app.locator.fix.value?.let { onFix(it) }
        }
    }
    // ---- tours and round trips ----
    /** The line that is being followed. [done]: metres of it that are behind; [handle] and [how]: the same laid onto the roads, and for which kind of way. */
    private class Guided(val name: String, val line: DoubleArray, @Volatile var done: Double = 0.0) { @Volatile var handle = 0L; @Volatile var how = -1 }
    @Volatile private var tour: Guided? = null; private val led = java.io.File(app.filesDir, "tour.json")
    private fun lead(g: Guided?) { val old = tour; if (old === g) return; tour = g; if (old != null) scope.launch(finder) { if (old.handle != 0L) Engine.closeTour(old.handle); old.handle = 0 }
        scope.launch(files) { try { if (g == null) led.delete() else led.writeText(Tours.json(g.name, g.line).toString()) } catch (e: java.io.IOException) { Log.w("viaro", "tour: ${e.message}") } } }
    private val files = Dispatchers.IO.limitedParallelism(1)
    /** Shows the way along this line; from where it passes, or from its beginning. */
    fun follow(name: String, line: DoubleArray) { if (driving || line.size < 4) return; drop(); keep(null); if (app.settings.way == 3 || app.settings.way == 0 && app.regions.all.value.any { it.paths && Engine.detailed(it.handle, line[0], line[1]) }) app.settings.way = 1
        lead(Guided(name, line)); plan(listOf(Place(name, line[line.size - 2], line[line.size - 1], cls = "tour"))) }
    data class Round(val metres: Double, val flat: Boolean, val seed: Int)
    /** Suggests round trips from here. */
    fun round(r: Round) { if (driving) return; drop(); keep(null); lead(null); if (app.settings.way == 3) app.settings.way = 2; _mode.value = Mode.Calculating(emptyList())
        work = scope.launch { var waited = 0; while (!app.regions.looked.value && waited++ < 40) delay(250); val f = position(); if (f == null) { _mode.value = Mode.Browse; message.value = R.string.no_position; return@launch }; message.value = null; val way = app.settings.move; val avoid = app.settings.avoid
            val l = withContext(finder) { if (way != 0 && app.settings.relief) try { val a = r.metres / 3.2 / 111_195; val o = a / kotlin.math.cos(Math.toRadians(f.lat)); app.relief.feed(doubleArrayOf(f.lat - a, f.lon - o, f.lat - a, f.lon + o, f.lat, f.lon + o, f.lat, f.lon - o, f.lat + a, f.lon - o, f.lat + a, f.lon + o)) } catch (e: Exception) { Log.w("viaro", "heights: ${e.message}") }
                val to = listOf(Place(app.getString(R.string.round), f.lat, f.lon, cls = "tour"))
                try { Engine.roundTrips(app.regions.roads(), f.lat, f.lon, r.metres, avoid, r.flat, r.seed)?.toList().orEmpty().mapNotNull { h -> try { Trip(h, to, way) } catch (e: Exception) { Engine.closeTrip(h); null } } } catch (e: java.io.IOException) { Log.w("viaro", "round: ${e.message}"); emptyList() } }
            if (!isActive) { l.forEach { it.close() }; return@launch }
            if (l.isEmpty()) { _mode.value = Mode.Browse; message.value = R.string.round_none } else { _mode.value = Mode.Preview(l[0], null, l, r); look(false) } } }

    // ---- stops on the way ----
    /** The stops as the user just set them, while the route for them is being looked for. */
    val draft = MutableStateFlow<List<Place>?>(null); private var waiting: List<Place>? = null
    /** The stop skipped last, for a few seconds. */
    val skipped = MutableStateFlow<Place?>(null)
    /** What still lies ahead, the destination last. An area is done as soon as the car is in it, wherever it drives there. */
    fun remaining(t: Trip): List<Place> { val l = t.targets.takeLast((_nav.value?.stops ?: t.targets.size).coerceAtLeast(1)); val f = app.locator.fix.value; val s = _nav.value; if (f == null || !driving) return l
        return if (l.size > 1 && l[0].area > 0 && s != null && metresBetween(f.lat, f.lon, l[0].lat, l[0].lon) <= l[0].area) l.drop(1) else l }
    private fun targets() = draft.value ?: when (val m = _mode.value) { is Mode.Driving -> remaining(m.trip); is Mode.Preview -> m.trip.targets; else -> null }
    /** Other stops, in this order; the last one is the destination. A route that cannot be found leaves everything as it was. */
    fun change(l: List<Place>) {
        if (l.isEmpty()) return; if (driving) { draft.value = l; reroute(l, true); if (!rerouting.value) draft.value = null; return }
        stopCountdown(); if (_mode.value !is Mode.Preview) return; val busy = draft.value != null; draft.value = l; if (busy) return
        scope.launch {
            while (true) { var old = _mode.value as? Mode.Preview ?: break; val want = draft.value ?: break; val f = app.locator.fix.value; if (f == null) { message.value = R.string.no_position; break }
                val t = calculate(f, want); if ((_mode.value as? Mode.Preview)?.trip !in old.ways) { t?.close(); break }; old = _mode.value as? Mode.Preview ?: break; if (draft.value != want) { t?.close(); continue }
                if (t == null) { if (why == R.string.no_map_there) missing.value = Missing(f, want) else message.value = why; break }
                _mode.value = Mode.Preview(t, null); old.ways.forEach { it.close() }; others(t, f); if (t.way == 0) app.traffic.way(t); scope.launch { look(false) }; break }
            draft.value = null
        }
    }
    /** Adds a stop where it is least out of the way; one found along the route where it lies. */
    fun addStop(p: Place) { if ((_mode.value as? Mode.Preview)?.round != null) return; val l = targets() ?: return; val t = (_mode.value as? Mode.Driving)?.trip; val f = app.locator.fix.value
        val i = if (t != null && p.ahead >= 0) { val at = (_nav.value?.at ?: 0.0) + p.ahead; l.dropLast(1).count { x -> (t.stops.getOrNull(t.targets.indexOf(x)) ?: 0.0) < at } }
            else l.indices.minByOrNull { k -> val a = if (k > 0) l[k - 1].lat to l[k - 1].lon else f?.let { it.lat to it.lon } ?: (p.lat to p.lon); val b = l[k]; metresBetween(a.first, a.second, p.lat, p.lon) + metresBetween(p.lat, p.lon, b.lat, b.lon) - metresBetween(a.first, a.second, b.lat, b.lon) } ?: 0
        change(l.take(i) + p.copy(metres = -1.0, ahead = -1.0) + l.drop(i)) }
    /** Leads on from here without the next stop. */
    fun skipStop() { val l = targets() ?: return; if (!driving || l.size < 2) return; val p = l[0]; skipped.value = p; change(l.drop(1)); scope.launch { delay(10_000); if (skipped.value === p) skipped.value = null } }
    fun unskip() { val p = skipped.value ?: return; skipped.value = null; val l = targets() ?: return; if (driving) change(listOf(p) + l) }

    private fun speed(v: Double, limit: Int) {
        if (!driving && kept?.chosen != null) return  // on a train or bus: the limit is not ours
        val k = v * 3.6; val known = limit in 5..200
        if (known && k > limit + 3) { if (++fast >= 2 && !beeped) { beeped = true; if (app.settings.speedTone) app.voice.beep() } } else { fast = 0; if (!known || k < limit + 1) beeped = false }
    }

    suspend fun along(classes: String): List<Place> { val t = (_mode.value as? Mode.Driving)?.trip ?: return emptyList(); val at = _nav.value?.at ?: 0.0
        return withContext(engine) { try { Place.answers(Engine.tripAlong(t.handle, classes.toByteArray(), at, 25)) } catch (_: Exception) { emptyList() } }.map { it.copy(ahead = it.ahead - at) } }
    companion object { const val COUNTDOWN = 8 }
}
