// Features -> vector scene (unit square, centre 0,0, radius 1, y down) -> SVG.
#include <cstdio>

#include "mandala.hpp"

namespace iris::mandala {

namespace {

Pt pt(double r, double deg) {
    double t = deg * M_PI / 180;
    return {r * std::sin(t), -r * std::cos(t)};
}

Prim polygon(std::vector<Pt> p, const RGB* fill, const RGB* stroke, double w, double opacity) {
    Prim x; x.kind = Prim::Polygon; x.pts = std::move(p);
    if (fill) { x.has_fill = true; x.fill = *fill; }
    if (stroke) { x.has_stroke = true; x.stroke = *stroke; }
    x.width = w; x.opacity = opacity;
    return x;
}
Prim polyline(std::vector<Pt> p, const RGB& c, double w, double opacity) {
    Prim x; x.kind = Prim::Polyline; x.pts = std::move(p);
    x.has_stroke = true; x.stroke = c; x.width = w; x.opacity = opacity;
    return x;
}
Prim circle(Pt c, double r, const RGB* fill, const RGB* stroke, double w, double opacity) {
    Prim x; x.kind = Prim::Circle; x.c = c; x.radius = r;
    if (fill) { x.has_fill = true; x.fill = *fill; }
    if (stroke) { x.has_stroke = true; x.stroke = *stroke; }
    x.width = w; x.opacity = opacity;
    return x;
}

}  // namespace

Scene build_scene(const Features& f, const Style& s) {
    Scene sc;
    sc.has_bg = true; sc.bg = s.background;
    auto& out = sc.prims;
    const int P = f.petals;
    const double pitch = 360.0 / P;
    const double r_pupil = std::min(0.34, std::max(0.16, 0.12 + 0.35 * f.pupil_ratio));
    const double r_out = 0.80;
    auto rad = [&](float rho) { return r_pupil + double(rho) * (r_out - r_pupil); };
    const RGB gold = s.accent;
    const float base_l = f.base.luma();
    const float lift = std::min(2.2f, std::max(1.0f, 0.42f / std::max(base_l, 0.05f)));
    const float pivot = std::min(1.f, base_l * lift);
    auto tone = [&](const RGB& c) {
        RGB v = vivid(scaled(c, lift), s.vividness);
        return RGB{clamp01(pivot + (v.r - pivot) * s.contrast), clamp01(pivot + (v.g - pivot) * s.contrast),
                   clamp01(pivot + (v.b - pivot) * s.contrast)};
    };

    // frame
    out.push_back(circle({0, 0}, 0.985, nullptr, &gold, 0.006, 0.9));
    out.push_back(circle({0, 0}, 0.955, nullptr, &gold, 0.003, 0.7));
    out.push_back(circle({0, 0}, 0.90, nullptr, &gold, 0.004, 0.8));
    for (int i = 0; i < 120; ++i) {
        bool major = i % 10 == 0, mid = i % 5 == 0;
        double r0 = 0.925, r1 = major ? 0.972 : (mid ? 0.958 : 0.945);
        out.push_back(polyline({pt(r0, i * 3.0), pt(r1, i * 3.0)}, gold, major ? 0.004 : 0.0025, major ? 0.95 : 0.55));
    }
    RGB limbal = mix(f.limbus, s.night, 0.55f);
    RGB limbal_outer = mix(limbal, s.night, 0.25f);
    RGB gap = mix(f.outer, s.night, 0.72f);
    out.push_back(circle({0, 0}, 0.90, &limbal_outer, nullptr, 0, 1));
    out.push_back(circle({0, 0}, 0.865, &limbal, &gold, 0.002, 1));
    out.push_back(circle({0, 0}, r_out + 0.012, &gap, nullptr, 0, 1));

    // petals
    auto half_width = [](double rho, double c, double hw) {
        if (rho <= c) return hw * (0.72 + 0.28 * rho / std::max(c, 0.05));
        double t = (rho - c) / std::max(1 - c, 0.05);
        return hw * std::max(0.04, 1 - std::pow(t, 2.4));
    };
    const double hw = pitch / 2 * 1.06;
    const double c = f.collarette_rho;
    for (int p = 0; p < P; ++p) {
        double center = p * pitch;
        const auto& bands = f.petal_bands[p];
        for (size_t b = 0; b < bands.size(); ++b) {
            double rho0 = f.band_edges[b], rho1 = f.band_edges[b + 1];
            RGB col = tone(bands[b]);
            double w0 = half_width(rho0, c, hw), w1 = half_width(rho1, c, hw);
            double r0 = rad(float(rho0)), r1 = rad(float(rho1));
            RGB light = scaled(col, 1.10f), dark = scaled(col, 0.80f);
            out.push_back(polygon({pt(r0, center - w0), pt(r0, center), pt(r1, center), pt(r1, center - w1)}, &light, &gold, 0.0015, 1));
            out.push_back(polygon({pt(r0, center), pt(r0, center + w0), pt(r1, center + w1), pt(r1, center)}, &dark, &gold, 0.0015, 1));
        }
        RGB bright = vivid(scaled(tone(bands[std::min<size_t>(bands.size() - 1, 1)]), 1.35f), 0.8f);
        for (const Fiber& fb : f.fibers[p]) {
            double a = center + fb.offset * hw * 0.6;
            double from = 0.04, to = 0.25 + fb.length * 0.7;
            out.push_back(polyline({pt(rad(float(from)), a), pt(rad(float(to)), a)}, bright, 0.002 + 0.0035 * fb.strength,
                                   0.35 + 0.5 * fb.strength));
        }
        out.push_back(polygon({pt(r_out + 0.012, center - 1.6), pt(r_out + 0.032, center), pt(r_out + 0.012, center + 1.6), pt(r_out - 0.004, center)},
                              &gold, nullptr, 0, 0.9));
        out.push_back(polyline({pt(0.865, center + pitch / 2), pt(0.90, center + pitch / 2)}, gold, 0.002, 0.5));
    }

    // collarette
    std::vector<Pt> jag;
    for (size_t h = 0; h < f.collarette_profile.size(); ++h) {
        double deg = (h + 0.5) * pitch / 2 - pitch / 2;
        jag.push_back(pt(rad(f.collarette_profile[h]) + (h % 2 == 0 ? 0.012 : -0.012), deg));
    }
    if (!jag.empty()) jag.push_back(jag.front());
    out.push_back(polyline(jag, gold, 0.003, 0.85));

    // nerve rings
    for (const Arc& arc : f.rings) {
        std::vector<Pt> pts;
        double r = rad(arc.rho);
        for (double d = arc.from_deg; d < arc.to_deg; d += 2) pts.push_back(pt(r, d));
        pts.push_back(pt(r, arc.to_deg));
        out.push_back(polyline(pts, gold, 0.0035, 0.75));
    }

    // lacunae
    for (const Blob& l : f.lacunae) {
        double r = rad(l.rho), dr = std::max(0.02, l.height_rho * (r_out - r_pupil) * 0.6);
        double da = std::max(1.2, l.width_deg * 0.5 * 0.9);
        out.push_back(polygon({pt(r - dr, l.angle_deg), pt(r, l.angle_deg - da), pt(r + dr, l.angle_deg), pt(r, l.angle_deg + da)},
                              &s.night, &gold, 0.002, 0.55 + 0.35 * l.strength));
    }

    // pigment spots
    for (const Blob& sp : f.spots) {
        if (sp.color.luma() >= 0.8f) continue;   // glints are not pigment
        double r = rad(sp.rho), a = sp.angle_deg;
        double size = std::max(0.012, std::min(0.04, sp.width_deg * 0.0022));
        RGB col = vivid(sp.color, 1.5f), core = scaled(col, 1.4f);
        Pt centre = pt(r, a);
        std::vector<Pt> ring;
        for (int k = 0; k < 6; ++k) { double t = k * M_PI / 3; ring.push_back({centre.x + size * std::cos(t), centre.y + size * std::sin(t)}); }
        out.push_back(polygon(ring, &col, &gold, 0.002, 0.95));
        out.push_back(circle(centre, size * 0.35, &core, nullptr, 0, 0.9));
    }

    // pupil
    RGB pupil_in = mix(s.night, f.inner, 0.06f);
    out.push_back(circle({0, 0}, r_pupil * 1.07, &s.night, &gold, 0.004, 1));
    out.push_back(circle({0, 0}, r_pupil * 0.92, &pupil_in, &gold, 0.0025, 0.9));
    return sc;
}

std::string scene_to_svg(const Scene& sc, int size) {
    std::string s;
    char buf[256];
    auto n = [&](double v) { std::snprintf(buf, sizeof buf, "%.4f", v); return std::string(buf); };
    s += "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" + std::to_string(size) + "\" height=\"" + std::to_string(size) +
         "\" viewBox=\"-1.02 -1.02 2.04 2.04\">\n";
    if (sc.has_bg) s += "<rect x=\"-1.02\" y=\"-1.02\" width=\"2.04\" height=\"2.04\" fill=\"" + hex(sc.bg) + "\"/>\n";
    s += "<g stroke-linejoin=\"round\" stroke-linecap=\"round\">\n";
    auto points = [&](const std::vector<Pt>& p) {
        std::string t;
        for (size_t i = 0; i < p.size(); ++i) { if (i) t += ' '; t += n(p[i].x) + "," + n(p[i].y); }
        return t;
    };
    for (const Prim& p : sc.prims) {
        std::string fill = p.has_fill ? hex(p.fill) : "none", stroke = p.has_stroke ? hex(p.stroke) : "none";
        switch (p.kind) {
            case Prim::Polygon:
                s += "<polygon points=\"" + points(p.pts) + "\" fill=\"" + fill + "\" stroke=\"" + stroke + "\" stroke-width=\"" + n(p.width) + "\" opacity=\"" + n(p.opacity) + "\"/>\n";
                break;
            case Prim::Polyline:
                s += "<polyline points=\"" + points(p.pts) + "\" fill=\"none\" stroke=\"" + stroke + "\" stroke-width=\"" + n(p.width) + "\" opacity=\"" + n(p.opacity) + "\"/>\n";
                break;
            case Prim::Circle:
                s += "<circle cx=\"" + n(p.c.x) + "\" cy=\"" + n(p.c.y) + "\" r=\"" + n(p.radius) + "\" fill=\"" + fill + "\" stroke=\"" + stroke + "\" stroke-width=\"" + n(p.width) + "\" opacity=\"" + n(p.opacity) + "\"/>\n";
                break;
        }
    }
    s += "</g>\n</svg>\n";
    return s;
}

}  // namespace iris::mandala
