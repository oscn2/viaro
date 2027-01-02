package app.viaro

import org.junit.Assert.*
import org.junit.Test

class AddressesTest {
    @Test fun links() {
        fun at(u: String, a: Double, b: Double, name: String) { val x = Addresses.link(u)!!; assertEquals(u, a, x.lat!!, 1e-9); assertEquals(u, b, x.lon!!, 1e-9); assertEquals(u, name, x.name) }
        fun text(u: String, t: String, name: String = "") { val x = Addresses.link(u)!!; assertNull(u, x.lat); assertEquals(u, t, x.text); assertEquals(u, name, x.name) }
        at("geo:47.1,8.5", 47.1, 8.5, ""); at("geo:47.1,8.5?z=12", 47.1, 8.5, ""); at("geo:0,0?q=47.1,8.5(My%20place)", 47.1, 8.5, "My place"); at("geo:47.1,8.5?q=47.2,8.6(Horgen)", 47.2, 8.6, "Horgen")
        at("google.navigation:q=47.1,8.5&mode=d", 47.1, 8.5, ""); at("google.navigation:///?q=47.1,8.5", 47.1, 8.5, ""); at("geo:-33.4,-70.6;u=35", -33.4, -70.6, ""); at("geo:47.1,8.5?q=Seestrasse%201%2C%20Horgen", 47.1, 8.5, "Seestrasse 1, Horgen")
        text("geo:0,0?q=Bahnhofstrasse%2010%0A8001%20Z%C3%BCrich%0ASchweiz", "Bahnhofstrasse 10\n8001 Zürich\nSchweiz"); text("geo:0,0?q=Bahnhofstrasse+10%2C+8001+Z%C3%BCrich", "Bahnhofstrasse 10, 8001 Zürich"); text("geo:0,0?q=Seestrasse 1, Horgen(Anna)", "Seestrasse 1, Horgen", "Anna")
        text("geo:0,0?q=Cra%2015%20%23%2093-20%2C%20Bogot%C3%A1", "Cra 15 # 93-20, Bogotá"); text("geo:0,0?q=12,%2034%20Main%20St", "12, 34 Main St"); text("google.navigation:q=Horgen", "Horgen"); text("geo:0,0?q=8FVF4GR9+M3", "8FVF4GR9+M3"); text("geo:0,0?q=100%25+Shop", "100% Shop")
        for (u in listOf("geo:0,0", "geo:", "geo:0,0?q=", "nothing", "geo:91,200")) assertNull(u, Addresses.link(u)) }
    private val maps = listOf(Place("Bahnhofstrasse 10", 47.37, 8.54, "Zürich", "street"), Place("Bahnhofstrasse 10", 47.32, 8.58, "Küsnacht ZH", "street"), Place("In den Linden 5", 47.45, 8.45, "Rümlang", "street"), Place("Avenida Carrera 15 # 93-20", 4.67, -74.05, "El Nogal, Bogotá D.C.", "street"), Place("Uster", 47.35, 8.72, "", "town"),
        Place("Rue du Rhône 50", 46.2, 6.14, "Genève", "street"), Place("Genf", 46.2, 6.15, "", "city"), Place("Sustenweg 7", 47.08, 8.27, "Emmenbrücke", "street"), Place("Luzern", 47.05, 8.31, "", "city"))
    /** Like the engine: also answers with things that are only similar. */
    private fun ask(q: String): List<Place> { val w = Addresses.fold(q).split(' '); return maps.map { p -> p to w.count { x -> Addresses.fold(p.name + " " + p.city).split(' ').any { it.take(5) == x.take(5) } } }.filter { it.second > 0 }.sortedByDescending { it.second }.map { it.first } }
    @Test fun addresses() {
        fun is0(t: String, city: String?, name: String = "") { val p = Addresses.locate(t, ::ask); if (city == null) assertNull("$t -> $p", p) else { assertNotNull(t, p); assertEquals(t, city, p!!.city); assertTrue(t, p.name.contains(name)) } }
        for (t in listOf("Bahnhofstrasse 10\n8001 Zürich\nSchweiz", "Bahnhofstrasse 10\nZürich 8001\nZH\nSchweiz", "Bahnhofstr. 10, CH-8001 Zuerich", "Bahnhofstrasse 10, 8001 Zürich, Switzerland")) is0(t, "Zürich")
        is0("Bahnhofstrasse 10, 8700 Küsnacht", "Küsnacht ZH"); is0("Unter den Linden 5\n10117 Berlin\nDeutschland", null); is0("Musterweg 7, 6000 Luzern", null); is0("Cra 15 # 93-20\nBogotá", "El Nogal, Bogotá D.C."); is0("8610 Uster", "", "Uster"); is0("Rue du Rhône 50, 1204 Genf", "Genève"); is0("Bahnhofstrasse 77, 8001 Zürich", null); is0("", null) }
    /** A pinned place is kept by its position; a street with numbers is none. */
    @Test fun pinned() { assertEquals(47.12345 to 8.5, Addresses.spot("47.123450, 8.500000\nUster")); for (x in listOf("Bahnhofstrasse 10\n8001 Zürich", "8001 Zürich", "12, 14", "10, 1\nParis", "")) assertEquals(x, null, Addresses.spot(x)) }
}
