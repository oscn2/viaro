package app.viaro

import org.junit.Assert.*
import org.junit.Test

class TransitTest {
    @Test fun lineNames() { for ((a, b) in listOf("S3 10550/1" to "S3", "RB27 (10867)" to "RB27", "RE6 (89714)" to "RE6", "RV 4610" to "RV", "IC 675" to "IC 675", "S1" to "S1", "ICE 83" to "ICE 83", "2-44 (54)" to "2-44 (54)", "Red Line" to "Red Line")) assertEquals(b, Transit.short(a)) }
    @Test fun walkAtTheEnd() { val h = Halt("A", 48.0, 11.0, 0, 0); val e = Halt("B", 48.1, 11.0, 600_000, 660_000); val ride = Leg("train", "S1", "", h, e, emptyList(), emptyList(), false)
        val old = Leg("walk", "", "", e, Halt("", 48.1, 11.0, 700_000, 760_000), emptyList(), emptyList(), false); val c = Connection(listOf(ride, old), "world").onFoot(48.11, 11.0)
        assertEquals(2, c.legs.size); assertEquals(Connection(listOf(ride), "world").key, c.key); assertEquals(48.11, c.legs.last().end.lat, 1e-9); assertEquals(660_000.0 + 1_156_000, c.end.toDouble(), 5000.0) }
    /** A bus with stops 400 m apart, going north; the last stop is at 1200 m. */
    @Test fun getOff() { val m = 1 / 111_195.0; fun h(d: Int, t: Long) = Halt("$d", 47.0 + d * m, 8.0, t, t)
        val bus = Leg("bus", "4", "", h(0, 0), h(1200, 180_000), listOf(h(400, 60_000), h(800, 120_000)), emptyList(), false)
        val walk = Leg("walk", "", "", h(1200, 180_000), h(1200, 300_000), emptyList(), emptyList(), false); val next = Leg("metro", "U1", "", h(1200, 300_000), h(9000, 900_000), emptyList(), emptyList(), false); val c = Connection(listOf(bus, walk, next), "world")
        fun at(d: Int, s: Int, v: Double = 8.0, sure: Boolean = true, told: Set<Int> = emptySet()) = c.due(s * 1000L, 47.0 + d * m, 8.0, v, sure, told)
        assertEquals(-1, at(0, 10)); assertEquals(-1, at(300, 50)); assertEquals(-1, at(600, 90)); assertEquals(-1, at(800, 125, 0.0)); assertEquals(0, at(880, 130)); assertEquals(0, at(1100, 400))  // five minutes late
        assertEquals(-1, at(880, 130, told = setOf(0))); assertEquals(-1, at(0, 60, sure = false)); assertEquals(0, at(0, 85, sure = false))
        assertEquals(-1, at(1200, 200, 0.0, told = setOf(0))); assertEquals(-1, at(4000, 500, 20.0, told = setOf(0))); assertEquals(2, at(7200, 760, 20.0, told = setOf(0))); assertEquals(2, at(0, 801, sure = false, told = setOf(0))) }
}
