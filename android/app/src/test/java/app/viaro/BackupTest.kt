package app.viaro

import org.junit.Assert.*
import org.junit.Test
import java.io.ByteArrayOutputStream
import java.io.IOException
import java.util.zip.ZipEntry
import java.util.zip.ZipOutputStream

class BackupTest {
    private fun zip(vararg names: String) = ByteArrayOutputStream().also { o -> ZipOutputStream(o).use { z -> for (n in names) { z.putNextEntry(ZipEntry(n)); z.write(n.toByteArray()); z.closeEntry() } } }.toByteArray()
    private fun <T> dir(f: (java.io.File) -> T): T { val d = java.nio.file.Files.createTempDirectory("backup").toFile(); try { return f(d) } finally { d.deleteRecursively() } }
    /** A file from somewhere else must not put anything outside its own places. */
    @Test fun onlyOwnNames() = dir { d -> val inner = java.io.File(d, "a"); inner.mkdirs()
        Backup.unpack(zip("viaro.json", "trips/1767225600000.log", "flags/12.m4a", "../evil", "/evil", "trips/../../evil", "trips/x.log", "regions/malta.viaro", "shared_prefs/osm.xml").inputStream(), inner)
        assertEquals(setOf("a/viaro.json", "a/trips/1767225600000.log", "a/flags/12.m4a"), d.walk().filter { it.isFile }.map { it.relativeTo(d).path }.toSet()) }
    @Test fun noZip() { dir { d -> assertThrows(IOException::class.java) { Backup.unpack("<html>".byteInputStream(), d) } } }
    @Test fun cut() { dir { d -> val z = zip("viaro.json", "bookmarks.json"); assertThrows(IOException::class.java) { Backup.unpack(z.copyOf(45).inputStream(), d) } } }
}
