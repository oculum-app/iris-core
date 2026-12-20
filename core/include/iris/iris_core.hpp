// C++ API of the iris pipeline. Mobile apps use the C API (iris_passport.h);
// this header is for C++ callers, the CLI and tests.
#pragma once

#include <opencv2/core.hpp>

#include <string>
#include <vector>

namespace iris {

struct Circle {
    double cx = 0, cy = 0, r = 0;
};

struct EyeLocation {
    std::string side;                 // "left" | "right"
    double cx = 0, cy = 0, r = 0;     // rough iris circle, image px
    std::vector<cv::Point2f> eyelid;  // empty if unknown
    std::string source;               // "landmarks" | "pupil_seed" | "hough"
};

struct FrameReport {
    bool accepted = false;
    std::vector<std::string> hints;   // "closer", "hold_still", "less_light", "open_eye_wider", "iris_not_found"
    Circle iris_in_image;             // for the UI overlay
    double iris_diameter_px = 0;
    double sharpness = 0;
    std::string level;                // "", "color_only", "basic", "detailed"
};

// One analysis (both eyes, N frames each). Not thread-safe.
class Analyzer {
public:
    Analyzer();
    ~Analyzer();
    Analyzer(const Analyzer&) = delete;
    Analyzer& operator=(const Analyzer&) = delete;

    void reset();

    // bgr: CV_8UC3 image (already un-mirrored). side: "left" | "right".
    // landmarks: optional MediaPipe points in image px (5 iris + 16 eyelid points), may be null.
    FrameReport add_frame(const cv::Mat& bgr, const std::string& side,
                          const std::vector<cv::Point2f>* iris5 = nullptr,
                          const std::vector<cv::Point2f>* eyelid = nullptr);

    // Builds the iris-passport/1 JSON from all frames added so far.
    std::string build_passport_json(int indent = 2);

    // Debug access for the CLI: fused strip + valid mask of an eye (empty if none).
    bool debug_strip(const std::string& side, cv::Mat& strip, cv::Mat& valid);

private:
    struct Impl;
    Impl* impl_;
};

// Rough localisation for an eye close-up without a face (pupil seed + Daugman, Hough fallback).
bool locate_closeup(const cv::Mat& bgr, const std::string& side, EyeLocation& out);

struct IrisCircles {
    Circle iris;   // image px
    double pupil_r = 0;
};

// Finds the iris and pupil of ONE photo of one eye (same localisation + segmentation as Analyzer::add_frame,
// without any quality gate). iris5/eyelid: optional MediaPipe points in image px, may be null.
// Returns false if no iris was found.
bool find_iris(const cv::Mat& bgr, const std::string& side, const std::vector<cv::Point2f>* iris5,
               const std::vector<cv::Point2f>* eyelid, IrisCircles& out);

const char* version();

}  // namespace iris
