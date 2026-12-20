/*
 * iris_passport.h — C API of the on-device iris pipeline (iris-passport/1).
 *
 * Plain C so it can be called directly from Swift (bridging header / module map)
 * and from Kotlin through the thin JNI layer in android/iris_jni.cpp.
 *
 * Typical use (one analysis = one session):
 *     IrisSession* s = iris_session_create();
 *     for each camera frame of the RIGHT eye:
 *         IrisFrameResult r;
 *         iris_session_add_frame(s, &img, IRIS_EYE_RIGHT, &landmarks_or_NULL, 0, &r);
 *         // r.accepted == 0 -> show r.hints to the user ("closer", "less light", ...)
 *     ... the same for the LEFT eye ...
 *     const char* json = iris_session_build_passport(s);   // owned by the session
 *     send json to the server
 *     iris_session_destroy(s);
 *
 * Thread safety: one session must be used from one thread at a time.
 * Different sessions are independent.
 */
#ifndef IRIS_PASSPORT_H
#define IRIS_PASSPORT_H

#include <stdint.h>

#include "iris_mandala.h"

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32)
#define IRIS_API __declspec(dllexport)
#else
#define IRIS_API __attribute__((visibility("default")))
#endif

typedef enum {
    IRIS_FMT_BGR = 0,   /* 3 bytes per pixel, OpenCV default                       */
    IRIS_FMT_RGB = 1,
    IRIS_FMT_BGRA = 2,  /* iOS CVPixelBuffer kCVPixelFormatType_32BGRA             */
    IRIS_FMT_RGBA = 3,  /* Android Bitmap ARGB_8888 / ImageProxy RGBA_8888 output  */
    IRIS_FMT_GRAY = 4
} IrisPixelFormat;

typedef enum { IRIS_EYE_LEFT = 0, IRIS_EYE_RIGHT = 1 } IrisEye;

typedef struct {
    const uint8_t* data;
    int32_t width;
    int32_t height;
    int32_t row_stride;     /* bytes per row (>= width * bytes_per_pixel) */
    int32_t format;         /* IrisPixelFormat */
} IrisImage;

/*
 * Optional eye landmarks from MediaPipe Face Landmarker (run natively on the phone),
 * in PIXELS of the same image. iris[0] = centre (landmark 468 / 473),
 * iris[1..4] = contour (469..472 / 474..477). eyelid = 16 contour points
 * (see config: EYELID_LANDMARKS). Pass NULL for eye close-ups without a face.
 */
typedef struct {
    float iris_xy[5][2];
    float eyelid_xy[16][2];
    int32_t eyelid_count;   /* 0 if not available, else 16 */
} IrisLandmarks;

/* Frame-quality hints, bit flags (same strings as the Python prototype). */
enum {
    IRIS_HINT_CLOSER = 1 << 0,          /* "closer"          — iris too small     */
    IRIS_HINT_HOLD_STILL = 1 << 1,      /* "hold_still"      — blurred            */
    IRIS_HINT_LESS_LIGHT = 1 << 2,      /* "less_light"      — glare on the iris  */
    IRIS_HINT_OPEN_EYE_WIDER = 1 << 3,  /* "open_eye_wider"  — eyelids cover it   */
    IRIS_HINT_IRIS_NOT_FOUND = 1 << 4   /* "iris_not_found"                       */
};

typedef struct {
    int32_t accepted;           /* 1 = frame used, 0 = rejected                       */
    int32_t hints;              /* IRIS_HINT_* bit mask when rejected                 */
    float iris_cx, iris_cy, iris_r;   /* found iris circle in image pixels (for the UI overlay) */
    float iris_diameter_px;
    float sharpness;
    int32_t level;              /* 0 none, 1 color_only, 2 basic, 3 detailed          */
} IrisFrameResult;

typedef struct IrisSession IrisSession;

IRIS_API const char* iris_version(void);            /* e.g. "0.1.0 (iris-passport/1)" */

IRIS_API IrisSession* iris_session_create(void);
IRIS_API void iris_session_destroy(IrisSession* s);
IRIS_API void iris_session_reset(IrisSession* s);

/* mirrored = 1 for front-camera (selfie) frames: the image is flipped first.
 * landmarks may be NULL. out may be NULL. Returns 0 on success (accepted or not),
 * negative on error (see iris_last_error). */
IRIS_API int32_t iris_session_add_frame(IrisSession* s, const IrisImage* img, int32_t eye,
                                        const IrisLandmarks* landmarks, int32_t mirrored,
                                        IrisFrameResult* out);

/* Builds the passport JSON (UTF-8). The pointer stays valid until the next call on
 * this session or until it is destroyed. Never NULL. */
IRIS_API const char* iris_session_build_passport(IrisSession* s);

IRIS_API const char* iris_last_error(IrisSession* s);

/*
 * Mandala art from ONE photo of one eye (see iris_mandala.h for what to do with the result).
 * The iris is found by the same pipeline as iris_session_add_frame (landmarks may be NULL), no quality gate.
 * mirrored = 1 for front-camera frames (flipped first, so the mandala shows the real eye).
 * petals 8...96 (32 = reference look). Returns NULL and sets *err (IRIS_MANDALA_ERR_*) on failure; err may be NULL.
 * Free with iris_mandala_destroy(). Needs no session and can be called from any thread.
 */
IRIS_API IrisMandala* iris_mandala_from_photo(const IrisImage* img, int32_t eye, const IrisLandmarks* landmarks,
                                              int32_t mirrored, int32_t petals, int32_t* err);

#ifdef __cplusplus
}
#endif

#endif /* IRIS_PASSPORT_H */
