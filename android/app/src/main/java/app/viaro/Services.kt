package app.viaro

import android.content.Context
import android.util.Log
import okhttp3.Request
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.io.IOException

/**
 * Which public services the app may ask. They belong to others, who can want us to stop or to go elsewhere at any time, and that must
 * not need a new version of the app: the list is a file in the project's repository, looked at once a day and only before such a service
 * is asked. An empty list switches the service off.
 */
object Services {
    /** Tells every service who asks and where to complain. */
    const val AGENT = "Viaro/${BuildConfig.VERSION_NAME} (+https://github.com/oscn2/viaro)"
    private const val LIST = "https://raw.githubusercontent.com/oscn2/viaro/main/services.json"
    private val known = mapOf("search" to listOf("https://nominatim.openstreetmap.org/search"), "way" to listOf("https://routing.openstreetmap.de/routed-car", "https://router.project-osrm.org"), "transit" to listOf("https://api.transitous.org"))
    private var file: File? = null; private var list: Map<String, List<String>> = known; private var tried = 0L
    /** Another address for the list, only for tests. */
    @Volatile var test: String? = null

    fun open(c: Context) { file = File(c.filesDir, "services.json").also { f -> try { if (f.exists()) list = read(f.readText()) } catch (e: Exception) { Log.w("viaro", "services: ${e.message}") } } }
    /** The addresses for [what], the first one preferred. Not on the main thread. */
    fun of(what: String): List<String> { look(); return list[what].orEmpty().ifEmpty { throw IOException("$what is switched off") } }

    @Synchronized private fun look() { val f = file ?: return; val now = System.currentTimeMillis(); val age = now - f.lastModified()
        if (f.exists() && age in 0..DAY || now - tried < 600_000) return; tried = now
        try { Catalogue.http.newCall(Request.Builder().url(test ?: LIST).header("User-Agent", AGENT).build()).execute().use { r -> if (!r.isSuccessful) throw IOException("answer ${r.code}"); val t = r.peekBody(20_000).string(); list = read(t); f.writeText(t) } }
        catch (e: Exception) { Log.w("viaro", "services: ${e.message}") } }  // then what was known before
    /** What the file does not name stays as it is built in; anything that is not https is left out. */
    fun read(t: String): Map<String, List<String>> { val o = JSONObject(t); return known.mapValues { (k, v) -> (o.opt(k) as? JSONArray)?.let { a -> List(a.length()) { a.getString(it) }.filter { it.startsWith("https://") } } ?: v } }
    private const val DAY = 86_400_000L
}
