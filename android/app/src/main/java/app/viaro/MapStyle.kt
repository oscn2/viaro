package app.viaro

import android.content.Context
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.Path
import org.maplibre.android.style.expressions.Expression
import org.maplibre.android.style.layers.PaintPropertyValue
import org.maplibre.android.style.layers.PropertyValue

/** Fills the palette into assets/style.json (made by tools/make_style.py). */
object MapStyle {
    private val day = mapOf(
        "land" to "#F8F5EE", "residential" to "#F3EFE6", "commercial" to "#F6EEE2", "industrial" to "#EFEDEC", "park" to "#CBE9B9", "pitch" to "#B9E2B4",
        "school" to "#F3EBDB", "hospital" to "#F8E4E2", "parking" to "#ECEBEA", "wood" to "#D2E8C3", "grass" to "#DDEFCF", "farm" to "#F1F0DC", "ice" to "#EEF7FB",
        "rock" to "#E8E4DE", "sand" to "#F8EFD2", "wetland" to "#D3EADF", "scrub" to "#DBEBCB", "water" to "#A6D7F2", "water_text" to "#4A8DB8", "aeroway" to "#DEDEE6",
        "motorway" to "#FBD27B", "motorway_case" to "#E5AC48", "trunk" to "#FDE3A3", "trunk_case" to "#E0BD6C", "primary" to "#FFF3D1", "primary_case" to "#DCC795",
        "secondary" to "#FFFFFF", "secondary_case" to "#D5CFC2", "minor" to "#FFFFFF", "minor_case" to "#E0DBD0", "track" to "#E3DAC4", "pedestrian" to "#F3EDF3", "path" to "#C2AE8C",
        "rail" to "#B4B3B8", "boundary" to "#A99BB5", "building" to "#EBE6DB", "building_line" to "#DBD4C6", "text" to "#3A3A3C", "text_soft" to "#77777C", "halo" to "#FFFFFF",
        "shade" to "#5B5347", "light" to "#FFFFFF", "slope" to "#8C8069", "contour" to "#B08D5E", "number" to "#A39D92", "ref_text" to "#FFFFFF", "ref_halo" to "#8E8A7E", "peak" to "#8A6B4A",
        "poi_drive" to "#2C67D4", "poi_transit" to "#4A5BC9", "poi_health" to "#CC423D", "poi_food" to "#C46F1A", "poi_shop" to "#A87408", "poi_other" to "#6B7079")
    private val night = mapOf(
        "land" to "#22252C", "residential" to "#262930", "commercial" to "#2A2B31", "industrial" to "#282A31", "park" to "#23382C", "pitch" to "#274032",
        "school" to "#2D2C2E", "hospital" to "#35292D", "parking" to "#2B2E36", "wood" to "#212F28", "grass" to "#24302A", "farm" to "#282B28", "ice" to "#303D47",
        "rock" to "#2B2D31", "sand" to "#33302A", "wetland" to "#213335", "scrub" to "#242F29", "water" to "#17344B", "water_text" to "#6C9CC0", "aeroway" to "#363A45",
        "motorway" to "#8F733C", "motorway_case" to "#4A3C22", "trunk" to "#75633F", "trunk_case" to "#3E3626", "primary" to "#5F5847", "primary_case" to "#33312B",
        "secondary" to "#4E525C", "secondary_case" to "#1B1D23", "minor" to "#414550", "minor_case" to "#1B1D23", "track" to "#45433D", "pedestrian" to "#3A3C47", "path" to "#6B6252",
        "rail" to "#5C606B", "boundary" to "#7C708A", "building" to "#30343D", "building_line" to "#3B404A", "text" to "#EBEBF0", "text_soft" to "#9C9FA8", "halo" to "#1B1D23",
        "shade" to "#05070B", "light" to "#7C8698", "slope" to "#10131A", "contour" to "#6E5F49", "number" to "#7F838D", "ref_text" to "#FFFFFF", "ref_halo" to "#5E5A50", "peak" to "#BDA283",
        "poi_drive" to "#7FB2F2", "poi_transit" to "#9AA8F0", "poi_health" to "#F0908B", "poi_food" to "#EBA766", "poi_shop" to "#C79BE6", "poi_other" to "#A4C2A4")
    fun colour(name: String, dark: Boolean) = (if (dark) night else day).getValue(name)
    private val token = Regex("@([a-z_]+)")

    fun json(c: Context, dark: Boolean, stamp: Long): String {
        val colours = if (dark) night else day
        return c.assets.open("style.json").bufferedReader().use { it.readText() }
            .replace(token) { if (it.groupValues[1] == "stamp") stamp.toString() else if (it.groupValues[1] == "wname") (if (java.util.Locale.getDefault().language == "de") "name_de" else "name") else colours.getValue(it.groupValues[1]) }
    }

    /** The colours of every layer, to change them without loading the map again. */
    fun paint(c: Context, dark: Boolean): List<Pair<String, Array<PropertyValue<*>>>> { val colours = if (dark) night else day; val l = ArrayList<Pair<String, Array<PropertyValue<*>>>>()
        val layers = org.json.JSONObject(c.assets.open("style.json").bufferedReader().use { it.readText() }).getJSONArray("layers")
        for (i in 0 until layers.length()) { val x = layers.getJSONObject(i); val p = x.optJSONObject("paint") ?: continue; val set = ArrayList<PropertyValue<*>>()
            for (k in p.keys()) { val v = p.get(k).toString(); if ('@' !in v) continue; val t = v.replace(token) { colours.getValue(it.groupValues[1]) }; set += if (v[0] == '[') PaintPropertyValue(k, Expression.raw(t)) else PaintPropertyValue(k, t) }
            if (set.isNotEmpty()) l += x.getString("id") to set.toTypedArray() }
        return l }

    /** A one-colour shape; the style tints it. */
    fun symbol(c: Context, triangle: Boolean): Bitmap {
        val s = (9 * c.resources.displayMetrics.density).toInt(); val f = s.toFloat()
        return Bitmap.createBitmap(s, s, Bitmap.Config.ARGB_8888).also { b ->
            val canvas = Canvas(b); val paint = Paint(Paint.ANTI_ALIAS_FLAG)
            if (triangle) canvas.drawPath(Path().apply { moveTo(f / 2, f * .1f); lineTo(f * .95f, f * .9f); lineTo(f * .05f, f * .9f); close() }, paint)
            else canvas.drawCircle(f / 2, f / 2, f * .38f, paint)
        }
    }
}
