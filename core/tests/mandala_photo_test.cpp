// iris_mandala_from_photo: the iris is found by the core pipeline (no geometry from the caller).
#include <opencv2/imgproc.hpp>

#include <cstdio>
#include <string>

#include "iris/iris_passport.h"

static int failures = 0;
#define CHECK(c, msg) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, msg); ++failures; } } while (0)

// eye close-up: skin, sclera, blue-grey iris with amber ring, dark pupil, small glint
static cv::Mat eye_photo(int size = 900, double iris_r = 300) {
    cv::Mat img(size, size, CV_8UC3, cv::Scalar(110, 150, 215));   // skin (BGR)
    cv::Point c(size / 2, size / 2);
    cv::ellipse(img, c, {int(size * 0.48), int(size * 0.30)}, 0, 0, 360, cv::Scalar(235, 240, 245), -1, cv::LINE_AA);
    cv::circle(img, c, int(iris_r), cv::Scalar(150, 130, 95), -1, cv::LINE_AA);        // blue-grey iris
    cv::circle(img, c, int(iris_r * 0.45), cv::Scalar(50, 110, 170), -1, cv::LINE_AA); // amber inner ring
    cv::circle(img, c, int(iris_r * 0.30), cv::Scalar(18, 18, 20), -1, cv::LINE_AA);   // pupil
    cv::GaussianBlur(img, img, {5, 5}, 1.2);
    return img;
}

int main() {
    cv::Mat bgr = eye_photo();
    IrisImage img{bgr.data, bgr.cols, bgr.rows, int32_t(bgr.step[0]), IRIS_FMT_BGR};

    // 1. no landmarks: close-up localisation
    int32_t err = -1;
    IrisMandala* m = iris_mandala_from_photo(&img, IRIS_EYE_RIGHT, nullptr, 0, 32, &err);
    CHECK(m && err == 0, "from_photo (close-up)");
    if (m) {
        std::string f = iris_mandala_features_json(m);
        CHECK(f.find("iris-mandala-features/1") != std::string::npos, "features json");
        const char* svg = iris_mandala_svg(m, 256);
        CHECK(std::string(svg).rfind("<svg", 0) == 0, "svg");
        iris_mandala_destroy(m);
    }

    // 2. with landmarks (centre + 4 contour points on the iris circle)
    IrisLandmarks lm{};
    float cx = bgr.cols / 2.f, cy = bgr.rows / 2.f, r = 300;
    lm.iris_xy[0][0] = cx; lm.iris_xy[0][1] = cy;
    lm.iris_xy[1][0] = cx + r; lm.iris_xy[1][1] = cy;
    lm.iris_xy[2][0] = cx; lm.iris_xy[2][1] = cy - r;
    lm.iris_xy[3][0] = cx - r; lm.iris_xy[3][1] = cy;
    lm.iris_xy[4][0] = cx; lm.iris_xy[4][1] = cy + r;
    IrisMandala* m2 = iris_mandala_from_photo(&img, IRIS_EYE_RIGHT, &lm, 0, 32, &err);
    CHECK(m2 && err == 0, "from_photo (landmarks)");
    if (m2) {
        // pupil/iris ratio ~0.30/1.0 of the painted eye
        std::string f = iris_mandala_features_json(m2);
        size_t p = f.find("\"pupil_ratio\":");
        double ratio = p == std::string::npos ? 0 : std::atof(f.c_str() + p + 14);
        CHECK(ratio > 0.22 && ratio < 0.42, "pupil ratio found by the core");
        std::vector<uint8_t> px(256 * 256 * 4);
        CHECK(iris_mandala_render_rgba(m2, 256, 0, px.data()) == 0, "raster");
        iris_mandala_destroy(m2);
    }

    // 3. blank frame: iris not found, no crash
    cv::Mat blank(400, 400, CV_8UC3, cv::Scalar(128, 128, 128));
    IrisImage bi{blank.data, blank.cols, blank.rows, int32_t(blank.step[0]), IRIS_FMT_BGR};
    CHECK(iris_mandala_from_photo(&bi, IRIS_EYE_LEFT, nullptr, 0, 32, &err) == nullptr && err != 0, "blank photo rejected");

    // 4. bad arguments
    CHECK(iris_mandala_from_photo(nullptr, 0, nullptr, 0, 32, &err) == nullptr && err == IRIS_MANDALA_ERR_ARGS, "null image");

    // 5. mirrored frame gives a valid mandala too
    cv::Mat flipped;
    cv::flip(bgr, flipped, 1);
    IrisImage fi{flipped.data, flipped.cols, flipped.rows, int32_t(flipped.step[0]), IRIS_FMT_BGR};
    IrisMandala* m3 = iris_mandala_from_photo(&fi, IRIS_EYE_RIGHT, nullptr, 1, 32, &err);
    CHECK(m3 && err == 0, "mirrored");
    iris_mandala_destroy(m3);

    std::printf(failures ? "FAILED (%d)\n" : "mandala photo tests passed\n", failures);
    return failures ? 1 : 0;
}
