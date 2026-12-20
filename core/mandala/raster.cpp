// Small anti-aliased rasteriser for the mandala scene: 3x3 sub-pixel coverage, even-odd fill, strokes as
// unions of quads and round joins. Same pixels on iOS and Android; no dependencies.
#include <cstring>

#include "mandala.hpp"

namespace iris::mandala {

namespace {

constexpr int SS = 3;

struct Mask {
    int x0, y0, w, h;
    std::vector<uint16_t> bits;
    Mask(int ax0, int ay0, int aw, int ah) : x0(ax0), y0(ay0), w(aw), h(ah), bits(size_t(aw) * ah, 0) {}
};

struct Canvas {
    int size;
    std::vector<float> px;   // premultiplied RGBA
    explicit Canvas(int s) : size(s), px(size_t(s) * s * 4, 0.f) {}
};

int popcount9(uint16_t v) { int n = 0; while (v) { n += v & 1; v >>= 1; } return n; }

// even-odd fill of a polygon (pixel coordinates) into the mask (union)
void fill_polygon(Mask& m, const std::vector<Pt>& p) {
    if (p.size() < 3) return;
    double min_y = 1e30, max_y = -1e30;
    for (const Pt& q : p) { min_y = std::min(min_y, q.y); max_y = std::max(max_y, q.y); }
    int sy0 = std::max(int(std::floor(min_y * SS)) - 1, m.y0 * SS), sy1 = std::min(int(std::ceil(max_y * SS)) + 1, (m.y0 + m.h) * SS - 1);
    std::vector<double> xs;
    for (int sy = sy0; sy <= sy1; ++sy) {
        double y = (sy + 0.5) / SS;
        xs.clear();
        for (size_t i = 0, n = p.size(); i < n; ++i) {
            const Pt& a = p[i];
            const Pt& b = p[(i + 1) % n];
            if ((a.y <= y && b.y > y) || (b.y <= y && a.y > y)) xs.push_back(a.x + (y - a.y) / (b.y - a.y) * (b.x - a.x));
        }
        std::sort(xs.begin(), xs.end());
        int py = sy / SS - 0;
        if (sy < 0) continue;
        int sub_row = sy % SS;
        for (size_t k = 0; k + 1 < xs.size(); k += 2) {
            int kx0 = int(std::ceil(xs[k] * SS - 0.5)), kx1 = int(std::floor(xs[k + 1] * SS - 0.5));
            kx0 = std::max(kx0, m.x0 * SS);
            kx1 = std::min(kx1, (m.x0 + m.w) * SS - 1);
            for (int kx = kx0; kx <= kx1; ++kx) {
                int pxx = kx / SS - m.x0, pyy = py - m.y0;
                m.bits[size_t(pyy) * m.w + pxx] |= uint16_t(1u << (sub_row * SS + kx % SS));
            }
        }
    }
}

std::vector<Pt> disc(Pt c, double r) {
    int n = std::max(8, std::min(48, int(r * 6)));
    std::vector<Pt> v;
    for (int i = 0; i < n; ++i) { double t = 2 * M_PI * i / n; v.push_back({c.x + r * std::cos(t), c.y + r * std::sin(t)}); }
    return v;
}

void stroke_polyline(Mask& m, const std::vector<Pt>& p, double w, bool closed) {
    double h = std::max(w, 0.8) / 2;
    size_t n = p.size();
    size_t segs = closed ? n : (n ? n - 1 : 0);
    for (size_t i = 0; i < segs; ++i) {
        const Pt& a = p[i];
        const Pt& b = p[(i + 1) % n];
        double dx = b.x - a.x, dy = b.y - a.y, len = std::sqrt(dx * dx + dy * dy);
        if (len < 1e-9) continue;
        double nx = -dy / len * h, ny = dx / len * h;
        fill_polygon(m, {{a.x + nx, a.y + ny}, {b.x + nx, b.y + ny}, {b.x - nx, b.y - ny}, {a.x - nx, a.y - ny}});
    }
    for (const Pt& q : p) fill_polygon(m, disc(q, h));
}

void blend(Canvas& cv, const Mask& m, const RGB& c, double opacity) {
    for (int y = 0; y < m.h; ++y) {
        int py = y + m.y0;
        if (py < 0 || py >= cv.size) continue;
        for (int x = 0; x < m.w; ++x) {
            uint16_t bits = m.bits[size_t(y) * m.w + x];
            if (!bits) continue;
            int pxx = x + m.x0;
            if (pxx < 0 || pxx >= cv.size) continue;
            float a = float(opacity) * popcount9(bits) / float(SS * SS);
            float* d = &cv.px[(size_t(py) * cv.size + pxx) * 4];
            float k = 1 - a;
            d[0] = d[0] * k + c.r * a; d[1] = d[1] * k + c.g * a; d[2] = d[2] * k + c.b * a; d[3] = d[3] * k + a;
        }
    }
}

bool bbox(const std::vector<Pt>& p, double pad, int size, int& x0, int& y0, int& w, int& h) {
    double mnx = 1e30, mny = 1e30, mxx = -1e30, mxy = -1e30;
    for (const Pt& q : p) { mnx = std::min(mnx, q.x); mny = std::min(mny, q.y); mxx = std::max(mxx, q.x); mxy = std::max(mxy, q.y); }
    x0 = std::max(0, int(std::floor(mnx - pad)) - 1); y0 = std::max(0, int(std::floor(mny - pad)) - 1);
    int x1 = std::min(size - 1, int(std::ceil(mxx + pad)) + 1), y1 = std::min(size - 1, int(std::ceil(mxy + pad)) + 1);
    w = x1 - x0 + 1; h = y1 - y0 + 1;
    return w > 0 && h > 0;
}

}  // namespace

void rasterize(const Scene& sc, int size, bool transparent, uint8_t* out) {
    Canvas cv(size);
    const double k = size / 2.04, off = 1.02;
    auto to_px = [&](Pt p) { return Pt{(p.x + off) * k, (p.y + off) * k}; };
    if (sc.has_bg && !transparent)
        for (size_t i = 0; i < cv.px.size(); i += 4) { cv.px[i] = sc.bg.r; cv.px[i + 1] = sc.bg.g; cv.px[i + 2] = sc.bg.b; cv.px[i + 3] = 1; }

    for (const Prim& p : sc.prims) {
        std::vector<Pt> pts;
        bool closed = false;
        double width = p.width * k;
        if (p.kind == Prim::Circle) {
            Pt c = to_px(p.c);
            double r = p.radius * k;
            int n = std::max(48, std::min(720, int(r * 1.5)));
            for (int i = 0; i < n; ++i) { double t = 2 * M_PI * i / n; pts.push_back({c.x + r * std::cos(t), c.y + r * std::sin(t)}); }
            closed = true;
        } else {
            for (const Pt& q : p.pts) pts.push_back(to_px(q));
            closed = p.kind == Prim::Polygon;
        }
        if (pts.empty()) continue;
        int x0, y0, w, h;
        double pad = p.has_stroke ? std::max(width, 0.8) : 0;
        if (!bbox(pts, pad, size, x0, y0, w, h)) continue;
        if (p.kind != Prim::Polyline && p.has_fill) {
            Mask m(x0, y0, w, h);
            fill_polygon(m, pts);
            blend(cv, m, p.fill, p.opacity);
        }
        if (p.has_stroke) {
            Mask m(x0, y0, w, h);
            stroke_polyline(m, pts, width, closed);
            blend(cv, m, p.stroke, p.opacity);
        }
    }
    for (size_t i = 0, n = size_t(size) * size; i < n; ++i) {
        const float* s = &cv.px[i * 4];
        float a = s[3];
        float inv = a > 1e-6f ? 1.f / a : 0.f;
        out[i * 4 + 0] = uint8_t(std::lround(clamp01(s[0] * inv) * 255));
        out[i * 4 + 1] = uint8_t(std::lround(clamp01(s[1] * inv) * 255));
        out[i * 4 + 2] = uint8_t(std::lround(clamp01(s[2] * inv) * 255));
        out[i * 4 + 3] = uint8_t(std::lround(clamp01(a) * 255));
    }
}

}  // namespace iris::mandala
