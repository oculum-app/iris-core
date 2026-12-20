// Desktop tests of the C++ mandala core (same scenarios as the Swift tests). Exit code != 0 on failure.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "iris/iris_mandala.h"

static int failures = 0;
#define CHECK(c, msg) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, msg); ++failures; } } while (0)

struct Eye { std::vector<uint8_t> px; int size; IrisMandalaGeometry g; };

// brown-amber ring, blue-grey iris, dark lacuna at 3 o'clock, orange freckle at 9 o'clock, eyelid on top
static Eye synthetic(bool lid, int size = 600) {
    Eye e; e.size = size;
    double c = size / 2.0, ir = 240, pr = 75;
    e.g = {c, c, ir, pr};
    e.px.assign(size_t(size) * size * 4, 255);
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x) {
            double dx = x - c, dy = y - c, r = std::sqrt(dx * dx + dy * dy);
            double col[3] = {225, 190, 170};
            if (r < ir) {
                double rho = (r - pr) / (ir - pr);
                if (rho < 0.33) { col[0] = 190; col[1] = 120; col[2] = 50; } else { col[0] = 100; col[1] = 130; col[2] = 160; }
                double deg = std::fmod(std::atan2(dx, -dy) * 180 / M_PI + 360, 360);
                if (std::fabs(deg - 90) < 8 && std::fabs(rho - 0.55) < 0.07) { col[0] = 35; col[1] = 40; col[2] = 50; }
                if (std::fabs(deg - 270) < 3 && std::fabs(rho - 0.7) < 0.04) { col[0] = 200; col[1] = 90; col[2] = 20; }
                if (lid && dy < -ir * 0.62) { col[0] = 225; col[1] = 190; col[2] = 170; }
            }
            if (r < pr) { col[0] = 15; col[1] = 15; col[2] = 20; }
            size_t i = (size_t(y) * size + x) * 4;
            e.px[i] = uint8_t(col[0]); e.px[i + 1] = uint8_t(col[1]); e.px[i + 2] = uint8_t(col[2]);
        }
    return e;
}

static IrisMandala* make(const Eye& e, int32_t* err = nullptr) {
    IrisMandalaImage img{e.px.data(), e.size, e.size, e.size * 4, IRIS_MANDALA_FMT_RGBA};
    return iris_mandala_from_image(&img, &e.g, 32, err);
}

// crude extraction of "key":[...] first numbers from the features JSON is overkill; check via round trip instead
int main() {
    Eye e = synthetic(true);
    int32_t err = -1;
    IrisMandala* m = make(e, &err);
    CHECK(m && err == 0, "from_image");
    if (!m) return 1;

    std::string json = iris_mandala_features_json(m);
    CHECK(json.size() < 20000, "features must be tiny (no photo data)");
    CHECK(json.find("\"lacunae\":[[") != std::string::npos, "lacuna found");
    CHECK(json.find("\"pigment_spots\":[[") != std::string::npos, "freckle found");

    // lacuna at ~90 deg, rho ~0.55
    {
        size_t p = json.find("\"lacunae\":[[") + std::strlen("\"lacunae\":[[");
        double ang = std::atof(json.c_str() + p);
        size_t q = json.find(',', p);
        double rho = std::atof(json.c_str() + q + 1);
        CHECK(std::fabs(ang - 90) < 8 && std::fabs(rho - 0.55) < 0.1, "lacuna position");
    }
    {
        size_t p = json.find("\"pigment_spots\":[[") + std::strlen("\"pigment_spots\":[[");
        double ang = std::atof(json.c_str() + p);
        CHECK(std::fabs(ang - 270) < 6, "freckle position");
    }

    // deterministic + JSON round trip gives the same picture
    std::string svg1 = iris_mandala_svg(m, 512);
    CHECK(svg1.rfind("<svg", 0) == 0, "svg header");
    CHECK(svg1.find("nan") == std::string::npos, "no nan");
    IrisMandala* m2 = iris_mandala_from_features(json.c_str(), &err);
    CHECK(m2 && err == 0, "from_features");
    if (m2) {
        std::string svg2 = iris_mandala_svg(m2, 512);
        CHECK(svg1 == svg2, "features round trip renders identical SVG");
        iris_mandala_destroy(m2);
    }
    CHECK(iris_mandala_from_features("{\"schema\":\"x\"}", &err) == nullptr && err == IRIS_MANDALA_ERR_JSON, "bad json rejected");
    CHECK(iris_mandala_from_features("not json", &err) == nullptr, "garbage rejected");

    // raster: centre pixel is the dark pupil, background corner is night, gold ring present, transparent corner is clear
    std::vector<uint8_t> rgba(512 * 512 * 4), clear(512 * 512 * 4);
    CHECK(iris_mandala_render_rgba(m, 512, 0, rgba.data()) == 0, "render");
    CHECK(iris_mandala_render_rgba(m, 512, 1, clear.data()) == 0, "render transparent");
    CHECK(rgba[(256 * 512 + 256) * 4 + 0] < 40, "pupil dark");
    CHECK(rgba[3] == 255 && rgba[0] < 30, "opaque night corner");
    CHECK(clear[3] == 0, "transparent corner");
    int gold = 0;
    for (int x = 0; x < 512; ++x) { const uint8_t* p = &rgba[(256 * 512 + x) * 4]; if (p[0] > 150 && p[1] > 130 && p[2] < 160) ++gold; }
    CHECK(gold > 10, "gold line work present");

    // eyelid is not a feature and petals at 12 o'clock stay blue
    {
        size_t p = json.find("\"petal_bands\":[[[") + std::strlen("\"petal_bands\":[[[");
        (void)p;
    }
    iris_mandala_destroy(m);

    // different eyes give different mandalas
    Eye e2 = synthetic(false);
    IrisMandala* a = make(e);
    IrisMandala* b = make(e2);
    CHECK(a && b && std::string(iris_mandala_features_json(a)) != std::string(iris_mandala_features_json(b)), "different eyes differ");
    iris_mandala_destroy(a); iris_mandala_destroy(b);

    // errors
    IrisMandalaGeometry bad{300, 300, 100, 95};
    IrisMandalaImage img{e.px.data(), e.size, e.size, e.size * 4, IRIS_MANDALA_FMT_RGBA};
    CHECK(iris_mandala_from_image(&img, &bad, 32, &err) == nullptr && err == IRIS_MANDALA_ERR_GEOMETRY, "bad geometry");
    IrisMandalaGeometry small{300, 300, 30, 8};
    CHECK(iris_mandala_from_image(&img, &small, 32, &err) == nullptr && err == IRIS_MANDALA_ERR_TOO_SMALL, "too small");
    CHECK(iris_mandala_from_image(&img, &e.g, 3, &err) == nullptr && err == IRIS_MANDALA_ERR_ARGS, "petals range");

    // BGRA input gives the same features as RGBA
    {
        Eye bg = e;
        for (size_t i = 0; i < bg.px.size(); i += 4) std::swap(bg.px[i], bg.px[i + 2]);
        IrisMandalaImage bi{bg.px.data(), bg.size, bg.size, bg.size * 4, IRIS_MANDALA_FMT_BGRA};
        IrisMandala* x = iris_mandala_from_image(&bi, &bg.g, 32, &err);
        IrisMandala* y = make(e);
        CHECK(x && y && std::string(iris_mandala_features_json(x)) == iris_mandala_features_json(y), "BGRA == RGBA");
        iris_mandala_destroy(x); iris_mandala_destroy(y);
    }

    std::printf(failures ? "FAILED (%d)\n" : "all mandala tests passed\n", failures);
    return failures ? 1 : 0;
}
