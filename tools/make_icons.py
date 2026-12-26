#!/usr/bin/env python3
"""Place symbols: make_icons.py DIR writes PoiIcons.kt from Material Icons SVG files (Apache-2.0, github.com/google/material-design-icons)."""
import re,sys,pathlib
use=dict(station="train",tram="tram",bus="directions_bus",airport="flight",ferry="directions_boat",fuel="local_gas_station",charging="ev_station",parking="local_parking",services="local_gas_station",rest_area="local_parking",hospital="local_hospital",doctor="medical_services",health="medical_services",pharmacy="local_pharmacy",police="local_police",fire_station="local_fire_department",post="local_post_office",bank="account_balance",townhall="account_balance",atm="local_atm",toilets="wc",restaurant="restaurant",fast_food="fastfood",cafe="local_cafe",bar="local_bar",nightlife="nightlife",school="school",library="local_library",theatre="theater_comedy",cinema="local_movies",worship="church",hotel="hotel",hut="cottage",camping="festival",museum="museum",attraction="attractions",zoo="forest",park="park",nature="landscape",**{"pass":"landscape"},viewpoint="camera_alt",supermarket="local_grocery_store",shop="local_mall",bakery="storefront",car_repair="car_repair",car_wash="local_car_wash",swimming="pool",stadium="stadium",sport="sports_soccer",playground="child_friendly",castle="castle",culture="brush",office="work",place="domain")
colour=dict(drive="#3478F6",transit="#5B6EE1",health="#E8544F",food="#F0943A",shop="#E3A11C",night="#A259D9",culture="#D0579B",nature="#43A85B",other="#8A8F99")
group=dict(drive="fuel charging parking services rest_area car_repair car_wash",transit="station tram bus airport ferry",health="hospital doctor health pharmacy",food="restaurant fast_food cafe bakery",shop="supermarket shop",night="bar nightlife",culture="theatre cinema museum attraction culture castle library worship",nature="park nature pass viewpoint zoo camping hut playground sport stadium swimming")
if __name__=="__main__":
    d=pathlib.Path(sys.argv[1]); of={c:g for g,l in group.items() for c in l.split()}; out=[]
    for c,f in sorted(use.items()):
        s=(d/(f+".svg")).read_text(); p=[]
        for tag,attr in re.findall(r"<(path|circle|rect|polygon)([^>]*)>",s):
            if 'fill="none"' in attr: continue
            a=dict(re.findall(r'(?<![\w-])([\w-]+)="([^"]*)"',attr)); n=lambda k:float(a.get(k,0))
            if tag=="path": p.append(a["d"])
            elif tag=="circle": x,y,r=n("cx"),n("cy"),n("r"); p.append(f"M{x-r} {y}a{r} {r} 0 1 0 {2*r} 0a{r} {r} 0 1 0 {-2*r} 0z")
            elif tag=="polygon": q=re.split(r"[ ,]+",a["points"].strip()); p.append("M"+" L".join(f"{x} {y}" for x,y in zip(q[::2],q[1::2]))+"z")
            else: p.append(f"M{n('x')} {n('y')}h{n('width')}v{n('height')}h{-n('width')}z")
        out.append(f'        "{c}" to Icon(0x{"FF"+colour[of.get(c,"other")][1:]}.toInt(), "{" ".join(p)}")')
    k=pathlib.Path(__file__).resolve().parent.parent/"android/app/src/main/java/app/viaro/PoiIcons.kt"
    k.write_text('''package app.viaro

import android.content.Context
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import androidx.core.graphics.PathParser

/** Round place symbols. Written by tools/make_icons.py from Material Icons (Apache-2.0). */
object PoiIcons {
    private class Icon(val colour: Int, val path: String)
    private val icons = mapOf(
'''+",\n".join(out)+'''
    )
    fun all(c: Context, night: Boolean): Map<String, Bitmap> { val s = (21 * c.resources.displayMetrics.density).toInt(); val f = s / 2f
        return icons.map { (cls, i) -> "p_$cls" to Bitmap.createBitmap(s, s, Bitmap.Config.ARGB_8888).also { b -> val v = Canvas(b); val p = Paint(Paint.ANTI_ALIAS_FLAG)
            p.color = if (night) 0xFF22262E.toInt() else Color.WHITE; v.drawCircle(f, f, f, p); p.color = i.colour; v.drawCircle(f, f, f * .9f, p); p.color = Color.WHITE
            val k = s * .56f / 24; v.translate(f - 12 * k, f - 12 * k); v.scale(k, k); v.drawPath(PathParser.createPathFromPathData(i.path), p) } }.toMap() }
}
''')
