package app.viaro

import android.app.Application
import org.maplibre.android.MapLibre
import org.maplibre.android.RenderingEngine
import org.maplibre.android.WellKnownTileServer
import org.maplibre.android.module.http.HttpRequestUtil
import kotlin.concurrent.thread

class ViaroApp : Application() {
    lateinit var health: Health; private set
    lateinit var regions: Regions; private set
    val settings by lazy { Settings(this) }
    val bookmarks by lazy { Bookmarks(this) }
    val locator by lazy { Locator(this) }
    val voice by lazy { Voice(this, settings) }
    val traffic by lazy { Traffic(this, settings, regions) }
    lateinit var relief: Relief; private set
    val trips by lazy { TripLog(this, settings) }
    val tours by lazy { Tours(this) }
    val flags by lazy { Flags(this, settings) }
    val edits by lazy { Edits(this, settings) }
    val layers by lazy { Layers(this) }
    val raw by lazy { RawStore(this) }
    val memo by lazy { Memo(this) }
    val session by lazy { Session(this) }

    override fun onCreate() {
        super.onCreate()
        health = Health(this); health.install()
        regions = Regions(this)
        if (getProcessNameCompat().endsWith(":import")) return  // the import process needs no map
        Services.open(this)
        relief = Relief(this, settings, regions); if (!health.safeMode) relief.run()
        // MapLibre's own store of map pieces: ours are on the phone already, and when it is full it holds everything up.
        for (x in listOf("", "-journal", "-wal", "-shm")) java.io.File(filesDir, "mbgl-offline.db$x").delete()
        if (health.safeMode) MapLibre.getInstance(this, null, WellKnownTileServer.MapLibre, RenderingEngine.Type.OPENGL)
        else MapLibre.getInstance(this, null, WellKnownTileServer.MapLibre)
        MapLibre.setConnected(true)  // tiles are local: never wait for a network
        val source = MapSource(assets, regions, relief); HttpRequestUtil.setOkHttpClient(source.client()); HttpRequestUtil.setLogEnabled(false); thread(name = "fonts") { source.warm() }
        thread(name = "startup") { if (!health.safeMode) regions.refresh(); health.collectSystemReports() }
    }

    private fun getProcessNameCompat(): String =
        if (android.os.Build.VERSION.SDK_INT >= 28) getProcessName()
        else try { java.io.File("/proc/self/cmdline").readText().trimEnd('\u0000') } catch (_: Exception) { packageName }
}
