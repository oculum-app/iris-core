// JNI bridge for Kotlin: app.oculum.iris.IrisMandalaNative (see kotlin/app/oculum/iris/IrisMandala.kt).
// The mandala algorithm itself is the shared C++ core in packages/IrisMandala/Sources/CIrisMandala.
#include <jni.h>

#include <vector>

#include "iris_mandala.h"

namespace {
IrisMandala* M(jlong h) { return reinterpret_cast<IrisMandala*>(h); }
}  // namespace

extern "C" {

// Returns the handle (> 0) or a negative IRIS_MANDALA_ERR_* code.
JNIEXPORT jlong JNICALL Java_app_oculum_iris_IrisMandalaNative_nativeFromBuffer(
        JNIEnv* env, jobject, jobject buffer, jint width, jint height, jint rowStride, jint format,
        jdouble cx, jdouble cy, jdouble irisR, jdouble pupilR, jint petals) {
    auto* data = static_cast<const uint8_t*>(env->GetDirectBufferAddress(buffer));
    if (!data) return -IRIS_MANDALA_ERR_ARGS;
    IrisMandalaImage img{data, width, height, rowStride, format};
    IrisMandalaGeometry g{cx, cy, irisR, pupilR};
    int32_t err = 0;
    IrisMandala* m = iris_mandala_from_image(&img, &g, petals, &err);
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
