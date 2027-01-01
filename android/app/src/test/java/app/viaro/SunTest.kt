package app.viaro

import org.junit.Assert.*
import org.junit.Test
import java.time.Instant

class SunTest {
    private fun down(la: Double, lo: Double, t: String) = Sun.down(la, lo, Instant.parse(t).toEpochMilli())
    @Test fun sunset() {  // Bern: sunset 1 January 16:51, 21 June 21:28 local time; Bogota 21 March about 18:05; Sydney 21 December about 20:05
        assertFalse(down(46.95, 7.45, "2027-01-01T15:45:00Z")); assertTrue(down(46.95, 7.45, "2027-01-01T16:20:00Z"))
        assertFalse(down(46.95, 7.45, "2027-06-21T19:25:00Z")); assertTrue(down(46.95, 7.45, "2027-06-21T20:00:00Z"))
        assertTrue(down(46.95, 7.45, "2027-01-01T06:40:00Z")); assertFalse(down(46.95, 7.45, "2027-01-01T07:20:00Z"))
        assertFalse(down(4.65, -74.1, "2027-03-21T23:00:00Z")); assertTrue(down(4.65, -74.1, "2027-03-21T23:30:00Z"))
        assertFalse(down(-33.87, 151.2, "2027-12-21T09:00:00Z")); assertTrue(down(-33.87, 151.2, "2027-12-21T09:30:00Z"))
        assertFalse(down(69.65, 18.95, "2027-06-21T23:00:00Z")); assertTrue(down(69.65, 18.95, "2027-12-21T11:00:00Z"))  // Tromso
    }
    @Test fun light() { val l = ArrayList<Boolean>(); val d = Dusk { l += it }
        fun at(from: Int, to: Int, lux: Float) { for (t in from until to) d.seen(lux, t * 1000L + 1) }
        at(0, 10, 5000f); at(10, 12, 2f); at(12, 20, 5000f); assertEquals(emptyList<Boolean>(), l)  // a bridge
        at(20, 30, 4f); assertEquals(listOf(true), l); at(30, 40, 30f); at(40, 42, 500f); at(42, 50, 8f); assertEquals(listOf(true), l); at(50, 60, 800f); assertEquals(listOf(true, false), l) }
}
