package app.viaro

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.size
import androidx.compose.material3.Icon
import androidx.compose.material3.LocalContentColor
import androidx.compose.material3.LocalTextStyle
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.graphics.vector.PathParser
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp

/** The drawings as pictures for the buttons. No emojis and no foreign symbols: a new sign is drawn in Drawings.kt. */
object Icons {
    private val made = HashMap<String, ImageVector>()
    fun of(name: String): ImageVector = made.getOrPut(name) { val d = (Drawings.of(name) ?: Drawings.of("pin")!!).split('|'); val ink = SolidColor(Color.Black)
        ImageVector.Builder(name, 24.dp, 24.dp, 24f, 24f).addPath(PathParser().parsePathString(d[0]).toNodes(), stroke = ink, strokeLineWidth = 2f, strokeLineCap = StrokeCap.Round, strokeLineJoin = StrokeJoin.Round)
            .apply { if (d.size > 1) addPath(PathParser().parsePathString(d[1]).toNodes(), fill = ink) }.build() }
    val close get() = of("close"); val search get() = of("search"); val here get() = of("here"); val menu get() = of("menu"); val back get() = of("back"); val star get() = of("star"); val starFull get() = of("star_full")
    val volume get() = of("volume"); val mute get() = of("mute"); val flag get() = of("flag"); val mic get() = of("mic")
}

/** A sign beside a text that says the same, so it is silent for screen readers unless it gets its own words. */
@Composable fun Sign(name: String, size: Dp = 24.dp, modifier: Modifier = Modifier, tint: Color = LocalContentColor.current, says: String? = null) = Icon(Icons.of(name), says, modifier.size(size), tint)

/** A sign and a text in one line. */
@Composable fun SignText(name: String, text: String, modifier: Modifier = Modifier, style: TextStyle = LocalTextStyle.current, lines: Int = 1, size: Dp = 18.dp) =
    Row(modifier, Arrangement.spacedBy(6.dp), Alignment.CenterVertically) { Sign(name, size); Text(text, style = style, maxLines = lines, overflow = TextOverflow.Ellipsis) }
