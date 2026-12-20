// C API wrapper (iris_passport.h) around iris::Analyzer.
#include <opencv2/imgproc.hpp>

#include <exception>
#include <string>
#include <vector>

#include "iris/iris_core.hpp"
#include "iris/iris_passport.h"

struct IrisSession {
    iris::Analyzer analyzer;
    std::string json;
    std::string error;
};

namespace {

bool to_bgr(const IrisImage* img, cv::Mat& out, std::string& err) {
    if (!img || !img->data || img->width <= 0 || img->height <= 0) { err = "empty image"; return false; }
    int ch, conv = -1;
    switch (img->format) {
        case IRIS_FMT_BGR: ch = 3; break;
        case IRIS_FMT_RGB: ch = 3; conv = cv::COLOR_RGB2BGR; break;
        case IRIS_FMT_BGRA: ch = 4; conv = cv::COLOR_BGRA2BGR; break;
        case IRIS_FMT_RGBA: ch = 4; conv = cv::COLOR_RGBA2BGR; break;
        case IRIS_FMT_GRAY: ch = 1; conv = cv::COLOR_GRAY2BGR; break;
        default: err = "unknown pixel format"; return false;
    }
    size_t stride = img->row_stride > 0 ? size_t(img->row_stride) : size_t(img->width) * ch;
    // wraps the caller's memory without copying; cvtColor/clone copies it
    cv::Mat src(img->height, img->width, CV_8UC(ch), const_cast<uint8_t*>(img->data), stride);
    if (conv < 0) out = src.clone();
    else cv::cvtColor(src, out, conv);
    return true;
}

}  // namespace

extern "C" {

const char* iris_version(void) { return iris::version(); }

IrisSession* iris_session_create(void) {
    try { return new IrisSession(); } catch (...) { return nullptr; }
}

void iris_session_destroy(IrisSession* s) { delete s; }

void iris_session_reset(IrisSession* s) {
    if (!s) return;
    s->analyzer.reset();
    s->json.clear();
    s->error.clear();
}

int32_t iris_session_add_frame(IrisSession* s, const IrisImage* img, int32_t eye, const IrisLandmarks* lm,
                               int32_t mirrored, IrisFrameResult* out) {
    if (!s) return -1;
    try {
        cv::Mat bgr;
        if (!to_bgr(img, bgr, s->error)) return -2;
        const int w = bgr.cols;
        if (mirrored) cv::flip(bgr, bgr, 1);
        std::vector<cv::Point2f> iris5, lid;
        if (lm) {
            auto fx = [&](float x) { return mirrored ? float(w - 1) - x : x; };
            for (int i = 0; i < 5; ++i) iris5.emplace_back(fx(lm->iris_xy[i][0]), lm->iris_xy[i][1]);
            for (int i = 0; i < lm->eyelid_count && i < 16; ++i) lid.emplace_back(fx(lm->eyelid_xy[i][0]), lm->eyelid_xy[i][1]);
        }
        const std::string side = eye == IRIS_EYE_LEFT ? "left" : "right";
        iris::FrameReport r = s->analyzer.add_frame(bgr, side, lm ? &iris5 : nullptr, lid.empty() ? nullptr : &lid);
        if (out) {
            out->accepted = r.accepted ? 1 : 0;
            out->hints = 0;
            for (auto& h : r.hints) {
                if (h == "closer") out->hints |= IRIS_HINT_CLOSER;
                else if (h == "hold_still") out->hints |= IRIS_HINT_HOLD_STILL;
                else if (h == "less_light") out->hints |= IRIS_HINT_LESS_LIGHT;
                else if (h == "open_eye_wider") out->hints |= IRIS_HINT_OPEN_EYE_WIDER;
                else if (h == "iris_not_found") out->hints |= IRIS_HINT_IRIS_NOT_FOUND;
            }
            double cx = r.iris_in_image.cx;
            if (mirrored) cx = (w - 1) - cx;     // back to the caller's (mirrored) preview coordinates
            out->iris_cx = float(cx);
            out->iris_cy = float(r.iris_in_image.cy);
            out->iris_r = float(r.iris_in_image.r);
            out->iris_diameter_px = float(r.iris_diameter_px);
            out->sharpness = float(r.sharpness);
            out->level = r.level == "detailed" ? 3 : r.level == "basic" ? 2 : r.level == "color_only" ? 1 : 0;
        }
        return 0;
    } catch (const std::exception& e) {
        s->error = e.what();
        return -3;
    } catch (...) {
        s->error = "unknown error";
        return -3;
    }
}

const char* iris_session_build_passport(IrisSession* s) {
    if (!s) return "{}";
    try {
        s->json = s->analyzer.build_passport_json(2);
    } catch (const std::exception& e) {
        s->error = e.what();
        s->json = "{\"error\":\"internal\"}";
    }
    return s->json.c_str();
}

const char* iris_last_error(IrisSession* s) { return s ? s->error.c_str() : "no session"; }

IrisMandala* iris_mandala_from_photo(const IrisImage* img, int32_t eye, const IrisLandmarks* lm, int32_t mirrored,
                                     int32_t petals, int32_t* err) {
    int32_t rc = IRIS_MANDALA_ERR_ARGS;
    IrisMandala* m = nullptr;
    try {
        cv::Mat bgr;
        std::string e;
        if (to_bgr(img, bgr, e)) {
            const int w = bgr.cols;
            if (mirrored) cv::flip(bgr, bgr, 1);
            std::vector<cv::Point2f> iris5, lid;
            if (lm) {
                auto fx = [&](float x) { return mirrored ? float(w - 1) - x : x; };
                for (int i = 0; i < 5; ++i) iris5.emplace_back(fx(lm->iris_xy[i][0]), lm->iris_xy[i][1]);
                for (int i = 0; i < lm->eyelid_count && i < 16; ++i) lid.emplace_back(fx(lm->eyelid_xy[i][0]), lm->eyelid_xy[i][1]);
            }
            iris::IrisCircles c;
            if (!iris::find_iris(bgr, eye == IRIS_EYE_LEFT ? "left" : "right", lm ? &iris5 : nullptr,
                                 lid.empty() ? nullptr : &lid, c)) {
                rc = IRIS_MANDALA_ERR_IRIS_NOT_FOUND;
            } else {
                IrisMandalaImage mi{bgr.data, bgr.cols, bgr.rows, int32_t(bgr.step[0]), IRIS_MANDALA_FMT_BGR};
                IrisMandalaGeometry g{c.iris.cx, c.iris.cy, c.iris.r, c.pupil_r};
                m = iris_mandala_from_image(&mi, &g, petals, &rc);
            }
        }
    } catch (...) { m = nullptr; rc = IRIS_MANDALA_ERR_ARGS; }
    if (err) *err = m ? IRIS_MANDALA_OK : rc;
    return m;
}

}  // extern "C"
