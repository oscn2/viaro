package app.viaro

import org.junit.Assert.*
import org.junit.Test

class ToursTest {
    private fun read(s: String) = Tours.read(s.byteInputStream(), org.kxml2.io.KXmlParser())
    private fun pts(tag: String, vararg p: Pair<Double, Double>) = p.joinToString("") { "<$tag lat=\"${it.first}\" lon=\"${it.second}\"><ele>400</ele><name>x</name></$tag>" }
    @Test fun longestTrack() { val r = read("""<?xml version="1.0"?><gpx xmlns="http://www.topografix.com/GPX/1/1"><metadata><name>File</name></metadata><wpt lat="1" lon="1"><name>Hut</name></wpt>
        <trk><name>Short</name><trkseg>${pts("trkpt", 47.0 to 8.0, 47.001 to 8.0)}</trkseg></trk><trk><name>Long &amp; nice</name><trkseg>${pts("trkpt", 47.0 to 8.0, 47.1 to 8.0)}</trkseg><trkseg>${pts("trkpt", 47.2 to 8.0)}</trkseg></trk>
        <rte>${pts("rtept", 40.0 to 8.0, 47.0 to 8.0)}</rte></gpx>""")!!
        assertEquals("Long & nice", r.first); assertArrayEquals(doubleArrayOf(47.0, 8.0, 47.1, 8.0, 47.2, 8.0), r.second, 1e-9); assertEquals(22240.0, Tours.length(r.second), 60.0) }
    @Test fun routeAndFileName() { val r = read("<gpx><name>File</name><rte>${pts("rtept", 47.0 to 8.0, 47.0 to 8.1)}</rte></gpx>")!!; assertEquals("File", r.first); assertEquals(4, r.second.size) }
    @Test fun nothingInside() { assertNull(read("<gpx><wpt lat=\"1\" lon=\"1\"/></gpx>")); assertNull(read("<gpx><trk><trkseg>${pts("trkpt", 47.0 to 8.0, 99.0 to 8.0)}</trkseg></trk></gpx>")); assertNull(read("no xml")) }
    @Test fun keptAndThinned() { val l = DoubleArray(200) { if (it % 2 == 0) 47.0 + it * .0001 else 8.0 }; assertArrayEquals(l, Tours.line(org.json.JSONObject(Tours.json("a", l).toString())), 1e-6)
        val t = Tours.thin(l, 500.0); assertTrue(t.size in 8..14); assertEquals(l[0], t[0], 0.0); assertEquals(l[198], t[t.size - 2], 0.0) }
}
