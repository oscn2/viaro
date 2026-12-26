package app.viaro

import android.content.Context
import android.util.Log
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import java.io.File

data class RegionSource(val id: String, val nameRes: Int, val url: String)

/** Where files are and which region is open. [current] changes only after a complete file is in place. */
class Regions(context: Context) {
    data class Open(val handle: Long, val stamp: Long)

    val dir = File(context.filesDir, "regions").apply { mkdirs() }
    private val _current = MutableStateFlow<Open?>(null)
    val current: StateFlow<Open?> = _current
    @Volatile var problem: String? = null; private set

    fun file(id: String) = File(dir, "$id.viaro")

    /** Opens the region, or its newer version. Cheap when nothing changed. Not for the main thread. */
    @Synchronized fun refresh(id: String) {
        val f = file(id); val old = _current.value
        if (!f.exists()) return
        val stamp = f.lastModified()
        if (old?.stamp == stamp) return
        try {
            _current.value = Open(Engine.open(f.path), stamp); problem = null
            old?.let { Engine.close(it.handle) }
        } catch (e: Exception) {
            Log.e("viaro", "region $id cannot be opened", e); problem = e.message
            File(dir, "$id.damaged").let { d -> d.delete(); f.renameTo(d) }  // offer a new download, do not fail again
        }
    }

    companion object {
        val SWITZERLAND = RegionSource("switzerland", R.string.switzerland, "https://download.geofabrik.de/europe/switzerland-latest.osm.pbf")
    }
}
