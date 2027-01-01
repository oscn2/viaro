package app.viaro

import org.junit.Assert.*
import org.junit.Test

class RawStoreTest {
    @Test fun head() { assertEquals(5011L to "https://download.geofabrik.de/europe/switzerland/updates", RawStore.head("5011\nhttps://download.geofabrik.de/europe/switzerland/updates"))
        assertNull(RawStore.head("-1\n")); assertNull(RawStore.head("12\nhttps://example.org/x")); assertNull(RawStore.head("")) }
    @Test fun address() { assertEquals("https://x/u/000/005/012.osc.gz", RawStore.address("https://x/u", 5012)); assertEquals("https://x/u/001/234/567.osc.gz", RawStore.address("https://x/u", 1_234_567)) }
    @Test fun latest() { assertEquals(5017L, RawStore.latest("# original OSM minutely replication sequence number 7439346\ntimestamp=2026-12-31T21\\:24\\:20Z\nsequenceNumber=5017\n")); assertThrows(java.io.IOException::class.java) { RawStore.latest("<html>") } }
    @Test fun many() { assertFalse(RawStore.tooMany(14, 13_000_000, 554_000_000)); assertTrue(RawStore.tooMany(100, 120_000_000, 554_000_000)); assertTrue(RawStore.tooMany(200, 1, 554_000_000)) }
}
