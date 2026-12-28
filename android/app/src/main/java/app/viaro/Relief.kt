package app.viaro

import android.content.Context
import android.graphics.BitmapFactory
import android.util.Log
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.async
import kotlinx.coroutines.awaitAll
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.collectLatest
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch
import okhttp3.OkHttpClient
import okhttp3.Request
import java.io.File
import java.io.IOException
import java.util.concurrent.TimeUnit
import kotlin.math.PI
import kotlin.math.asinh
import kotlin.math.tan

/**
 * Heights of the ground (mapterhorn.com, open data) for the regions on the phone: fetched once, piece by piece, then used without a network.
 * Each piece is a picture of 512 x 512 heights; a file without content stands for a piece that does not exist, like open sea.
 */
class Relief(private val c: Context, private val settings: Settings, private val regions: Regions) {
    private val dir = File(c.filesDir, "relief"); private val prefs = c.getSharedPreferences("relief", Context.MODE_PRIVATE)
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO.limitedParallelism(4)); private val wish = MutableStateFlow(0)
    /** Changes when there is more to show; 0: nothing to show. */
    val version = MutableStateFlow(if (settings.relief) prefs.getInt("version", 0) else 0)
    /** Percent while loading, or null. */
    val progress = MutableStateFlow<Int?>(null)
    /** Why something is still missing. */
    sealed interface Wrong { data class Space(val needed: Long) : Wrong; data object Net : Wrong; data object Wifi : Wrong }
    val wrong = MutableStateFlow<Wrong?>(null)
    private val http by lazy { OkHttpClient.Builder().connectTimeout(10, TimeUnit.SECONDS).readTimeout(30, TimeUnit.SECONDS).build() }

    fun tile(z: Int, x: Int, y: Int): ByteArray? = try { File(dir, "$z-$x-$y").readBytes().takeIf { it.isNotEmpty() } } catch (_: IOException) { null }

    fun switch(on: Boolean) { settings.relief = on; version.value = if (on) prefs.getInt("version", 0) else 0; wish.value++ }
    /** Keeps the pieces in step with the regions. */
    fun run() { scope.launch { regions.looked.first { it }; combine(regions.all, wish) { a, b -> a to b }.collectLatest { delay(3000); while (true) { val done = try { sync() } finally { progress.value = null }; if (done) break; delay(5 * 60_000) } } } }

    /** False: something is still missing, try again later. */
    private suspend fun sync(): Boolean {
        if (!settings.relief) { dir.deleteRecursively(); prefs.edit().remove("version").apply(); return true }
        val open = regions.all.value; val need = LinkedHashSet<String>(); val fine = ArrayList<String>()
        for (r in open) { val t = try { Engine.tilesAt(r.handle, FINEST) } catch (e: IOException) { null } ?: return false
            for (i in t.indices step 2) { var x = t[i]; var y = t[i + 1]; fine += "$FINEST-$x-$y"; for (z in FINEST - 1 downTo COARSEST) { x = x shr 1; y = y shr 1; if (!need.add("$z-$x-$y")) break } } }
        // The coarse ones first, then from where the user is outwards: soon something is seen everywhere.
        val p = c.getSharedPreferences("camera", Context.MODE_PRIVATE); val la = p.getFloat("lat", 46.9f).toDouble(); val n = (1 shl FINEST).toDouble(); val cx = (p.getFloat("lon", 8.2f) + 180) / 360 * n; val cy = (1 - asinh(tan(Math.toRadians(la))) / PI) / 2 * n
        need += fine.sortedBy { val (_, x, y) = it.split('-'); kotlin.math.hypot(x.toDouble() - cx, y.toDouble() - cy) }
        dir.mkdirs(); val have = dir.list().orEmpty().toHashSet()
        // A map that cannot be opened just now keeps its heights.
        if (open.size == regions.dir.listFiles { f -> f.name.endsWith(".viaro") }.orEmpty().size) have.filter { it !in need }.forEach { File(dir, it).delete() }
        val missing = need.filter { it !in have }; wrong.value = null; if (missing.isEmpty()) { if (version.value == 0) more(); return true }
        if (!settings.updateMobile && Catalogue.metered(c)) { wrong.value = Wrong.Wifi; return false }
        val needed = 300_000_000L + missing.size * 130_000L; if (dir.usableSpace < needed) { wrong.value = Wrong.Space(needed - dir.usableSpace); return false }
        Log.i("viaro", "relief: ${missing.size} of ${need.size} pieces to load"); var got = 0; var bad = 0; var new = have.isNotEmpty() && version.value == 0; var shown = 0L
        try {
        for (l in missing.chunked(8)) {
            if (new && (missing[got.coerceAtMost(missing.size - 1)].startsWith("$FINEST-") || got == 0) && System.currentTimeMillis() - shown > 30_000) { more(); new = false; shown = System.currentTimeMillis() }
            progress.value = (need.size - missing.size + got) * 100 / need.size
            bad = if (coroutineScope { l.map { async { fetch(it) } }.awaitAll() }.all { it }) 0 else bad + 1
            got += l.size; new = true; if (bad >= 3) { wrong.value = Wrong.Net; break }
        }
        } finally { if (new) more() }  // also when a new map interrupts
        val left = missing.count { !File(dir, it).exists() }; Log.i("viaro", "relief: $left missing"); return left == 0
    }
    private fun more() { val v = prefs.getInt("version", 0) + 1; prefs.edit().putInt("version", v).apply(); if (settings.relief) version.value = v }
    private fun fetch(name: String): Boolean = try {
        http.newCall(Request.Builder().url("https://tiles.mapterhorn.com/${name.replace('-', '/')}.webp").header("User-Agent", "Viaro/${BuildConfig.VERSION_NAME}").build()).execute().use { r ->
            val b = if (r.code == 404 || r.code == 204) ByteArray(0) else if (!r.isSuccessful) throw IOException("server answered ${r.code}") else { val s = r.body!!.source(); if (s.request(4_000_000)) throw IOException("too large"); s.readByteArray() }
            if (b.isNotEmpty() && (b.size < 20 || String(b, 0, 4, Charsets.ISO_8859_1) != "RIFF" || String(b, 8, 4, Charsets.ISO_8859_1) != "WEBP")) throw IOException("not a picture")
            val t = File(dir, "$name.part"); t.writeBytes(b); if (!t.renameTo(File(dir, name))) throw IOException("cannot store") }
        true
    } catch (e: IOException) { Log.w("viaro", "relief $name: ${e.message}"); false }

    private val decoded = object : LinkedHashMap<String, FloatArray>(8, .75f, true) { override fun removeEldestEntry(e: MutableMap.MutableEntry<String, FloatArray>) = size > 6 }
    @Synchronized private fun piece(x: Int, y: Int): FloatArray? { val name = "$FINEST-$x-$y"
        return decoded[name] ?: decode(x, y)?.also { decoded[name] = it } }
    private fun decode(x: Int, y: Int): FloatArray? { val b = tile(FINEST, x, y) ?: return null; val m = BitmapFactory.decodeByteArray(b, 0, b.size) ?: return null; if (m.width != SIZE || m.height != SIZE) return null
            val p = IntArray(SIZE * SIZE); m.getPixels(p, 0, SIZE, 0, 0, SIZE, SIZE); m.recycle(); val h = FloatArray(p.size) { i -> val v = p[i]; (v shr 16 and 255) * 256f + (v shr 8 and 255) + (v and 255) / 256f - 32768f }; return h }
    /** Lines of equal height as a vector tile: every 100 m, from zoom level 13 on every 20 m. */
    fun contours(z: Int, x: Int, y: Int): ByteArray? {
        if (z !in FINEST..FINEST + 2) return null; val k = z - FINEST; val n = SIZE shr k; val x0 = x * n - 2; val y0 = y * n - 2; val m = n + 4; val h = FloatArray(m * m) { Float.NaN }; val all = SIZE shl FINEST; if (piece(x shr k, y shr k) == null) return null
        var j = 0; while (j < m) { val gy = y0 + j; val py = Math.floorDiv(gy, SIZE); val rows = minOf(m - j, (py + 1) * SIZE - gy)
            var i = 0; while (i < m) { val gx = Math.floorMod(x0 + i, all); val px = gx / SIZE; val cols = minOf(m - i, (px + 1) * SIZE - gx); val p = if (gy < 0 || gy >= all) null else piece(px, py)
                if (p != null) for (r in 0 until rows) System.arraycopy(p, (gy + r - py * SIZE) * SIZE + gx - px * SIZE, h, (j + r) * m + i, cols)
                i += cols }
            j += rows }
        // At the edge of what is loaded the last known height goes on.
        for (r in 0 until m) for (q in 0 until m) if (h[r * m + q].isNaN()) h[r * m + q] = h[r.coerceIn(2, m - 3) * m + q.coerceIn(2, m - 3)]
        return Engine.contours(h, n, if (k == 2) 20 else 100)
    }
    /** Gives the engine the heights around these places (lat, lon, ...), for bicycle and foot. */
    fun feed(p: DoubleArray) { val n = (1 shl FINEST).toDouble(); fun x(lon: Double) = (lon + 180) / 360 * n
        fun y(lat: Double) = (1 - asinh(tan(Math.toRadians(lat))) / PI) / 2 * n
        val need = LinkedHashSet<Pair<Int, Int>>()
        for (i in 0..p.size - 4 step 2) { val ax = x(p[i + 1]); val ay = y(p[i]); val dx = x(p[i + 3]) - ax; val dy = y(p[i + 2]) - ay; val far = kotlin.math.hypot(dx, dy); val wide = 0.8 + far * .12; val steps = (far * 2).toInt() + 1
            for (k in 0..steps) { val cx = ax + dx * k / steps; val cy = ay + dy * k / steps; for (a in (cx - wide).toInt()..(cx + wide).toInt()) for (b in (cy - wide).toInt()..(cy + wide).toInt()) need += a to b } }
        if (need.size > 250) return  // a very long way: without heights
        val new = need.filter { !Engine.hasHeights(it.first, it.second) }; if (new.isEmpty()) return
        fed += new.size; if (fed > 400) { Engine.heights(0, 0, null); fed = need.size }
        for ((a, b) in if (fed == need.size) need.toList() else new) { val m = decode(a, b) ?: continue; val h = ShortArray(256 * 256) { i -> val r = i / 256 * 2; val c = i % 256 * 2; ((m[r * SIZE + c] + m[r * SIZE + c + 1] + m[(r + 1) * SIZE + c] + m[(r + 1) * SIZE + c + 1]) / 4).toInt().toShort() }; Engine.heights(a, b, h) }
    }
    private var fed = 0
    /** Metres above the sea, or null when unknown. Reads a file the first time: not for the main thread. */
    fun height(lat: Double, lon: Double): Double? {
        val n = (1 shl FINEST).toDouble(); val fx = (lon + 180) / 360 * n; val fy = (1 - asinh(tan(Math.toRadians(lat))) / PI) / 2 * n; val x = fx.toInt(); val y = fy.toInt(); val h = piece(x, y) ?: return null
        val px = ((fx - x) * SIZE - .5).coerceIn(0.0, SIZE - 1.001); val py = ((fy - y) * SIZE - .5).coerceIn(0.0, SIZE - 1.001); val i = px.toInt(); val j = py.toInt(); val a = px - i; val b = py - j
        fun at(u: Int, v: Int) = h[v * SIZE + u].toDouble()
        return (at(i, j) * (1 - a) + at(i + 1, j) * a) * (1 - b) + (at(i, j + 1) * (1 - a) + at(i + 1, j + 1) * a) * b
    }
    companion object { private const val FINEST = 11; private const val COARSEST = 6; private const val SIZE = 512 }
}
