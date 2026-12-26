package app.viaro

import android.content.res.AssetManager
import okhttp3.Dispatcher
import okhttp3.Interceptor
import okhttp3.MediaType.Companion.toMediaType
import okhttp3.OkHttpClient
import okhttp3.Protocol
import okhttp3.Response
import okhttp3.ResponseBody.Companion.toResponseBody
import java.io.IOException

/**
 * Answers MapLibre's requests from the engine and the app's assets. There is no server and no open port:
 * the interceptor replies before any network code runs, and other addresses are refused.
 */
class MapSource(private val assets: AssetManager, private val regions: Regions) : Interceptor {
    private val binary = "application/x-protobuf".toMediaType()

    fun client(): OkHttpClient = OkHttpClient.Builder()
        .dispatcher(Dispatcher().apply { maxRequests = 32; maxRequestsPerHost = 32 })
        .addInterceptor(this).build()

    override fun intercept(chain: Interceptor.Chain): Response {
        val url = chain.request().url
        if (url.host != HOST) throw IOException("offline map: ${url.host} refused")
        val p = url.pathSegments
        val data: ByteArray? = when (p.firstOrNull()) {
            "tile" -> regions.all.value.let { l -> if (l.isEmpty()) null else Engine.tile(0, handles(l), p[2].toInt(), p[3].toInt(), p[4].toInt()) }
            "world" -> if (regions.world == 0L) null else Engine.tile(regions.world, handles(regions.all.value), p[2].toInt(), p[3].toInt(), p[4].toInt())
            "font" -> try { assets.open("fonts/${p[1]}/${p[2]}").use { it.readBytes() } } catch (_: IOException) { ByteArray(0) }
            else -> null
        }
        return Response.Builder().request(chain.request()).protocol(Protocol.HTTP_1_1)
            .code(if (data == null) 204 else 200).message("OK").header("Cache-Control", "no-store")
            .body((data ?: ByteArray(0)).toResponseBody(binary)).build()
    }

    private fun handles(l: List<Regions.Open>) = LongArray(l.size) { l[it].handle }

    companion object { const val HOST = "map.viaro.invalid" }
}
