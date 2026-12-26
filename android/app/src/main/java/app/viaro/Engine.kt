package app.viaro

import java.io.IOException

/** The C++ engine. Every call is thread-safe and reports problems as [IOException]. */
object Engine {
    init { System.loadLibrary("viaro_jni") }
    @Throws(IOException::class) external fun open(path: String): Long
    external fun close(handle: Long)
    @Throws(IOException::class) external fun tile(handle: Long, z: Int, x: Int, y: Int): ByteArray?
    /** Blocks until done; false when cancelled. */
    @Throws(IOException::class) external fun importRegion(input: String, output: String, temp: String, threads: Int): Boolean
    external fun importPercent(): Int
    external fun cancelImport()
}
