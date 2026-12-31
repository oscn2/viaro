package app.viaro

import org.junit.Assert.*
import org.junit.Test

class TransitTest {
    @Test fun lineNames() { for ((a, b) in listOf("S3 10550/1" to "S3", "RB27 (10867)" to "RB27", "RE6 (89714)" to "RE6", "RV 4610" to "RV", "IC 675" to "IC 675", "S1" to "S1", "ICE 83" to "ICE 83", "2-44 (54)" to "2-44 (54)", "Red Line" to "Red Line")) assertEquals(b, Transit.short(a)) }
    @Test fun walkAtTheEnd() { val h = Halt("A", 48.0, 11.0, 0, 0); val e = Halt("B", 48.1, 11.0, 600_000, 660_000); val ride = Leg("train", "S1", "", h, e, emptyList(), emptyList(), false)
        val old = Leg("walk", "", "", e, Halt("", 48.1, 11.0, 700_000, 760_000), emptyList(), emptyList(), false); val c = Connection(listOf(ride, old), "world").onFoot(48.11, 11.0)
        assertEquals(2, c.legs.size); assertEquals(Connection(listOf(ride), "world").key, c.key); assertEquals(48.11, c.legs.last().end.lat, 1e-9); assertEquals(660_000.0 + 1_156_000, c.end.toDouble(), 5000.0) }
}
