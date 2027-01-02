package app.viaro

import android.Manifest
import android.content.ContentUris
import android.content.pm.PackageManager
import android.media.ExifInterface
import android.net.Uri
import android.os.Build
import android.provider.ContactsContract.CommonDataKinds.StructuredPostal
import android.provider.MediaStore
import android.util.Log
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.asCoroutineDispatcher
import kotlinx.coroutines.cancelAndJoin
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.launch
import java.io.File
import java.util.concurrent.Executors

/** Somebody from the address book at the place of the address. */
data class Person(/** its entry in the address book */ val row: Long, val name: String, val address: String, val lat: Double, val lon: Double, val about: Boolean)
data class Photo(val id: Long, val time: Long, val lat: Double, val lon: Double) { val uri: Uri get() = ContentUris.withAppendedId(MediaStore.Images.Media.EXTERNAL_CONTENT_URI, id) }

/**
 * Contacts and photos on the map, both off until the user wants them. Everything is worked out on the phone and nothing is sent anywhere.
 * Found positions are kept, so that the next time is quick: photos by their number, addresses only as a checksum.
 */
class Layers(private val app: ViaroApp) {
    private val work = CoroutineScope(SupervisorJob() + Executors.newFixedThreadPool(2) { r -> Thread(r, "layers").apply { priority = Thread.MIN_PRIORITY } }.asCoroutineDispatcher())
    private val _people = MutableStateFlow<List<Person>>(emptyList()); val people: StateFlow<List<Person>> = _people
    private val _photos = MutableStateFlow<List<Photo>>(emptyList()); val photos: StateFlow<List<Photo>> = _photos
    /** Addresses found, and how many there are; null while nothing is known. */
    val found = MutableStateFlow<Pair<Int, Int>?>(null)
    /** Percent of the photos looked at, null when done. */
    val looking = MutableStateFlow<Int?>(null)
    private var one: Job? = null; private var two: Job? = null

    private fun has(p: String) = app.checkSelfPermission(p) == PackageManager.PERMISSION_GRANTED
    val mayPeople get() = has(Manifest.permission.READ_CONTACTS)
    val mayPhotos get() = (if (Build.VERSION.SDK_INT >= 33) has(Manifest.permission.READ_MEDIA_IMAGES) || Build.VERSION.SDK_INT >= 34 && has(Manifest.permission.READ_MEDIA_VISUAL_USER_SELECTED) else has(Manifest.permission.READ_EXTERNAL_STORAGE)) && (Build.VERSION.SDK_INT < 29 || has(Manifest.permission.ACCESS_MEDIA_LOCATION))
    val askPhotos: Array<String> get() = listOfNotNull(if (Build.VERSION.SDK_INT >= 33) Manifest.permission.READ_MEDIA_IMAGES else Manifest.permission.READ_EXTERNAL_STORAGE, if (Build.VERSION.SDK_INT >= 34) Manifest.permission.READ_MEDIA_VISUAL_USER_SELECTED else null, if (Build.VERSION.SDK_INT >= 29) Manifest.permission.ACCESS_MEDIA_LOCATION else null).toTypedArray()

    /** Looks again; what is known already comes at once. Switched off: forgets everything. */
    @Synchronized fun refresh() {
        val a = one; val b = two
        one = work.launch { a?.cancelAndJoin(); if (app.settings.showPeople && mayPeople) try { people(this) } catch (e: SecurityException) { _people.value = emptyList() } else { _people.value = emptyList(); found.value = null; if (!app.settings.showPeople) File(app.filesDir, "people.pos").delete() } }
        two = work.launch { b?.cancelAndJoin(); if (app.settings.showPhotos && mayPhotos) try { photos(this) } catch (e: SecurityException) { _photos.value = emptyList(); looking.value = null } else { _photos.value = emptyList(); looking.value = null; if (!app.settings.showPhotos) File(app.filesDir, "photos.pos").delete() } }
    }

    /** A small picture; null when it is gone. */
    fun small(p: Photo, size: Int): android.graphics.Bitmap? = try { if (Build.VERSION.SDK_INT >= 29) app.contentResolver.loadThumbnail(p.uri, android.util.Size(size, size), null) else @Suppress("DEPRECATION") MediaStore.Images.Thumbnails.getThumbnail(app.contentResolver, p.id, MediaStore.Images.Thumbnails.MINI_KIND, null) } catch (_: Exception) { null }

    private fun save(name: String, lines: Sequence<String>) = try { val t = File(app.filesDir, "$name.new"); t.bufferedWriter().use { w -> lines.forEach { w.write(it); w.write("\n") } }; t.renameTo(File(app.filesDir, name)) } catch (e: java.io.IOException) { Log.w("viaro", "$name: ${e.message}"); false }
    private fun load(name: String) = try { File(app.filesDir, name).readLines().map { it.split(' ') } } catch (_: java.io.IOException) { emptyList() }

    // ---- contacts ----
    private fun near() = app.locator.fix.value?.let { it.lat to it.lon } ?: app.getSharedPreferences("camera", 0).let { it.getFloat("lat", 46.9f).toDouble() to it.getFloat("lon", 8.2f).toDouble() }
    /** Where an address is on the maps of the phone, or null. Not for the main thread. */
    fun locate(address: String, near: Pair<Double, Double> = near()): Place? = Addresses.spot(address)?.let { Place("", it.first, it.second) } ?: Addresses.locate(address) { app.regions.search(it, near.first, near.second, 8) }
    /** What to write into the address book for a place, parts as in [Contacts.HOME]: its address, or the nearest house, or the position. Not for the main thread. */
    fun write(p: Place): List<String> { fun line(street: String, code: String, town: String) = listOf(street, "", code, town.substringAfterLast(", "), "", "")
        val map = app.regions.at(p.lat, p.lon)?.takeIf { Engine.detailed(it.handle, p.lat, p.lon) } ?: return line(listOf(p.name, p.city).filter { it.isNotEmpty() }.joinToString(", "), "", "")
        val house = Engine.address(map.handle, p.lat, p.lon, 60.0)?.let { b -> val o = org.json.JSONObject(String(b)); Place.of(o, Land.of(map.source.url).numberFirst) to o.optString("extra") }
        if (p.cls == "street" && p.name.any { it.isDigit() } && (p.about || house == null || house.first.name != p.name)) return line(p.name, "", p.city)  // asked for like this; the nearest house may be another one
        if (house != null) return line(house.first.name, house.second, house.first.city)
        val town = Place.answers(Engine.nearest(map.handle, "city,town,village".toByteArray(), p.lat, p.lon, 1)).firstOrNull { it.metres < 15_000 }?.name.orEmpty()
        return line("%.6f, %.6f".format(java.util.Locale.ROOT, p.lat, p.lon), "", town) }
    private fun people(job: CoroutineScope) {
        val maps = app.regions.all.value; if (maps.isEmpty()) return
        val stamp = maps.fold(7L) { a, m -> a * 31 + m.stamp }.toString()  // with other maps what was missing may be found
        val known = HashMap<String, List<String>>(); for (l in load("people.pos")) if (l.size >= 2) known[l[0]] = l
        val all = ArrayList<Triple<Long, String, String>>()
        app.contentResolver.query(StructuredPostal.CONTENT_URI, arrayOf(StructuredPostal.DISPLAY_NAME, StructuredPostal.FORMATTED_ADDRESS, StructuredPostal._ID), null, null, null)?.use { c -> while (c.moveToNext()) { val a = c.getString(1)?.trim().orEmpty(); if (a.isNotEmpty()) all += Triple(c.getLong(2), c.getString(0) ?: "", a) } }
        val todo = all.distinctBy { it.second to Addresses.fold(it.third) }; val sha = java.security.MessageDigest.getInstance("SHA-256"); val out = ArrayList<Person>(); val used = HashMap<String, List<String>>(); var shown = 0L
        fun show() { _people.value = ArrayList(out); found.value = out.size to todo.size; shown = System.currentTimeMillis() }
        val near = near()
        try {
            // Those known already first.
            fun key(a: String) = sha.digest(Addresses.fold(a).toByteArray()).take(12).joinToString("") { "%02x".format(it) }
            fun ready(l: List<String>?) = l != null && l[1] == stamp
            val (old, new) = todo.map { it to key(it.third) }.partition { ready(known[it.second]) }
            for ((x, k) in old + new) { val (row, name, address) = x; job.ensureActive()
                var l = used[k] ?: known[k]?.takeIf { ready(it) }
                if (l == null) { val p = locate(address, near); l = if (p == null) listOf(k, stamp) else listOf(k, stamp, p.lat.toString(), p.lon.toString(), if (p.about) "1" else "0") }
                used[k] = l; if (l.size > 4) out += Person(row, name, Addresses.oneLine(address), l[2].toDouble(), l[3].toDouble(), l[4] == "1")
                if (System.currentTimeMillis() - shown > 1500 && out.size > _people.value.size) show() }
            show()
        } finally { save("people.pos", (if (job.coroutineContext[Job]?.isActive == true) used else known + used).values.asSequence().map { it.joinToString(" ") }) }
    }

    // ---- photos ----
    private fun photos(job: CoroutineScope) {
        val known = HashMap<Long, List<String>>(); for (l in load("photos.pos")) if (l.size >= 2) l[0].toLongOrNull()?.let { known[it] = l }
        val all = ArrayList<LongArray>(); val used = HashMap<Long, List<String>>(); val out = ArrayList<Photo>(); val media = MediaStore.Images.Media.EXTERNAL_CONTENT_URI
        @Suppress("InlinedApi") val taken = MediaStore.Images.Media.DATE_TAKEN
        app.contentResolver.query(media, arrayOf(MediaStore.Images.Media._ID, MediaStore.Images.Media.DATE_MODIFIED, taken), null, null, "${MediaStore.Images.Media.DATE_MODIFIED} DESC")?.use { c -> while (c.moveToNext()) all += longArrayOf(c.getLong(0), c.getLong(1), c.getLong(2).takeIf { it > 0 } ?: (c.getLong(1) * 1000)) }
        fun ready(x: LongArray) = known[x[0]]?.takeIf { it[1] == x[1].toString() }
        fun add(x: LongArray, l: List<String>) { used[x[0]] = l; if (l.size > 3) out += Photo(x[0], x[2], l[2].toDouble(), l[3].toDouble()) }
        val new = ArrayList<LongArray>(); for (x in all) { val l = ready(x); if (l != null) add(x, l) else new += x }
        var shown = System.currentTimeMillis(); _photos.value = ArrayList(out)
        try {
            val at = FloatArray(2)
            new.forEachIndexed { i, x -> job.ensureActive()
                val here = try { val u = ContentUris.withAppendedId(media, x[0]); app.contentResolver.openFileDescriptor(if (Build.VERSION.SDK_INT >= 29) MediaStore.setRequireOriginal(u) else u, "r")?.use { @Suppress("DEPRECATION") ExifInterface(it.fileDescriptor).getLatLong(at) } == true && (at[0] != 0f || at[1] != 0f) && at[0] in -85f..85f && at[1] in -180f..180f } catch (e: SecurityException) { throw e } catch (e: Exception) { false }
                add(x, if (here) listOf("${x[0]}", "${x[1]}", "${at[0]}", "${at[1]}") else listOf("${x[0]}", "${x[1]}"))
                if (System.currentTimeMillis() - shown > 2000) { shown = System.currentTimeMillis(); looking.value = (i + 1) * 100 / new.size; if (out.size > _photos.value.size) _photos.value = ArrayList(out) } }
            _photos.value = ArrayList(out); looking.value = null
        } finally { if (new.isNotEmpty() || used.size != known.size) save("photos.pos", (if (job.coroutineContext[Job]?.isActive == true) used else known + used).values.asSequence().map { it.joinToString(" ") }) }
    }
}
