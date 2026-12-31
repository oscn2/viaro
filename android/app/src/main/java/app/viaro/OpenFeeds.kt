package app.viaro

import android.util.Log
import kotlinx.coroutines.async
import kotlinx.coroutines.awaitAll
import kotlinx.coroutines.coroutineScope
import okhttp3.OkHttpClient
import okhttp3.Request
import org.json.JSONArray
import org.json.JSONObject
import java.io.IOException
import java.net.URLEncoder
import java.time.Instant
import java.time.LocalDate
import java.time.LocalTime
import java.time.ZoneId
import java.time.ZonedDateTime
import java.util.zip.GZIPInputStream

/**
 * Traffic messages that road authorities publish for everybody: no key, no account. Each answer covers a whole country, or one German
 * motorway; the engine picks what lies on the route. Nothing about the driver is sent, but in Germany the numbers of the motorways on the route.
 */
class OpenFeeds(private val http: OkHttpClient) {
    /** [box]: south, west, north, east; only used for maps that cover several countries. */
    private class Land(val id: String, val map: String, val box: DoubleArray, val url: String, val form: Int)
    private class Kept(var at: Long, var tag: String?, var tried: Long)
    private val kept = HashMap<String, Kept>()

    /** Places on the way with the address their map came from (it names the country), and the motorways used. Returns true when anything changed. */
    suspend fun refresh(way: List<Triple<Double, Double, String>>, motorways: List<String>, swiss: Boolean, language: String, force: Boolean): Boolean = coroutineScope {
        val now = System.currentTimeMillis(); val jobs = ArrayList<Pair<String, () -> Boolean>>()
        fun near(map: String, b: DoubleArray) = way.any { (la, lo, id) -> if (NAMED.any { it in id }) map in id else la in b[0]..b[2] && lo in b[1]..b[3] }
        for (l in LANDS) if (near(l.map, l.box)) jobs += l.id to { datex(l) }
        if (swiss && near("switzerland", doubleArrayOf(45.8, 5.9, 47.85, 10.5))) jobs += "ch" to { switzerland(language) }
        if (way.any { (la, lo, _) -> la in 51.28..51.70 && lo in -0.52..0.34 }) jobs += "london" to { london() }
        if (near("germany", doubleArrayOf(47.2, 5.8, 55.1, 15.1))) for (m in motorways.filter { MOTORWAY.matches(it) }.map { it.replace(" ", "") }.distinct().take(16)) jobs += "de $m" to { germany(m) }
        val wanted = jobs.map { it.first }.toSet()
        var changed = false
        for ((id, k) in kept.toList()) if (id !in wanted || now - k.at > 30 * 60_000L) if (k.at > 0 || id !in wanted) { Engine.trafficDrop(id); kept.remove(id); changed = true }  // rather nothing than old news
        val due = jobs.filter { (id, _) -> force || now - (kept[id]?.tried ?: 0) > EVERY }; due.forEach { (id, _) -> kept.getOrPut(id) { Kept(0, null, 0) }.tried = now }
        due.map { (id, get) -> async { try { val fresh = get(); kept[id]?.at = System.currentTimeMillis(); fresh } catch (e: Exception) { if (e is kotlinx.coroutines.CancellationException) throw e; Log.w("viaro", "traffic $id: ${e.message}"); kept[id]?.tried = now - EVERY + 60_000; false } } }.awaitAll().any { it } || changed
    }

    /** null: the same as last time. */
    private fun get(id: String, url: String): ByteArray? {
        val q = Request.Builder().url(url).header("User-Agent", "Viaro/${BuildConfig.VERSION_NAME}"); kept[id]?.tag?.let { q.header("If-None-Match", it) }
        http.newCall(q.build()).execute().use { r ->
            if (r.code == 304) return null; if (!r.isSuccessful) throw IOException("server answered ${r.code}")
            val b = r.body!!.source(); if (b.request(MAX + 1)) throw IOException("answer too large"); val d = b.readByteArray(); kept[id]?.tag = r.header("ETag")
            if (d.size < 2 || d[0] != 0x1f.toByte() || d[1] != 0x8b.toByte()) return d
            return GZIPInputStream(d.inputStream()).use { z -> val o = java.io.ByteArrayOutputStream(); val k = ByteArray(65536); while (true) { val n = z.read(k); if (n < 0) break; o.write(k, 0, n); if (o.size() > MAX) throw IOException("answer too large") }; o.toByteArray() }
        }
    }
    private fun hand(id: String, data: ByteArray, form: Int): Boolean { try { val n = Engine.trafficPlaced(id, data, form); Log.i("viaro", "traffic $id: $n messages"); return true } catch (e: IOException) { kept[id]?.tag = null; throw e } }
    private fun datex(l: Land) = get(l.id, l.url)?.let { hand(l.id, it, l.form) } ?: false

    private class Message(val id: String, val kind: String, val start: Long, val end: Long, val both: Boolean, val periods: List<Pair<Long, Long>>, val road: String, val text: String, val reach: Int, val lines: String, val ramp: Boolean = false)
    private fun lines(l: List<Message>) = l.joinToString("\n") { m -> listOf(m.id, m.kind, m.start, m.end, 0, if (m.ramp) 2 else if (m.both) 1 else 0, m.periods.joinToString(",") { "${it.first}-${it.second}" }, m.road, m.text.take(600), m.reach, m.lines).joinToString("\t") { it.toString().replace(Regex("[\\t\\r\\n]+"), " ") } }.toByteArray()

    // ---- London: every closed street and road works as a line ----
    private fun london(): Boolean { val day = LocalDate.now(ZoneId.of("Europe/London")); val a = try { JSONArray(String(get("london", "https://api.tfl.gov.uk/Road/all/Street/Disruption?startDate=$day&endDate=${day.plusDays(1)}") ?: return false)) } catch (e: org.json.JSONException) { throw IOException("unreadable answer") }
        val out = ArrayList<Message>()
        for (i in 0 until a.length()) try { val x = a.getJSONObject(i); val l = JSONArray(x.getString("lineString")).let { s -> List(s.length()) { k -> s.getJSONArray(k).let { doubleArrayOf(it.getDouble(1), it.getDouble(0)) } } }; if (l.isEmpty()) continue
            // The lines are not always drawn the way one drives: the word says it.
            val to = x.optString("directions").lowercase(); val north = l.last()[0] - l.first()[0]; val east = l.last()[1] - l.first()[1]; val one = to in listOf("northbound", "southbound", "eastbound", "westbound"); val turned = when (to) { "northbound" -> north < 0; "southbound" -> north > 0; "eastbound" -> east < 0; "westbound" -> east > 0; else -> false }
            val name = x.optString("streetName").substringBefore(" (").replace(Regex("^\\[(.+?)] ?"), "$1 ").lowercase().replace(Regex("\\b[a-z]")) { it.value.uppercase() }
            out += Message("london ${x.optString("disruptionId")} $i", if (x.optString("closure") == "Closed") "closure" else "roadworks", Instant.parse(x.getString("startDateTime")).epochSecond, Instant.parse(x.getString("endDateTime")).epochSecond, !one, emptyList(), name, x.optString("comments"), 20, (if (turned) l.reversed() else l).joinToString(" ") { "%.6f,%.6f".format(java.util.Locale.ROOT, it[0], it[1]) })
        } catch (e: org.json.JSONException) { Log.w("viaro", "traffic london: ${e.message}") } catch (e: java.time.DateTimeException) { Log.w("viaro", "traffic london: ${e.message}") }
        return hand("london", lines(out), 0) }

    // ---- Germany: autobahn.de ----
    private fun germany(road: String): Boolean {
        val out = ArrayList<Message>(); var fresh = false
        for (what in listOf("warning", "closure")) { val b = http.newCall(Request.Builder().url("https://verkehr.autobahn.de/o/autobahn/$road/services/$what").header("User-Agent", "Viaro/${BuildConfig.VERSION_NAME}").build()).execute().use { r ->
                if (r.code == 404) return@use null; if (!r.isSuccessful) throw IOException("server answered ${r.code}"); val s = r.body!!.source(); if (s.request(MAX + 1)) throw IOException("answer too large"); s.readByteArray() } ?: continue
            fresh = true; val l = try { JSONObject(String(b)).getJSONArray(what) } catch (e: org.json.JSONException) { throw IOException("unreadable answer") }
            for (i in 0 until l.length()) try { german(l.getJSONObject(i), road, what)?.let { out += it } } catch (e: org.json.JSONException) { Log.w("viaro", "traffic de: ${e.message}") } }
        return fresh && hand("de $road", lines(out), 0)
    }
    private fun german(x: JSONObject, road: String, what: String): Message? {
        val d = x.getJSONArray("description").let { a -> List(a.length()) { a.optString(it).trim() } }.filter { it.isNotEmpty() }; val text = d.joinToString(" "); val type = x.optString("display_type"); if (type == "CLOSURE_LOAD_VZ_3_5") return null  // lorries
        // Works at night come with a list of nights; without looking at it, an open road would count as closed.
        val periods = PERIOD.findAll(text).mapNotNull { m -> val (a, b, c, e) = m.destructured; val s = time(a, b); val f = time(c.ifEmpty { a }, e); if (s != null && f != null && f > s) s to f else null }.toList()
        if (periods.isEmpty() && "folgenden Zeit" in text) return null
        if (periods.isEmpty() && x.optString("future") == "true") return null
        val signs = x.optJSONObject("impact")?.optJSONArray("symbols").let { a -> if (a == null) emptyList() else List(a.length()) { a.optString(it) } }
        val open = signs.any { it.startsWith("ARROW") }; val shut = x.optString("isBlocked") == "true" || (what == "closure" && "CLOSED" in signs && !open)
        val kind = when { shut -> "closure"; "Falschfahrer" in text -> "wrong_way"; "Personen auf der" in text || "Kinder auf der" in text -> "people"; "Tiere auf der" in text -> "animals"; Regex("[Uu]nfall(?!folgen)").containsMatchIn(text) -> "accident"
            "stockend" in text || "zähfließend" in text -> "slow"; Regex("\\b[Ss]tau|Stillstand").containsMatchIn(text) -> "jam"; "liegengeblieben" in text || "Gegenstände" in text || "defekt" in text -> "obstacle"; what == "closure" -> if ("ENTRY_EXIT" in type) return null else "lane_closed"; else -> "danger" }
        val g = x.optJSONObject("geometry") ?: return null; val c = g.getJSONArray("coordinates"); val lines = if (g.optString("type") == "MultiLineString") List(c.length()) { path(c.getJSONArray(it)) } else listOf(path(c))
        val start = try { ZonedDateTime.parse(x.optString("startTimestamp")).toEpochSecond() } catch (_: Exception) { 0L }
        val ramp = "ENTRY_EXIT" in type  // its line ends on the motorway, which is open; and it carries other numbers
        return Message(x.getString("identifier"), kind, if (periods.isEmpty()) start else 0, 0, false, periods, if (ramp) "" else road, x.optString("title") + ". " + d.filter { !it.startsWith("Ereignisnummer") && !it.startsWith("Beginn") && "konnte nicht ermittelt" !in it }.joinToString(" "), if (ramp) 22 else 30, lines.joinToString(";"), ramp)
    }
    /** GeoJSON has the longitude first. */
    private fun path(a: JSONArray): String { val b = StringBuilder(); for (i in 0 until a.length()) { val p = a.getJSONArray(i); if (i > 0) b.append(' '); b.append(p.getDouble(1)).append(',').append(p.getDouble(0)) }; return b.toString() }
    private fun time(day: String, hour: String): Long? = try { val (d, m, y) = day.split('.').map { it.toInt() }; val (h, n) = hour.split(':').map { it.toInt() }; LocalDate.of(2000 + y % 100, m, d).atTime(LocalTime.MIDNIGHT).atZone(ZoneId.of("Europe/Berlin")).plusHours(h.toLong()).plusMinutes(n.toLong()).toEpochSecond() } catch (_: Exception) { null }

    // ---- Switzerland: truckinfo.ch of the Federal Roads Office: works and closures, no sudden jams ----
    private fun switzerland(language: String): Boolean {
        val lang = if (language in listOf("de", "fr", "it")) language else "de"; val out = ArrayList<Message>(); val seen = HashSet<String>()
        for (layer in listOf(1, 0)) {  // closed stretches as lines, then all others as single places
            val u = "$TRUCKINFO/$layer/query?where=" + URLEncoder.encode("dd <= CURRENT_TIMESTAMP + 1 AND (df IS NULL OR df >= CURRENT_TIMESTAMP)", "UTF-8") + "&outFields=xml_id,dd,df,r,te_de,validitystatus,txt_de" + (if (lang == "de") "" else ",txt_$lang") + "&outSR=4326&geometryPrecision=5&f=json"
            val b = http.newCall(Request.Builder().url(u).header("User-Agent", "Viaro/${BuildConfig.VERSION_NAME}").build()).execute().use { r -> if (!r.isSuccessful) throw IOException("server answered ${r.code}"); val s = r.body!!.source(); if (s.request(MAX + 1)) throw IOException("answer too large"); s.readByteArray() }
            val l = try { JSONObject(String(b)).getJSONArray("features") } catch (e: org.json.JSONException) { throw IOException("unreadable answer") }
            for (i in 0 until l.length()) try { val x = l.getJSONObject(i); val a = x.getJSONObject("attributes"); val id = a.getString("xml_id").split('.').take(2).joinToString("."); if (layer == 0 && !seen.add(id)) continue; swiss(x, a, id, layer == 1, lang)?.let { out += it; seen += id } } catch (e: org.json.JSONException) { Log.w("viaro", "traffic ch: ${e.message}") }
        }
        return hand("ch", lines(out), 0)
    }
    private fun swiss(x: JSONObject, a: JSONObject, id: String, line: Boolean, lang: String): Message? {
        fun s(k: String) = if (a.isNull(k)) "" else a.optString(k)
        val de = s("txt_de"); val start = a.optLong("dd") / 1000; val end = if (a.isNull("df")) 0 else a.optLong("df") / 1000; val both = "<->" in de
        if (PLACES.containsMatchIn(de.substringAfter("Sachlage:").take(40))) return null  // a car park or an exit, not the road
        val works = "Baustelle" in de || "Unterhalt" in de; val shut = Regex("(Strecke|Tunnel|Pass|Strasse|Brücke) gesperrt").containsMatchIn(de)
        // A single place does not tell the direction: only what is closed both ways may change the route.
        val kind = when { shut && (line || both) -> "closure"; works -> "roadworks"; "Unfall" in de -> "accident"; "Stau" in de -> "jam"; "verglas" in s("txt_fr") || s("te_de").startsWith("Glatteis") -> "slippery"; else -> "danger" }
        val g = x.getJSONObject("geometry"); val road = s("r").substringAfter(':')
        val where = if (line) { val p = g.getJSONArray("paths"); List(p.length()) { path(p.getJSONArray(it)).let { t -> if (both) t else t.split(' ').reversed().joinToString(" ") } }.joinToString(";") } else "${g.getDouble("y")},${g.getDouble("x")}"  // the lines run against the driving direction
        val each = s("validitystatus"); val text = s("txt_$lang").ifEmpty { de }.trim().substringAfter(": ").replace(Regex("\\s+"), " ")
        return Message(id, kind, start, end, both, if (end > 0 && each.startsWith("duringThe")) daily(start, end) else emptyList(), road, text, if (line) 35 else if (road.any { it.isDigit() }) 100 else 40, where)
    }
    /** From the hour of the start to the hour of the end, every day or night in between. */
    private fun daily(start: Long, end: Long): List<Pair<Long, Long>> {
        val z = ZoneId.of("Europe/Zurich"); val a = Instant.ofEpochSecond(start).atZone(z); val b = Instant.ofEpochSecond(end).atZone(z); val r = ArrayList<Pair<Long, Long>>(); var d = a
        while (d.isBefore(b) && r.size < 200) { var e = d.toLocalDate().atTime(b.toLocalTime()).atZone(z); if (!e.isAfter(d)) e = e.plusDays(1); r += d.toEpochSecond() to minOf(e.toEpochSecond(), end); d = d.plusDays(1) }
        return r
    }

    companion object {
        private const val EVERY = 240_000L; private const val MAX = 25_000_000L
        private const val TRUCKINFO = "https://services3.arcgis.com/IXAVBLfeIsfhE7s9/arcgis/rest/services/Truckinfo/FeatureServer"
        private val MOTORWAY = Regex("A \\d{1,3}"); private val PLACES = Regex("Parkplatz|Rastplatz|Rasthof|Ausfahrt|Einfahrt|Raststätte")
        private val PERIOD = Regex("(\\d\\d\\.\\d\\d\\.\\d\\d) (?:von )?(\\d\\d:\\d\\d) bis (?:zum )?(?:(\\d\\d\\.\\d\\d\\.\\d\\d) )?(\\d\\d:\\d\\d)")
        private val NAMED = listOf("switzerland", "germany", "france", "spain", "netherlands", "belgium", "austria", "italy", "liechtenstein", "luxembourg", "portugal", "poland", "czech", "slovenia", "denmark")
        private val LANDS = listOf(
            Land("fr", "france", doubleArrayOf(42.3, -5.2, 51.1, 8.3), "https://tipi.bison-fute.gouv.fr/bison-fute-ouvert/publicationsDIR/Evenementiel-DIR/grt/RRN/content.xml", 1),
            Land("es", "spain", doubleArrayOf(36.0, -9.4, 43.8, 3.4), "https://nap.dgt.es/datex2/v3/dgt/SituationPublication/datex2_v37.xml", 1),
            Land("nl", "netherlands", doubleArrayOf(50.7, 3.3, 53.6, 7.3), "https://opendata.ndw.nu/actueel_beeld.xml.gz", 1),
            Land("be", "belgium", doubleArrayOf(49.4, 2.5, 51.6, 6.5), "https://www.verkeerscentrum.be/uitwisseling/datex2v3", 2))
    }
}
