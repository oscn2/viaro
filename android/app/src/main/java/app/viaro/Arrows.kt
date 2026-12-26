package app.viaro

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.size
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import kotlin.math.cos
import kotlin.math.sin

/** Turn arrows and lane arrows, drawn like the ones on the road. The drawing area is 100 x 100. */
private fun DrawScope.at(x: Double, y: Double) = Offset((x / 100 * size.width).toFloat(), (y / 100 * size.height).toFloat())
private fun DrawScope.head(x: Double, y: Double, deg: Double, s: Double, c: Color) {
    val r = Math.toRadians(deg); fun p(f: Double, side: Double) = at(x + sin(r) * f + cos(r) * side, y - cos(r) * f + sin(r) * side)
    drawPath(Path().apply { val a = p(s, 0.0); moveTo(a.x, a.y); p(-s * .35, s * .85).let { lineTo(it.x, it.y) }; p(-s * .35, -s * .85).let { lineTo(it.x, it.y) }; close() }, c)
}
/** An arrow that comes from below and leaves at [deg], 0 is straight on, positive is right. */
private fun DrawScope.bent(deg: Double, c: Color, w: Double, foot: Double = 0.0, short: Boolean = false) {
    val st = Stroke((w / 100 * size.width).toFloat(), cap = StrokeCap.Butt, join = StrokeJoin.Round); val s = if (short) 17.0 else 20.0
    if (kotlin.math.abs(deg) > 160) { val d = if (deg > 0) 1 else -1; val p = Path(); at(50.0 - d * 16, 94.0).let { p.moveTo(it.x, it.y) }; at(50.0 - d * 16, 40.0).let { p.lineTo(it.x, it.y) }
        val a = at(50.0 - d * 16, 12.0); val b = at(50.0 + d * 18, 12.0); val e = at(50.0 + d * 18, 40.0); p.cubicTo(a.x, a.y, b.x, b.y, e.x, e.y); at(50.0 + d * 18, 62.0).let { p.lineTo(it.x, it.y) }; drawPath(p, c, style = st); head(50.0 + d * 18, 64.0, 180.0, s, c); return }
    val r = Math.toRadians(deg); val bx = 50.0 + foot - sin(r) * 14; val by = if (kotlin.math.abs(deg) < 20) 50.0 else 54.0; val l = if (kotlin.math.abs(deg) < 20) 26.0 else 30.0
    val ex = bx + sin(r) * l; val ey = by - cos(r) * l; val p = Path(); at(bx, 95.0).let { p.moveTo(it.x, it.y) }; at(bx, by + 14).let { p.lineTo(it.x, it.y) }
    val k = at(bx, by); val e = at(ex, ey); p.quadraticTo(k.x, k.y, e.x, e.y); drawPath(p, c, style = st); head(ex, ey, deg, s, c)
}

@Composable fun TurnArrow(m: Maneuver, size: Dp, colour: Color) = Canvas(Modifier.size(size)) {
    val faint = colour.copy(alpha = .38f)
    when (m.type) {
        "roundabout" -> { val r = size.toPx() * .2f; val o = at(50.0, 46.0); drawCircle(faint, r, o, style = Stroke(size.toPx() * .1f))
            val a = Math.toRadians(m.angle.toDouble()); val st = size.toPx() * .11f; drawLine(colour, at(50.0, 96.0), at(50.0, 66.0), st)
            // Travelled part of the ring: from the entry (below) to the exit, counter-clockwise like in right-hand traffic.
            val sweep = -(((180.0 - m.angle) % 360 + 360) % 360).let { if (it < 5) 360.0 else it }; drawArc(colour, 90f, sweep.toFloat(), false, Offset(o.x - r, o.y - r), androidx.compose.ui.geometry.Size(2 * r, 2 * r), style = Stroke(st))
            drawLine(colour, at(50 + sin(a) * 20, 46 - cos(a) * 20), at(50 + sin(a) * 32, 46 - cos(a) * 32), st); head(50 + sin(a) * 32, 46 - cos(a) * 32, m.angle.toDouble(), 15.0, colour) }
        "arrive" -> { drawCircle(colour, size.toPx() * .3f, at(50.0, 42.0)); drawPath(Path().apply { at(26.0, 58.0).let { moveTo(it.x, it.y) }; at(74.0, 58.0).let { lineTo(it.x, it.y) }; at(50.0, 96.0).let { lineTo(it.x, it.y) }; close() }, colour); drawCircle(Color(0xFF1C2430), size.toPx() * .12f, at(50.0, 42.0)) }
        "keep_left", "exit_left" -> { bent(if (m.type == "exit_left") 0.0 else 30.0, faint, 9.0, 8.0); bent(-35.0, colour, 13.0) }
        "keep_right", "exit_right" -> { bent(if (m.type == "exit_right") 0.0 else -30.0, faint, 9.0, -8.0); bent(35.0, colour, 13.0) }
        "slight_left" -> bent(-40.0, colour, 13.0); "slight_right" -> bent(40.0, colour, 13.0); "left" -> bent(-90.0, colour, 13.0); "right" -> bent(90.0, colour, 13.0)
        "sharp_left" -> bent(-135.0, colour, 13.0); "sharp_right" -> bent(135.0, colour, 13.0); "uturn" -> bent(-180.0, colour, 13.0)
        "merge" -> { drawLine(faint, at(36.0, 96.0), at(36.0, 10.0), size.toPx() * .1f); bent(-30.0, colour, 12.0, 14.0) }
        else -> bent(0.0, colour, 13.0)
    }
}

/** Lanes as the engine sends them: bits for directions, 4096 when this lane is right. */
@Composable fun Lanes(lanes: IntArray, colour: Color, modifier: Modifier = Modifier) {
    if (lanes.isEmpty() || lanes.size > 9) return
    val size = if (lanes.size > 6) 26.dp else 34.dp
    Row(modifier, Arrangement.spacedBy(if (lanes.size > 6) 2.dp else 6.dp), Alignment.CenterVertically) {
        lanes.forEach { l -> Canvas(Modifier.size(size)) {
            val use = l and 4096 != 0; val c = if (use) colour else colour.copy(alpha = .33f); val b = l and 4095
            val all = listOf(4 to -135.0, 1 to -90.0, 2 to -40.0, 256 to -40.0, 8 to 0.0, 512 to 40.0, 32 to 40.0, 16 to 90.0, 64 to 135.0, 128 to -180.0).filter { b and it.first != 0 }.map { it.second }.distinct()
            (all.ifEmpty { listOf(0.0) }).forEach { bent(it, c, 12.0, short = all.size > 1) }
        } }
    }
}
