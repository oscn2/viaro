package app.viaro

import android.content.Context
import java.io.File

/** What the previous Viaro (based on Organic Maps, same app id) left in this app's own storage. */
object OldApp {
    /** Its saved places. The files are only read, never changed. */
    fun places(c: Context): List<File> = File(c.filesDir, "bookmarks").listFiles { f -> f.isFile && f.name.endsWith(".kml", true) }?.sorted() ?: emptyList()

    /** Its downloaded maps, which this app cannot use: <storage>/<date>/<country>.mwm, also half-loaded ones. */
    fun maps(c: Context): List<File> = (c.getExternalFilesDirs(null).filterNotNull() + c.filesDir)
        .flatMap { root -> root.listFiles { d -> d.isDirectory && Regex("\\d{6}").matches(d.name) }?.toList() ?: emptyList() }
        .flatMap { d -> d.listFiles { f -> f.isFile && f.name.contains(".mwm") }?.toList() ?: emptyList() }

    fun deleteMaps(c: Context) = maps(c).forEach { f -> val d = f.parentFile; f.delete(); d?.delete() }  // a folder only goes when it is empty
}
