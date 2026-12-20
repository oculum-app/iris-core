// JNI bridge for Kotlin: app.oculum.iris.IrisMandalaNative (see kotlin/app/oculum/iris/IrisMandala.kt).
// The mandala algorithm itself is the shared C++ core in core/mandala.
#include <jni.h>

#include <vector>

#include "iris/iris_passport.h"

namespace {
IrisMandala* M(jlong h) { return reinterpret_cast<IrisMandala*>(h); }

// landmarks: null or FloatArray of 10 (iris 5 x,y) or 42 (iris 10 + eyelid 32) values, image px (as for IrisAnalyzer)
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
}  // namespace

extern "C" {

// Returns the handle (> 0) or a negative IRIS_MANDALA_ERR_* code.
JNIEXPORT jlong JNICALL Java_app_oculum_iris_IrisMandalaNative_nativeFromPhoto(
        JNIEnv* env, jobject, jobject buffer, jint width, jint height, jint rowStride, jint format, jint eye,
        jfloatArray landmarks, jboolean mirrored, jint petals) {
    auto* data = static_cast<const uint8_t*>(env->GetDirectBufferAddress(buffer));
    if (!data) return -IRIS_MANDALA_ERR_ARGS;
    IrisImage img{data, width, height, rowStride, format};
    IrisLandmarks lm;
    bool has = read_landmarks(env, landmarks, lm);
    int32_t err = 0;
    IrisMandala* m = iris_mandala_from_photo(&img, eye, has ? &lm : nullptr, mirrored ? 1 : 0, petals, &err);
    return m ? reinterpret_cast<jlong>(m) : -static_cast<jlong>(err ? err : IRIS_MANDALA_ERR_ARGS);
}

JNIEXPORT jlong JNICALL Java_app_oculum_iris_IrisMandalaNative_nativeFromFeatures(JNIEnv* env, jobject, jstring json) {
    if (!json) return -IRIS_MANDALA_ERR_JSON;
    const char* s = env->GetStringUTFChars(json, nullptr);
    if (!s) return -IRIS_MANDALA_ERR_JSON;
    int32_t err = 0;
    IrisMandala* m = iris_mandala_from_features(s, &err);
    env->ReleaseStringUTFChars(json, s);
    return m ? reinterpret_cast<jlong>(m) : -static_cast<jlong>(err ? err : IRIS_MANDALA_ERR_JSON);
}

JNIEXPORT void JNICALL Java_app_oculum_iris_IrisMandalaNative_nativeDestroy(JNIEnv*, jobject, jlong h) {
    iris_mandala_destroy(M(h));
}

JNIEXPORT jstring JNICALL Java_app_oculum_iris_IrisMandalaNative_nativeFeaturesJson(JNIEnv* env, jobject, jlong h) {
    return env->NewStringUTF(iris_mandala_features_json(M(h)));
}

JNIEXPORT jstring JNICALL Java_app_oculum_iris_IrisMandalaNative_nativeSvg(JNIEnv* env, jobject, jlong h, jint size) {
    return env->NewStringUTF(iris_mandala_svg(M(h), size));
}

// size*size*4 bytes RGBA (straight alpha) or null on error
JNIEXPORT jbyteArray JNICALL Java_app_oculum_iris_IrisMandalaNative_nativeRenderRgba(
        JNIEnv* env, jobject, jlong h, jint size, jboolean transparent) {
    if (size < 64 || size > 4096) return nullptr;
    std::vector<uint8_t> px(static_cast<size_t>(size) * size * 4);
    if (iris_mandala_render_rgba(M(h), size, transparent ? 1 : 0, px.data()) != 0) return nullptr;
    jbyteArray out = env->NewByteArray(static_cast<jsize>(px.size()));
    if (!out) return nullptr;
    env->SetByteArrayRegion(out, 0, static_cast<jsize>(px.size()), reinterpret_cast<const jbyte*>(px.data()));
    return out;
}

}  // extern "C"
