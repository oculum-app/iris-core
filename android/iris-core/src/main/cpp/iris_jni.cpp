// JNI bridge for Kotlin: app.oculum.iris.IrisNative (see kotlin/app/oculum/iris/IrisAnalyzer.kt).
// If you change the Kotlin package, rename the Java_app_oculum_iris_IrisNative_* symbols.
#include <jni.h>

#include <vector>

#include "iris/iris_passport.h"

namespace {

IrisSession* S(jlong h) { return reinterpret_cast<IrisSession*>(h); }

// landmarks: null or FloatArray of 10 (iris 5 x,y) or 42 (iris 10 + eyelid 32) values, image px
bool read_landmarks(JNIEnv* env, jfloatArray arr, IrisLandmarks& lm) {
    if (!arr) return false;
    jsize n = env->GetArrayLength(arr);
    if (n != 10 && n != 42) return false;
    std::vector<jfloat> v(n);
    env->GetFloatArrayRegion(arr, 0, n, v.data());
    lm = IrisLandmarks{};
    for (int i = 0; i < 5; ++i) { lm.iris_xy[i][0] = v[2 * i]; lm.iris_xy[i][1] = v[2 * i + 1]; }
    if (n == 42) {
        for (int i = 0; i < 16; ++i) { lm.eyelid_xy[i][0] = v[10 + 2 * i]; lm.eyelid_xy[i][1] = v[10 + 2 * i + 1]; }
        lm.eyelid_count = 16;
    }
    return true;
}

jfloatArray pack(JNIEnv* env, int rc, const IrisFrameResult& r) {
    // [rc, accepted, hints, iris_cx, iris_cy, iris_r, iris_diameter_px, sharpness, level]
    jfloat v[9] = {jfloat(rc), jfloat(r.accepted), jfloat(r.hints), r.iris_cx, r.iris_cy, r.iris_r,
                   r.iris_diameter_px, r.sharpness, jfloat(r.level)};
    jfloatArray out = env->NewFloatArray(9);
    env->SetFloatArrayRegion(out, 0, 9, v);
    return out;
}

}  // namespace

extern "C" {

JNIEXPORT jstring JNICALL Java_app_oculum_iris_IrisNative_nativeVersion(JNIEnv* env, jobject) {
    return env->NewStringUTF(iris_version());
}

JNIEXPORT jlong JNICALL Java_app_oculum_iris_IrisNative_nativeCreate(JNIEnv*, jobject) {
    return reinterpret_cast<jlong>(iris_session_create());
}

JNIEXPORT void JNICALL Java_app_oculum_iris_IrisNative_nativeDestroy(JNIEnv*, jobject, jlong h) {
    iris_session_destroy(S(h));
}

JNIEXPORT void JNICALL Java_app_oculum_iris_IrisNative_nativeReset(JNIEnv*, jobject, jlong h) {
    iris_session_reset(S(h));
}

// Pixels in a direct ByteBuffer (Bitmap.copyPixelsToBuffer / ImageProxy plane converted to RGBA).
JNIEXPORT jfloatArray JNICALL Java_app_oculum_iris_IrisNative_nativeAddFrameBuffer(
        JNIEnv* env, jobject, jlong h, jobject buffer, jint width, jint height, jint rowStride, jint format,
        jint eye, jfloatArray landmarks, jboolean mirrored) {
    IrisFrameResult r{};
    auto* data = static_cast<const uint8_t*>(env->GetDirectBufferAddress(buffer));
    if (!data) return pack(env, -2, r);
    IrisImage img{data, width, height, rowStride, format};
    IrisLandmarks lm;
    bool has = read_landmarks(env, landmarks, lm);
    int rc = iris_session_add_frame(S(h), &img, eye, has ? &lm : nullptr, mirrored ? 1 : 0, &r);
    return pack(env, rc, r);
}

// Pixels in a ByteArray (simplest, one extra copy).
JNIEXPORT jfloatArray JNICALL Java_app_oculum_iris_IrisNative_nativeAddFrameBytes(
        JNIEnv* env, jobject, jlong h, jbyteArray bytes, jint width, jint height, jint rowStride, jint format,
        jint eye, jfloatArray landmarks, jboolean mirrored) {
    IrisFrameResult r{};
    IrisLandmarks lm;
    bool has = read_landmarks(env, landmarks, lm);   // before the critical section (no JNI calls inside)
    auto* data = static_cast<uint8_t*>(env->GetPrimitiveArrayCritical(bytes, nullptr));
    if (!data) return pack(env, -2, r);
    IrisImage img{data, width, height, rowStride, format};
    int rc = iris_session_add_frame(S(h), &img, eye, has ? &lm : nullptr, mirrored ? 1 : 0, &r);
    env->ReleasePrimitiveArrayCritical(bytes, data, JNI_ABORT);
    return pack(env, rc, r);
}

JNIEXPORT jstring JNICALL Java_app_oculum_iris_IrisNative_nativeBuildPassport(JNIEnv* env, jobject, jlong h) {
    return env->NewStringUTF(iris_session_build_passport(S(h)));
}

JNIEXPORT jstring JNICALL Java_app_oculum_iris_IrisNative_nativeLastError(JNIEnv* env, jobject, jlong h) {
    return env->NewStringUTF(iris_last_error(S(h)));
}

}  // extern "C"
