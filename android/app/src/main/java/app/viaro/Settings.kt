package app.viaro

import android.content.Context
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import java.util.Locale
import kotlin.properties.ReadWriteProperty
import kotlin.reflect.KProperty

/** Everything the user can choose. Reading is instant, screens update by themselves. */
class Settings(private val c: Context) {
    private val p = c.getSharedPreferences("settings", Context.MODE_PRIVATE)
    private fun flag(key: String, default: Boolean) = object : ReadWriteProperty<Any?, Boolean> {
        var v by mutableStateOf(p.getBoolean(key, default))
        override fun getValue(thisRef: Any?, property: KProperty<*>) = v
        override fun setValue(thisRef: Any?, property: KProperty<*>, value: Boolean) { v = value; p.edit().putBoolean(key, value).apply() }
    }
    var voiceOn by flag("voice", true)
    var speakNames by flag("names", false)
    /** The next turn stays above other apps while driving. */
    var smallWindow by flag("smallWindow", true)
    /** Where the car was left after a trip, until the next one. Only on the phone, not in the backup. */
    var keepParking by flag("parking", true)
    private var _parked by mutableStateOf(try { Place.list(p.getString("parked", "[]")!!).firstOrNull() } catch (_: Exception) { null })
    val parked get() = _parked; val parkedAt get() = p.getLong("parkedAt", 0)
    fun park(x: Place?) { if (x == null && _parked == null) return; _parked = x; p.edit().putString("parked", Place.json(listOfNotNull(x))).putLong("parkedAt", System.currentTimeMillis()).apply() }
    var speedTone by flag("speedTone", true)
    /** Off until the user wants it; the same in every country. */
    var speedCams by flag("speedCams", false)
    var autoUpdate by flag("autoUpdate", true)
    /** Map updates by themselves also over mobile data. A download the user starts always runs on any network. */
    var updateMobile by flag("updateMobile", true)
    private fun text(key: String, default: String) = object : ReadWriteProperty<Any?, String> {
        var v by mutableStateOf(p.getString(key, default)!!)
        override fun getValue(thisRef: Any?, property: KProperty<*>) = v
        override fun setValue(thisRef: Any?, property: KProperty<*>, value: String) { v = value; p.edit().putString(key, value).apply() }
    }
    /** Maps with the network for bicycle and foot. A file, because the process that prepares maps must see it too. */
    private val pathFile = java.io.File(c.filesDir, "paths"); private var _paths by mutableStateOf(false)
    /** New users get the paths with their first map. Who already has maps keeps what was chosen. */
    init { if (!p.contains("pathsAsked")) { if (java.io.File(c.filesDir, "regions").list().isNullOrEmpty()) pathFile.createNewFile(); p.edit().putBoolean("pathsAsked", true).apply() }; _paths = pathFile.exists() }
    var paths: Boolean get() = _paths; set(v) { _paths = v; if (v) pathFile.createNewFile() else pathFile.delete() }
    /** 0 car, 1 bicycle, 2 foot, 3 train and bus. After some hours it is the car again: nobody should get a footpath by surprise. */
    private var _way by mutableStateOf(if (System.currentTimeMillis() - p.getLong("wayAt", 0) < 3 * 3_600_000L) p.getInt("way", 0) else 0)
    var way: Int get() = _way; set(v) { _way = v; p.edit().putInt("way", v).putLong("wayAt", System.currentTimeMillis()).apply() }
    /** How the engine looks for a way: beside trains and buses one walks. */
    val move get() = if (way == 3) 2 else way
    /** The user has seen that start and destination go to a timetable service. */
    var transitKnown by flag("transitKnown", false)
    /** Driven trips are kept on the phone. Off until the user wants it. */
    var logTrips by flag("logTrips", false)
    /** How much of the way is kept with a flag. 0: none, 1: 20 s and 400 m each way, 2: 60 s and 1200 m. */
    private var _flagWay by mutableStateOf(p.getInt("flagWay", 1)); var flagWay: Int get() = _flagWay; set(v) { _flagWay = v; p.edit().putInt("flagWay", v).apply() }
    /** Contacts with an address, and places where photos were taken, on the map. Off until the user wants it. */
    var showPeople by flag("showPeople", false)
    var showPhotos by flag("showPhotos", false)
    /** The button on the map: the photos can be hidden for a moment without switching them off. */
    var photosOpen by flag("photosOpen", true)
    /** Colours of the app and of the map. App: 0 automatic, 1 light, 2 dark. Map the same. Automatic: like the phone (the map: like the app), and dark while navigating at night and in tunnels. */
    private var _look by mutableStateOf(p.getInt("look", 0)); var look: Int get() = _look; set(v) { _look = v; p.edit().putInt("look", v).apply() }
    private var _mapLook by mutableStateOf(p.getInt("mapLook", 0)); var mapLook: Int get() = _mapLook; set(v) { _mapLook = v; p.edit().putInt("mapLook", v).apply() }
    /** Navigating where it is dark outside. */
    var dim by mutableStateOf(false)
    fun appDark(phone: Boolean) = if (look == 0) phone || dim else look == 2
    fun mapDark(phone: Boolean) = if (mapLook == 0) appDark(phone) || dim else mapLook == 2
    /** Mountains shown by light and shadow. */
    var relief by flag("relief", true)
    /** Traffic messages of the countries a route runs through. */
    var traffic by flag("traffic", true)
    /** The user's own key for opentransportdata.swiss; stays on the phone. */
    var trafficKey by text("trafficKey", "")
    val trafficEvery get() = if (BuildConfig.DEBUG) p.getString("trafficEvery", null)?.toLong() ?: 150_000L else 150_000L
    val transitUrl get() = if (BuildConfig.DEBUG) p.getString("transitUrl", null) else null
    /** Another server for corrections, only for tests. */
    val osmUrl get() = if (BuildConfig.DEBUG) p.getString("osmUrl", null) else null
    val trafficUrl get() = if (BuildConfig.DEBUG) p.getString("trafficUrl", null) ?: Traffic.URL else Traffic.URL
    /** 0: as on the signs of the country, 1: kilometres, 2: miles. */
    private var _units by mutableStateOf(p.getInt("units", 0)); var units: Int get() = _units; set(v) { _units = v; p.edit().putInt("units", v).apply(); Units.choose(v) }
    var noMotorway by flag("noMotorway", false)
    var noToll by flag("noToll", false)
    var noFerry by flag("noFerry", false)
    var noUnpaved by flag("noUnpaved", false)
    val avoid get() = (if (noMotorway) 1 else 0) or (if (noToll) 2 else 0) or (if (noFerry) 4 else 0) or (if (noUnpaved) 8 else 0) or (move shl 4)

    private var _voice by mutableStateOf(p.getString("voiceId", null))
    var voice: String
        get() = _voice?.takeIf { v -> voices.any { it.first == v } } ?: Locale.getDefault().language.takeIf { l -> voices.any { it.first == l } } ?: "en"
        set(v) { _voice = v; p.edit().putString("voiceId", v).apply() }
    /** id to name, "de" to "Thorsten · Mann" */
    val voices: List<Pair<String, String>> by lazy {
        (c.assets.list("voice") ?: emptyArray()).map { id -> id to try { c.assets.open("voice/$id/name.txt").bufferedReader().use { it.readText().trim() } } catch (_: Exception) { id } }
    }

    private var _recent by mutableStateOf(try { Place.list(p.getString("recent", "[]")!!) } catch (_: Exception) { emptyList() })
    /** Places chosen before, the last one first. */
    val recent get() = _recent
    /** 0 for the place chosen last, or a high number. */
    fun age(x: Place) = _recent.indexOfFirst { it.near(x) < 40 && (it.name == x.name || x.cls == "bookmark" || x.cls == "home") }.let { if (it < 0) 1000 else it }
    fun forget() { _recent = emptyList(); p.edit().remove("recent").apply() }
    fun visited(x: Place) { if (x.cls == "parked" || x.cls == "tour") return; _recent = (listOf(x.copy(metres = -1.0)) + _recent.filter { it.near(x) > 60 }).take(40); p.edit().putString("recent", Place.json(_recent)).apply() }
}
