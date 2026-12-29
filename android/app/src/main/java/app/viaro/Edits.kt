package app.viaro

import android.content.Context
import android.net.Uri
import android.util.Base64
import android.util.Log
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import okhttp3.FormBody
import okhttp3.MediaType.Companion.toMediaType
import okhttp3.OkHttpClient
import okhttp3.Request
import okhttp3.RequestBody.Companion.toRequestBody
import org.json.JSONException
import org.json.JSONObject
import java.io.IOException
import java.security.MessageDigest
import java.security.SecureRandom
import java.util.Locale
import java.util.concurrent.TimeUnit
import kotlin.math.abs
import kotlin.math.atan2
import kotlin.math.cos
import kotlin.math.hypot

/** A point or line of OpenStreetMap as the server has it now. [refs]: the points of a line, [line]: where they are. */
class Thing(val type: String, val id: Long, val version: Long, val tags: Map<String, String>, val refs: List<Long>, val line: List<DoubleArray>) {
    val name get() = tags["name"].orEmpty()
    val road get() = type == "way" && tags["highway"] in ROADS
    /** "shop" to "bakery" */
    val main get() = MAIN.firstOrNull { it in tags }?.let { it to tags.getValue(it) }
    val metres by lazy { (1 until line.size).sumOf { metresBetween(line[it - 1][0], line[it - 1][1], line[it][0], line[it][1]) } }
    val closed get() = refs.size > 2 && refs.first() == refs.last()
    /** Metres from a place; [heading]: the way one drives there, or -1. A road across counts as further away. */
    fun away(lat: Double, lon: Double, heading: Double = -1.0): Double {
        val k = 111_320.0; val kx = k * cos(Math.toRadians(lat))
        fun x(i: Int) = (line[i][1] - lon) * kx
        fun y(i: Int) = (line[i][0] - lat) * k
        if (line.size == 1) return hypot(x(0), y(0))
        var best = 1e9
        for (i in 1 until line.size) { val ax = x(i - 1); val ay = y(i - 1); val dx = x(i) - ax; val dy = y(i) - ay; val q = dx * dx + dy * dy; val t = if (q == 0.0) 0.0 else (-(ax * dx + ay * dy) / q).coerceIn(0.0, 1.0)
            var m = hypot(ax + t * dx, ay + t * dy)
            if (heading >= 0 && q > 0) { val turn = abs(((Math.toDegrees(atan2(dx, dy)) - heading) % 360 + 540) % 360 - 180); if (minOf(turn, 180 - turn) > 35) m += 25 else if (turn > 90 && tags["oneway"] == "yes") m += 25 }
            best = minOf(best, m) }
        return best
    }
    companion object {
        val ROADS = setOf("motorway", "trunk", "primary", "secondary", "tertiary", "unclassified", "residential", "living_street", "service", "track", "pedestrian", "road", "motorway_link", "trunk_link", "primary_link", "secondary_link", "tertiary_link")
        val MAIN = listOf("shop", "amenity", "tourism", "leisure", "healthcare", "craft", "office", "railway", "historic")
    }
}

/** What the user is correcting: "limit", "name", "data" (an existing place) or "new". [flag]: the flag it began with, or 0.
 *  One question at a time: [step] counts from 0, the last one is the preview. A limit asks for the number, the begin, the end; the others for the place, then what is there. */
data class Task(val what: String, val lat: Double, val lon: Double, val heading: Double = -1.0, val name: String = "", val flag: Long = 0,
    /** The limit [value] holds from [a] to [b], or on the [whole] road at [a]. [redo]: the own correction that is being changed. [sent]: number of the changeset once it is done. */
    val step: Int = 0, val value: String = "", val a: Spot? = null, val b: Spot? = null, val whole: Boolean = false, val redo: Long = 0, val sent: Long = 0) {
    val last get() = if (what == "limit") 3 else 2
    /** The map was touched: sets only what is being asked for right now. */
    fun touched(la: Double, lo: Double) = when { sent > 0 -> this; what == "limit" -> if (step == 1) copy(a = Spot(la, lo)) else if (step == 2) copy(b = Spot(la, lo)) else this
        step == 0 -> copy(lat = la, lon = lo, heading = -1.0, name = ""); else -> this }
    fun back(): Task? = if (sent > 0 || step == 0) null else copy(step = if (what == "limit" && step == 3 && whole) 1 else step - 1)
}

/** What is sent at once: one thing with other tags (or a new place), or another limit on a stretch. */
sealed interface Change {
    class One(val old: Thing?, val tags: Map<String, String>, val lat: Double, val lon: Double) : Change
    class Stretch(val span: Span, val value: String) : Change
}

/** A correction of the user. [set]: its number; [watch]: ask when passing there; [ok]: seen to be right; [asked]: when last asked. */
data class Mine(val set: Long, val at: Long, val what: String, val lat: Double, val lon: Double, val a: Spot?, val b: Spot?, val text: String, val watch: Boolean, val ok: Boolean = false, val asked: Long = 0) {
    /** The new limit or name, as far as the comment tells it. */
    val value get() = Regex(if (what == "limit") "-> (\\d+(?: mph)?) on " else "-> (.+), seen").find(text)?.groupValues?.get(1).orEmpty()
}
/** How the server has it now. [now]: the limits or names there; [later]: somebody else changed it since. */
class Look(val what: String, val lat: Double, val lon: Double, val name: String, val line: List<DoubleArray>, val now: List<String>, val later: Boolean)

/** Corrections sent to OpenStreetMap in the name of the user, one at a time, each looked at before. Nothing is sent by itself. */
class Edits(c: Context, private val settings: Settings) {
    private val p = c.getSharedPreferences("osm", Context.MODE_PRIVATE)
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Main.immediate)
    /** The user's name there, "" when signed out. */
    val user = MutableStateFlow(if (p.getString("token", "").isNullOrEmpty()) "" else p.getString("user", "").orEmpty().ifEmpty { "OpenStreetMap" })
    val task = MutableStateFlow<Task?>(null)
    private val web get() = settings.osmUrl ?: Flags.SHOW; private val api get() = settings.osmUrl ?: Flags.OSM
    /** False while Viaro is not registered at the server: then nothing of this is shown. */
    val possible get() = client.isNotEmpty()
    private val client get() = if (settings.osmUrl != null) "test" else BuildConfig.OSM_CLIENT

    // Sending twice would put a place on the map twice: no silent second try.
    private val http: OkHttpClient by lazy { Catalogue.http.newBuilder().retryOnConnectionFailure(false).callTimeout(40, TimeUnit.SECONDS).build() }

    class SignedOut : IOException("signed out")
    /** Somebody else changed it meanwhile. */
    class Changed : IOException("changed meanwhile")
    /** The line broke while sending; [set] is the number to ask for later. */
    class Unsure(val set: Long) : IOException("no answer after sending")
    /** The server says no; [message] are its own words. */
    class Refused(m: String) : IOException(m)

    // ---- account: OAuth 2 with PKCE. The password is only typed on openstreetmap.org; Viaro gets a key for the two rights below.
    private fun random() = ByteArray(32).also { SecureRandom().nextBytes(it) }.let(::b64)
    private fun b64(b: ByteArray) = Base64.encodeToString(b, Base64.URL_SAFE or Base64.NO_PADDING or Base64.NO_WRAP)
    /** The page to open in the browser. The secret is stored: Android may end Viaro while the browser is in front. */
    fun signIn(): Uri { val v = random(); val s = random(); p.edit().putString("verifier", v).putString("state", s).commit()
        return Uri.parse("$web/oauth2/authorize").buildUpon().appendQueryParameter("response_type", "code").appendQueryParameter("client_id", client).appendQueryParameter("redirect_uri", BACK).appendQueryParameter("scope", "read_prefs write_api")
            .appendQueryParameter("state", s).appendQueryParameter("code_challenge", b64(MessageDigest.getInstance("SHA-256").digest(v.toByteArray()))).appendQueryParameter("code_challenge_method", "S256").build() }
    /** The browser came back. Only an answer to our own question counts. [done]: signed in or not, null when the user said no. */
    fun signedIn(u: Uri, done: (Boolean?) -> Unit) {
        val s = p.getString("state", null); val v = p.getString("verifier", null); if (u.isOpaque || s == null || v == null || u.getQueryParameter("state") != s) { Log.w("viaro", "osm: unexpected answer"); return }
        p.edit().remove("state").remove("verifier").apply(); val code = u.getQueryParameter("code") ?: return done(null)
        scope.launch { done(try { val (t, n) = withContext(Dispatchers.IO) {
                val t = JSONObject(ask(Request.Builder().url("$web/oauth2/token").post(FormBody.Builder().add("grant_type", "authorization_code").add("code", code).add("redirect_uri", BACK).add("client_id", client).add("code_verifier", v).build()), "")).getString("access_token")
                t to try { JSONObject(ask(Request.Builder().url("$api/api/0.6/user/details.json"), t)).getJSONObject("user").getString("display_name") } catch (e: Exception) { Log.w("viaro", "osm: ${e.message}"); "" } }
            p.edit().putString("token", t).putString("user", n).apply(); user.value = n.ifEmpty { "OpenStreetMap" }; true } catch (e: Exception) { Log.w("viaro", "osm: ${e.message}"); false }) } }
    /** Also takes the key back at the server when it can be reached. */
    fun signOut() { val t = p.getString("token", "").orEmpty(); p.edit().clear().apply(); user.value = ""; _mine.value = emptyList(); passing.value = null
        if (t.isNotEmpty()) scope.launch(Dispatchers.IO) { try { ask(Request.Builder().url("$web/oauth2/revoke").post(FormBody.Builder().add("token", t).add("client_id", client).build()), "") } catch (e: IOException) { Log.w("viaro", "osm: ${e.message}") } } }

    private fun ask(b: Request.Builder, token: String = p.getString("token", "").orEmpty()): String {
        b.header("User-Agent", "Viaro/${BuildConfig.VERSION_NAME}"); if (token.isNotEmpty()) b.header("Authorization", "Bearer $token")
        http.newCall(b.build()).execute().use { r -> val t = r.body?.string().orEmpty(); if (r.isSuccessful) return t
            Log.w("viaro", "osm: ${r.code}")
            when (r.code) { 401 -> { if (token.isNotEmpty()) { p.edit().remove("token").apply(); user.value = "" }; throw SignedOut() }; 409, 410, 412 -> throw Changed()
                400, 403, 413, 429 -> throw Refused(t.replace(Regex("<[^>]*>"), " ").trim().take(300).ifEmpty { "${r.code}" }); else -> throw IOException("server answered ${r.code}") } }
    }

    // ---- reading
    /** Everything around a place, as it is on the server now. Wider when no road is close: long roads have few points. */
    fun around(t: Task): List<Thing> {
        var l = emptyList<Thing>()
        for (m in listOf(150.0, 600.0)) { val a = m / 111_320; val o = a / cos(Math.toRadians(t.lat))
            l = things(ask(Request.Builder().url(String.format(Locale.ROOT, "%s/api/0.6/map.json?bbox=%.6f,%.6f,%.6f,%.6f", api, t.lon - o, t.lat - a, t.lon + o, t.lat + a)), ""))
            if (t.what == "data" || t.what == "new" || l.any { it.road && it.away(t.lat, t.lon) < 12 }) break }
        return l
    }
    private fun things(s: String): List<Thing> = try { val a = JSONObject(s).getJSONArray("elements"); val l = List(a.length()) { a.getJSONObject(it) }.filter { it.optBoolean("visible", true) }
        val at = l.filter { it.getString("type") == "node" }.associate { it.getLong("id") to doubleArrayOf(it.getDouble("lat"), it.getDouble("lon")) }
        l.filter { it.has("tags") && it.getString("type") != "relation" }.map { o -> val refs = o.optJSONArray("nodes")?.let { n -> List(n.length()) { n.getLong(it) } }.orEmpty(); val tags = o.getJSONObject("tags")
            Thing(o.getString("type"), o.getLong("id"), o.getLong("version"), tags.keys().asSequence().associateWith { tags.getString(it) }, refs, if (refs.isEmpty()) listOf(at.getValue(o.getLong("id"))) else refs.mapNotNull { at[it] }) }.filter { it.line.isNotEmpty() }
    } catch (e: JSONException) { throw IOException("unreadable answer") }

    /** What is missing between two places. [done]: where was looked already. */
    fun between(a: Spot, b: Spot, done: MutableList<Spot>): List<Thing> { val n = (metresBetween(a.lat, a.lon, b.lat, b.lon) / 250).toInt() + 1; val out = ArrayList<Thing>()
        for (i in 0..n) { val s = Spot(a.lat + (b.lat - a.lat) * i / n, a.lon + (b.lon - a.lon) * i / n); if (done.any { metresBetween(it.lat, it.lon, s.lat, s.lon) < 60 }) continue
            val y = 170 / 111_320.0; val x = y / cos(Math.toRadians(s.lat)); out += things(ask(Request.Builder().url(String.format(Locale.ROOT, "%s/api/0.6/map.json?bbox=%.6f,%.6f,%.6f,%.6f", api, s.lon - x, s.lat - y, s.lon + x, s.lat + y)), "")); done += s }
        return out }
    private fun elements(s: String): List<JSONObject> = try { val a = JSONObject(s).getJSONArray("elements"); List(a.length()) { a.getJSONObject(it) } } catch (e: JSONException) { throw IOException("unreadable answer") }
    private fun ways(ids: Collection<Long>) = ids.chunked(100).flatMap { elements(ask(Request.Builder().url("$api/api/0.6/ways.json?ways=${it.joinToString(",")}"))) }
    private fun refs(o: JSONObject): List<Long> = o.optJSONArray("nodes")?.let { n -> List(n.length()) { n.getLong(it) } }.orEmpty()

    // ---- the user's corrections: kept here, and read from the server for those sent before or from another phone
    private val _mine = MutableStateFlow(try { val a = org.json.JSONArray(p.getString("mine", "[]")); List(a.length()) { a.getJSONObject(it) }.map { o -> fun spot(k: String) = o.optJSONArray(k)?.let { Spot(it.getDouble(0), it.getDouble(1)) }
        Mine(o.getLong("set"), o.getLong("at"), o.getString("what"), o.getDouble("lat"), o.getDouble("lon"), spot("a"), spot("b"), o.getString("text"), o.getBoolean("watch"), o.getBoolean("ok"), o.getLong("asked")) } } catch (e: JSONException) { emptyList() })
    /** Newest first. */ val mine: StateFlow<List<Mine>> = _mine
    /** The one the user is just passing. */ val passing = MutableStateFlow<Mine?>(null)
    private fun keep(l: List<Mine>) { _mine.value = l.sortedByDescending { it.set }; val a = org.json.JSONArray(); fun spot(s: Spot?) = s?.let { org.json.JSONArray().put(it.lat).put(it.lon) }
        for (m in _mine.value) a.put(JSONObject().put("set", m.set).put("at", m.at).put("what", m.what).put("lat", m.lat).put("lon", m.lon).put("a", spot(m.a)).put("b", spot(m.b)).put("text", m.text).put("watch", m.watch).put("ok", m.ok).put("asked", m.asked)); p.edit().putString("mine", a.toString()).apply() }
    fun add(m: Mine) = keep(_mine.value.filter { it.set != m.set } + m)
    fun change(set: Long, f: (Mine) -> Mine) { keep(_mine.value.map { if (it.set == set) f(it) else it }); passing.value?.let { x -> if (x.set == set) passing.value = null } }
    /** Asks the server for corrections made with Viaro that are not known here. */
    suspend fun refresh(): Boolean { val name = p.getString("user", "").orEmpty(); if (name.isEmpty() || user.value.isEmpty()) return false
        val l = try { withContext(Dispatchers.IO) { val a = JSONObject(ask(Request.Builder().url(Uri.parse("$api/api/0.6/changesets.json").buildUpon().appendQueryParameter("display_name", name).build().toString()))).getJSONArray("changesets"); List(a.length()) { a.getJSONObject(it) } } } catch (e: IOException) { Log.w("viaro", "osm: ${e.message}"); return false } catch (e: JSONException) { return false }
        val new = l.mapNotNull { o -> val t = o.optJSONObject("tags"); val text = t?.optString("comment").orEmpty(); if (t == null || !t.optString("created_by").startsWith("Viaro") || o.optInt("changes_count") == 0 || !o.has("min_lat") || _mine.value.any { it.set == o.getLong("id") }) null else {
            val at = try { java.time.Instant.parse(o.getString("created_at")).toEpochMilli() } catch (_: Exception) { 0L }; val what = if (text.startsWith("Speed limit")) "limit" else if (text.startsWith("Road name")) "name" else "data"
            Mine(o.getLong("id"), at, what, (o.getDouble("min_lat") + o.getDouble("max_lat")) / 2, (o.getDouble("min_lon") + o.getDouble("max_lon")) / 2, null, null, text, what != "data" && System.currentTimeMillis() - at < 60 * 86_400_000L) } }
        if (user.value.isEmpty()) return false; if (new.isNotEmpty()) keep(_mine.value + new); p.edit().putBoolean("read", true).apply(); return true }
    /** Once, for corrections sent before Viaro kept them. */
    suspend fun first() { if (possible && user.value.isNotEmpty() && !p.getBoolean("read", false)) refresh() }
    /** One correction as it is on the server now. */
    fun look(m: Mine): Look { val own = _mine.value.map { it.set }.toSet() + m.set
        val sent = Regex("<(way|node) [^>]*>").findAll(ask(Request.Builder().url("$api/api/0.6/changeset/${m.set}/download"))).mapNotNull { x ->
            fun of(k: String) = Regex("\\b$k=\"(\\d+)\"").find(x.value)?.groupValues?.get(1)?.toLong()
            (of("id") ?: return@mapNotNull null) to (x.groupValues[1] to (of("version") ?: 0L)) }.toList()
        val lines = sent.filter { it.second.first == "way" }.take(12); val points = sent.filter { it.second.first == "node" }
        val now = (if (lines.isNotEmpty()) ways(lines.map { it.first }) else elements(ask(Request.Builder().url("$api/api/0.6/nodes.json?nodes=${points.take(12).joinToString(",") { "${it.first}" }}"))))
        val later = now.any { o -> !o.optBoolean("visible", true) || (sent.firstOrNull { it.first == o.getLong("id") }?.let { o.getLong("version") > it.second.second } == true && o.optLong("changeset") !in own) }
        val whole = lines.mapNotNull { l -> if (now.any { it.getLong("id") == l.first && it.optBoolean("visible", true) }) things(ask(Request.Builder().url("$api/api/0.6/way/${l.first}/full.json"))).firstOrNull { it.type == "way" && it.id == l.first } else null } + if (lines.isEmpty()) things(JSONObject().put("elements", org.json.JSONArray(now)).toString()) else emptyList()
        val span = if (m.a != null && m.b != null) Cut.span(between(m.a, m.b, ArrayList()).distinctBy { it.type to it.id }, m.a, m.b) else null
        val l = span?.parts?.map { it.way } ?: whole.filter { m.what == "limit" && it.tags["maxspeed"] == m.value }.ifEmpty { whole }; val x = l.maxByOrNull { it.metres }; val what = if (m.what == "data" && x?.road == true) "limit" else m.what; val line = span?.line ?: x?.line?.takeIf { x.type == "way" }.orEmpty()
        val mid = if (span == null && x != null) Cut.point(x, (x.line.size - 1) / 2.0) else doubleArrayOf(m.lat, m.lon)
        return Look(what, mid[0], mid[1], x?.name.orEmpty(), line, l.mapNotNull { if (what == "limit") it.tags["maxspeed"] else it.tags["name"] }.distinct(), later) }
    /** Every position: is one of the user's corrections here? Asked once per passing, and not right after sending. */
    fun pass(lat: Double, lon: Double) { val now = System.currentTimeMillis(); fun far(m: Mine) = listOfNotNull(Spot(m.lat, m.lon), m.a, m.b).minOf { metresBetween(it.lat, it.lon, lat, lon) }
        passing.value?.let { if (far(it) > 800) passing.value = null; return }
        val m = _mine.value.firstOrNull { it.watch && !it.ok && now - it.at > 3_600_000 && now - it.asked > 12 * 3_600_000L && far(it) < 120 } ?: return; change(m.set) { it.copy(asked = now) }; passing.value = m }

    // ---- sending
    /** Cuts the roads of a stretch as they are now, with all bus lines and turn bans that use them. */
    private fun plan(c: Change.Stretch): Cut.Plan { val x = Cut.cut(c.span) { limit(it.tags, c.value) ?: throw Changed() }
        val now = ways(x.pieces.keys).associate { it.getLong("id") to it.getLong("version") }; if (x.versions.any { now[it.key] != it.value }) throw Changed()
        val l = x.pieces.filter { it.value.size > 1 }.keys.flatMap { id -> elements(ask(Request.Builder().url("$api/api/0.6/way/$id/relations.json"))) }.distinctBy { it.getLong("id") }.map { o -> val m = o.getJSONArray("members"); val t = o.optJSONObject("tags") ?: JSONObject()
            Relation(o.getLong("id"), o.getLong("version"), t.keys().asSequence().associateWith { t.getString(it) }, List(m.length()) { m.getJSONObject(it).let { y -> Member(y.getString("type"), y.getLong("ref"), y.getString("role")) } }) }
        val need = Cut.neighbours(x, l); return Cut.relations(x, l, if (need.isEmpty()) emptyMap() else ways(need).associate { it.getLong("id") to refs(it) }) }
    /** Sends one change and returns the number of the changeset. [before]: number of a try whose end is not known. */
    fun send(c: Change, comment: String, before: Long): Long {
        if (before > 0 && arrived(before)) return before
        // The way as it is now, not as it was when the user began to type.
        val old = (c as? Change.One)?.old; val plan = (c as? Change.Stretch)?.let { plan(it) }
        if (old != null) { val now = things(ask(Request.Builder().url("$api/api/0.6/${old.type}/${old.id}" + (if (old.type == "way") "/full" else "") + ".json"))).firstOrNull { it.type == old.type && it.id == old.id } ?: throw Changed(); if (now.version != old.version) throw Changed() }
        val set = ask(Request.Builder().url("$api/api/0.6/changeset/create").put("<osm><changeset>${xml(mapOf("created_by" to "Viaro ${BuildConfig.VERSION_NAME}", "comment" to comment, "source" to "survey"))}</changeset></osm>".toRequestBody(XML))).trim().toLongOrNull() ?: throw IOException("unreadable answer")
        try { ask(Request.Builder().url("$api/api/0.6/changeset/$set/upload").post((if (c is Change.One) change(old, c.tags, c.lat, c.lon, set) else Cut.xml(plan!!, set)).toRequestBody(XML))) }
        catch (e: IOException) { if (e is SignedOut) throw e; if (e is Changed || e is Refused) { close(set); throw e }
            if (try { arrived(set) } catch (_: IOException) { throw Unsure(set) }) { close(set); return set }  // it was the answer that got lost
            close(set); throw e }
        close(set); return set
    }
    private fun arrived(set: Long): Boolean = try { JSONObject(ask(Request.Builder().url("$api/api/0.6/changeset/$set.json"))).let { it.optJSONObject("changeset") ?: it.getJSONArray("elements").getJSONObject(0) }.getInt("changes_count") > 0 } catch (e: JSONException) { throw IOException("unreadable answer") }
    /** An open changeset closes by itself after an hour. */
    private fun close(set: Long) { try { ask(Request.Builder().url("$api/api/0.6/changeset/$set/close").put("".toRequestBody())) } catch (e: IOException) { Log.w("viaro", "osm: close ${e.message}") } }
    fun page(set: Long): Uri = Uri.parse("$web/changeset/$set")

    companion object {
        const val BACK = "app.viaro:/osm"
        private val XML = "text/xml; charset=utf-8".toMediaType()
        fun esc(s: String) = buildString { for (c in s) when { c == '&' -> append("&amp;"); c == '<' -> append("&lt;"); c == '>' -> append("&gt;"); c == '"' -> append("&quot;"); c < ' ' -> append(' '); else -> append(c) } }
        fun xml(t: Map<String, String>) = t.entries.joinToString("") { (k, v) -> "<tag k=\"${esc(k)}\" v=\"${esc(v)}\"/>" }
        fun deg(d: Double) = String.format(Locale.ROOT, "%.7f", d)
        fun change(old: Thing?, tags: Map<String, String>, lat: Double, lon: Double, set: Long): String { val t = xml(tags)
            return "<osmChange version=\"0.6\" generator=\"Viaro\">" + when {
                old == null -> "<create><node id=\"-1\" changeset=\"$set\" lat=\"${deg(lat)}\" lon=\"${deg(lon)}\">$t</node></create>"
                old.type == "node" -> "<modify><node id=\"${old.id}\" version=\"${old.version}\" changeset=\"$set\" lat=\"${deg(old.line[0][0])}\" lon=\"${deg(old.line[0][1])}\">$t</node></modify>"
                else -> "<modify><way id=\"${old.id}\" version=\"${old.version}\" changeset=\"$set\">${old.refs.joinToString("") { "<nd ref=\"$it\"/>" }}$t</way></modify>" } + "</osmChange>" }

        /** The tags with another limit, or null where one number is not the whole truth (other limits by direction, lane or time). */
        fun limit(t: Map<String, String>, value: String): Map<String, String>? {
            if (LIMITS.any { k -> t.keys.any { it == k || it.startsWith("$k:") } } || t["maxspeed"] in setOf("signals", "variable")) return null
            if (t["maxspeed"] == value) return t
            val n = LinkedHashMap(t); n["maxspeed"] = value
            // Where the old number came from ("inside a town", "zone 30") is no longer true: the user saw a sign.
            for (k in listOf("source:maxspeed", "maxspeed:type")) if (k in n) n[k] = "sign"; n.remove("zone:maxspeed"); n.remove("maxspeed:source"); return n
        }
        private val LIMITS = listOf("maxspeed:forward", "maxspeed:backward", "maxspeed:both_ways", "maxspeed:lanes", "maxspeed:conditional", "maxspeed:variable")
        /** Miles where the roads around are signed in miles. */
        fun miles(l: List<Thing>) = l.mapNotNull { it.tags["maxspeed"] }.let { v -> v.count { it.endsWith("mph") } * 2 > v.size }
        /** Another name; the same name written once more for a language goes along. An empty text takes the name away. */
        fun rename(t: Map<String, String>, name: String): Map<String, String> { val old = t["name"]; val n = LinkedHashMap(t)
            if (name.isEmpty()) { n.remove("name"); return n }; if (old != null) for (k in t.keys) if (Regex("name:[a-z]{2,3}").matches(k) && t[k] == old) n[k] = name; n["name"] = name; n.remove("noname"); return n }
        /** The place keeps its own way to write a key: "phone" or "contact:phone". */
        fun key(t: Map<String, String>, k: String) = if (k !in t && "contact:$k" in t) "contact:$k" else k
        fun put(t: Map<String, String>, k: String, v: String): Map<String, String> = LinkedHashMap(t).apply { if (v.isBlank()) remove(k) else put(k, v.trim()) }
        fun phoneOk(s: String) = s.isBlank() || s.split(';').all { Regex("\\+[0-9][0-9 ()/.-]{5,20}").matches(it.trim()) }
        fun webOk(s: String) = s.isBlank() || Regex("https?://[^\\s/.]+\\.[^\\s]+").matches(s.trim())
        fun web(s: String) = s.trim().let { if (it.isEmpty() || it.contains("://")) it else "https://$it" }
        private val DAY = "(?:Mo|Tu|We|Th|Fr|Sa|Su|PH|SH)"; private val SPAN = "\\d{1,2}:\\d{2}\\s?-\\s?\\d{1,2}:\\d{2}\\+?"
        private val HOURS = Regex("24/7|(?:$DAY(?:\\s?[-,]\\s?$DAY)*\\s+)?(?:off|closed|$SPAN(?:\\s?,\\s?$SPAN)*)")
        /** The usual forms; anything else is left as it is but not written new. */
        fun hoursOk(s: String) = s.isBlank() || s.trim().trimEnd(';').split(';').all { HOURS.matches(it.trim()) }
        /** Lines as they were and will be: key, before, after. */
        fun diff(a: Map<String, String>, b: Map<String, String>) = (a.keys + b.keys).filter { a[it] != b[it] }.map { Triple(it, a[it].orEmpty(), b[it].orEmpty()) }

        /** Places one can add: our kind, the tags, and whether a name is needed. Other kinds go as a note. */
        val NEW = listOf(New("restaurant", "amenity"), New("cafe", "amenity"), New("fast_food", "amenity"), New("bar", "amenity"), New("bakery", "shop"), New("supermarket", "shop"), New("hairdresser", "shop"), New("hotel", "tourism"), New("pharmacy", "amenity"), New("doctor", "amenity", "doctors"),
            New("bank", "amenity"), New("atm", "amenity", named = false), New("fuel", "amenity"), New("charging", "amenity", "charging_station", false), New("parking", "amenity", named = false), New("toilets", "amenity", named = false), New("drinking_water", "amenity", named = false), New("playground", "leisure", named = false), New("viewpoint", "tourism", named = false), New("bench", "amenity", named = false))
    }
    class New(val cls: String, val key: String, val value: String = cls, val named: Boolean = true)
}
