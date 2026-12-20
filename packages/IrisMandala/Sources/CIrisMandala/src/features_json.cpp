// Features <-> JSON (compact, versioned). Tiny hand-written writer and parser: no dependencies.
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>

#include "mandala.hpp"

namespace iris::mandala {

namespace {

std::string num(double v) {
    char b[48];
    std::snprintf(b, sizeof b, "%.9g", v);
    return b;
}
std::string rgb(const RGB& c) { return "[" + num(c.r) + "," + num(c.g) + "," + num(c.b) + "]"; }

template <class T, class F>
std::string list(const std::vector<T>& v, F f) {
    std::string s = "[";
    for (size_t i = 0; i < v.size(); ++i) { if (i) s += ','; s += f(v[i]); }
    return s + "]";
}

struct J {
    enum T { Null, Num, Arr, Obj, Str } t = Null;
    double n = 0;
    std::vector<J> a;
    std::vector<std::pair<std::string, J>> o;
    const J* get(const char* k) const { for (auto& kv : o) if (kv.first == k) return &kv.second; return nullptr; }
};

struct Parser {
    const char* p;
    const char* e;
    bool ok = true;
    void ws() { while (p < e && (*p == ' ' || *p == '\n' || *p == '\t' || *p == '\r')) ++p; }
    J value(int depth) {
        J j;
        ws();
        if (p >= e || depth > 16) { ok = false; return j; }
        if (*p == '[') {
            ++p; j.t = J::Arr; ws();
            if (p < e && *p == ']') { ++p; return j; }
            while (ok) {
                j.a.push_back(value(depth + 1));
                ws();
                if (p < e && *p == ',') { ++p; continue; }
                if (p < e && *p == ']') { ++p; break; }
                ok = false;
            }
        } else if (*p == '{') {
            ++p; j.t = J::Obj; ws();
            if (p < e && *p == '}') { ++p; return j; }
            while (ok) {
                ws();
                if (p >= e || *p != '"') { ok = false; break; }
                std::string k = str();
                ws();
                if (p >= e || *p != ':') { ok = false; break; }
                ++p;
                j.o.emplace_back(k, value(depth + 1));
                ws();
                if (p < e && *p == ',') { ++p; continue; }
                if (p < e && *p == '}') { ++p; break; }
                ok = false;
            }
        } else if (*p == '"') {
            j.t = J::Str; str();
        } else {
            char* end = nullptr;
            j.n = std::strtod(p, &end);
            if (end == p) { ok = false; return j; }
            p = end; j.t = J::Num;
        }
        return j;
    }
    std::string str() {
        std::string s;
        ++p;
        while (p < e && *p != '"') { if (*p == '\\' && p + 1 < e) ++p; s += *p++; }
        if (p < e) ++p; else ok = false;
        return s;
    }
};

bool get_num(const J* j, float& out) { if (!j || j->t != J::Num) return false; out = float(j->n); return true; }
bool get_rgb(const J* j, RGB& c) {
    if (!j || j->t != J::Arr || j->a.size() != 3) return false;
    c = {float(j->a[0].n), float(j->a[1].n), float(j->a[2].n)};
    return true;
}
bool get_floats(const J* j, std::vector<float>& v) {
    if (!j || j->t != J::Arr) return false;
    v.clear();
    for (auto& x : j->a) { if (x.t != J::Num) return false; v.push_back(float(x.n)); }
    return true;
}
bool get_blobs(const J* j, std::vector<Blob>& v) {
    if (!j || j->t != J::Arr) return false;
    v.clear();
    for (auto& x : j->a) {
        if (x.t != J::Arr || x.a.size() != 8) return false;
        Blob b;
        b.angle_deg = float(x.a[0].n); b.rho = float(x.a[1].n); b.width_deg = float(x.a[2].n); b.height_rho = float(x.a[3].n);
        b.strength = float(x.a[4].n); b.color = {float(x.a[5].n), float(x.a[6].n), float(x.a[7].n)};
        v.push_back(b);
    }
    return true;
}

}  // namespace

std::string features_to_json(const Features& f) {
    std::string s = "{\"schema\":\"iris-mandala-features/1\",\"petals\":" + std::to_string(f.petals) + ",\"pupil_ratio\":" + num(f.pupil_ratio);
    s += ",\"base\":" + rgb(f.base) + ",\"inner\":" + rgb(f.inner) + ",\"outer\":" + rgb(f.outer) + ",\"limbus\":" + rgb(f.limbus);
    s += ",\"collarette_rho\":" + num(f.collarette_rho);
    s += ",\"band_edges\":" + list(f.band_edges, [](float v) { return num(v); });
    s += ",\"petal_bands\":" + list(f.petal_bands, [](const std::vector<RGB>& r) { return list(r, rgb); });
    s += ",\"fibers\":" + list(f.fibers, [](const std::vector<Fiber>& r) {
        return list(r, [](const Fiber& x) { return "[" + num(x.offset) + "," + num(x.length) + "," + num(x.strength) + "]"; }); });
    s += ",\"collarette_profile\":" + list(f.collarette_profile, [](float v) { return num(v); });
    auto blobs = [](const std::vector<Blob>& v) {
        return list(v, [](const Blob& b) {
            return "[" + num(b.angle_deg) + "," + num(b.rho) + "," + num(b.width_deg) + "," + num(b.height_rho) + "," + num(b.strength) + "," +
                   num(b.color.r) + "," + num(b.color.g) + "," + num(b.color.b) + "]"; });
    };
    s += ",\"lacunae\":" + blobs(f.lacunae) + ",\"pigment_spots\":" + blobs(f.spots);
    s += ",\"nerve_rings\":" + list(f.rings, [](const Arc& a) {
        return "[" + num(a.rho) + "," + num(a.from_deg) + "," + num(a.to_deg) + "," + num(a.strength) + "]"; });
    return s + "}";
}

bool features_from_json(const std::string& text, Features& out) {
    Parser ps{text.data(), text.data() + text.size()};
    J root = ps.value(0);
    if (!ps.ok || root.t != J::Obj) return false;
    const J* sch = root.get("schema");
    if (!sch || sch->t != J::Str) return false;
    Features f;
    float pet = 0;
    if (!get_num(root.get("petals"), pet) || pet < 8 || pet > 96) return false;
    f.petals = int(pet);
    if (!get_num(root.get("pupil_ratio"), f.pupil_ratio) || !get_num(root.get("collarette_rho"), f.collarette_rho)) return false;
    if (!get_rgb(root.get("base"), f.base) || !get_rgb(root.get("inner"), f.inner) || !get_rgb(root.get("outer"), f.outer) ||
        !get_rgb(root.get("limbus"), f.limbus)) return false;
    if (!get_floats(root.get("band_edges"), f.band_edges) || f.band_edges.size() < 2) return false;
    if (!get_floats(root.get("collarette_profile"), f.collarette_profile) || int(f.collarette_profile.size()) != 2 * f.petals) return false;
    const J* pb = root.get("petal_bands");
    if (!pb || pb->t != J::Arr || int(pb->a.size()) != f.petals) return false;
    for (auto& row : pb->a) {
        if (row.t != J::Arr || row.a.size() + 1 != f.band_edges.size()) return false;
        std::vector<RGB> r;
        for (auto& c : row.a) { RGB col; if (!get_rgb(&c, col)) return false; r.push_back(col); }
        f.petal_bands.push_back(r);
    }
    const J* fb = root.get("fibers");
    if (!fb || fb->t != J::Arr || int(fb->a.size()) != f.petals) return false;
    for (auto& row : fb->a) {
        if (row.t != J::Arr) return false;
        std::vector<Fiber> r;
        for (auto& x : row.a) {
            if (x.t != J::Arr || x.a.size() != 3) return false;
            r.push_back({float(x.a[0].n), float(x.a[1].n), float(x.a[2].n)});
        }
        f.fibers.push_back(r);
    }
    if (!get_blobs(root.get("lacunae"), f.lacunae) || !get_blobs(root.get("pigment_spots"), f.spots)) return false;
    const J* nr = root.get("nerve_rings");
    if (!nr || nr->t != J::Arr) return false;
    for (auto& x : nr->a) {
        if (x.t != J::Arr || x.a.size() != 4) return false;
        f.rings.push_back({float(x.a[0].n), float(x.a[1].n), float(x.a[2].n), float(x.a[3].n)});
    }
    out = std::move(f);
    return true;
}

}  // namespace iris::mandala
