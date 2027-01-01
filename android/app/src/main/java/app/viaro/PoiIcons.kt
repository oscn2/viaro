package app.viaro

import android.content.Context
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import androidx.core.graphics.PathParser

/** Round signs of the places on the map: the drawings of Drawings.kt in white on the colour of their group. */
object PoiIcons {
    private val colours = mapOf(
        0xFF5B6EE1 to "airport|bus|ferry|station|tram",
        0xFF8A8F99 to "atm|bank|fire_station|hotel|office|place|police|post|school|toilets|townhall",
        0xFFD0579B to "attraction|castle|cinema|culture|library|museum|theatre|worship",
        0xFFF0943A to "bakery|cafe|fast_food|restaurant",
        0xFFA259D9 to "bar|nightlife",
        0xFF43A85B to "camping|hut|nature|park|pass|playground|sport|stadium|swimming|viewpoint|zoo",
        0xFF3478F6 to "car_repair|car_wash|charging|fuel|parking|rest_area|services",
        0xFFE8544F to "doctor|health|hospital|pharmacy",
        0xFFE3A11C to "shop|supermarket"
    )
    fun all(c: Context, night: Boolean): Map<String, Bitmap> = colours.flatMap { (colour, names) -> names.split('|').map { "p_$it" to badge(c, 21f, colour.toInt(), it, night) } }.toMap()
    fun badge(c: Context, dp: Float, colour: Int, cls: String, night: Boolean): Bitmap { val s = (dp * c.resources.displayMetrics.density).toInt(); val f = s / 2f
        return Bitmap.createBitmap(s, s, Bitmap.Config.ARGB_8888).also { b -> val v = Canvas(b); val p = Paint(Paint.ANTI_ALIAS_FLAG)
            p.color = if (night) 0xFF22262E.toInt() else Color.WHITE; v.drawCircle(f, f, f, p); p.color = colour; v.drawCircle(f, f, f * .9f, p); p.color = Color.WHITE
            val k = s * .62f / 24; v.translate(f - 12 * k, f - 12 * k); v.scale(k, k); val d = Drawings.of(cls)!!.split('|'); if (d.size > 1) v.drawPath(PathParser.createPathFromPathData(d[1]), p)
            p.style = Paint.Style.STROKE; p.strokeWidth = 2.2f; p.strokeCap = Paint.Cap.ROUND; p.strokeJoin = Paint.Join.ROUND; v.drawPath(PathParser.createPathFromPathData(d[0]), p) } }
}
