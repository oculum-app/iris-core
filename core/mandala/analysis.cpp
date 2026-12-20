// Photo -> PolarMap -> Features. Port of the (former) Swift implementation; keep behaviour identical.
#include <array>
#include <cstdio>
#include <functional>

#include "iris/iris_mandala.h"
#include "mandala.hpp"

namespace iris::mandala {

std::string hex(const RGB& c) {
    char b[8];
    auto h = [](float x) { return int(std::lround(clamp01(x) * 255)); };
    std::snprintf(b, sizeof b, "#%02x%02x%02x", h(c.r), h(c.g), h(c.b));
    return b;
}

namespace {

float median(std::vector<float> v) {
    if (v.empty()) return 0;
    std::sort(v.begin(), v.end());
    return v[v.size() / 2];
}

struct Run { int start, len; };

// circular runs of true; len may wrap past the end
std::vector<Run> circular_runs(const std::vector<bool>& f) {
    int n = int(f.size());
    int s0 = -1;
    for (int i = 0; i < n; ++i) if (!f[i]) { s0 = i; break; }
    if (s0 < 0) return {{0, n}};
    std::vector<Run> out;
    int i = 0;
    while (i < n) {
        if (f[(s0 + i) % n]) {
            int l = 0;
            while (i + l < n && f[(s0 + i + l) % n]) ++l;
            out.push_back({(s0 + i) % n, l});
            i += l;
        } else ++i;
    }
    return out;
}

std::vector<float> circular_median(const std::vector<float>& v, int window) {
    int n = int(v.size()), h = window / 2;
    std::vector<float> out(n);
    for (int i = 0; i < n; ++i) {
        std::vector<float> w;
        for (int k = -h; k <= h; ++k) w.push_back(v[(i + k + n) % n]);
        out[i] = median(w);
    }
    return out;
}

// box blur on the (ring, angle) grid; angle wraps
std::vector<float> box_blur(const std::vector<float>& v, int R, int A, int rr, int ra) {
    std::vector<float> out(v.size());
    for (int r = 0; r < R; ++r)
        for (int a = 0; a < A; ++a) {
            float s = 0, n = 0;
            for (int dr = -rr; dr <= rr; ++dr) {
                int y = r + dr;
                if (y < 0 || y >= R) continue;
                for (int da = -ra; da <= ra; ++da) { s += v[y * A + (a + da + A) % A]; n += 1; }
            }
            out[r * A + a] = s / n;
        }
    return out;
}

int pmod(int a, int n) { return ((a % n) + n) % n; }

struct Polar {
    int R, A;
    std::vector<RGB> px;
    std::vector<char> valid;
    const RGB& at(int r, int a) const { return px[r * A + pmod(a, A)]; }

    RGB ring_median(int r, bool valid_only = true) const {
        std::vector<float> rs, gs, bs;
        for (int a = 0; a < A; ++a)
            if (!valid_only || valid[r * A + a]) { rs.push_back(px[r * A + a].r); gs.push_back(px[r * A + a].g); bs.push_back(px[r * A + a].b); }
        if (rs.empty()) return {0.3f, 0.3f, 0.3f};
        return {median(rs), median(gs), median(bs)};
    }

    void mask_occlusions() {
        std::vector<RGB> med(R);
        for (int r = 0; r < R; ++r) med[r] = ring_median(r);
        auto dev = [&](int r, int a) { return px[r * A + a].distance(med[r]); };
        int outer = int(R * 0.82f);
        std::vector<bool> bad(A, false);
        for (int a = 0; a < A; ++a) {
            float d = 0;
            for (int r = outer; r < R; ++r) d += dev(r, a);
            bad[a] = d / float(R - outer) > 0.20f;
        }
        int min_run = std::max(5, int(A * 14.0 / 360));
        for (const Run& run : circular_runs(bad)) {
            if (run.len < min_run || run.len >= A) continue;
            for (int k = 0; k < run.len; ++k) {
                int col = (run.start + k) % A;
                int r = R - 1, miss = 0, first = R;
                while (r >= R / 3 && miss < 3) {   // walk inwards while the column still looks like skin
                    if (dev(r, col) > 0.16f) { first = r; miss = 0; } else ++miss;
                    --r;
                }
                for (int rr = std::max(0, first - 2); rr < R; ++rr) valid[rr * A + col] = 0;
            }
        }
    }

    void fill_invalid() {
        for (int r = 0; r < R; ++r) {
            int base = r * A, nvalid = 0;
            for (int a = 0; a < A; ++a) nvalid += valid[base + a] ? 1 : 0;
            if (nvalid == A) continue;
            if (nvalid == 0) {
                RGB m = ring_median(r, false);
                for (int a = 0; a < A; ++a) px[base + a] = m;
                continue;
            }
            for (int a = 0; a < A; ++a) {
                if (valid[base + a]) continue;
                int l = a, lc = 0;
                while (!valid[base + pmod(l, A)] && lc < A) { --l; ++lc; }
                int h = a, hc = 0;
                while (!valid[base + h % A] && hc < A) { ++h; ++hc; }
                const RGB lo = px[base + pmod(l, A)], hi = px[base + h % A];
                px[base + a] = mix(lo, hi, float(lc) / float(std::max(1, lc + hc)));
            }
        }
    }
};

RGB sample_pixel(const Image& im, int x, int y) {
    x = std::min(std::max(x, 0), im.w - 1);
    y = std::min(std::max(y, 0), im.h - 1);
    const uint8_t* p = im.data + size_t(y) * im.stride;
    float a, b, c;
    switch (im.fmt) {
        case IRIS_MANDALA_FMT_RGB: p += x * 3; a = p[0]; b = p[1]; c = p[2]; break;
        case IRIS_MANDALA_FMT_BGR: p += x * 3; a = p[2]; b = p[1]; c = p[0]; break;
        case IRIS_MANDALA_FMT_BGRA: p += x * 4; a = p[2]; b = p[1]; c = p[0]; break;
        default: p += x * 4; a = p[0]; b = p[1]; c = p[2]; break;   // RGBA
    }
    return {a / 255.f, b / 255.f, c / 255.f};
}

RGB bilinear(const Image& im, double x, double y) {
    int x0 = int(std::floor(x)), y0 = int(std::floor(y));
    float fx = float(x - x0), fy = float(y - y0);
    RGB top = mix(sample_pixel(im, x0, y0), sample_pixel(im, x0 + 1, y0), fx);
    RGB bot = mix(sample_pixel(im, x0, y0 + 1), sample_pixel(im, x0 + 1, y0 + 1), fx);
    return mix(top, bot, fy);
}

Polar unwrap(const Image& img, const Geometry& g, int R, int A) {
    Polar m{R, A, std::vector<RGB>(size_t(R) * A), std::vector<char>(size_t(R) * A, 1)};
    double outer = g.iris_r * 0.96, inner = g.pupil_r * 1.04;
    for (int a = 0; a < A; ++a) {
        double th = (a + 0.5) / A * 2 * M_PI;
        for (int r = 0; r < R; ++r) {
            double rho = (r + 0.5) / R, rad = inner + rho * (outer - inner);
            RGB acc{0, 0, 0};
            for (double d : {-0.25, 0.25}) {
                double t = th + d * 2 * M_PI / A;
                RGB c = bilinear(img, g.cx + rad * std::sin(t), g.cy - rad * std::cos(t));
                acc.r += c.r; acc.g += c.g; acc.b += c.b;
            }
            RGB c{acc.r / 2, acc.g / 2, acc.b / 2};
            m.px[size_t(r) * A + a] = c;
            if (c.minc() > 0.88f) m.valid[size_t(r) * A + a] = 0;   // specular glint
        }
    }
    m.mask_occlusions();
    m.fill_invalid();
    return m;
}

bool arcs_overlap(const Arc& a, const Arc& b) {
    return std::max(a.from_deg, b.from_deg) < std::min(a.to_deg, b.to_deg) - 0.5f * std::min(a.to_deg - a.from_deg, b.to_deg - b.from_deg);
}

}  // namespace

int extract_features(const Image& img, const Geometry& g, int P, Features& out) {
    if (!img.data || img.w <= 0 || img.h <= 0 || P < 8 || P > 96) return IRIS_MANDALA_ERR_ARGS;
    if (img.fmt < 0 || img.fmt > IRIS_MANDALA_FMT_RGBA) return IRIS_MANDALA_ERR_ARGS;
    if (!(g.iris_r > 0 && g.pupil_r > 0 && g.pupil_r < g.iris_r * 0.8)) return IRIS_MANDALA_ERR_GEOMETRY;
    if (g.iris_r < 40) return IRIS_MANDALA_ERR_TOO_SMALL;

    const int R = 48, A = 360;
    Polar m = unwrap(img, g, R, A);
    std::vector<float> luma(m.px.size());
    for (size_t i = 0; i < luma.size(); ++i) luma[i] = m.px[i].luma();
    std::vector<RGB> med(R);
    for (int r = 0; r < R; ++r) med[r] = m.ring_median(r);

    // ---- collarette (global)
    float c_rho = 0.35f, best = 0;
    for (int r = int(0.15f * R); r <= int(0.55f * R); ++r) {
        float d = med[std::min(R - 1, r + 2)].distance(med[std::max(0, r - 2)]);
        if (d > best) { best = d; c_rho = (r + 0.5f) / R; }
    }
    // ---- collarette per angle
    std::vector<float> per_angle(A, c_rho);
    int lo = std::max(2, int((c_rho - 0.12f) * R)), hi = std::min(R - 3, int((c_rho + 0.12f) * R));
    for (int a = 0; a < A; ++a) {
        float best_d = -1;
        int best_r = int(c_rho * R);
        if (lo < hi)
            for (int r = lo; r <= hi; ++r) {
                float d = 0;
                for (int k = -3; k <= 3; ++k) d += m.at(r + 2, a + k).distance(m.at(r - 2, a + k));
                if (d > best_d) { best_d = d; best_r = r; }
            }
        per_angle[a] = (best_r + 0.5f) / R;
    }
    per_angle = circular_median(per_angle, 15);
    std::vector<float> profile;
    for (int h = 0; h < 2 * P; ++h) {
        int a = std::min(A - 1, int((h + 0.5f) * A / float(2 * P)));
        profile.push_back(per_angle[a]);
    }

    // ---- bands and petal colours
    float c = c_rho;
    std::vector<float> edges{0, c, c + (1 - c) * 0.38f, c + (1 - c) * 0.72f, 1};
    int B = int(edges.size()) - 1;
    std::vector<std::vector<RGB>> petal_bands;
    for (int p = 0; p < P; ++p) {
        int a0 = p * A / P - A / (2 * P), a1 = a0 + A / P;
        std::vector<RGB> row;
        for (int b = 0; b < B; ++b) {
            int r0 = int(edges[b] * R), r1 = std::max(r0 + 1, int(edges[b + 1] * R));
            std::vector<float> rs, gs, bs;
            for (int r = r0; r < std::min(R, r1); ++r)
                for (int a = a0; a < a1; ++a) { const RGB& col = m.at(r, a); rs.push_back(col.r); gs.push_back(col.g); bs.push_back(col.b); }
            row.push_back({median(rs), median(gs), median(bs)});
        }
        petal_bands.push_back(row);
    }
    auto zone_color = [&](float r0, float r1) {
        std::vector<float> rs, gs, bs;
        int s = int(r0 * R), e = std::max(s + 1, int(r1 * R));
        for (int r = s; r < e; ++r) { const RGB& col = med[std::min(R - 1, r)]; rs.push_back(col.r); gs.push_back(col.g); bs.push_back(col.b); }
        return RGB{median(rs), median(gs), median(bs)};
    };
    RGB base = zone_color(0.25f, 0.9f), inner = zone_color(0.03f, std::max(0.1f, c - 0.03f));
    RGB outer = zone_color(0.7f, 0.92f), limbus = zone_color(0.9f, 1.0f);

    // ---- residuals for blob detection
    std::vector<float> warm(m.px.size());
    for (size_t i = 0; i < warm.size(); ++i) warm[i] = m.px[i].warmth();
    std::vector<float> sm = box_blur(luma, R, A, 1, 1), warm_sm = box_blur(warm, R, A, 1, 1);
    std::vector<float> luma_res(R * A), warm_res(R * A);
    for (int r = 0; r < R; ++r)
        for (int a = 0; a < A; ++a) {
            luma_res[r * A + a] = sm[r * A + a] - med[r].luma();
            warm_res[r * A + a] = warm_sm[r * A + a] - med[r].warmth();
        }
    int r_min = int(0.14f * R), r_max = int(0.94f * R);
    std::vector<char> lac_mask(R * A, 0), spot_mask(R * A, 0);
    for (int r = r_min; r < r_max; ++r)
        for (int a = 0; a < A; ++a) {
            int i = r * A + a;
            if (!m.valid[i]) continue;
            if (luma_res[i] < -0.10f && warm_res[i] < 0.10f) lac_mask[i] = 1;
            else if (warm_res[i] > 0.12f && luma_res[i] > -0.20f) spot_mask[i] = 1;
        }

    auto blobs = [&](const std::vector<char>& mask, size_t min_cells, size_t max_cells, size_t max_count,
                     const std::function<float(int)>& strength) {
        std::vector<char> seen(R * A, 0);
        std::vector<std::pair<size_t, Blob>> found;
        for (int start = 0; start < R * A; ++start) {
            if (!mask[start] || seen[start]) continue;
            std::vector<int> stack{start}, cells;
            seen[start] = 1;
            while (!stack.empty()) {
                int i = stack.back(); stack.pop_back();
                cells.push_back(i);
                int r = i / A, a = i % A;
                const int dr[4] = {1, -1, 0, 0}, da[4] = {0, 0, 1, -1};
                for (int k = 0; k < 4; ++k) {
                    int nr = r + dr[k];
                    if (nr < 0 || nr >= R) continue;
                    int j = nr * A + (a + da[k] + A) % A;
                    if (mask[j] && !seen[j]) { seen[j] = 1; stack.push_back(j); }
                }
            }
            if (cells.size() < min_cells || cells.size() > max_cells) continue;
            int a0 = cells[0] % A;
            float sum_a = 0, sum_r = 0, cr = 0, cg = 0, cb = 0, st = 0;
            int min_a = 0, max_a = 0, min_r = R, max_r = 0;
            for (int i : cells) {
                int da = i % A - a0;
                if (da > A / 2) da -= A;
                if (da < -A / 2) da += A;
                sum_a += float(da); sum_r += float(i / A);
                min_a = std::min(min_a, da); max_a = std::max(max_a, da);
                min_r = std::min(min_r, i / A); max_r = std::max(max_r, i / A);
                const RGB& col = m.px[i];
                cr += col.r; cg += col.g; cb += col.b; st += strength(i);
            }
            float n = float(cells.size());
            float ang = std::fmod((a0 + sum_a / n + 0.5f) * 360.f / A, 360.f);
            if (ang < 0) ang += 360.f;
            Blob b;
            b.angle_deg = ang; b.rho = (sum_r / n + 0.5f) / R;
            b.width_deg = float(max_a - min_a + 1) * 360.f / A;
            b.height_rho = float(max_r - min_r + 1) / R;
            b.strength = clamp01(st / n);
            b.color = {cr / n, cg / n, cb / n};
            found.emplace_back(cells.size(), b);
        }
        std::stable_sort(found.begin(), found.end(), [](const auto& x, const auto& y) { return x.first > y.first; });
        std::vector<Blob> out_b;
        for (size_t i = 0; i < found.size() && i < max_count; ++i) out_b.push_back(found[i].second);
        return out_b;
    };
    auto lacunae = blobs(lac_mask, 14, 1600, 8, [&](int i) { return clamp01(-luma_res[i] / 0.3f); });
    auto spots = blobs(spot_mask, 5, 260, 8, [&](int i) { return clamp01(warm_res[i] / 0.4f); });

    // ---- nerve rings
    std::vector<Arc> arcs;
    std::vector<float> ang_sm = box_blur(luma, R, A, 0, 3);
    for (int r = int(0.22f * R); r < int(0.92f * R); ++r) {
        std::vector<bool> flags(A, false);
        for (int a = 0; a < A; ++a) {
            float ctx = 0, n = 0;
            for (int k : {-5, -4, -3, 3, 4, 5})
                if (r + k >= 0 && r + k < R) { ctx += ang_sm[(r + k) * A + a]; n += 1; }
            flags[a] = n > 0 && ang_sm[r * A + a] - ctx / n < -0.03f;
        }
        for (const Run& run : circular_runs(flags)) {
            if (run.len < 35) continue;
            Arc cand{(r + 0.5f) / R, run.start * 360.f / A, (run.start + run.len) * 360.f / A, 0.6f};
            bool merged = false;
            for (Arc& ex : arcs)
                if (std::fabs(ex.rho - cand.rho) < 3.5f / R && arcs_overlap(ex, cand)) {
                    if (cand.to_deg - cand.from_deg > ex.to_deg - ex.from_deg) ex = cand;
                    merged = true; break;
                }
            if (!merged) arcs.push_back(cand);
        }
    }
    std::stable_sort(arcs.begin(), arcs.end(), [](const Arc& x, const Arc& y) { return (x.to_deg - x.from_deg) > (y.to_deg - y.from_deg); });
    if (arcs.size() > 5) arcs.resize(5);

    // ---- fibres
    std::vector<std::vector<Fiber>> fibers;
    int fr0 = int((c + 0.08f) * R), fr1 = int(0.9f * R);
    for (int p = 0; p < P; ++p) {
        int a0 = p * A / P - A / (2 * P), n = A / P;
        std::vector<float> prof(n), sp(n);
        for (int k = 0; k < n; ++k) {
            float s = 0;
            for (int r = fr0; r < fr1; ++r) s += luma[r * A + pmod(a0 + k, A)];
            prof[k] = s / float(fr1 - fr0);
        }
        float mean = 0;
        for (float v : prof) mean += v;
        mean /= float(n);
        for (int k = 0; k < n; ++k) {
            float l = prof[std::max(0, k - 1)], mid = prof[k], rt = prof[std::min(n - 1, k + 1)];
            sp[k] = (l + 2 * mid + rt) / 4 - mean;
        }
        std::vector<std::pair<int, float>> peaks;
        for (int k = 1; k < n - 1; ++k)
            if (sp[k] > sp[k - 1] && sp[k] >= sp[k + 1] && sp[k] > 0.012f) peaks.emplace_back(k, sp[k]);
        std::stable_sort(peaks.begin(), peaks.end(), [](auto& x, auto& y) { return x.second > y.second; });
        if (peaks.size() > 4) peaks.resize(4);
        std::vector<Fiber> row;
        for (auto& pk : peaks) {
            int good = 0;
            for (int r = fr0; r < fr1; ++r)
                if (luma[r * A + pmod(a0 + pk.first, A)] > med[r].luma()) ++good;
            float frac = float(good) / float(fr1 - fr0);
            row.push_back({(pk.first + 0.5f) / n * 2 - 1, 0.35f + 0.6f * frac, clamp01(pk.second / 0.07f)});
        }
        std::sort(row.begin(), row.end(), [](const Fiber& x, const Fiber& y) { return x.offset < y.offset; });
        fibers.push_back(row);
    }

    out = Features{};
    out.petals = P;
    out.pupil_ratio = float(g.pupil_r / g.iris_r);
    out.base = base; out.inner = inner; out.outer = outer; out.limbus = limbus;
    out.collarette_rho = c_rho;
    out.band_edges = edges;
    out.petal_bands = petal_bands;
    out.fibers = fibers;
    out.collarette_profile = profile;
    out.lacunae = lacunae; out.spots = spots; out.rings = arcs;
    return IRIS_MANDALA_OK;
}

}  // namespace iris::mandala
