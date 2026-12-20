// Internal types of the mandala core. Pure C++17, no OpenCV.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace iris::mandala {

struct RGB {
    float r = 0, g = 0, b = 0;
    float luma() const { return 0.2126f * r + 0.7152f * g + 0.0722f * b; }
    float maxc() const { return std::max({r, g, b}); }
    float minc() const { return std::min({r, g, b}); }
    float warmth() const { return r - b; }
    float distance(const RGB& o) const {
        float dr = r - o.r, dg = g - o.g, db = b - o.b;
        return std::sqrt(dr * dr + dg * dg + db * db);
    }
};
inline float clamp01(float x) { return std::min(1.f, std::max(0.f, x)); }
inline RGB mix(const RGB& a, const RGB& b, float t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }
inline RGB scaled(const RGB& c, float k) { return {clamp01(c.r * k), clamp01(c.g * k), clamp01(c.b * k)}; }
inline RGB vivid(const RGB& c, float k) {
    float l = c.luma();
    return {clamp01(l + (c.r - l) * k), clamp01(l + (c.g - l) * k), clamp01(l + (c.b - l) * k)};
}
std::string hex(const RGB& c);

struct Image { const uint8_t* data; int w, h, stride, fmt; };
struct Geometry { double cx, cy, iris_r, pupil_r; };

struct Blob { float angle_deg = 0, rho = 0, width_deg = 0, height_rho = 0, strength = 0; RGB color; };
struct Fiber { float offset = 0, length = 0, strength = 0; };
struct Arc { float rho = 0, from_deg = 0, to_deg = 0, strength = 0; };

struct Features {
    int version = 1;
    int petals = 32;
    float pupil_ratio = 0.3f;
    RGB base, inner, outer, limbus;
    float collarette_rho = 0.35f;
    std::vector<float> band_edges;
    std::vector<std::vector<RGB>> petal_bands;   // [petal][band]
    std::vector<std::vector<Fiber>> fibers;      // [petal]
    std::vector<float> collarette_profile;       // 2 * petals
    std::vector<Blob> lacunae, spots;
    std::vector<Arc> rings;
};

// error codes = IRIS_MANDALA_ERR_* (0 = ok)
int extract_features(const Image& img, const Geometry& g, int petals, Features& out);

std::string features_to_json(const Features& f);
bool features_from_json(const std::string& text, Features& out);

struct Pt { double x, y; };
struct Prim {
    enum Kind { Polygon, Polyline, Circle } kind = Polygon;
    std::vector<Pt> pts;      // polygon / polyline
    Pt c{0, 0};               // circle
    double radius = 0;
    bool has_fill = false, has_stroke = false;
    RGB fill, stroke;         // polyline uses `stroke`
    double width = 0, opacity = 1;
};
struct Scene {
    bool has_bg = true;
    RGB bg;
    std::vector<Prim> prims;
};

struct Style {
    RGB background{0x0C / 255.f, 0x0A / 255.f, 0x1A / 255.f};
    RGB accent{0xC9 / 255.f, 0xB2 / 255.f, 0x7C / 255.f};
    RGB night{0x0C / 255.f, 0x0A / 255.f, 0x1A / 255.f};
    float vividness = 1.25f, contrast = 1.15f;
};

Scene build_scene(const Features& f, const Style& style = Style());
std::string scene_to_svg(const Scene& s, int size);
// RGBA8 straight alpha, size*size*4 bytes
void rasterize(const Scene& s, int size, bool transparent, uint8_t* out);

}  // namespace iris::mandala
