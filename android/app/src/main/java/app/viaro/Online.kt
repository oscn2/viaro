package app.viaro

import org.json.JSONArray
import org.json.JSONObject
import java.io.IOException
import java.util.Locale
import okhttp3.HttpUrl.Companion.toHttpUrl
import okhttp3.Request

/** Help from public OpenStreetMap services, only where no map is loaded and only when the user asks for something there. */
object Online {
    private fun get(url: okhttp3.HttpUrl): String = Catalogue.http.newCall(Request.Builder().url(url).header("User-Agent", "Viaro/${BuildConfig.VERSION_NAME}").header("Accept-Language", Locale.getDefault().toLanguageTag()).build()).execute().use { r ->
        if (!r.isSuccessful) throw IOException("server answered ${r.code}"); val b = r.body ?: throw IOException("empty answer"); if (b.contentLength() > 8_000_000) throw IOException("answer too large"); b.string() }

    /** Places anywhere in the world. One question per touch: the service does not allow searching while typing. */
    fun find(q: String): List<Place> { val a = JSONArray(get("https://nominatim.openstreetmap.org/search".toHttpUrl().newBuilder().addQueryParameter("format", "jsonv2").addQueryParameter("limit", "12").addQueryParameter("q", q.take(200)).build()))
        return List(a.length()) { val o = a.getJSONObject(it); val all = o.optString("display_name"); val name = o.optString("name").ifEmpty { all.substringBefore(", ") }
            Place(name, o.getDouble("lat"), o.getDouble("lon"), all.removePrefix(name).removePrefix(", ")) } }

    val POSTCODE = Regex("[A-Za-z]{1,2}\\d[A-Za-z\\d]? ?\\d[A-Za-z]{2}")
    /** Where a British postcode is, or null when there is none like it. */
    fun postcode(code: String): Place? { val u = "https://api.postcodes.io/postcodes/".toHttpUrl().newBuilder().addPathSegment(code.replace(" ", "").uppercase(Locale.ROOT)).build()
        return Catalogue.http.newCall(Request.Builder().url(u).header("User-Agent", "Viaro/${BuildConfig.VERSION_NAME}").build()).execute().use { r -> if (r.code == 404) return null; if (!r.isSuccessful) throw IOException("server answered ${r.code}"); val o = JSONObject(r.body!!.string()).getJSONObject("result"); if (o.isNull("latitude")) null else Place(o.getString("postcode"), o.getDouble("latitude"), o.getDouble("longitude"), o.optString("admin_ward").let { if (it == "null") "" else it }, "postcode") } }

    /** Roughly the way through these places (lat, lon, ...), a point at least every kilometre. The places are sent rounded to about a kilometre. */
    fun way(p: DoubleArray): DoubleArray {
        val at = (p.indices step 2).joinToString(";") { "%.2f,%.2f".format(Locale.ROOT, p[it + 1], p[it]) }; var last: Exception? = null
        for (host in listOf("https://routing.openstreetmap.de/routed-car", "https://router.project-osrm.org")) try {
            val o = JSONObject(get("$host/route/v1/driving/$at?overview=full&geometries=geojson&steps=false".toHttpUrl())); val l = o.getJSONArray("routes").getJSONObject(0).getJSONObject("geometry").getJSONArray("coordinates")
            val v = DoubleArray(l.length() * 2 + 4); v[0] = p[0]; v[1] = p[1]; for (i in 0 until l.length()) { val c = l.getJSONArray(i); v[i * 2 + 2] = c.getDouble(1); v[i * 2 + 3] = c.getDouble(0) }; v[v.size - 2] = p[p.size - 2]; v[v.size - 1] = p[p.size - 1]; return dense(v)
        } catch (e: Exception) { android.util.Log.w("viaro", "way: ${e.message}"); last = e }
        throw IOException(last)
    }
    /** A point about every kilometre: near ones are left out, gaps are filled. */
    fun dense(p: DoubleArray): DoubleArray { val o = ArrayList<Double>(); o.add(p[0]); o.add(p[1])
        for (i in 2 until p.size step 2) { val a = o[o.size - 2]; val b = o[o.size - 1]; val m = metresBetween(a, b, p[i], p[i + 1]); if (m < 700 && i + 2 < p.size) continue; val n = maxOf(1, (m / 1000).toInt()); for (k in 1..n) { o.add(a + (p[i] - a) * k / n); o.add(b + (p[i + 1] - b) * k / n) } }
        return o.toDoubleArray() }
}
