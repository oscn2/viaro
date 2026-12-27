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
        need += fine  // the coarse ones first: soon something is seen everywhere
        dir.mkdirs(); val have = dir.list().orEmpty().toHashSet()
        // A map that cannot be opened just now keeps its heights.
        if (open.size == regions.dir.listFiles { f -> f.name.endsWith(".viaro") }.orEmpty().size) have.filter { it !in need }.forEach { File(dir, it).delete() }
        val missing = need.filter { it !in have }; if (missing.isEmpty()) return true
        if (!settings.updateMobile && Catalogue.metered(c)) return false
        if (dir.usableSpace < 500_000_000L + missing.size * 200_000L) return false
        Log.i("viaro", "relief: ${missing.size} of ${need.size} pieces to load"); var got = 0; var bad = 0
        for (l in missing.chunked(8)) {
            progress.value = (need.size - missing.size + got) * 100 / need.size
            bad = if (coroutineScope { l.map { async { fetch(it) } }.awaitAll() }.all { it }) 0 else bad + 1
            got += l.size; if (bad >= 3) break
        }
        prefs.edit().putInt("version", prefs.getInt("version", 0) + 1).apply(); version.value = prefs.getInt("version", 1)
        val left = missing.count { !File(dir, it).exists() }; Log.i("viaro", "relief: $left missing"); return left == 0
    }
    private fun fetch(name: String): Boolean = try {
        http.newCall(Request.Builder().url("https://tiles.mapterhorn.com/${name.replace('-', '/')}.webp").header("User-Agent", "Viaro/${BuildConfig.VERSION_NAME}").build()).execute().use { r ->
            val b = if (r.code == 404 || r.code == 204) ByteArray(0) else if (!r.isSuccessful) throw IOException("server answered ${r.code}") else { val s = r.body!!.source(); if (s.request(4_000_000)) throw IOException("too large"); s.readByteArray() }
            if (b.isNotEmpty() && (b.size < 20 || String(b, 0, 4, Charsets.ISO_8859_1) != "RIFF" || String(b, 8, 4, Charsets.ISO_8859_1) != "WEBP")) throw IOException("not a picture")
            val t = File(dir, "$name.part"); t.writeBytes(b); if (!t.renameTo(File(dir, name))) throw IOException("cannot store") }
        true
    } catch (e: IOException) { Log.w("viaro", "relief $name: ${e.message}"); false }

    private val decoded = object : LinkedHashMap<String, ShortArray>(8, .75f, true) { override fun removeEldestEntry(e: MutableMap.MutableEntry<String, ShortArray>) = size > 4 }
    /** Metres above the sea, or null when unknown. Reads a file the first time: not for the main thread. */
    @Synchronized fun height(lat: Double, lon: Double): Double? {
        val n = (1 shl FINEST).toDouble(); val fx = (lon + 180) / 360 * n; val fy = (1 - asinh(tan(Math.toRadians(lat))) / PI) / 2 * n; val x = fx.toInt(); val y = fy.toInt(); val name = "$FINEST-$x-$y"
        val h = decoded[name] ?: run { val b = tile(FINEST, x, y) ?: return null; val m = BitmapFactory.decodeByteArray(b, 0, b.size) ?: return null; if (m.width != SIZE || m.height != SIZE) return null
            val p = IntArray(SIZE * SIZE); m.getPixels(p, 0, SIZE, 0, 0, SIZE, SIZE); m.recycle(); ShortArray(p.size) { i -> val v = p[i]; ((v shr 16 and 255) * 256 + (v shr 8 and 255) - 32768).toShort() }.also { decoded[name] = it } }
        val px = ((fx - x) * SIZE - .5).coerceIn(0.0, SIZE - 1.001); val py = ((fy - y) * SIZE - .5).coerceIn(0.0, SIZE - 1.001); val i = px.toInt(); val j = py.toInt(); val a = px - i; val b = py - j
        fun at(u: Int, v: Int) = h[v * SIZE + u].toDouble()
        return (at(i, j) * (1 - a) + at(i + 1, j) * a) * (1 - b) + (at(i, j + 1) * (1 - a) + at(i + 1, j + 1) * a) * b
    }
    companion object { private const val FINEST = 11; private const val COARSEST = 6; private const val SIZE = 512 }
}
