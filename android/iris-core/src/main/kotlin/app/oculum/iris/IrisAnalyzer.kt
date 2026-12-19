package app.oculum.iris

import android.graphics.Bitmap
import java.nio.ByteBuffer
import java.nio.ByteOrder

/** Kotlin side of the JNI bridge (src/main/cpp/iris_jni.cpp). */
internal object IrisNative {
    init { System.loadLibrary("iris_core_jni") }

    external fun nativeVersion(): String
    external fun nativeCreate(): Long
    external fun nativeDestroy(handle: Long)
    external fun nativeReset(handle: Long)
    external fun nativeAddFrameBuffer(handle: Long, buffer: ByteBuffer, width: Int, height: Int, rowStride: Int,
                                      format: Int, eye: Int, landmarks: FloatArray?, mirrored: Boolean): FloatArray
    external fun nativeAddFrameBytes(handle: Long, bytes: ByteArray, width: Int, height: Int, rowStride: Int,
                                     format: Int, eye: Int, landmarks: FloatArray?, mirrored: Boolean): FloatArray
    external fun nativeBuildPassport(handle: Long): String
    external fun nativeLastError(handle: Long): String
}

enum class Eye(val code: Int) { LEFT(0), RIGHT(1) }

data class FrameResult(
    val accepted: Boolean,
    val hints: Set<String>,          // "closer", "hold_still", "less_light", "open_eye_wider", "iris_not_found"
    val irisCx: Float, val irisCy: Float, val irisR: Float,   // for the green circle overlay
    val irisDiameterPx: Float,
    val sharpness: Float,
    val level: Int,                  // 0 none, 1 color_only, 2 basic, 3 detailed
)

/**
 * One analysis session (both eyes, several frames each). Not thread-safe: call it from one
 * worker thread (e.g. the CameraX analyzer executor). Close it when done.
 *
 *   IrisAnalyzer().use { a ->
 *       a.addFrame(bitmap, Eye.RIGHT, landmarks = mediapipeIrisAndEyelid)
 *       val json = a.buildPassport()
 *   }
 */
class IrisAnalyzer : AutoCloseable {
    private var handle: Long = IrisNative.nativeCreate()

    /** landmarks: null, or 10 floats (iris centre + 4 contour points, px) or 42 floats (+16 eyelid points). */
    fun addFrame(bitmap: Bitmap, eye: Eye, landmarks: FloatArray? = null, mirrored: Boolean = false): FrameResult {
        val bmp = if (bitmap.config == Bitmap.Config.ARGB_8888) bitmap else bitmap.copy(Bitmap.Config.ARGB_8888, false)
        val buf = ByteBuffer.allocateDirect(bmp.byteCount).order(ByteOrder.nativeOrder())
        bmp.copyPixelsToBuffer(buf)   // ARGB_8888 is laid out in memory as R,G,B,A
        buf.rewind()
        val r = IrisNative.nativeAddFrameBuffer(handle, buf, bmp.width, bmp.height, bmp.rowBytes,
                                                FORMAT_RGBA, eye.code, landmarks, mirrored)
        return unpack(r)
    }

    fun addFrame(rgba: ByteArray, width: Int, height: Int, rowStride: Int, eye: Eye,
                 landmarks: FloatArray? = null, mirrored: Boolean = false): FrameResult =
        unpack(IrisNative.nativeAddFrameBytes(handle, rgba, width, height, rowStride, FORMAT_RGBA,
                                              eye.code, landmarks, mirrored))

    fun buildPassport(): String = IrisNative.nativeBuildPassport(handle)
    fun reset() = IrisNative.nativeReset(handle)

    override fun close() {
        if (handle != 0L) { IrisNative.nativeDestroy(handle); handle = 0L }
    }

    private fun unpack(r: FloatArray): FrameResult {
        if (r[0] < 0) throw IllegalStateException("iris_core: " + IrisNative.nativeLastError(handle))
        val bits = r[2].toInt()
        val names = listOf("closer", "hold_still", "less_light", "open_eye_wider", "iris_not_found")
        return FrameResult(r[1] > 0.5f, names.filterIndexed { i, _ -> bits and (1 shl i) != 0 }.toSet(),
                           r[3], r[4], r[5], r[6], r[7], r[8].toInt())
    }

    companion object {
        const val FORMAT_RGBA = 3
        val version: String get() = IrisNative.nativeVersion()

        /**
         * Builds the 42-float landmark array from MediaPipe FaceLandmarker output
         * (normalized 0..1 coordinates), e.g.
         *   val face = result.faceLandmarks()[0]
         *   IrisAnalyzer.landmarksFrom({ face[it].x() }, { face[it].y() }, Eye.RIGHT, w, h)
         */
        fun landmarksFrom(x: (Int) -> Float, y: (Int) -> Float, eye: Eye, width: Int, height: Int): FloatArray {
            val iris = if (eye == Eye.RIGHT) listOf(468, 469, 470, 471, 472) else listOf(473, 474, 475, 476, 477)
            val lid = if (eye == Eye.RIGHT)
                listOf(33, 246, 161, 160, 159, 158, 157, 173, 133, 155, 154, 153, 145, 144, 163, 7)
            else listOf(263, 466, 388, 387, 386, 385, 384, 398, 362, 382, 381, 380, 374, 373, 390, 249)
            return (iris + lid).flatMap { listOf(x(it) * width, y(it) * height) }.toFloatArray()
        }
    }
}
