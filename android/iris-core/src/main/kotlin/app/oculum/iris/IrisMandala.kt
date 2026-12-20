package app.oculum.iris

import android.graphics.Bitmap
import java.nio.ByteBuffer
import java.nio.ByteOrder

/** Kotlin side of the JNI bridge (src/main/cpp/iris_mandala_jni.cpp). */
internal object IrisMandalaNative {
    init { System.loadLibrary("iris_core_jni") }

    external fun nativeFromBuffer(buffer: ByteBuffer, width: Int, height: Int, rowStride: Int, format: Int,
                                  cx: Double, cy: Double, irisR: Double, pupilR: Double, petals: Int): Long
    external fun nativeFromFeatures(json: String): Long
    external fun nativeDestroy(handle: Long)
    external fun nativeFeaturesJson(handle: Long): String
    external fun nativeSvg(handle: Long, size: Int): String
    external fun nativeRenderRgba(handle: Long, size: Int, transparent: Boolean): ByteArray?
}

/** Where the iris is in the photo, in pixels (IrisAnalyzer's FrameResult gives irisCx/irisCy/irisR). */
data class MandalaGeometry(val centerX: Double, val centerY: Double, val irisRadius: Double, val pupilRadius: Double)

/** code: 1 bad arguments, 2 bad geometry, 3 iris too small (< 40 px), 4 unreadable features, 5 render failed. */
class MandalaException(val code: Int) : Exception("iris mandala error $code")

/**
 * A mandala made of one iris photo's own colours and features. Same C++ core and the same pixels as the iOS
 * Swift package `IrisMandala`.
 *
 *   IrisMandala.fromBitmap(photo, MandalaGeometry(cx, cy, irisR, pupilR)).use { m ->
 *       val stored = m.featuresJson          // ~8 KB, contains no pixels of the photo; keep it, drop the photo
 *       val bitmap = m.toBitmap(2048)        // share in stories
 *       val svg = m.svg(1024)
 *   }
 *   IrisMandala.fromFeatures(stored)          // later, without the photo
 *
 * Not thread-safe: use one object from one thread at a time. Close it when done.
 */
class IrisMandala private constructor(private var handle: Long) : AutoCloseable {

    companion object {
        /** petals: 8..96, 32 matches the reference look. */
        fun fromBitmap(bitmap: Bitmap, geometry: MandalaGeometry, petals: Int = 32): IrisMandala {
            val bmp = if (bitmap.config == Bitmap.Config.ARGB_8888) bitmap else bitmap.copy(Bitmap.Config.ARGB_8888, false)
            val buf = ByteBuffer.allocateDirect(bmp.byteCount).order(ByteOrder.nativeOrder())
            bmp.copyPixelsToBuffer(buf)   // ARGB_8888 is laid out in memory as R,G,B,A
            buf.rewind()
            return create(IrisMandalaNative.nativeFromBuffer(buf, bmp.width, bmp.height, bmp.rowBytes, FORMAT_RGBA,
                geometry.centerX, geometry.centerY, geometry.irisRadius, geometry.pupilRadius, petals))
        }

        fun fromFeatures(json: String): IrisMandala = create(IrisMandalaNative.nativeFromFeatures(json))

        private fun create(h: Long): IrisMandala {
            if (h <= 0) throw MandalaException((-h).toInt().coerceAtLeast(1))
            return IrisMandala(h)
        }

        private const val FORMAT_RGBA = 3
    }

    /** Compact JSON of the eye's features. Store this instead of the photo. */
    val featuresJson: String get() = IrisMandalaNative.nativeFeaturesJson(alive())

    /** Self-contained SVG, scales without loss. */
    fun svg(size: Int = 1024): String = IrisMandalaNative.nativeSvg(alive(), size)

    /** size × size ARGB_8888 bitmap (size 64..4096). Transparent background if [transparent]. */
    fun toBitmap(size: Int = 1024, transparent: Boolean = false): Bitmap {
        val rgba = IrisMandalaNative.nativeRenderRgba(alive(), size, transparent) ?: throw MandalaException(5)
        if (transparent) {   // Bitmap wants premultiplied alpha
            var i = 0
            while (i < rgba.size) {
                val a = rgba[i + 3].toInt() and 255
                if (a != 255) for (k in 0..2) rgba[i + k] = (((rgba[i + k].toInt() and 255) * a + 127) / 255).toByte()
                i += 4
            }
        }
        val bmp = Bitmap.createBitmap(size, size, Bitmap.Config.ARGB_8888)
        bmp.copyPixelsFromBuffer(ByteBuffer.wrap(rgba))
        return bmp
    }

    private fun alive(): Long { check(handle != 0L) { "IrisMandala is closed" }; return handle }

    override fun close() {
        if (handle != 0L) { IrisMandalaNative.nativeDestroy(handle); handle = 0 }
    }
}
