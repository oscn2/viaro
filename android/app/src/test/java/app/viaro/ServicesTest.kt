package app.viaro

import org.junit.Assert.*
import org.junit.Test

class ServicesTest {
    /** The file in the repository is the one every app reads. */
    @Test fun published() { val m = Services.read(java.io.File("../../services.json").readText()); assertEquals(setOf("search", "way", "transit"), m.keys); assertTrue(m.values.all { it.isNotEmpty() }) }
    @Test fun switches() { val m = Services.read("""{"search": [], "way": ["http://a.example", "https://b.example"]}"""); assertEquals(emptyList<String>(), m["search"]); assertEquals(listOf("https://b.example"), m["way"]); assertEquals(1, m["transit"]!!.size) }
}
