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
    var speedTone by flag("speedTone", true)
    var autoUpdate by flag("autoUpdate", true)
    var noMotorway by flag("noMotorway", false)
    var noToll by flag("noToll", false)
    var noFerry by flag("noFerry", false)
    var noUnpaved by flag("noUnpaved", false)
    val avoid get() = (if (noMotorway) 1 else 0) or (if (noToll) 2 else 0) or (if (noFerry) 4 else 0) or (if (noUnpaved) 8 else 0)

    private var _voice by mutableStateOf(p.getString("voiceId", null))
    var voice: String
        get() = _voice?.takeIf { v -> voices.any { it.first == v } } ?: Locale.getDefault().language.takeIf { l -> voices.any { it.first == l } } ?: "en"
        set(v) { _voice = v; p.edit().putString("voiceId", v).apply() }
    /** id to name, "de" to "Thorsten · Mann" */
    val voices: List<Pair<String, String>> by lazy {
        (c.assets.list("voice") ?: emptyArray()).map { id -> id to try { c.assets.open("voice/$id/name.txt").bufferedReader().use { it.readText().trim() } } catch (_: Exception) { id } }
    }

    private var _recent by mutableStateOf(try { Place.list(p.getString("recent", "[]")!!) } catch (_: Exception) { emptyList() })
    val recent get() = _recent
    fun visited(x: Place) { _recent = (listOf(x) + _recent.filter { it.near(x) > 60 }).take(12); p.edit().putString("recent", Place.json(_recent)).apply() }
}
