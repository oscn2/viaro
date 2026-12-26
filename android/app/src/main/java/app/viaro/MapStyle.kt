package app.viaro

import android.content.Context
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.Path

/** Fills the palette into assets/style.json (made by tools/make_style.py). */
object MapStyle {
    private val day = mapOf(
        "land" to "#F4F2EC", "residential" to "#E9E6E0", "commercial" to "#F0E4E0", "industrial" to "#E6E3EA", "park" to "#CDE8BE", "pitch" to "#B9DFC0",
        "school" to "#F1ECD6", "hospital" to "#F6E1E1", "parking" to "#E4E6EC", "wood" to "#BFDDB0", "grass" to "#DDEBCB", "farm" to "#E6E9CC", "ice" to "#E6F3F8",
        "rock" to "#DDDAD6", "sand" to "#F3E9C6", "wetland" to "#CBE3DA", "scrub" to "#D0E3BD", "water" to "#9CCBEA", "water_text" to "#2F6E99", "aeroway" to "#D3D3DE",
        "motorway" to "#F28C3A", "motorway_case" to "#C4611A", "trunk" to "#F6AE55", "trunk_case" to "#CC7F2A", "primary" to "#FBD071", "primary_case" to "#D3A03F",
        "secondary" to "#FDEBA4", "secondary_case" to "#CDB667", "minor" to "#FFFFFF", "minor_case" to "#CBC6BC", "track" to "#D9C9A3", "pedestrian" to "#EFEAF4", "path" to "#B08D5B",
        "rail" to "#8A8A92", "boundary" to "#9A6FA5", "building" to "#DCD5CA", "building_line" to "#C6BDAF", "text" to "#2B2B2B", "text_soft" to "#5E5E5E", "halo" to "#FFFFFF",
        "number" to "#7A746A", "ref_text" to "#FFFFFF", "ref_halo" to "#A97E22", "peak" to "#6B4B2A",
        "poi_drive" to "#1F62B5", "poi_transit" to "#3C4FA3", "poi_health" to "#C0342F", "poi_food" to "#B8601A", "poi_shop" to "#7B3FA0", "poi_other" to "#4B6B4B")
    private val night = mapOf(
        "land" to "#1B1F26", "residential" to "#21262E", "commercial" to "#262731", "industrial" to "#24262F", "park" to "#1E3027", "pitch" to "#20362C",
        "school" to "#292A2C", "hospital" to "#30262B", "parking" to "#262B35", "wood" to "#1B2B24", "grass" to "#1F2A26", "farm" to "#23291F", "ice" to "#2C3A44",
        "rock" to "#282A2E", "sand" to "#312E25", "wetland" to "#1D2F30", "scrub" to "#202D25", "water" to "#12314A", "water_text" to "#6FA6CE", "aeroway" to "#343945",
        "motorway" to "#C8702A", "motorway_case" to "#5E3414", "trunk" to "#A9702F", "trunk_case" to "#4F3617", "primary" to "#8B7038", "primary_case" to "#3F351E",
        "secondary" to "#6B6040", "secondary_case" to "#35311F", "minor" to "#444B58", "minor_case" to "#14171C", "track" to "#4A4436", "pedestrian" to "#3B3D4A", "path" to "#6F6049",
        "rail" to "#646A76", "boundary" to "#8A6A96", "building" to "#303641", "building_line" to "#3C4350", "text" to "#E6E6E6", "text_soft" to "#A9AEB8", "halo" to "#14171C",
        "number" to "#8A909C", "ref_text" to "#FFFFFF", "ref_halo" to "#54451F", "peak" to "#C2A17C",
        "poi_drive" to "#7FB2F2", "poi_transit" to "#9AA8F0", "poi_health" to "#F0908B", "poi_food" to "#EBA766", "poi_shop" to "#C79BE6", "poi_other" to "#A4C2A4")
    private val token = Regex("@([a-z_]+)")

    fun json(c: Context, dark: Boolean, stamp: Long): String {
        val colours = if (dark) night else day
        return c.assets.open("style.json").bufferedReader().use { it.readText() }
            .replace(token) { if (it.groupValues[1] == "stamp") stamp.toString() else colours.getValue(it.groupValues[1]) }
    }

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
