package app.viaro

import android.content.Context
import android.util.Log
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import okhttp3.MediaType.Companion.toMediaType
import okhttp3.OkHttpClient
import okhttp3.Request
import okhttp3.RequestBody.Companion.toRequestBody
import org.json.JSONObject
import java.io.File
import java.io.IOException
import java.time.Instant
import java.util.concurrent.TimeUnit
import java.util.zip.ZipInputStream

/** One message on the route ahead. [from], [to]: metres from the start of the route. */
data class Trouble(val id: String, val kind: String, val from: Double, val to: Double, val lost: Int, val stated: Boolean, val fresh: Boolean, val road: String, val a: String, val b: String, val text: String) {
    companion object {
        fun list(b: ByteArray?, language: String): Pair<String, List<Trouble>> { val o = JSONObject(String(b ?: return "" to emptyList())); val l = o.getJSONArray("list")
            return o.getString("avoided") to List(l.length()) { i -> l.getJSONObject(i).let { Trouble(it.getString("id"), it.getString("kind"), it.getDouble("from"), it.getDouble("to"), it.getInt("lost"), it.getInt("stated") == 1, it.getInt("new") == 1, it.getString("road"), it.getString("a"), it.getString("b"), it.optString(language, "").ifEmpty { it.getString("de") }.ifEmpty { it.optString("text") }) } } }
    }
}

/**
 * Traffic messages for the countries on the way: open sources (see OpenFeeds), and with the user's own free key also the sudden jams and
 * accidents of the Swiss Federal Roads Office (FEDRO), fetched straight from opentransportdata.swiss.
 * Fetched only while a route is planned or driven. No position is sent: the answer covers the whole country and the engine picks what matters.
 */
class Traffic(private val c: Context, private val settings: Settings, private val regions: Regions) {
    enum class State { OFF, LOADING, OK, KEY, NET }
    val state = MutableStateFlow(State.OFF)
    /** Changes with every new set of messages. */
    val version = MutableStateFlow(0L)
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO); private val one = Mutex(); private var job: Job? = null
    private var last = 0L; private var full = 0L; private var stamp: Instant? = null; private var tables = false; private var keyUsed = ""
    private val http by lazy { OkHttpClient.Builder().connectTimeout(8, TimeUnit.SECONDS).readTimeout(25, TimeUnit.SECONDS).build() }
    private val dir = File(c.filesDir, "tmc")
    private val open by lazy { OpenFeeds(http) }
    private class Way(val places: List<DoubleArray>, val motorways: List<String>)
    @Volatile private var way = Way(emptyList(), emptyList())
    /** Where the trip goes: lat, lon. Motorways are kept until the trip ends: forgetting the one that was avoided would lead back into the jam. */
    fun way(places: List<DoubleArray>, motorways: List<String>, first: Boolean = false) { way = Way(places, (motorways + if (first) emptyList() else way.motorways).distinct()) }
    fun way(t: Trip) = way(List(41) { i -> DoubleArray(3).also { t.pointAt(t.metres * i / 40, it) } }, t.motorways)

    /** Waits for news, but not longer than [ms]; the download goes on by itself. */
    suspend fun wait(ms: Long) { val j = scope.launch { refresh() }; kotlinx.coroutines.withTimeoutOrNull(ms) { j.join() } }

    /** Keeps the messages fresh as long as it is wanted. */
    fun run(yes: Boolean) { if (!yes) { job?.cancel(); job = null } else if (job?.isActive != true) job = scope.launch { while (isActive) { refresh(); delay(if (state.value == State.NET) 45_000 else minOf(settings.trafficEvery, 120_000L)) } } }

    /** Returns when the messages are at most a few minutes old, or it did not work. */
    suspend fun refresh(force: Boolean = false) = withContext(Dispatchers.IO) { one.withLock { own(force); others() } }
    private suspend fun others() {
        val w = way; val on = settings.traffic
        val l = if (on) w.places.map { Triple(it[0], it[1], regions.at(it[0], it[1])?.source?.url.orEmpty()) } else emptyList()
        if (open.refresh(l, if (on) w.motorways else emptyList(), state.value != State.OK, java.util.Locale.getDefault().language, false)) version.value++
    }
    private fun own(force: Boolean) {
        val key = settings.trafficKey.trim(); val now = System.currentTimeMillis()
        if (key.isEmpty()) { if (state.value != State.OFF) { state.value = State.OFF; Engine.trafficClear(); version.value++ }; return }
        if (key != keyUsed) { keyUsed = key; full = 0; last = 0 }
        if (!force && now - last < minOf(100_000L, settings.trafficEvery - 1000) && state.value == State.OK) return
        if (state.value != State.OK) state.value = State.LOADING
        try {
            if (!tables) { tables(); tables = true }
            val whole = now - full > 6 * 3_600_000L || stamp == null; val asked = Instant.now()
            val req = Request.Builder().url(settings.trafficUrl).header("Authorization", "Bearer $key").header("SOAPAction", "http://opentransportdata.swiss/TDP/Soap_Datex2/Pull/v1/pullTrafficMessages").header("User-Agent", "Viaro/${BuildConfig.VERSION_NAME}")
                .post(BODY.toRequestBody("text/xml; charset=utf-8".toMediaType()))
            if (!whole) req.header("If-Modified-Since", stamp!!.minusSeconds(60).toString().substringBefore('.').removeSuffix("Z"))  // read as UTC
            http.newCall(req.build()).execute().use { r ->
                if (r.code == 401 || r.code == 403) { state.value = State.KEY; return }
                if (r.code == 304) { stamp = asked; last = now; state.value = State.OK; return }
                if (!r.isSuccessful) throw IOException("server answered ${r.code}")
                val n = Engine.trafficFeed(r.body!!.bytes(), whole); if (whole) full = now
                stamp = asked; last = now; state.value = State.OK; version.value++; Log.i("viaro", "traffic: $n messages")
            }
        } catch (e: IOException) { Log.w("viaro", "traffic: ${e.message}"); state.value = State.NET; if (now - last > 20 * 60_000L && last > 0) { last = 0; stamp = null; Engine.trafficClear(); version.value++ } }  // rather nothing than old news
    }

    /** The table that says where the numbered places in the messages are; public, about 1.5 MB, renewed twice a year. */
    private fun tables() {
        val files = listOf("POINTS.DAT", "POFFSETS.DAT", "SEGMENTS.DAT", "ROADS.DAT", "NAMES.DAT"); val mark = File(dir, "ok")
        fun load() = Engine.trafficTables(dir.path)
        if (mark.exists() && System.currentTimeMillis() - mark.lastModified() < 180 * 86_400_000L) try { load(); return } catch (e: IOException) { Log.w("viaro", "location table: ${e.message}") }
        try {
            val page = http.newCall(Request.Builder().url("https://data.opentransportdata.swiss/en/dataset/rds-tmc").build()).execute().use { if (it.isSuccessful) it.body!!.string() else "" }
            val url = Regex("https://data\\.opentransportdata\\.swiss/[^\"\\s]*/tmc_location_codes_v[\\d-]+\\.zip").find(page)?.value ?: TABLE
            val new = File(c.filesDir, "tmc.new").apply { deleteRecursively(); mkdirs() }
            http.newCall(Request.Builder().url(url).build()).execute().use { r -> if (!r.isSuccessful) throw IOException("server answered ${r.code}")
                ZipInputStream(r.body!!.byteStream().buffered()).use { z -> while (true) { val e = z.nextEntry ?: break; val n = e.name.substringAfterLast('/').uppercase(); if (n in files) File(new, n).outputStream().use { o -> val b = ByteArray(65536); var sum = 0L; while (true) { val k = z.read(b); if (k < 0) break; sum += k; if (sum > 64L shl 20) throw IOException("table too big"); o.write(b, 0, k) } } } } }
            Engine.trafficTables(new.path); File(new, "ok").writeText(url); dir.deleteRecursively(); if (!new.renameTo(dir)) throw IOException("cannot store the location table")
        } catch (e: IOException) { if (!mark.exists()) throw e; load() }  // the old one still works
    }

    companion object {
        const val URL = "https://api.opentransportdata.swiss/TDP/Soap_Datex2/TrafficSituations/Pull"
        private const val TABLE = "https://data.opentransportdata.swiss/dataset/70c603be-92c8-4581-bab7-d97ab06bb490/resource/92268dac-e915-48e6-9b4e-8b7ca61192b6/download/tmc_location_codes_v7-6.zip"
        private const val BODY = """<?xml version="1.0" encoding="utf-8"?><soap:Envelope xmlns:soap="http://schemas.xmlsoap.org/soap/envelope/"><soap:Body><d2LogicalModel xmlns:xsd="http://www.w3.org/2001/XMLSchema" xmlns:xsi="http://www.w3.org/2001/XMLSchema-instance" modelBaseVersion="2" xmlns="http://datex2.eu/schema/2/2_0"><exchange><supplierIdentification><country>ch</country><nationalIdentifier>FEDRO</nationalIdentifier></supplierIdentification><subscription><operatingMode>operatingMode1</operatingMode><subscriptionStartTime>2025-05-01T08:00:00.00+01:00</subscriptionStartTime><subscriptionState>active</subscriptionState><updateMethod>singleElementUpdate</updateMethod><target><address></address><protocol>http</protocol></target></subscription></exchange></d2LogicalModel></soap:Body></soap:Envelope>"""
    }
}
