/*
 * iris_mandala.h — C API of the iris mandala generator (pure C++17 core, no OpenCV, no other dependencies).
 *
 * (From a photo, the easy way is iris_mandala_from_photo() in iris_passport.h: it finds the iris itself.)
 *
 * Photo + iris geometry  ->  features (compact JSON, no pixels of the photo)  ->  mandala (SVG or RGBA raster).
 * The same code runs on iOS (Swift package IrisCore) and Android (JNI, android/iris-core).
 *
 *     IrisMandalaImage img = { rgba, w, h, stride, IRIS_MANDALA_FMT_RGBA };
 *     IrisMandalaGeometry g = { cx, cy, iris_r, pupil_r };       // pixels of img
 *     int err = 0;
 *     IrisMandala* m = iris_mandala_from_image(&img, &g, 32, &err);   // err != 0 -> NULL
 *     const char* svg = iris_mandala_svg(m, 1024);                    // owned by m
 *     iris_mandala_render_rgba(m, 1024, buffer);                      // 1024*1024*4 bytes, straight alpha
 *     const char* features = iris_mandala_features_json(m);           // store this instead of the photo
 *     iris_mandala_destroy(m);
 *     IrisMandala* again = iris_mandala_from_features(features, &err);
 *
 * Angles: 0 = 12 o'clock, clockwise. Thread safety: one IrisMandala object per thread at a time.
 */
#ifndef IRIS_MANDALA_H
#define IRIS_MANDALA_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32)
#define IRIS_MANDALA_API __declspec(dllexport)
#else
#define IRIS_MANDALA_API __attribute__((visibility("default")))
#endif

/* same numeric values as IrisPixelFormat in iris_passport.h */
enum { IRIS_MANDALA_FMT_BGR = 0, IRIS_MANDALA_FMT_RGB = 1, IRIS_MANDALA_FMT_BGRA = 2, IRIS_MANDALA_FMT_RGBA = 3 };

enum {
    IRIS_MANDALA_OK = 0,
    IRIS_MANDALA_ERR_ARGS = 1,       /* NULL / unsupported format / petals out of 8...96 */
    IRIS_MANDALA_ERR_GEOMETRY = 2,   /* radii not usable                                   */
    IRIS_MANDALA_ERR_TOO_SMALL = 3,  /* iris radius < 40 px                                */
    IRIS_MANDALA_ERR_JSON = 4,       /* features JSON could not be read                    */
    IRIS_MANDALA_ERR_IRIS_NOT_FOUND = 5  /* iris_mandala_from_photo: no iris in the photo       */
};

typedef struct {
    const uint8_t* data;
    int32_t width, height;
    int32_t row_stride;   /* bytes per row */
    int32_t format;       /* IRIS_MANDALA_FMT_* */
} IrisMandalaImage;

typedef struct {
    double center_x, center_y;   /* image pixels */
    double iris_radius;
    double pupil_radius;
} IrisMandalaGeometry;

typedef struct IrisMandala IrisMandala;

IRIS_MANDALA_API const char* iris_mandala_version(void);

/* petals: 8...96, 32 matches the reference look. Returns NULL and sets *err on failure (err may be NULL). */
IRIS_MANDALA_API IrisMandala* iris_mandala_from_image(const IrisMandalaImage* img, const IrisMandalaGeometry* g,
                                                      int32_t petals, int32_t* err);
IRIS_MANDALA_API IrisMandala* iris_mandala_from_features(const char* features_json, int32_t* err);
IRIS_MANDALA_API void iris_mandala_destroy(IrisMandala* m);

/* Strings are UTF-8, owned by the object, valid until the next call of the same function or destroy. */
IRIS_MANDALA_API const char* iris_mandala_features_json(IrisMandala* m);
IRIS_MANDALA_API const char* iris_mandala_svg(IrisMandala* m, int32_t size);

/* Raster: size x size x 4 bytes, RGBA, non-premultiplied. Night background (opaque) unless transparent = 1.
 * Returns 0 on success. size 64...4096. Anti-aliased by 3x3 supersampling. */
IRIS_MANDALA_API int32_t iris_mandala_render_rgba(IrisMandala* m, int32_t size, int32_t transparent, uint8_t* out);

#ifdef __cplusplus
}
#endif

#endif /* IRIS_MANDALA_H */
