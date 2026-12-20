#include "iris/iris_mandala.h"

#include <new>
#include <string>

#include "mandala.hpp"

using namespace iris::mandala;

struct IrisMandala {
    Features features;
    std::string features_json, svg;
};

const char* iris_mandala_version(void) { return "0.1.0 (iris-mandala-features/1)"; }

IrisMandala* iris_mandala_from_image(const IrisMandalaImage* img, const IrisMandalaGeometry* g, int32_t petals, int32_t* err) {
    int rc = IRIS_MANDALA_ERR_ARGS;
    IrisMandala* m = nullptr;
    if (img && g) {
        try {
            m = new IrisMandala();
            Image im{img->data, img->width, img->height, img->row_stride, img->format};
            rc = extract_features(im, Geometry{g->center_x, g->center_y, g->iris_radius, g->pupil_radius}, petals, m->features);
            if (rc != IRIS_MANDALA_OK) { delete m; m = nullptr; }
        } catch (const std::exception&) { delete m; m = nullptr; rc = IRIS_MANDALA_ERR_ARGS; }
    }
    if (err) *err = rc;
    return m;
}

IrisMandala* iris_mandala_from_features(const char* json, int32_t* err) {
    IrisMandala* m = nullptr;
    int rc = IRIS_MANDALA_ERR_JSON;
    if (json) {
        try {
            m = new IrisMandala();
            if (features_from_json(json, m->features)) rc = IRIS_MANDALA_OK; else { delete m; m = nullptr; }
        } catch (const std::exception&) { delete m; m = nullptr; }
    }
    if (err) *err = rc;
    return m;
}

void iris_mandala_destroy(IrisMandala* m) { delete m; }

const char* iris_mandala_features_json(IrisMandala* m) {
    if (!m) return "";
    m->features_json = features_to_json(m->features);
    return m->features_json.c_str();
}

const char* iris_mandala_svg(IrisMandala* m, int32_t size) {
    if (!m) return "";
    m->svg = scene_to_svg(build_scene(m->features), size);
    return m->svg.c_str();
}

int32_t iris_mandala_render_rgba(IrisMandala* m, int32_t size, int32_t transparent, uint8_t* out) {
    if (!m || !out || size < 64 || size > 4096) return IRIS_MANDALA_ERR_ARGS;
    try { rasterize(build_scene(m->features), size, transparent != 0, out); } catch (const std::bad_alloc&) { return IRIS_MANDALA_ERR_ARGS; }
    return IRIS_MANDALA_OK;
}
