package app.viaro

import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.graphics.Color
import java.util.Locale
import kotlin.math.roundToInt

/** What differs from country to country on the road. Taken from the map one is on: Geofabrik's addresses name the country. */
class Land(val id: String) {
    val british = id in setOf("united-kingdom", "great-britain", "britain-and-ireland", "isle-of-man", "guernsey-jersey")
    val american = id == "us" || id.startsWith("us-")
    /** Distances and speeds are signed in miles. */
    val miles = british || american
    /** "10 Downing Street", not "Downing Street 10". */
    val numberFirst = miles || id in setOf("ireland-and-northern-ireland", "france", "monaco", "luxembourg", "canada", "australia", "new-zealand", "south-africa", "india", "malaysia-singapore-brunei", "israel-and-palestine")
    private val greenMotorways = american || id in setOf("switzerland", "liechtenstein", "alps", "italy", "sweden", "denmark", "finland", "croatia", "slovenia", "serbia", "bosnia-herzegovina", "montenegro", "macedonia", "albania", "kosovo", "czech-republic", "slovakia", "greece", "bulgaria", "turkey", "cyprus", "")
    private val swiss = id in setOf("switzerland", "liechtenstein", "alps", "")
    /** Background and text of the signs above motorways, main roads and other roads. */
    fun sign(motorway: Boolean, trunk: Boolean): Pair<Color, Color> = when {
        motorway -> (if (greenMotorways) GREEN else BLUE) to Color.White
        british -> if (trunk) Color(0xFF00573F) to Color.White else Color.White to Color.Black
        american -> GREEN to Color.White
        id == "germany" || id == "dach" -> Color(0xFFFFCC00) to Color.Black
        id == "france" || id == "monaco" -> (if (trunk) GREEN to Color.White else Color.White to Color.Black)
        else -> BLUE to Color.White
    }
    /** Colours of a road number on such a sign. */
    fun number(motorway: Boolean, trunk: Boolean): Pair<Color, Color> = if (swiss) Color(0xFFC8102E) to Color.White else if (british && !motorway && trunk) Color.Transparent to Color(0xFFFFD200) else Color.Transparent to sign(motorway, trunk).second
    /** In most of Europe "A 7" is a motorway; in Britain it is any main road. */
    val aIsMotorway get() = !british && !american

    companion object {
        private val GREEN = Color(0xFF00703C); private val BLUE = Color(0xFF1450A0)
        fun of(url: String): Land = Land(url.substringAfter("geofabrik.de/", "").removeSuffix("-latest.osm.pbf").split('/').let { p -> if (p.size > 1) p[1] else "" })
    }
}

/** Distances and speeds as the signs around show them, or as the user wants them. */
object Units {
    var land by mutableStateOf(Land("")); private set
    private var choice by mutableStateOf(0)
    val miles get() = if (choice == 0) land.miles else choice == 2
    private val feet get() = miles && land.american
    /** [choice] 0: as on the signs, 1: kilometres, 2: miles. */
    fun choose(c: Int) { choice = c; tell() }
    fun enter(l: Land) { if (l.id != land.id) { land = l; tell() } }
    private fun tell() = Engine.miles(miles)

    private const val YARD = .9144; private const val MILE = 1609.344
    /** Distances the way road signs show them. */
    fun distance(m: Double): String { val x = m.coerceAtLeast(0.0)
        if (!miles) return when { x < 300 -> "${(x / 10).toInt() * 10} m"; x < 1000 -> "${(x / 50).toInt() * 50} m"; x < 10_000 -> String.format(Locale.getDefault(), "%.1f km", x / 1000); else -> "${(x / 1000).toInt()} km" }
        if (x < MILE / 4) { val u = x / if (feet) .3048 else YARD; val step = if (feet) (if (u < 500) 50 else 100) else if (u < 200) 10 else 50; return "${(u / step).toInt() * step} ${if (feet) "ft" else "yd"}" }
        return if (x < 10 * MILE) String.format(Locale.getDefault(), "%.1f mi", x / MILE) else "${(x / MILE).toInt()} mi" }
    /** Metres per second as shown on the speedometer. */
    fun speed(v: Double) = (v.coerceAtLeast(0.0) * (if (miles) 2.236936 else 3.6) + .3).toInt()
    /** A limit the engine gives in km/h, as on the sign. */
    fun limit(kmh: Int) = if (miles) (kmh / 1.609344 / 5).roundToInt() * 5 else kmh
    val speedUnit get() = if (miles) "mph" else "km/h"
    /** The recorded words for a distance the engine wants spoken. */
    fun clip(m: Int): String = if (!miles) "in_" + when (m) { 1000 -> "1_kilometer"; 1500 -> "1_5_kilometers"; 2000 -> "2_kilometers"; 2500 -> "2_5_kilometers"; else -> "${m}_meters" }
        else "in_" + when { m > 2800 -> "2_miles"; m > 2000 -> "1_5_miles"; m > 1400 -> "1_mile"; m > 1000 -> "3_quarter_miles"; m > 600 -> "half_mile"
            feet -> when { m > 320 -> "quarter_mile"; m > 230 -> "900_feet"; m > 140 -> "600_feet"; m > 70 -> "300_feet"; else -> "150_feet" }
            m > 320 -> "400_yards"; m > 230 -> "300_yards"; m > 140 -> "200_yards"; m > 70 -> "100_yards"; else -> "50_yards" }
}
fun showMetres(m: Double): String = Units.distance(m)
