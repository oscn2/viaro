package app.viaro

import android.content.Context
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.Path
import android.os.SystemClock
import android.view.Choreographer
import android.view.MotionEvent
import android.view.View
import android.view.ViewConfiguration
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import org.maplibre.android.camera.CameraPosition
import org.maplibre.android.camera.CameraUpdateFactory
import org.maplibre.android.geometry.LatLng
import org.maplibre.android.maps.MapLibreMap
import org.maplibre.android.maps.MapView
import org.maplibre.android.maps.Style
import org.maplibre.android.style.expressions.Expression
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import org.maplibre.android.style.layers.CircleLayer
import org.maplibre.android.style.layers.FillLayer
import org.maplibre.android.style.layers.HillshadeLayer
import org.maplibre.android.style.layers.LineLayer
import org.maplibre.android.style.layers.Property
import org.maplibre.android.style.layers.PropertyFactory.*
import org.maplibre.android.style.layers.PropertyValue
import org.maplibre.android.style.layers.SymbolLayer
import org.maplibre.android.style.sources.GeoJsonOptions
import org.maplibre.android.style.sources.GeoJsonSource
import org.maplibre.android.style.sources.RasterDemSource
import org.maplibre.android.style.sources.TileSet
import org.maplibre.android.style.sources.VectorSource
import org.maplibre.geojson.Feature
import org.maplibre.geojson.FeatureCollection
import org.maplibre.geojson.LineString
import org.maplibre.geojson.Point
import kotlin.math.abs
import kotlin.math.cos
import kotlin.math.exp
import kotlin.math.hypot

/** A marked place: "flag" (where the user set it), "other" (another flag), "begin", "end" or "place". */
data class Pin(val kind: String, val lat: Double, val lon: Double, val text: String = "")
/** What a correction shows on the map: the street it is about ([pale] while only proposed) with the new limit as a [sign], the places, the [way] driven at the flag. [see]: what must be in view. */
data class Mark(val line: List<DoubleArray> = emptyList(), val pins: List<Pin> = emptyList(), val sign: String = "", val pale: Boolean = false, val way: List<DoubleArray> = emptyList(), val see: List<Spot> = emptyList(), val zoom: Double = 17.0)

/**
 * Everything that moves on the map: own position, route, pins and the camera that follows.
 * Positions come once per second; in between the display glides on, along the route when there is one.
 * While following, the arrow is a fixed picture above the map, so it never trembles.
 */
class MapDriver(private val c: Context, private val session: Session, private val fix: () -> Fix?) : Choreographer.FrameCallback {
    var map: MapLibreMap? = null; private set
    private var view: View? = null; private var style: Style? = null; private var running = false
    /** Where the arrow picture is drawn, in pixels; null while the arrow is part of the map. */
    var puck by mutableStateOf<Puck?>(null); private set
    data class Puck(val x: Float, val y: Float, val turn: Float, val tilt: Float)
    /** Space covered by panels: left, top, right, bottom. */
    var padding = doubleArrayOf(0.0, 0.0, 0.0, 0.0); set(v) { if (!v.contentEquals(field)) { field = v; dirty = true } }
    /** Height of the round buttons above the bottom panel: a whole route may lie beside them. */
    var buttons = 0
    var lastTouch = 0L; private set
    private var trip: Trip? = null; private var pins: List<Place> = emptyList(); private var marks: List<Bookmark> = emptyList(); private var dark = false
    private val den = c.resources.displayMetrics.density

    // What is shown now.
    private var lat = 0.0; private var lon = 0.0; private var brg = 0.0; private var at = -1.0; private var zoom = 16.0; private var tilt = 0.0; private var camBrg = 0.0; private var known = false; private var dirty = true
    private var frame = 0L; private var puckDrawn = 0L; private var passedDrawn = -1e9; private var turnDrawn = -1; private var gliding = 0f; private var state: NavState? = null; private var stateAt = 0.0; private var v = 0.0
    private val tmp = DoubleArray(3)

    fun attach(m: MapLibreMap, mapView: MapView) {
        map = m; view = mapView; m.addOnCameraMoveListener { buildings(false) }; mapView.addOnDidFinishRenderingFrameListener(MapView.OnDidFinishRenderingFrameListener { _, _, _ -> drawnFrames++ }); var x = 0f; var y = 0f; val slop = ViewConfiguration.get(c).scaledTouchSlop
        mapView.setOnTouchListener { _, e ->
            touched()
            when (e.actionMasked) { MotionEvent.ACTION_DOWN -> { x = e.x; y = e.y }
                MotionEvent.ACTION_POINTER_DOWN -> session.follow.value = false
                MotionEvent.ACTION_MOVE -> if (hypot(e.x - x, e.y - y) > slop) session.follow.value = false }
            false
        }
    }
    fun touched() { lastTouch = SystemClock.elapsedRealtime() }
    fun run(yes: Boolean) { if (yes && !running) { running = true; frame = 0; dirty = true; Choreographer.getInstance().postFrameCallback(this) } else if (!yes) { running = false; Choreographer.getInstance().removeFrameCallback(this) } }
    fun detach() { run(false); map = null; view = null; style = null }

    // ---- layers ----
    fun styled(s: Style, night: Boolean) {
        style = s; dark = night
        s.addImage("puck", arrow(c, 34f)); s.addImage("pin", pin(c, 0xFFD32F2F.toInt())); s.addImage("mark", pin(c, 0xFFF57C00.toInt())); s.addImage("home", pin(c, 0xFF1565C0.toInt())); s.addImage("head", head(c))
        s.addImage("begin", letter(c, 0xFF2E7D32.toInt(), "A")); s.addImage("end", letter(c, 0xFFC62828.toInt(), "B")); s.addImage("flag", flag(c))
        for (id in listOf("areas", "ghost", "way", "edit", "spots", "trace", "other", "route", "trouble", "passed", "turn", "turnhead", "pins", "marks", "puck")) s.addSource(GeoJsonSource(id))
        s.addSource(GeoJsonSource("people")); s.addSource(GeoJsonSource("photos", GeoJsonOptions().withCluster(true).withClusterRadius(44).withClusterMaxZoom(16)));
        val below = "waterway_name"; val w = { extra: Float -> Expression.interpolate(Expression.exponential(1.4f), Expression.zoom(), Expression.stop(6, 3f + extra), Expression.stop(13, 6f + extra), Expression.stop(17, 14f + extra * 1.5f), Expression.stop(19, 26f + extra * 2)) }
        fun line(id: String, src: String, extra: Float) = s.addLayerBelow(LineLayer(id, src).withProperties(lineWidth(w(extra)), lineCap(Property.LINE_CAP_ROUND), lineJoin(Property.LINE_JOIN_ROUND)), below)
        line("trace_case", "trace", 2f); line("trace", "trace", 0f)
        line("other_case", "other", 2.5f); line("other", "other", 0f)
        line("route_case", "route", 3f); line("route", "route", 0f); line("passed", "passed", 1f)
        s.addLayerBelow(LineLayer("trouble", "trouble").withProperties(lineColor(Expression.get("c")), lineWidth(w(-1f)), lineCap(Property.LINE_CAP_ROUND), lineJoin(Property.LINE_JOIN_ROUND)), below)
        s.addLayerBelow(LineLayer("turn_case", "turn").withProperties(lineColor("#23324A"), lineWidth(w(1f)), lineCap(Property.LINE_CAP_ROUND), lineJoin(Property.LINE_JOIN_ROUND)).apply { minZoom = 14f }, below)
        s.addLayerBelow(LineLayer("turn", "turn").withProperties(lineColor("#FFFFFF"), lineWidth(w(-2f)), lineCap(Property.LINE_CAP_ROUND), lineJoin(Property.LINE_JOIN_ROUND)).apply { minZoom = 14f }, below)
        s.addLayerBelow(LineLayer("way", "way").withProperties(lineWidth(3f), lineDasharray(arrayOf(1.2f, 1.6f))), below)
        s.addLayerBelow(FillLayer("areas", "areas").withProperties(fillColor("#1E6FE0")), below); s.addLayerBelow(LineLayer("areas_edge", "areas").withProperties(lineWidth(2.5f), lineDasharray(arrayOf(2f, 1.5f))), below)
        line("edit_case", "edit", 3f); line("edit", "edit", 0f)
        s.addLayer(SymbolLayer("turnhead", "turnhead").withProperties(iconImage("head"), iconRotate(Expression.get("b")), iconRotationAlignment(Property.ICON_ROTATION_ALIGNMENT_MAP), iconPitchAlignment(Property.ICON_PITCH_ALIGNMENT_MAP), iconAllowOverlap(true), iconIgnorePlacement(true)).apply { minZoom = 14f })
        s.addLayer(SymbolLayer("photos", "photos").withProperties(iconImage("photo"), iconAllowOverlap(true), iconIgnorePlacement(true), textField(Expression.toString(Expression.get("point_count_abbreviated"))), textFont(arrayOf("Noto Sans Medium")), textSize(13f), textAnchor(Property.TEXT_ANCHOR_LEFT), textOffset(arrayOf(1.1f, 0f)), textOptional(true), textHaloWidth(1.8f)))
        s.addLayer(SymbolLayer("people", "people").withProperties(iconImage("person"), iconAllowOverlap(true), iconSize(Expression.interpolate(Expression.linear(), Expression.zoom(), Expression.stop(7, .6f), Expression.stop(12, 1f))), textField(Expression.step(Expression.zoom(), Expression.literal(""), Expression.stop(11, Expression.get("n")))), textFont(arrayOf("Noto Sans Medium")), textSize(13f), textAnchor(Property.TEXT_ANCHOR_TOP), textOffset(arrayOf(0f, 1.1f)), textOptional(true), textMaxWidth(9f), textHaloWidth(1.5f)))
        s.addLayer(CircleLayer("marks_far", "marks").withProperties(circleColor("#F57C00"), circleRadius(5f), circleStrokeColor("#FFFFFF"), circleStrokeWidth(2f)).apply { maxZoom = 11f })
        s.addLayer(SymbolLayer("marks", "marks").withProperties(iconImage(Expression.get("i")), iconAnchor(Property.ICON_ANCHOR_BOTTOM), iconAllowOverlap(true), textField(Expression.get("n")), textFont(arrayOf("Noto Sans Medium")), textSize(13f), textAnchor(Property.TEXT_ANCHOR_TOP), textOptional(true), textHaloWidth(1.5f)).apply { minZoom = 11f })
        s.addLayer(SymbolLayer("pins", "pins").withProperties(iconImage("pin"), iconAnchor(Property.ICON_ANCHOR_BOTTOM), iconAllowOverlap(true), iconIgnorePlacement(true), iconSize(1.25f)))
        fun spots(id: String, vararg kinds: String) = SymbolLayer(id, "spots").apply { setFilter(Expression.any(*kinds.map { Expression.eq(Expression.get("k"), it) }.toTypedArray())); s.addLayer(this) }.also { it.setProperties(iconImage(Expression.get("i")), iconAllowOverlap(true), iconIgnorePlacement(true), textField(Expression.get("n")), textFont(arrayOf("Noto Sans Medium")), textSize(14f), textAllowOverlap(true), textIgnorePlacement(true), textHaloWidth(2f)) }
        spots("spot_flag", "flag").setProperties(iconAnchor(Property.ICON_ANCHOR_BOTTOM_LEFT), iconOffset(arrayOf(-4f, 0f)), textAnchor(Property.TEXT_ANCHOR_BOTTOM), textOffset(arrayOf(1.1f, -5.1f)))
        spots("spot_other", "other").setProperties(iconAnchor(Property.ICON_ANCHOR_BOTTOM_LEFT), iconOffset(arrayOf(-4f, 0f)), iconSize(.7f))
        spots("spot_sign", "sign").setProperties(iconAnchor(Property.ICON_ANCHOR_CENTER))
        spots("spot_pin", "begin", "end", "pin").setProperties(iconAnchor(Property.ICON_ANCHOR_BOTTOM), textAnchor(Property.TEXT_ANCHOR_TOP), textOffset(arrayOf(0f, .2f)))
        s.addLayer(SymbolLayer("ghost", "ghost").withProperties(iconImage("puck"), iconRotate(Expression.get("b")), iconRotationAlignment(Property.ICON_ROTATION_ALIGNMENT_MAP), iconPitchAlignment(Property.ICON_PITCH_ALIGNMENT_MAP), iconAllowOverlap(true), iconIgnorePlacement(true)))
        s.addLayer(SymbolLayer("puck", "puck").withProperties(iconImage("puck"), iconRotate(Expression.get("b")), iconRotationAlignment(Property.ICON_ROTATION_ALIGNMENT_MAP), iconPitchAlignment(Property.ICON_PITCH_ALIGNMENT_MAP), iconAllowOverlap(true), iconIgnorePlacement(true)))
        tint(s); drawRelief(); buildings(true); setCalm(calm); drawTrace(); drawMark(); drawTrip(); drawOthers(); drawPins(); drawMarks(); drawOwn(); puckDrawn = 0; passedDrawn = -1e9; turnDrawn = -1; dirty = true
    }
    /** The colours of our own layers, by day and by night. */
    private fun tint(s: Style) { val night = dark; fun set(id: String, vararg p: PropertyValue<*>) { s.getLayer(id)?.setProperties(*p) }; fun line(id: String, d: String, n: String) = set(id, lineColor(if (night) n else d))
        line("trace_case", "#5B2A91", "#3A1E5C"); line("trace", "#9355DB", "#B98AF0"); line("other_case", "#FFFFFF", "#20262F"); line("other", "#6F7F99", "#8E9DB8"); line("route_case", "#1B4E9B", "#0B2E66"); line("route", "#3B82F6", "#5C9DFF"); line("passed", "#A9B2C0", "#5A6270")
        line("way", "#44597A", "#9FB3CC"); line("areas_edge", "#1E6FE0", "#7FB2FF"); line("edit_case", "#4A148C", "#4A148C"); line("edit", "#D05CFF", "#D05CFF"); set("areas", fillOpacity(if (night) .22f else .14f))
        val halo = textHaloColor(if (night) "#14171C" else "#FFFFFF"); fun text(id: String, d: String, n: String) = set(id, textColor(if (night) n else d), halo)
        text("photos", "#00594F", "#7FD6CB"); text("people", "#4A2391", "#CDB2F5"); text("marks", "#8A4200", "#FFB068"); for (id in listOf("spot_flag", "spot_other", "spot_sign", "spot_pin")) text(id, "#1C2430", "#FFFFFF")
        s.addImage("person", PoiIcons.badge(c, 26f, 0xFF7B4BC4.toInt(), "person", night)); s.addImage("parked", PoiIcons.badge(c, 32f, 0xFF1565C0.toInt(), "car", night)); s.addImage("photo", PoiIcons.badge(c, 26f, 0xFF00897B.toInt(), "camera", night)) }
    /** From day to night or back while the map stays: nothing flashes at the mouth of a tunnel. */
    suspend fun recolour(night: Boolean) { if (style == null || night == dark) return
        val paint = withContext(Dispatchers.Default) { MapStyle.paint(c, night) }; val icons = withContext(Dispatchers.Default) { HashMap(PoiIcons.all(c, night)) }
        val s = style?.takeIf { it.isFullyLoaded } ?: return; dark = night; for ((id, p) in paint) s.getLayer(id)?.setProperties(*p); s.addImages(icons); tint(s); fun colour(n: String) = MapStyle.colour(n, dark)
        s.getLayer("relief")?.setProperties(hillshadeShadowColor(arrayOf(colour("shade"))), hillshadeHighlightColor(arrayOf(colour("light"))), hillshadeAccentColor(colour("slope"))); s.getLayer("contour")?.setProperties(lineColor(colour("contour"))); s.getLayer("contour_text")?.setProperties(textColor(colour("contour")), textHaloColor(colour("halo"))) }
    private fun src(id: String): GeoJsonSource? = try { style?.takeIf { it.isFullyLoaded }?.getSourceAs(id) } catch (_: IllegalStateException) { null }
    private fun line(l: List<DoubleArray>) = LineString.fromLngLats(l.map { Point.fromLngLat(it[1], it[0]) })
    private val nothing = FeatureCollection.fromFeatures(emptyList())

    fun setTrip(t: Trip?) { if (t === trip) return; trip = t; state = null; at = -1.0; passedDrawn = -1e9; turnDrawn = -1; drawTrip() }
    private fun drawTrip() { val t = trip; src("passed")?.setGeoJson(nothing); src("turn")?.setGeoJson(nothing); src("turnhead")?.setGeoJson(nothing); if (t == null) src("route")?.setGeoJson(nothing) else src("route")?.setGeoJson(line(t.piece(0.0, t.metres))) }
    /** The ways that were not chosen, in grey. */
    fun setOthers(l: List<Trip>) { if (l == others) return; others = l; drawOthers() }
    private var others: List<Trip> = emptyList()
    private fun drawOthers() { src("other")?.setGeoJson(if (others.isEmpty()) nothing else FeatureCollection.fromFeatures(others.map { Feature.fromGeometry(line(it.piece(0.0, it.metres))) })) }
    /** The grey way under a touch. */
    fun otherAt(p: LatLng): Trip? { val m = map?.projection ?: return null; val t = m.toScreenLocation(p); val reach = 24 * den; val a = m.fromScreenLocation(android.graphics.PointF(t.x - reach * 3, t.y - reach * 3)); val b = m.fromScreenLocation(android.graphics.PointF(t.x + reach * 3, t.y + reach * 3)); val s = minOf(a.latitude, b.latitude); val n = maxOf(a.latitude, b.latitude); val w = minOf(a.longitude, b.longitude); val e = maxOf(a.longitude, b.longitude)
        return others.map { x -> var best = 1e9f; val l = x.line; var old: android.graphics.PointF? = null
            for (i in 0 until x.points) { val la = l[i * 3]; val lo = l[i * 3 + 1]; val j = minOf(i + 1, x.points - 1) * 3; if (maxOf(la, l[j]) < s || minOf(la, l[j]) > n || maxOf(lo, l[j + 1]) < w || minOf(lo, l[j + 1]) > e) { old = null; continue }
                val c = old ?: m.toScreenLocation(LatLng(la, lo)); val d = m.toScreenLocation(LatLng(l[j], l[j + 1])); old = d; val dx = d.x - c.x; val dy = d.y - c.y; val k = if (dx * dx + dy * dy > 0) (((t.x - c.x) * dx + (t.y - c.y) * dy) / (dx * dx + dy * dy)).coerceIn(0f, 1f) else 0f; best = minOf(best, hypot(c.x + dx * k - t.x, c.y + dy * k - t.y)) }
            x to best }.filter { it.second < reach }.minByOrNull { it.second }?.first }
    private var trace: List<DoubleArray> = emptyList()
    /** The line of a trip driven before. */
    fun setTrace(l: List<DoubleArray>) { trace = l; drawTrace() }
    private fun drawTrace() { if (trace.size < 2) src("trace")?.setGeoJson(nothing) else src("trace")?.setGeoJson(line(trace)) }
    /** Contacts and photos, prepared elsewhere because there can be thousands. */
    fun setPeople(l: FeatureCollection?) { people = l; src("people")?.setGeoJson(l ?: nothing) }
    fun setPhotos(l: FeatureCollection?) { photos = l; src("photos")?.setGeoJson(l ?: nothing) }
    private var people: FeatureCollection? = null; private var photos: FeatureCollection? = null
    private fun drawOwn() { src("people")?.setGeoJson(people ?: nothing); src("photos")?.setGeoJson(photos ?: nothing) }
    private var mark = Mark()
    fun setMark(m: Mark) { if (m != mark) { mark = m; drawMark() } }
    private fun drawMark() { val m = mark; if (src("edit") == null) return
        for ((id, l) in listOf("edit" to m.line, "way" to m.way)) if (l.size < 2) src(id)?.setGeoJson(nothing) else src(id)?.setGeoJson(line(l))
        for (l in listOf("edit_case", "edit")) style?.getLayer(l)?.setProperties(lineOpacity(if (m.pale) .4f else 1f))
        fun at(la: Double, lo: Double, kind: String, image: String, text: String) = Feature.fromGeometry(Point.fromLngLat(lo, la)).apply { addStringProperty("k", kind); addStringProperty("i", image); addStringProperty("n", text) }
        val l = m.pins.map { p -> (if (p.kind == "place") "pin" else p.kind).let { at(p.lat, p.lon, it, if (it == "other") "flag" else it, p.text) } }.toMutableList()
        if (m.sign.isNotEmpty() && m.line.size > 1) { val id = "sign${m.sign}"; style?.addImage(id, sign(c, m.sign)); middle(m.line).let { l += at(it[0], it[1], "sign", id, "") } }
        src("spots")?.setGeoJson(FeatureCollection.fromFeatures(l)) }
    private fun middle(l: List<DoubleArray>): DoubleArray {
        fun leg(i: Int) = metresBetween(l[i - 1][0], l[i - 1][1], l[i][0], l[i][1])
        var left = (1 until l.size).sumOf { leg(it) } / 2
        for (i in 1 until l.size) { val m = leg(i); if (m >= left && m > 0) { val t = left / m; return doubleArrayOf(l[i - 1][0] + (l[i][0] - l[i - 1][0]) * t, l[i - 1][1] + (l[i][1] - l[i - 1][1]) * t) }; left -= m }; return l.last() }
    /** Shows a moment of an earlier drive the way it looked from the car; [move]: the map goes along. */
    fun replay(x: Seen?, move: Boolean) { if (x == null) { src("ghost")?.setGeoJson(nothing); return }
        src("ghost")?.setGeoJson(Feature.fromGeometry(Point.fromLngLat(x.lon, x.lat)).apply { addNumberProperty("b", x.bearing) })
        if (move) { session.follow.value = false; map?.easeCamera(CameraUpdateFactory.newCameraPosition(CameraPosition.Builder().target(LatLng(x.lat, x.lon)).zoom(17.0).tilt(45.0).bearing(x.bearing).padding(padding[0], padding[1], padding[2], padding[3]).build()), 700, false) } }
    private var troubles: List<Trouble> = emptyList()
    fun setTroubles(l: List<Trouble>) { troubles = l; drawTroubles() }
    private fun drawTroubles() { val t = trip; src("trouble")?.setGeoJson(if (t == null || troubles.isEmpty()) nothing else FeatureCollection.fromFeatures(troubles.map { x -> val mid = maxOf(x.to - x.from, 120.0); Feature.fromGeometry(line(t.piece(x.from, x.from + mid))).apply { addStringProperty("c", if (x.kind in listOf("jam", "closure", "accident")) "#C62828" else "#E08A00") } })) }
    /** While driving the map stays calm: no shops, restaurants and house numbers. */
    fun setCalm(yes: Boolean) { calm = yes; val s = style?.takeIf { it.isFullyLoaded } ?: return; for (id in listOf("people", "photos", "poi_mid", "poi_minor", "housenumber", "contour", "contour_text")) s.getLayer(id)?.setProperties(visibility(if (yes) Property.NONE else Property.VISIBLE)) }
    private var calm = false
    /** Which state of the mountains to show; 0: none. New pieces come in without drawing the whole map anew. */
    fun setRelief(v: Int) { if (v != relief) { relief = v; drawRelief() } }
    private var relief = 0; private var hilly = true
    private fun drawRelief() { val s = style?.takeIf { it.isFullyLoaded } ?: return; hilly = true
        for (l in listOf("contour_text", "contour", "relief")) s.removeLayer(l); for (l in listOf("contour", "relief")) s.removeSource(l); if (relief == 0) return
        s.addSource(RasterDemSource("relief", TileSet("2.2.0", "https://${MapSource.HOST}/relief/$relief/{z}/{x}/{y}").apply { encoding = "terrarium"; minZoom = 6f; maxZoom = 11f; attribution = "<a href=\"https://mapterhorn.com/attribution\">© Mapterhorn</a>" }, 512).apply { isVolatile = true })
        s.addSource(VectorSource("contour", TileSet("2.2.0", "https://${MapSource.HOST}/contour/$relief/{z}/{x}/{y}").apply { minZoom = 11f; maxZoom = 13f }).apply { isVolatile = true })
        fun colour(n: String) = MapStyle.colour(n, dark)
        val zoom = Expression.zoom(); val line = Expression.linear()
        s.addLayerBelow(HillshadeLayer("relief", "relief").withProperties(hillshadeShadowColor(arrayOf(colour("shade"))), hillshadeHighlightColor(arrayOf(colour("light"))), hillshadeAccentColor(colour("slope")), hillshadeIlluminationAnchor(Property.HILLSHADE_ILLUMINATION_ANCHOR_MAP), hillshadeIlluminationDirection(arrayOf(315f)),
            hillshadeExaggeration(Expression.interpolate(line, zoom, Expression.stop(6, .25f), Expression.stop(9, .36f), Expression.stop(11, .5f), Expression.stop(14, .45f), Expression.stop(17, .3f), Expression.stop(19, .1f)))).apply { minZoom = 6f }, "water")
        val main = Expression.has("main")
        s.addLayerBelow(LineLayer("contour", "contour").apply { sourceLayer = "contour"; minZoom = 11.5f }.withProperties(lineColor(colour("contour")), lineWidth(Expression.switchCase(main, Expression.literal(1.3f), Expression.literal(.6f))),
            lineOpacity(Expression.interpolate(line, zoom, Expression.stop(11.5f, 0f), Expression.stop(12.5f, .5f), Expression.stop(18, .5f)))), "water")
        s.addLayerBelow(SymbolLayer("contour_text", "contour").apply { sourceLayer = "contour"; minZoom = 13f; setFilter(main) }.withProperties(symbolPlacement(Property.SYMBOL_PLACEMENT_LINE), textField(Expression.toString(Expression.get("ele"))), textFont(arrayOf("Noto Sans Regular")), textSize(10.5f), textColor(colour("contour")), textHaloColor(colour("halo")), textHaloWidth(1.2f), symbolSpacing(420f)), "peak")
        setCalm(calm); hills(true) }
    /** Light and shadow of the mountains cost a slow phone too much while driving. */
    private fun hills(fresh: Boolean) { val yes = !(weak && following); if (yes == hilly && !fresh) return; val s = style?.takeIf { it.isFullyLoaded } ?: return; hilly = yes; s.getLayer("relief")?.setProperties(visibility(if (yes) Property.VISIBLE else Property.NONE)) }
    /** Buildings in 3D take more than half the time a piece of the map needs, and from straight above nobody sees it: only while the map is tilted. */
    private fun buildings(fresh: Boolean) {
        hills(fresh)
        val tilt = map?.cameraPosition?.tilt ?: return; val yes = tilt > (if (solid) 3.0 else 8.0) && !(weak && following); if (yes == solid && !fresh) return
        val s = style?.takeIf { it.isFullyLoaded } ?: return; solid = yes
        s.getLayer("building")?.setProperties(visibility(if (yes) Property.VISIBLE else Property.NONE)); s.getLayer("building_flat")?.maxZoom = if (yes) 15f else 25.5f
    }
    private var solid = false
    /** This phone cannot draw 3D buildings quickly enough while the map follows the driver; then they stay flat there. Measured, and again after each update. */
    private val prefs = c.getSharedPreferences("map", Context.MODE_PRIVATE); private var weak = prefs.getInt("weak", 0) == BuildConfig.VERSION_CODE
    private var drawnFrames = 0; private var countedFrom = 0L; private var slowTimes = 0; private var following = false
    /** Called for each frame that moves the map. Three times 4 seconds with less than 18 pictures a second: too slow. */
    private fun pace() {
        if (weak || !solid) { countedFrom = 0; return }
        if (countedFrom == 0L || frame - lastMoved > 400_000_000L) { countedFrom = frame; drawnFrames = 0 }
        else if (frame - countedFrom > 4_000_000_000L) { val rate = drawnFrames / ((frame - countedFrom) / 1e9); countedFrom = frame; drawnFrames = 0; if (rate < 18) slowTimes++ else slowTimes = 0
            if (slowTimes >= 3) { weak = true; if (ImportStatus.read(c)?.running != true) prefs.edit().putInt("weak", BuildConfig.VERSION_CODE).apply();  // while a map is prepared any phone is slow: only for this time
                android.util.Log.i("viaro", "buildings stay flat: %.0f pictures a second".format(java.util.Locale.ROOT, rate)) } }
        lastMoved = frame
    }
    private var lastMoved = 0L
    fun setPins(l: List<Place>) { if (l != pins) { pins = l; drawPins() } }
    private fun drawPins() {
        src("areas")?.setGeoJson(FeatureCollection.fromFeatures(pins.filter { it.area > 0 }.map { p -> Feature.fromGeometry(org.maplibre.geojson.Polygon.fromLngLats(listOf(List(73) { i -> val a = Math.toRadians(i * 5.0); Point.fromLngLat(p.lon + p.area / 111_320.0 / cos(Math.toRadians(p.lat)) * kotlin.math.sin(a), p.lat + p.area / 111_320.0 * cos(a)) }))) }))
        src("pins")?.setGeoJson(FeatureCollection.fromFeatures(pins.filter { it.area == 0 }.map { Feature.fromGeometry(Point.fromLngLat(it.lon, it.lat)) })) }
    fun setMarks(l: List<Bookmark>) { if (l != marks) { marks = l; drawMarks() } }
    /** Where the car stands. */
    fun setParked(x: Place?) { if (x != parked) { parked = x; drawMarks() } }
    private var parked: Place? = null
    private fun drawMarks() { src("marks")?.setGeoJson(FeatureCollection.fromFeatures(marks.map { b -> Feature.fromGeometry(Point.fromLngLat(b.place.lon, b.place.lat)).apply { addStringProperty("n", b.place.name); addStringProperty("i", if (b.home) "home" else "mark") } } + listOfNotNull(parked?.let { x -> Feature.fromGeometry(Point.fromLngLat(x.lon, x.lat)).apply { addStringProperty("n", ""); addStringProperty("i", "parked") } }))) }
    /** A new answer of the engine about the trip. */
    fun setState(s: NavState?) { state = s; stateAt = SystemClock.elapsedRealtimeNanos() / 1e9; if (s != null) drawTurn(s) }

    private fun drawTurn(s: NavState) {
        val t = trip ?: return
        if (s.next != turnDrawn) { turnDrawn = s.next; val m = t.turns.getOrNull(s.next)
            if (m == null || m.type == "arrive" || m.type == "merge") { src("turn")?.setGeoJson(nothing); src("turnhead")?.setGeoJson(nothing) }
            else { val end = if (m.type == "roundabout") 45.0 + m.exit * 14 else 38.0; src("turn")?.setGeoJson(line(t.piece(m.at - 38, m.at + end))); t.pointAt(m.at + end, tmp)
                src("turnhead")?.setGeoJson(Feature.fromGeometry(Point.fromLngLat(tmp[1], tmp[0])).apply { addNumberProperty("b", tmp[2]) }) } }
        if (abs(s.at - passedDrawn) > 15) { passedDrawn = s.at; if (s.at > 20) src("passed")?.setGeoJson(line(t.piece(s.at - 4000, s.at - 2))) else src("passed")?.setGeoJson(nothing) }
    }

    // ---- moving ----
    override fun doFrame(now: Long) {
        if (!running) return
        Choreographer.getInstance().postFrameCallback(this)
        val dt = if (frame == 0L) 0.016 else ((now - frame) / 1e9).coerceIn(0.0, 0.25); frame = now
        try { move(dt) } catch (e: IllegalStateException) { android.util.Log.w("viaro", "map: ${e.message}") }  // style just being replaced
    }
    private fun near(a: Double, b: Double, k: Double): Double { var d = (b - a) % 360; if (d > 180) d -= 360; if (d < -180) d += 360; return (a + d * k + 360) % 360 }

    private fun move(dt: Double) {
        val m = map ?: return; val f = fix() ?: return; val t = trip; val s = state; val now = SystemClock.elapsedRealtimeNanos() / 1e9
        val oldLat = lat; val oldLon = lon; val oldBrg = brg; val driving = session.driving
        if (driving && t != null && s != null && !s.off) {
            val speed = if (s.estimated) v else f.speed.coerceAtLeast(0.0); v = if (speed > 0.5) speed else 0.0
            val age = (now - stateAt).coerceIn(0.0, 1.6); val want = (s.at + v * age).coerceAtMost(t.metres)
            if (at < 0 || abs(want - at) > 250) at = want
            else { val step = v * dt + (want - at) * (1 - exp(-dt / .6)); at = if (step > 0) at + step else if (want < at - 40) at + step else at }  // never glide backwards for small corrections
            t.pointAt(at, tmp); lat = tmp[0]; lon = tmp[1]; val ahead = DoubleArray(3); t.pointAt((at + 6).coerceAtMost(t.metres), ahead); brg = if (known) near(brg, ahead[2], 1 - exp(-dt / .25)) else ahead[2]
        } else {
            at = -1.0; val age = (now - f.time).coerceIn(0.0, 1.6); val sp = if (f.speed > 1.5 && f.bearing >= 0) f.speed else 0.0; val r = Math.toRadians(f.bearing); val mLat = 1 / 111_320.0; val mLon = mLat / cos(Math.toRadians(f.lat))
            val wLat = f.lat + sp * age * cos(r) * mLat; val wLon = f.lon + sp * age * kotlin.math.sin(r) * mLon; val far = metresBetween(lat, lon, wLat, wLon) > 400
            if (!known || far) { lat = wLat; lon = wLon; if (f.bearing >= 0) brg = f.bearing }
            else { val k = 1 - exp(-dt / .5); lat += sp * dt * cos(r) * mLat + (wLat - lat) * k; lon += sp * dt * kotlin.math.sin(r) * mLon + (wLon - lon) * k; if (f.bearing >= 0 && f.speed > 1.5) brg = near(brg, f.bearing, 1 - exp(-dt / .35)) }
        }
        known = true
        val moved = dirty || metresBetween(oldLat, oldLon, lat, lon) > .02 || abs(oldBrg - brg) > .05; val h = view?.height ?: 0; val wd = view?.width ?: 0
        if (session.follow.value && h > 0) {
            val begins = !following; following = true; gliding = (gliding + (dt / .7).toFloat()).coerceAtMost(1f); val cam = m.cameraPosition
            if (begins) { zoom = cam.zoom; tilt = cam.tilt; camBrg = cam.bearing }
            val fast = driving || f.speed > 4; val toTurn = if (driving) s?.toNext ?: 1e9 else 1e9; val k = f.speed.coerceAtLeast(0.0) * 3.6
            var z = when { !fast -> if (zoom < 14.5) 16.0 else zoom; k < 35 -> 17.0; k < 60 -> 17.0 - (k - 35) * .024; k < 100 -> 16.4 - (k - 60) * .022; else -> (15.5 - (k - 100) * .022).coerceAtLeast(14.7) }
            if (fast && toTurn < 350 && k > 35) z = maxOf(z, 16.6)
            if (session.way == 2) z = 17.8
            val wantTilt = if (driving) 56.0 else if (fast) 45.0 else tilt; val wantBrg = if (fast) brg else camBrg
            // From far away straight there: a flight would load every place and zoom level on the way.
            if (begins && (abs(z - zoom) > 2.5 || (cam.target?.let { metresBetween(it.latitude, it.longitude, lat, lon) } ?: 1e9) > 3 * wd / den * 78_271.5 * cos(Math.toRadians(lat)) / Math.pow(2.0, zoom))) { zoom = z; tilt = wantTilt; camBrg = wantBrg; gliding = 1f }
            val ez = 1 - exp(-dt / 1.1); zoom += (z - zoom) * ez; tilt += (wantTilt - tilt) * ez; camBrg = near(camBrg, wantBrg, if (gliding < 1) .12 else 1 - exp(-dt / .3))
            if (moved || abs(z - zoom) > .002 || abs(wantTilt - tilt) > .05 || gliding < 1) {
                dirty = false; pace(); val g = gliding * gliding * (3 - 2 * gliding); val from = cam.target
                val target = if (g >= 1 || from == null) LatLng(lat, lon) else LatLng(from.latitude + (lat - from.latitude) * g, from.longitude + (lon - from.longitude) * g)
                // The arrow sits in the lower part of the free area, so more of the way ahead is visible.
                val p = padding; val free = (h - p[1] - p[3]).coerceAtLeast(100.0); val top = if (fast) p[1] + free * .45 else p[1]
                m.moveCamera(CameraUpdateFactory.newCameraPosition(CameraPosition.Builder().target(target).zoom(zoom).tilt(tilt).bearing(camBrg).padding(p[0], top, p[2], p[3]).build()))
                val n = Puck(((p[0] + wd - p[2]) / 2).toFloat(), ((top + h - p[3]) / 2).toFloat(), (((brg - camBrg) + 540) % 360 - 180).toFloat(), tilt.toFloat())
                puck = if (g >= 1) n else null
                if (g >= 1) { if (puckDrawn >= 0) { src("puck")?.setGeoJson(nothing); puckDrawn = -1 } } else drawPuck()
            }
        } else {
            gliding = 0f; following = false; if (puck != null) { puck = null; puckDrawn = 0; dirty = true }
            if ((moved || puckDrawn <= 0) && frame - puckDrawn > 90_000_000L) { dirty = false; drawPuck() }
        }
    }
    private fun drawPuck() { src("puck")?.let { puckDrawn = frame; it.setGeoJson(Feature.fromGeometry(Point.fromLngLat(lon, lat)).apply { addNumberProperty("b", brg) }) } }

    fun showAll(points: List<DoubleArray>, margin: Int = 24) {
        val m = map ?: return; if (points.isEmpty()) return; session.follow.value = false
        val a = points.minOf { it[0] }; val b = points.maxOf { it[0] }; val x = points.minOf { it[1] }; val y = points.maxOf { it[1] }; val p = padding.copyOf().also { it[1] += 36.0 * den; it[3] += 24.0 * den }; val v = view ?: return
        if (b - a < 1e-5 && y - x < 1e-5) { goTo(a, x, 16.0); return }
        // Worked out here: the map's own function counts the space of the panels twice when the camera already has it.
        fun north(la: Double) = Math.log(Math.tan(Math.PI / 4 + Math.toRadians(la) / 2)) / (2 * Math.PI)
        val e = 2 * margin * den; val top = north(b); val low = north(a)
        fun zoom(q: DoubleArray): Double { val w = (v.width - q[0] - q[2] - e).coerceAtLeast(80.0 * den); val h = (v.height - q[1] - q[3] - e - (margin - 24) * den).coerceAtLeast(80.0 * den); return Math.log(minOf(w / maxOf((y - x) / 360, 1e-9), h / maxOf(top - low, 1e-9)) / (512 * den)) / Math.log(2.0) }
        // The round buttons cover a corner: the route lies above them or beside them, whichever shows it larger.
        val beside = doubleArrayOf(p[0], p[1], p[2] + 60 * den, p[3] - buttons); val q = if (zoom(beside) > zoom(p)) beside else p; val z = zoom(q); val mid = Math.toDegrees(2 * Math.atan(Math.exp((top + low) * Math.PI)) - Math.PI / 2)
        m.animateCamera(CameraUpdateFactory.newCameraPosition(CameraPosition.Builder().target(LatLng(mid, (x + y) / 2)).zoom(z.coerceIn(2.0, if (margin > 24) 18.0 else 17.0)).tilt(0.0).bearing(0.0).padding(q[0], q[1], q[2], q[3]).build()), 700)
    }
    /** The flag under a touch: its cloth is far above its foot. */
    fun flagAt(l: List<Flag>, p: LatLng): Flag? { val m = map?.projection ?: return null; val t = m.toScreenLocation(p); return l.filter { val s = m.toScreenLocation(LatLng(it.lat, it.lon)); t.x - s.x in -14 * den..36 * den && t.y - s.y in -58 * den..12 * den }.minByOrNull { abs(m.toScreenLocation(LatLng(it.lat, it.lon)).x - t.x) } }
    /** The photos behind the sign that was touched. */
    fun photosAt(p: LatLng): List<Long> { val m = map ?: return emptyList(); val t = m.projection.toScreenLocation(p); val r = 16 * den
        val f = m.queryRenderedFeatures(android.graphics.RectF(t.x - r, t.y - r, t.x + r, t.y + r), "photos").minByOrNull { (it.geometry() as? Point)?.let { g -> val s = m.projection.toScreenLocation(LatLng(g.latitude(), g.longitude())); hypot(s.x - t.x, s.y - t.y) } ?: 1e9f } ?: return emptyList()
        val l = if (f.hasProperty("point_count")) src("photos")?.getClusterLeaves(f, 500, 0)?.features().orEmpty() else listOf(f); return l.mapNotNull { it.getStringProperty("n")?.toLongOrNull() } }
    /** Is there a place in view, or just outside, for which [at] holds? */
    fun sees(at: (Double, Double) -> Boolean): Boolean { val b = try { map?.projection?.visibleRegion?.latLngBounds } catch (_: Exception) { null } ?: return true; val h = b.latitudeSpan; val w = b.longitudeSpan
        for (i in -2..10) for (k in -2..10) if (at((b.latitudeSouth + h * i / 8).coerceIn(-85.0, 85.0), (b.longitudeWest + w * k / 8).coerceIn(-180.0, 180.0))) return true; return false }
    fun goTo(la: Double, lo: Double, z: Double) { session.follow.value = false; map?.let { it.animateCamera(CameraUpdateFactory.newCameraPosition(CameraPosition.Builder(it.cameraPosition).target(LatLng(la, lo)).zoom(z).padding(padding[0], padding[1], padding[2], padding[3]).build()), 700) } }

    companion object {
        fun <T> points(l: List<T>, la: (T) -> Double, lo: (T) -> Double, name: (T) -> String): FeatureCollection = FeatureCollection.fromFeatures(l.map { x -> Feature.fromGeometry(Point.fromLngLat(lo(x), la(x))).apply { addStringProperty("n", name(x)) } })
        fun arrow(c: Context, dp: Float): Bitmap { val s = (dp * c.resources.displayMetrics.density).toInt(); val f = s / 100f
            return Bitmap.createBitmap(s, s, Bitmap.Config.ARGB_8888).also { b -> val k = Canvas(b); k.scale(f, f); val p = Paint(Paint.ANTI_ALIAS_FLAG)
                p.color = 0x33000000; k.drawCircle(50f, 52f, 47f, p); p.color = 0xFFFFFFFF.toInt(); k.drawCircle(50f, 50f, 44f, p); p.color = 0xFFF57C00.toInt()
                k.drawPath(Path().apply { moveTo(50f, 14f); lineTo(76f, 74f); lineTo(50f, 62f); lineTo(24f, 74f); close() }, p) } }
        private fun head(c: Context): Bitmap { val s = (30 * c.resources.displayMetrics.density).toInt(); val f = s / 100f
            return Bitmap.createBitmap(s, s, Bitmap.Config.ARGB_8888).also { b -> val k = Canvas(b); k.scale(f, f); val p = Paint(Paint.ANTI_ALIAS_FLAG); val t = Path().apply { moveTo(50f, 10f); lineTo(90f, 70f); lineTo(10f, 70f); close() }
                p.color = 0xFF23324A.toInt(); p.style = Paint.Style.STROKE; p.strokeWidth = 12f; p.strokeJoin = Paint.Join.ROUND; k.drawPath(t, p); p.style = Paint.Style.FILL; p.color = 0xFFFFFFFF.toInt(); k.drawPath(t, p) } }
        private fun picture(c: Context, w: Int, h: Int, draw: (Canvas, Paint) -> Unit): Bitmap { val d = c.resources.displayMetrics.density; return Bitmap.createBitmap((w * d).toInt(), (h * d).toInt(), Bitmap.Config.ARGB_8888).also { val k = Canvas(it); k.scale(d, d); draw(k, Paint(Paint.ANTI_ALIAS_FLAG)) } }
        private fun words(k: Canvas, p: Paint, t: String, x: Float, y: Float, size: Float, colour: Int) { p.style = Paint.Style.FILL; p.color = colour; p.textSize = size; p.textAlign = Paint.Align.CENTER; p.typeface = android.graphics.Typeface.DEFAULT_BOLD; k.drawText(t, x, y - (p.ascent() + p.descent()) / 2, p) }
        /** Begin and end of a stretch. */
        private fun letter(c: Context, colour: Int, t: String) = picture(c, 36, 46) { k, p -> val s = Path().apply { moveTo(18f, 45f); cubicTo(13f, 34f, 3f, 28f, 3f, 17.5f); cubicTo(3f, 8.5f, 9.5f, 2.5f, 18f, 2.5f); cubicTo(26.5f, 2.5f, 33f, 8.5f, 33f, 17.5f); cubicTo(33f, 28f, 23f, 34f, 18f, 45f); close() }
            p.color = colour; k.drawPath(s, p); p.style = Paint.Style.STROKE; p.strokeWidth = 2.2f; p.color = 0xFFFFFFFF.toInt(); k.drawPath(s, p); words(k, p, t, 18f, 18f, 18f, 0xFFFFFFFF.toInt()) }
        /** The user's flag: taller than the other marks, so that it is seen behind them. */
        private fun flag(c: Context) = picture(c, 38, 72) { k, p -> p.strokeCap = Paint.Cap.ROUND; p.strokeJoin = Paint.Join.ROUND; val s = Path().apply { moveTo(4f, 4f); cubicTo(14f, -1f, 22f, 10f, 35f, 4f); lineTo(35f, 23f); cubicTo(22f, 29f, 14f, 18f, 4f, 23f); close() }
            p.style = Paint.Style.STROKE; p.color = 0xFFFFFFFF.toInt(); p.strokeWidth = 6.5f; k.drawLine(4f, 4f, 4f, 68f, p); p.strokeWidth = 4f; k.drawPath(s, p)
            p.color = 0xFF1C2430.toInt(); p.strokeWidth = 3f; k.drawLine(4f, 4f, 4f, 68f, p); p.style = Paint.Style.FILL; p.color = 0xFFF57C00.toInt(); k.drawPath(s, p) }
        private fun sign(c: Context, value: String) = picture(c, 44, 44) { k, p -> p.color = 0xFFFFFFFF.toInt(); k.drawCircle(22f, 22f, 21f, p); p.color = 0xFFD50000.toInt(); k.drawCircle(22f, 22f, 19.5f, p); p.color = 0xFFFFFFFF.toInt(); k.drawCircle(22f, 22f, 14.5f, p); words(k, p, value.substringBefore(' '), 22f, 22f, if (value.substringBefore(' ').length > 2) 13f else 17f, 0xFF000000.toInt()) }
        private fun pin(c: Context, colour: Int): Bitmap { val d = c.resources.displayMetrics.density; val w = (26 * d).toInt(); val h = (34 * d).toInt(); val f = w / 26f
            return Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888).also { b -> val k = Canvas(b); k.scale(f, f); val p = Paint(Paint.ANTI_ALIAS_FLAG)
                val t = Path().apply { moveTo(13f, 33f); cubicTo(9f, 25f, 2f, 20f, 2f, 12.5f); cubicTo(2f, 6f, 7f, 1.5f, 13f, 1.5f); cubicTo(19f, 1.5f, 24f, 6f, 24f, 12.5f); cubicTo(24f, 20f, 17f, 25f, 13f, 33f); close() }
                p.color = colour; k.drawPath(t, p); p.style = Paint.Style.STROKE; p.strokeWidth = 1.6f; p.color = 0xFFFFFFFF.toInt(); k.drawPath(t, p); p.style = Paint.Style.FILL; k.drawCircle(13f, 12.5f, 4.6f, p) } }
    }
}
