package app.viaro

import android.content.Context

object Words {
    /** Texts in the language of the voice, whatever the phone speaks. */
    fun spoken(c: Context, language: String): Context = c.createConfigurationContext(android.content.res.Configuration(c.resources.configuration).apply { setLocale(java.util.Locale.forLanguageTag(language)) })
    fun trouble(c: Context, kind: String): String = c.getString(when (kind) { "jam" -> R.string.x_jam; "slow" -> R.string.x_slow; "accident" -> R.string.x_accident; "closure" -> R.string.x_closure; "lane_closed" -> R.string.x_lane; "roadworks" -> R.string.x_works; "obstacle" -> R.string.x_obstacle; "people" -> R.string.x_people
        "animals" -> R.string.x_animals; "wrong_way" -> R.string.x_wrong_way; "slippery" -> R.string.x_slippery; "fog" -> R.string.x_fog; else -> R.string.x_danger })
    fun troubleIcon(kind: String) = when (kind) { "jam", "slow" -> "🚗"; "accident" -> "💥"; "closure", "wrong_way" -> "⛔"; "roadworks", "lane_closed" -> "🚧"; else -> "⚠️" }
    fun turn(c: Context, m: Maneuver): String = c.getString(when (m.type) {
        "left" -> R.string.t_left; "right" -> R.string.t_right; "sharp_left" -> R.string.t_sharp_left; "sharp_right" -> R.string.t_sharp_right; "slight_left", "keep_left" -> R.string.t_keep_left; "slight_right", "keep_right" -> R.string.t_keep_right
        "uturn" -> R.string.t_uturn; "exit_left", "exit_right" -> R.string.t_exit; "merge" -> R.string.t_merge; "roundabout" -> R.string.t_roundabout; "ferry" -> R.string.t_ferry; "car_train" -> R.string.t_train; "arrive" -> R.string.t_arrive; else -> R.string.t_straight
    }, m.exit)
    private val kinds = mapOf("station" to R.string.k_station, "tram" to R.string.k_tram, "bus" to R.string.k_bus, "airport" to R.string.k_airport, "services" to R.string.k_services, "rest_area" to R.string.k_rest, "fuel" to R.string.k_fuel, "charging" to R.string.k_charging, "parking" to R.string.k_parking,
        "hospital" to R.string.k_hospital, "pharmacy" to R.string.k_pharmacy, "doctor" to R.string.k_doctor, "police" to R.string.k_police, "post" to R.string.k_post, "bank" to R.string.k_bank, "atm" to R.string.k_atm, "toilets" to R.string.k_toilets, "restaurant" to R.string.k_restaurant, "fast_food" to R.string.k_fast_food,
        "cafe" to R.string.k_cafe, "bar" to R.string.k_bar, "hotel" to R.string.k_hotel, "supermarket" to R.string.k_supermarket, "bakery" to R.string.k_bakery, "shop" to R.string.k_shop, "city" to R.string.k_town, "town" to R.string.k_town, "village" to R.string.k_village, "suburb" to R.string.k_suburb, "hamlet" to R.string.k_hamlet,
        "street" to R.string.k_street, "peak" to R.string.k_peak, "lake" to R.string.k_lake, "bookmark" to R.string.k_bookmark, "camping" to R.string.k_camping, "school" to R.string.k_school, "museum" to R.string.k_museum, "worship" to R.string.k_worship, "nightlife" to R.string.k_nightlife, "sport" to R.string.k_sport, "park" to R.string.k_park, "health" to R.string.k_health, "office" to R.string.k_office, "culture" to R.string.k_culture, "nature" to R.string.k_nature)
    fun kind(c: Context, cls: String) = kinds[cls]?.let { c.getString(it) } ?: ""
    fun icon(cls: String) = when (cls) { "nightlife" -> "🪩"; "sport" -> "🏟️"; "park" -> "🌳"; "health" -> "🩺"; "office" -> "🏢"; "culture" -> "🎨"; "nature" -> "🌿"; "station", "tram" -> "🚆"; "bus" -> "🚌"; "airport" -> "✈️"; "fuel" -> "⛽"; "charging" -> "🔌"; "parking" -> "🅿️"; "services", "rest_area" -> "🛣️"; "hospital", "doctor" -> "🏥"; "pharmacy" -> "💊"; "police" -> "👮"; "post" -> "📮"; "bank", "atm" -> "🏧"; "toilets" -> "🚻"
        "restaurant" -> "🍽️"; "fast_food" -> "🍔"; "cafe" -> "☕"; "bar" -> "🍺"; "hotel", "hut" -> "🛏️"; "supermarket", "shop" -> "🛒"; "bakery" -> "🥐"; "city", "town" -> "🏙️"; "village", "suburb", "hamlet" -> "🏘️"; "peak", "pass" -> "⛰️"; "lake" -> "🌊"; "bookmark" -> "⭐"; "home" -> "🏠"; "camping" -> "⛺"; "museum", "castle" -> "🏛️"; "school" -> "🏫"; "worship" -> "⛪"; "swimming" -> "🏊"; "cinema", "theatre" -> "🎭"; "street" -> "🛤️"; else -> "📍" }
}
