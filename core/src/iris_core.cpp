// iris_core.cpp — C++ port of the Python prototype (iris_pipeline/*.py).
// Only OpenCV core + imgproc + photo (inpaint) are used, all of which ship in the
// official OpenCV iOS framework and the OpenCV Android SDK.
//
// Every function names its Python counterpart; keep them in sync.

#include "iris/iris_core.hpp"

#include <opencv2/imgproc.hpp>
#include <opencv2/photo.hpp>
#if CV_VERSION_MAJOR >= 5
// OpenCV 5 moved contourArea / arcLength / minEnclosingCircle into the geometry module.
#include <opencv2/geometry.hpp>
#endif

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <set>

#include "config.hpp"
#include "json.hpp"

namespace iris {

namespace {

constexpr double PI = 3.14159265358979323846;

inline int py_round(double x) { return int(std::nearbyint(x)); }  // Python round(): half to even
inline int odd(int v) { return v | 1; }

// ---------------------------------------------------------------- small statistics
double median_of(std::vector<double> v) {  // numpy median (mean of two middles)
    if (v.empty()) return std::numeric_limits<double>::quiet_NaN();
    size_t n = v.size(), m = n / 2;
    std::nth_element(v.begin(), v.begin() + m, v.end());
    double hi = v[m];
    if (n % 2) return hi;
    double lo = *std::max_element(v.begin(), v.begin() + m);
    return 0.5 * (lo + hi);
}

double percentile_of(std::vector<double> v, double q) {  // numpy percentile, linear
    if (v.empty()) return 0;
    std::sort(v.begin(), v.end());
    double pos = q / 100.0 * double(v.size() - 1);
    size_t i = size_t(std::floor(pos));
    double f = pos - double(i);
    if (i + 1 >= v.size()) return v.back();
    return v[i] + f * (v[i + 1] - v[i]);
}

double std_of(const std::vector<double>& v) {  // population std (numpy default)
    if (v.empty()) return 0;
    double m = std::accumulate(v.begin(), v.end(), 0.0) / double(v.size());
    double s = 0;
    for (double x : v) s += (x - m) * (x - m);
    return std::sqrt(s / double(v.size()));
}

std::vector<double> masked_values(const cv::Mat& f32, const cv::Mat& mask) {
    std::vector<double> out;
    for (int y = 0; y < f32.rows; ++y) {
        const float* p = f32.ptr<float>(y);
        const uchar* m = mask.ptr<uchar>(y);
        for (int x = 0; x < f32.cols; ++x)
            if (m[x]) out.push_back(p[x]);
    }
    return out;
}

// ---------------------------------------------------------------- circles.py
cv::Mat sample(const cv::Mat& img, const cv::Mat& xs, const cv::Mat& ys) {
    cv::Mat fx = xs.reshape(1, 1), fy = ys.reshape(1, 1), out;
    cv::remap(img, out, fx, fy, cv::INTER_LINEAR, cv::BORDER_REPLICATE);
    return out.reshape(1, xs.rows);
}

std::vector<double> thetas(const std::vector<std::pair<double, double>>& sectors, int n = 48) {
    std::vector<double> th;
    for (auto& s : sectors) {
        double a = s.first * PI / 180.0, b = s.second * PI / 180.0;
        for (int i = 0; i < n; ++i) th.push_back(a + (b - a) * i / n);
    }
    return th;
}

std::pair<Circle, double> daugman_pass(const cv::Mat& gray, Circle c0, double center_range,
                                       double r_lo, double r_hi,
                                       const std::vector<std::pair<double, double>>& sectors,
                                       double step, int stride) {
    std::vector<double> th = thetas(sectors);
    std::vector<float> radii;
    for (double r = std::max(1.0, r_lo); r < r_hi; r += step) radii.push_back(float(r));
    if (radii.size() < 3) return {c0, -1e9};
    const int R = int(radii.size()), T = int(th.size());
    std::vector<float> sn(T), cs(T);
    for (int t = 0; t < T; ++t) { sn[t] = float(std::sin(th[t])); cs[t] = float(-std::cos(th[t])); }
    int d = std::max(0, py_round(center_range));
    double best_v = -1e9;
    Circle best = c0;
    cv::Mat xs(R, T, CV_32F), ys(R, T, CV_32F);
    for (int dy = -d; dy <= d; dy += stride) {
        for (int dx = -d; dx <= d; dx += stride) {
            double cx = c0.cx + dx, cy = c0.cy + dy;
            for (int i = 0; i < R; ++i) {
                float* px = xs.ptr<float>(i);
                float* py = ys.ptr<float>(i);
                for (int t = 0; t < T; ++t) {
                    px[t] = float(cx + radii[i] * sn[t]);
                    py[t] = float(cy + radii[i] * cs[t]);
                }
            }
            cv::Mat v = sample(gray, xs, ys);
            cv::Mat prof;
            cv::reduce(v, prof, 1, cv::REDUCE_AVG, CV_32F);   // R x 1
            cv::Mat der(R - 1, 1, CV_32F);
            for (int i = 0; i < R - 1; ++i)
                der.at<float>(i) = float((prof.at<float>(i + 1) - prof.at<float>(i)) / step);
            cv::GaussianBlur(der, der, cv::Size(1, 5), 1.0);
            double mx; cv::Point loc;
            cv::minMaxLoc(der, nullptr, &mx, nullptr, &loc);
            if (mx > best_v) {
                best_v = mx;
                best = {cx, cy, radii[loc.y] + step / 2};
            }
        }
    }
    return {best, best_v};
}

std::pair<Circle, double> daugman(const cv::Mat& gray, Circle c0, double center_range, double r_lo,
                                  double r_hi, const std::vector<std::pair<double, double>>& sectors) {
    int stride = std::max(1, py_round(center_range) / 4);
    Circle c = daugman_pass(gray, c0, center_range, r_lo, r_hi, sectors, 1.0, stride).first;
    return daugman_pass(gray, c, stride, c.r - 3, c.r + 3, sectors, 0.5, 1);
}

// ---------------------------------------------------------------- localize.py
bool pupil_seed(const cv::Mat& g, double& x, double& y, double& r) {
    std::vector<double> vals;
    vals.reserve(g.total());
    for (int i = 0; i < g.rows; ++i)
        for (int j = 0; j < g.cols; ++j) vals.push_back(g.at<uchar>(i, j));
    double base = percentile_of(vals, 0.1);
    double best_score = 0;
    bool found = false;
    for (int dt : {12, 25, 40}) {
        cv::Mat m = g <= base + dt;          // 255 / 0
        m = m / 255;
        cv::morphologyEx(m, m, cv::MORPH_CLOSE, cv::getStructuringElement(cv::MORPH_ELLIPSE, {7, 7}));
        cv::morphologyEx(m, m, cv::MORPH_OPEN, cv::getStructuringElement(cv::MORPH_ELLIPSE, {3, 3}));
        std::vector<std::vector<cv::Point>> cnts;
        cv::findContours(m, cnts, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_NONE);
        for (auto& c : cnts) {
            double area = cv::contourArea(c);
            if (area < 30 || area > 0.25 * double(g.total())) continue;
            double per = cv::arcLength(c, true);
            double circ = 4 * PI * area / std::max(per * per, 1e-6);
            cv::Point2f cc; float rr;
            cv::minEnclosingCircle(c, cc, rr);
            double fill = area / (PI * rr * rr + 1e-6);
            if (circ < 0.6 || fill < 0.6) continue;
            double score = std::sqrt(area) * circ * fill;
            if (score > best_score) {
                best_score = score; x = cc.x; y = cc.y; r = std::sqrt(area / PI); found = true;
            }
        }
    }
    return found;
}

}  // namespace

bool locate_closeup(const cv::Mat& bgr, const std::string& side, EyeLocation& out) {
    double scale = 480.0 / std::max(bgr.rows, bgr.cols);
    cv::Mat small, g, gf;
    cv::resize(bgr, small, cv::Size(), scale, scale, cv::INTER_AREA);
    cv::cvtColor(small, g, cv::COLOR_BGR2GRAY);
    cv::medianBlur(g, g, 5);
    cv::GaussianBlur(g, gf, {5, 5}, 1.5);
    gf.convertTo(gf, CV_32F);
    const std::vector<std::pair<double, double>> lateral = {{55, 125}, {235, 305}};
    double x = 0, y = 0, rp = 0;
    if (pupil_seed(g, x, y, rp) && rp >= 3) {
        double r_hi = std::min(5.0 * rp, 0.48 * std::min(g.rows, g.cols));
        auto res = daugman(gf, {x, y, 3 * rp}, 0.12 * 3 * rp, 1.6 * rp, r_hi, lateral);
        if (res.second > 2.0) {
            out = {side, res.first.cx / scale, res.first.cy / scale, res.first.r / scale, {}, "pupil_seed"};
            return true;
        }
    }
    int mn = std::min(g.rows, g.cols);
    std::vector<cv::Vec3f> circles;
    cv::HoughCircles(g, circles, cv::HOUGH_GRADIENT, 1.5, mn, 80, 25, int(mn * 0.10), int(mn * 0.48));
    if (circles.empty()) return false;
    double hr = circles[0][2];
    auto res = daugman(gf, {circles[0][0], circles[0][1], hr}, 0.25 * hr, 0.7 * hr,
                       std::min(1.4 * hr, 0.48 * mn), lateral);
    out = {side, res.first.cx / scale, res.first.cy / scale, res.first.r / scale, {}, "hough"};
    return true;
}

namespace {

// ---------------------------------------------------------------- segment.py
struct Segmentation {
    std::string side;
    cv::Mat crop;            // BGR
    double crop_scale = 1;
    cv::Mat M;               // 2x3 src->crop
    Circle pupil, iris;      // crop px
    cv::Mat valid;           // uint8 0/255
    double iris_diameter_src = 0;
    double sharpness = 0, glare_fraction = 0, occlusion = 0, limbus_edge = 0, pupil_edge = 0;
    bool eyelid_from_landmarks = false;
};

cv::Mat glare_mask(const cv::Mat& bgr) {
    cv::Mat hsv, m;
    cv::cvtColor(bgr, hsv, cv::COLOR_BGR2HSV);
    cv::inRange(hsv, cv::Scalar(0, 0, cfg::GLARE_V), cv::Scalar(255, cfg::GLARE_S, 255), m);
    cv::dilate(m, m, cv::getStructuringElement(cv::MORPH_ELLIPSE, {5, 5}));
    return m;
}

cv::Mat ring_mask(cv::Size sz, const Circle& pupil, const Circle& iris) {
    cv::Mat m = cv::Mat::zeros(sz, CV_8U);
    cv::circle(m, {py_round(iris.cx), py_round(iris.cy)}, py_round(iris.r), 255, -1);
    cv::circle(m, {py_round(pupil.cx), py_round(pupil.cy)}, py_round(pupil.r), 0, -1);
    return m;
}

Segmentation segment_once(const cv::Mat& img, const EyeLocation& eye, bool wide) {
    Segmentation sg;
    sg.side = eye.side;
    double side = cfg::CROP_SCALE * 2.0 * eye.r;
    int outsz = int(std::min<double>(py_round(side), cfg::CROP_MAX_SIDE));
    double s = outsz / side;
    const double m[6] = {s, 0, outsz / 2.0 - s * eye.cx, 0, s, outsz / 2.0 - s * eye.cy};
    sg.M = cv::Mat(2, 3, CV_64F, const_cast<double*>(m)).clone();
    cv::warpAffine(img, sg.crop, sg.M, {outsz, outsz}, s < 1 ? cv::INTER_AREA : cv::INTER_LINEAR,
                   cv::BORDER_REPLICATE);
    sg.crop_scale = s;

    const int S = outsz;
    double k = double(cfg::SEG_SIZE) / S;
    cv::Mat seg, gray, gray_f;
    cv::resize(sg.crop, seg, {cfg::SEG_SIZE, cfg::SEG_SIZE}, 0, 0, cv::INTER_AREA);
    cv::cvtColor(seg, gray, cv::COLOR_BGR2GRAY);
    double r0 = eye.r * s * k;
    cv::Mat glare_seg = glare_mask(seg), disc = cv::Mat::zeros(glare_seg.size(), CV_8U);
    cv::circle(disc, {cfg::SEG_SIZE / 2, cfg::SEG_SIZE / 2}, int(0.9 * r0 * (wide ? 0.8 : 1.0)), 255, -1);
    cv::bitwise_and(glare_seg, disc, glare_seg);
    cv::inpaint(gray, glare_seg, gray_f, 3, cv::INPAINT_TELEA);
    cv::GaussianBlur(gray_f, gray_f, {5, 5}, 1.2);
    gray_f.convertTo(gray_f, CV_32F);

    Circle c0{cfg::SEG_SIZE / 2.0, cfg::SEG_SIZE / 2.0, r0};
    double lo = wide ? cfg::LIMBUS_WIDE_LO : cfg::LIMBUS_LO, hi = wide ? cfg::LIMBUS_WIDE_HI : cfg::LIMBUS_HI;
    auto ir = daugman(gray_f, c0, (wide ? 0.2 : cfg::CENTER_SEARCH) * r0, lo * r0, hi * r0,
                      {{45, 135}, {225, 315}});
    Circle iris = ir.first;
    auto pr = daugman(gray_f, {iris.cx, iris.cy, 0}, 0.08 * iris.r, cfg::PUPIL_RATIO_LO * iris.r,
                      cfg::PUPIL_RATIO_HI * iris.r, {{0, 360}});
    Circle pupil = pr.first;

    sg.iris = {iris.cx / k, iris.cy / k, iris.r / k};
    sg.pupil = {pupil.cx / k, pupil.cy / k, pupil.r / k};
    cv::Mat ring = ring_mask(sg.crop.size(), sg.pupil, sg.iris);
    cv::Mat glare = glare_mask(sg.crop), notg;
    cv::bitwise_not(glare, notg);
    cv::bitwise_and(ring, notg, sg.valid);
    if (eye.eyelid.size() >= 3) {
        std::vector<cv::Point2f> poly;
        cv::transform(eye.eyelid, poly, sg.M);
        std::vector<cv::Point> ip;
        for (auto& p : poly) ip.emplace_back(py_round(p.x), py_round(p.y));
        cv::Mat lid = cv::Mat::zeros(sg.crop.size(), CV_8U);
        cv::fillPoly(lid, std::vector<std::vector<cv::Point>>{ip}, 255);
        cv::bitwise_and(sg.valid, lid, sg.valid);
        sg.eyelid_from_landmarks = true;
    }
    double ring_px = std::max(1, cv::countNonZero(ring));
    cv::Mat rg;
    cv::bitwise_and(ring, glare, rg);
    sg.glare_fraction = cv::countNonZero(rg) / ring_px;
    sg.occlusion = 1.0 - cv::countNonZero(sg.valid) / ring_px;
    cv::Mat lap;
    cv::Laplacian(gray, lap, CV_64F);
    cv::Scalar mu, sd;
    cv::meanStdDev(lap, mu, sd);
    sg.sharpness = sd[0] * sd[0];
    sg.limbus_edge = ir.second;
    sg.pupil_edge = pr.second;
    sg.iris_diameter_src = 2 * sg.iris.r / s;
    return sg;
}

Segmentation segment(const cv::Mat& img, const EyeLocation& eye) {
    bool wide = eye.source != "landmarks";
    Segmentation sg = segment_once(img, eye, wide);
    double src_r = sg.iris.r / sg.crop_scale;
    if (std::abs(src_r - eye.r) / eye.r > 0.12) {
        EyeLocation e2 = eye;
        e2.cx = eye.cx + (sg.iris.cx - sg.crop.cols / 2.0) / sg.crop_scale;
        e2.cy = eye.cy + (sg.iris.cy - sg.crop.rows / 2.0) / sg.crop_scale;
        e2.r = src_r;
        sg = segment_once(img, e2, false);
    }
    return sg;
}

std::string level_for(double d) {
    if (d >= cfg::LEVEL_DETAILED_PX) return "detailed";
    if (d >= cfg::LEVEL_BASIC_PX) return "basic";
    if (d >= cfg::MIN_IRIS_DIAMETER_PX) return "color_only";
    return "";
}

// rounded like the Python quality dict, so the gate decides identically
std::vector<std::string> quality_gate(const Segmentation& s) {
    auto r = [](double v, int d) { double p = std::pow(10.0, d); return std::nearbyint(v * p) / p; };
    std::vector<std::string> h;
    if (s.iris_diameter_src < cfg::MIN_IRIS_DIAMETER_PX) h.push_back("closer");
    if (r(s.sharpness, 1) < cfg::MIN_SHARPNESS) h.push_back("hold_still");
    if (r(s.glare_fraction, 3) > cfg::MAX_GLARE_FRACTION) h.push_back("less_light");
    if (r(s.occlusion, 3) > cfg::MAX_OCCLUSION) h.push_back("open_eye_wider");
    if (r(s.limbus_edge, 2) < 1.0) h.push_back("iris_not_found");
    return h;
}

// ---------------------------------------------------------------- normalize.py
struct WhiteBalance {
    std::string method = "none", reason;
    double gains[3] = {1, 1, 1};
    int sclera_px = 0;
};

cv::Mat sclera_white_balance(const Segmentation& sg, WhiteBalance& wb) {
    const cv::Mat& crop = sg.crop;
    cv::Mat hsv;
    cv::cvtColor(crop, hsv, cv::COLOR_BGR2HSV);
    cv::Mat cand = cv::Mat::zeros(crop.size(), CV_8U);
    std::vector<double> v;
    for (int y = 0; y < crop.rows; ++y) {
        for (int x = 0; x < crop.cols; ++x) {
            float dx = float(x) - float(sg.iris.cx), dy = float(y) - float(sg.iris.cy);
            float rr = std::sqrt(dx * dx + dy * dy) / float(sg.iris.r);
            double ang = std::fmod(std::atan2(double(dx), double(-dy)) * 180.0 / PI + 360.0, 360.0);
            bool lateral = (ang > 50 && ang < 130) || (ang > 230 && ang < 310);
            const cv::Vec3b& h = hsv.at<cv::Vec3b>(y, x);
            if (rr > 1.12f && rr < 1.45f && lateral && h[1] < 70 && h[2] < cfg::GLARE_V) {
                cand.at<uchar>(y, x) = 1;
                v.push_back(h[2]);
            }
        }
    }
    if (v.size() < 150) { wb.method = "none"; wb.reason = "sclera_not_visible"; return crop.clone(); }
    double p60 = percentile_of(v, 60);
    std::vector<double> ch[3];
    for (int y = 0; y < crop.rows; ++y)
        for (int x = 0; x < crop.cols; ++x)
            if (cand.at<uchar>(y, x) && hsv.at<cv::Vec3b>(y, x)[2] >= p60) {
                const cv::Vec3b& p = crop.at<cv::Vec3b>(y, x);
                for (int c = 0; c < 3; ++c) ch[c].push_back(p[c]);
            }
    double med[3];
    for (int c = 0; c < 3; ++c) med[c] = median_of(ch[c]);
    double mean = (med[0] + med[1] + med[2]) / 3.0;
    for (int c = 0; c < 3; ++c) wb.gains[c] = std::clamp(mean / std::max(med[c], 1.0), 0.6, 1.6);
    wb.method = "sclera";
    wb.sclera_px = int(ch[0].size());
    cv::Mat out(crop.size(), CV_8UC3);
    for (int y = 0; y < crop.rows; ++y)
        for (int x = 0; x < crop.cols; ++x) {
            const cv::Vec3b& p = crop.at<cv::Vec3b>(y, x);
            cv::Vec3b& o = out.at<cv::Vec3b>(y, x);
            for (int c = 0; c < 3; ++c)   // float32 multiply, clip, truncate — like numpy
                o[c] = uchar(std::clamp(float(p[c]) * float(wb.gains[c]), 0.0f, 255.0f));
        }
    return out;
}

void unwrap(const Segmentation& sg, const cv::Mat& image, int W, int H, cv::Mat& strip, cv::Mat& valid) {
    cv::Mat mx(H, W, CV_32F), my(H, W, CV_32F);
    for (int j = 0; j < W; ++j) {
        float th = float((j + 0.5f) / W * 2 * float(PI));
        float sn = std::sin(th), cs = -std::cos(th);
        float px = float(sg.pupil.cx + sg.pupil.r * sn), py = float(sg.pupil.cy + sg.pupil.r * cs);
        float ix = float(sg.iris.cx + sg.iris.r * sn), iy = float(sg.iris.cy + sg.iris.r * cs);
        for (int i = 0; i < H; ++i) {
            float r = (i + 0.5f) / H;
            mx.at<float>(i, j) = (1 - r) * px + r * ix;
            my.at<float>(i, j) = (1 - r) * py + r * iy;
        }
    }
    cv::remap(image, strip, mx, my, cv::INTER_LINEAR, cv::BORDER_REPLICATE);
    cv::remap(sg.valid, valid, mx, my, cv::INTER_NEAREST, cv::BORDER_CONSTANT, 0);
}

cv::Mat to_lab(const cv::Mat& bgr) {  // L 0..100, a/b centred on 0
    cv::Mat lab;
    cv::cvtColor(bgr, lab, cv::COLOR_BGR2Lab);
    lab.convertTo(lab, CV_32FC3);
    for (int y = 0; y < lab.rows; ++y)
        for (int x = 0; x < lab.cols; ++x) {
            cv::Vec3f& p = lab.at<cv::Vec3f>(y, x);
            p[0] *= 100.0f / 255.0f; p[1] -= 128.0f; p[2] -= 128.0f;
        }
    return lab;
}

cv::Mat strip_eyelid_mask(const cv::Mat& strip, const cv::Mat& valid) {
    const int H = valid.rows, W = valid.cols;
    cv::Mat lab = to_lab(strip);
    std::vector<bool> lateral(W);
    for (int j = 0; j < W; ++j) {
        double deg = (j + 0.5) / W * 360;
        lateral[j] = (deg > 60 && deg < 120) || (deg > 240 && deg < 300);
    }
    std::vector<double> ch[3];
    for (int i = int(0.3 * H); i < int(0.7 * H); ++i)
        for (int j = 0; j < W; ++j)
            if (lateral[j]) { auto p = lab.at<cv::Vec3f>(i, j); for (int c = 0; c < 3; ++c) ch[c].push_back(p[c]); }
    double ref[3];
    for (int c = 0; c < 3; ++c) ref[c] = median_of(ch[c]);
    cv::Mat de(H, W, CV_32F);
    for (int i = 0; i < H; ++i)
        for (int j = 0; j < W; ++j) {
            auto p = lab.at<cv::Vec3f>(i, j);
            float a = p[0] - float(ref[0]), b = p[1] - float(ref[1]), c = p[2] - float(ref[2]);
            de.at<float>(i, j) = std::sqrt(a * a + b * b + c * c);
        }
    cv::blur(de, de, {9, 3});
    cv::Mat depth(1, W, CV_8U);
    for (int j = 0; j < W; ++j) {
        int d = 0;
        if (!lateral[j]) {
            int i = H - 1;
            while (i > 0 && (de.at<float>(i, j) > 28 || lab.at<cv::Vec3f>(i, j)[0] < 12)) --i;
            d = H - 1 - i;
        }
        depth.at<uchar>(j) = uchar(std::min(d, 255));
    }
    cv::medianBlur(depth, depth, 5);
    cv::Mat out = valid.clone();
    for (int j = 0; j < W; ++j) {
        int d = depth.at<uchar>(j);
        if (d > 2)
            for (int i = H - d; i < H; ++i) out.at<uchar>(i, j) = 0;
    }
    return out;
}

std::vector<double> column_profile(const cv::Mat& bgr) {
    cv::Mat g;
    cv::cvtColor(bgr, g, cv::COLOR_BGR2GRAY);
    g.convertTo(g, CV_32F);
    cv::Mat m;
    cv::reduce(g, m, 0, cv::REDUCE_AVG, CV_64F);
    std::vector<double> v(m.cols);
    double mean = 0;
    for (int j = 0; j < m.cols; ++j) { v[j] = m.at<double>(j); mean += v[j]; }
    mean /= m.cols;
    for (double& x : v) x -= mean;
    return v;
}

int align_rotation(const cv::Mat& ref, const cv::Mat& strip) {
    auto a = column_profile(ref), b = column_profile(strip);
    const int n = int(a.size());
    int best = 0;
    double bv = -std::numeric_limits<double>::infinity();
    for (int k = 0; k < n; ++k) {      // circular cross-correlation c[k] = sum a[i+k] b[i]
        double s = 0;
        for (int i = 0; i < n; ++i) s += a[(i + k) % n] * b[i];
        if (s > bv) { bv = s; best = k; }
    }
    if (std::min(best, n - best) > n / 24) return 0;
    return best;
}

cv::Mat roll_cols(const cv::Mat& m, int k) {
    if (k == 0) return m.clone();
    cv::Mat out(m.size(), m.type());
    int W = m.cols;
    m.colRange(0, W - k).copyTo(out.colRange(k, W));
    m.colRange(W - k, W).copyTo(out.colRange(0, k));
    return out;
}

void fuse(const std::vector<cv::Mat>& strips, const std::vector<cv::Mat>& valids, cv::Mat& strip, cv::Mat& valid) {
    if (strips.size() == 1) { strip = strips[0].clone(); valid = valids[0].clone(); return; }
    const int N = int(strips.size());
    std::vector<cv::Mat> S(N), V(N);
    for (int f = 0; f < N; ++f) {
        int k = align_rotation(strips[0], strips[f]);
        S[f] = roll_cols(strips[f], k);
        V[f] = roll_cols(valids[f], k);
    }
    const int H = strips[0].rows, W = strips[0].cols;
    strip.create(H, W, CV_8UC3);
    valid.create(H, W, CV_8U);
    std::vector<double> vs, all;
    for (int i = 0; i < H; ++i)
        for (int j = 0; j < W; ++j) {
            int cnt = 0;
            for (int f = 0; f < N; ++f) cnt += V[f].at<uchar>(i, j) > 0;
            for (int c = 0; c < 3; ++c) {
                vs.clear(); all.clear();
                for (int f = 0; f < N; ++f) {
                    double p = S[f].at<cv::Vec3b>(i, j)[c];
                    all.push_back(p);
                    if (V[f].at<uchar>(i, j)) vs.push_back(p);
                }
                double m = vs.empty() ? median_of(all) : median_of(vs);
                strip.at<cv::Vec3b>(i, j)[c] = uchar(std::clamp(m, 0.0, 255.0));   // truncation like astype
            }
            valid.at<uchar>(i, j) = cnt >= std::max(1, N / 2) ? 255 : 0;
        }
}

// ---------------------------------------------------------------- features.py
const std::map<std::string, std::string> COLOR_UK = {
    {"blue", "блакитний"}, {"gray_blue", "сіро-блакитний"}, {"gray", "сірий"}, {"green", "зелений"},
    {"hazel", "горіховий"}, {"amber", "бурштиновий"}, {"light_brown", "світло-карий"},
    {"brown", "карий"}, {"dark_brown", "темно-карий"}};
const std::map<std::string, std::string> SPOT_UK = {{"orange", "помаранчева"}, {"brown", "коричнева"}, {"dark", "темна"}};
const std::map<std::string, std::string> RAYID_UK = {{"flower", "Квітка"}, {"jewel", "Самоцвіт"},
                                                     {"stream", "Потік"}, {"shaker", "Трясун"}};

cv::Mat masked_blur(const cv::Mat& img, const cv::Mat& valid, cv::Size k) {
    cv::Mat m;
    valid.convertTo(m, CV_32F, 1.0 / 255.0);
    cv::threshold(m, m, 0, 1, cv::THRESH_BINARY);
    cv::Mat num, den;
    if (img.channels() == 3) {
        cv::Mat m3; cv::merge(std::vector<cv::Mat>{m, m, m}, m3);
        cv::blur(img.mul(m3), num, k);
        cv::blur(m, den, k);
        cv::max(den, 1e-3, den);
        cv::Mat d3; cv::merge(std::vector<cv::Mat>{den, den, den}, d3);
        return num / d3;
    }
    cv::blur(img.mul(m), num, k);
    cv::blur(m, den, k);
    cv::max(den, 1e-3, den);
    return num / den;
}

double col_to_clock(double x, int W) {
    double deg = (x + 0.5) / W * 360.0;
    double c = std::nearbyint(deg / 30.0 * 2) / 2;
    return c == 0 ? 12.0 : c;
}

int row_to_zone(double y, int H) {
    return std::min(cfg::N_ZONES, 1 + int(std::floor((y + 0.5) / H * cfg::N_ZONES)));
}

std::string name_color(double L, double a, double b) {
    double chroma = std::hypot(a, b);
    if (chroma < 6) return L >= 40 ? "gray" : "dark_brown";
    if (b < 0) return chroma >= 10 ? "blue" : "gray_blue";
    if (a < 0) return L >= 35 ? "green" : "hazel";
    if (a < 4) return "hazel";
    if (chroma > 35 && L >= 45) return "amber";
    if (L >= 45) return "light_brown";
    if (L >= 28) return "brown";
    return "dark_brown";
}

Json lab_json(const double* v) {
    Json a = Json::array();
    for (int i = 0; i < 3; ++i) a.push(Json::number(v[i], 1));
    return a;
}

void median_lab(const cv::Mat& lab, const cv::Mat& mask, double out[3]) {
    std::vector<double> ch[3];
    for (int y = 0; y < lab.rows; ++y)
        for (int x = 0; x < lab.cols; ++x)
            if (mask.at<uchar>(y, x)) { auto p = lab.at<cv::Vec3f>(y, x); for (int c = 0; c < 3; ++c) ch[c].push_back(p[c]); }
    for (int c = 0; c < 3; ++c) out[c] = median_of(ch[c]);
}

Json color_features(const cv::Mat& lab, const cv::Mat& valid, double c_rho) {
    const int H = valid.rows, W = valid.cols;
    cv::Mat cil = cv::Mat::zeros(H, W, CV_8U), pup = cv::Mat::zeros(H, W, CV_8U), v = valid > 0;
    double cl = std::max(c_rho + 0.05, 0.35), pu = std::max(c_rho - 0.02, 0.1);
    for (int i = 0; i < H; ++i) {
        double rho = (i + 0.5) / H;
        for (int j = 0; j < W; ++j) {
            if (!v.at<uchar>(i, j)) continue;
            if (rho > cl && rho < 0.9) cil.at<uchar>(i, j) = 1;
            if (rho > 0.05 && rho < pu) pup.at<uchar>(i, j) = 1;
        }
    }
    int ncil = cv::countNonZero(cil), npup = cv::countNonZero(pup), nv = cv::countNonZero(v);
    double base[3];
    median_lab(lab, ncil > 50 ? cil : v, base);
    std::string key = name_color(base[0], base[1], base[2]);

    // k-means sample: lab[v][::step], row-major order like numpy boolean indexing
    int stepk = std::max(1, nv / 20000);
    std::vector<cv::Vec3f> px;
    int idx = 0;
    for (int i = 0; i < H; ++i)
        for (int j = 0; j < W; ++j)
            if (v.at<uchar>(i, j)) { if (idx % stepk == 0) px.push_back(lab.at<cv::Vec3f>(i, j)); ++idx; }
    const int K = cfg::KMEANS_K, N = int(px.size());
    std::vector<int> order(N);
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return px[a][0] < px[b][0]; });
    std::vector<cv::Vec3d> ctr(K);
    for (int k = 0; k < K; ++k) ctr[k] = px[order[int((k + 0.5) / K * (N - 1))]];
    std::vector<int> lbl(N);
    for (int it = 0; it < cfg::KMEANS_ITERS; ++it) {
        for (int n = 0; n < N; ++n) {
            double bd = 1e300; int bk = 0;
            for (int k = 0; k < K; ++k) {
                double d = 0;
                for (int c = 0; c < 3; ++c) { double t = px[n][c] - ctr[k][c]; d += t * t; }
                if (d < bd) { bd = d; bk = k; }
            }
            lbl[n] = bk;
        }
        for (int k = 0; k < K; ++k) {
            cv::Vec3d s(0, 0, 0); int c = 0;
            for (int n = 0; n < N; ++n) if (lbl[n] == k) { s += cv::Vec3d(px[n]); ++c; }
            if (c) ctr[k] = s / c;
        }
    }
    std::vector<int> cnt(K, 0);
    for (int n = 0; n < N; ++n) cnt[lbl[n]]++;
    std::vector<int> pk(K);
    std::iota(pk.begin(), pk.end(), 0);
    std::stable_sort(pk.begin(), pk.end(), [&](int a, int b) { return cnt[a] > cnt[b]; });
    Json palette = Json::array();
    for (int k : pk) {
        double c[3] = {ctr[k][0], ctr[k][1], ctr[k][2]};
        palette.push(Json::object().set("key", Json::string(name_color(c[0], c[1], c[2])))
                         .set("lab", lab_json(c)).set("share", Json::number(double(cnt[k]) / N, 3)));
    }
    Json het = Json::object().set("present", Json::boolean(false));
    if (npup > 50 && ncil > 50) {
        double in[3], outc[3];
        median_lab(lab, pup, in);
        median_lab(lab, cil, outc);
        double de = std::sqrt((in[0] - outc[0]) * (in[0] - outc[0]) + (in[1] - outc[1]) * (in[1] - outc[1]) +
                              (in[2] - outc[2]) * (in[2] - outc[2]));
        bool present = de >= cfg::HETEROCHROMIA_DE;
        het = Json::object().set("present", Json::boolean(present)).set("delta_e", Json::number(de, 1));
        if (present) {
            std::string ik = name_color(in[0], in[1], in[2]);
            het.set("color", Json::string(ik)).set("color_uk", Json::string(COLOR_UK.at(ik)));
        }
    }
    Json out = Json::object();
    out.set("base_color", Json::object().set("key", Json::string(key)).set("label_uk", Json::string(COLOR_UK.at(key)))
                              .set("lab", lab_json(base)));
    out.set("palette", palette);
    out.set("central_heterochromia", het);
    return out;
}

Json collarette(const cv::Mat& L, const cv::Mat& valid, double& rho_out, bool& detected) {
    const int H = L.rows, W = L.cols, nb = cfg::COLLARETTE_BINS;
    int lo = int(cfg::COLLARETTE_LO * H), hi = int(cfg::COLLARETTE_HI * H);
    cv::Mat Ls;
    cv::GaussianBlur(L, Ls, {0, 0}, W / 360.0 * 2, H / 64.0);
    cv::Mat gy = cv::abs(Ls.rowRange(1, H) - Ls.rowRange(0, H - 1));
    std::vector<double> pos(nb, std::nan("")), strength(nb, 0.0);
    for (int b = 0; b < nb; ++b) {
        int c0 = b * W / nb, c1 = (b + 1) * W / nb;
        double vm = cv::countNonZero(valid(cv::Range(lo, hi), cv::Range(c0, c1))) / double((hi - lo) * (c1 - c0));
        if (vm < 0.6) continue;
        cv::Mat prof;
        cv::reduce(gy(cv::Range(lo, hi), cv::Range(c0, c1)), prof, 1, cv::REDUCE_AVG, CV_64F);
        double mx; cv::Point loc;
        cv::minMaxLoc(prof, nullptr, &mx, nullptr, &loc);
        pos[b] = double(lo + loc.y + 1) / H;
        strength[b] = mx;
    }
    std::vector<double> okp, oks;
    for (int b = 0; b < nb; ++b) if (!std::isnan(pos[b])) { okp.push_back(pos[b]); oks.push_back(strength[b]); }
    detected = int(okp.size()) >= nb / 4;
    if (!detected) return Json::object().set("detected", Json::boolean(false));
    double med = median_of(okp), spread = std_of(okp), s_med = median_of(oks);
    std::vector<int> breaks;
    for (int b = 0; b < nb; ++b)
        if (!std::isnan(pos[b]) && (strength[b] < 0.35 * s_med || std::abs(pos[b] - med) > 0.12)) breaks.push_back(b);
    std::set<double> clocks;
    std::vector<int> run;
    auto flush = [&]() {
        if (!run.empty()) {
            double centre = (run.front() + run.back() + 1) / 2.0 * (double(W) / nb);
            clocks.insert(col_to_clock(centre - 0.5, W));
        }
    };
    for (int b : breaks) {
        if (run.empty() || b == run.back() + 1) { run.push_back(b); continue; }
        flush();
        run.assign(1, b);
    }
    flush();
    Json br = Json::array();
    for (double c : clocks) br.push(Json::number(c, 1));
    rho_out = med;
    bool even = spread < 0.04;
    return Json::object().set("detected", Json::boolean(true)).set("rho", Json::number(med, 3))
        .set("irregularity", Json::number(spread, 3)).set("shape", Json::string(even ? "even" : "irregular"))
        .set("shape_uk", Json::string(even ? "рівний" : "нерівний")).set("breaks_at_clock", br)
        .set("coverage", Json::number(double(okp.size()) / nb, 2));
}

struct Comp { int label, x, y, w, h, area; double cx, cy; };

std::vector<Comp> components(const cv::Mat& bin, cv::Mat& labels) {
    cv::Mat stats, cents;
    int n = cv::connectedComponentsWithStats(bin, labels, stats, cents, 8, CV_32S);
    std::vector<Comp> out;
    for (int i = 1; i < n; ++i)
        out.push_back({i, stats.at<int>(i, cv::CC_STAT_LEFT), stats.at<int>(i, cv::CC_STAT_TOP),
                       stats.at<int>(i, cv::CC_STAT_WIDTH), stats.at<int>(i, cv::CC_STAT_HEIGHT),
                       stats.at<int>(i, cv::CC_STAT_AREA), cents.at<double>(i, 0), cents.at<double>(i, 1)});
    return out;
}

cv::Mat highpass(const cv::Mat& L, const cv::Mat& valid) {
    const int H = L.rows, W = L.cols;
    return L - masked_blur(L, valid, {odd(std::max(3, W / 32)), odd(std::max(3, H / 4))});
}

template <class T>
void sort_by_clock_zone(std::vector<std::pair<std::pair<double, int>, T>>& v) {
    std::stable_sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.first < b.first; });
}

Json lacunae(const cv::Mat& L, const cv::Mat& valid, int& count, double& area_sum) {
    const int H = L.rows, W = L.cols;
    cv::Mat bg = masked_blur(L, valid, {odd(std::max(3, W / 12)), odd(std::max(3, H / 16))});
    cv::Mat d = bg - L;
    double tex = std_of(masked_values(d, valid));
    double delta = std::max(cfg::LACUNA_DARK_DELTA, 2.2 * tex);
    cv::Mat dark = (d > delta) & (valid > 0);
    dark.rowRange(0, int(0.06 * H)).setTo(0);
    dark.rowRange(int(0.94 * H), H).setTo(0);
    dark = dark / 255;
    cv::Mat k3 = cv::Mat::ones(3, 3, CV_8U);
    cv::morphologyEx(dark, dark, cv::MORPH_OPEN, k3);
    cv::morphologyEx(dark, dark, cv::MORPH_CLOSE, k3);
    cv::Mat labels;
    std::vector<std::pair<std::pair<double, int>, Json>> items;
    double total = double(W) * H;
    count = 0; area_sum = 0;
    for (auto& c : components(dark, labels)) {
        double frac = c.area / total;
        if (frac < cfg::LACUNA_MIN_AREA || frac > 0.08) continue;
        if (c.h > 3 * c.w) continue;
        if (c.w > 4 * c.h) continue;
        if (double(c.area) / (c.w * c.h) < 0.35) continue;
        double s = 0;
        for (int i = c.y; i < c.y + c.h; ++i)
            for (int j = c.x; j < c.x + c.w; ++j)
                if (labels.at<int>(i, j) == c.label) s += d.at<float>(i, j);
        double contrast = s / c.area;
        std::string size = frac < 0.002 ? "small" : (frac < 0.006 ? "medium" : "large");
        std::string size_uk = size == "small" ? "мала" : (size == "medium" ? "середня" : "велика");
        double clock = col_to_clock(c.cx, W);
        int zone = row_to_zone(c.cy, H);
        Json r = Json::object().set("clock", Json::number(clock, 1)).set("zone", Json::integer(zone))
                     .set("size", Json::string(size)).set("size_uk", Json::string(size_uk))
                     .set("area_fraction", Json::number(frac, 4))
                     .set("confidence", Json::number(std::min(1.0, contrast / (2.5 * delta)), 2));
        items.push_back({{clock, zone}, r});
        ++count; area_sum += std::nearbyint(frac * 1e4) / 1e4;
    }
    sort_by_clock_zone(items);
    Json out = Json::array();
    for (auto& it : items) out.push(it.second);
    return out;
}

Json pigment_spots(const cv::Mat& lab, const cv::Mat& valid, int& count) {
    const int H = valid.rows, W = valid.cols;
    cv::Mat bg = masked_blur(lab, valid, {odd(std::max(3, W / 24)), odd(std::max(3, H / 16))});
    cv::Mat spot = cv::Mat::zeros(H, W, CV_8U);
    for (int i = 0; i < H; ++i)
        for (int j = 0; j < W; ++j) {
            if (!valid.at<uchar>(i, j)) continue;
            auto p = lab.at<cv::Vec3f>(i, j);
            auto q = bg.at<cv::Vec3f>(i, j);
            double de = std::sqrt(double((p[0] - q[0]) * (p[0] - q[0]) + (p[1] - q[1]) * (p[1] - q[1]) +
                                         (p[2] - q[2]) * (p[2] - q[2])));
            double db = p[2] - q[2];
            double ch = std::hypot(p[1], p[2]), chb = std::hypot(q[1], q[2]);
            if (de > cfg::PIGMENT_DE && db > cfg::PIGMENT_DB && p[2] > 8 && ch - chb > cfg::PIGMENT_DB)
                spot.at<uchar>(i, j) = 1;
        }
    cv::morphologyEx(spot, spot, cv::MORPH_OPEN, cv::Mat::ones(2, 2, CV_8U));
    cv::Mat labels;
    std::vector<std::pair<std::pair<double, int>, Json>> items;
    double total = double(W) * H;
    for (auto& c : components(spot, labels)) {
        double frac = c.area / total;
        if (frac < cfg::PIGMENT_MIN_AREA || frac > cfg::PIGMENT_MAX_AREA) continue;
        if (std::max(c.w, c.h) > 3.5 * std::min(c.w, c.h)) continue;
        cv::Vec3d s(0, 0, 0);
        for (int i = c.y; i < c.y + c.h; ++i)
            for (int j = c.x; j < c.x + c.w; ++j)
                if (labels.at<int>(i, j) == c.label) s += cv::Vec3d(lab.at<cv::Vec3f>(i, j));
        s /= c.area;
        std::string kind = s[0] < 25 ? "dark" : ((s[2] > 25 && s[1] > 8) ? "orange" : "brown");
        double clock = col_to_clock(c.cx, W);
        int zone = row_to_zone(c.cy, H);
        items.push_back({{clock, zone}, Json::object().set("clock", Json::number(clock, 1)).set("zone", Json::integer(zone))
                                             .set("color", Json::string(kind)).set("color_uk", Json::string(SPOT_UK.at(kind)))
                                             .set("area_fraction", Json::number(frac, 4))});
    }
    sort_by_clock_zone(items);
    count = int(items.size());
    Json out = Json::array();
    for (auto& it : items) out.push(it.second);
    return out;
}

Json nerve_rings(const cv::Mat& L, const cv::Mat& valid, bool has_c, double c_rho) {
    const int H = L.rows, W = L.cols;
    cv::Mat hp = highpass(L, valid);
    cv::blur(hp, hp, {odd(std::max(3, W / 36)), 1});
    cv::Mat arcs = (hp < -2.5) & (valid > 0);
    arcs.rowRange(0, int(0.3 * H)).setTo(0);
    arcs.rowRange(int(0.9 * H), H).setTo(0);
    arcs = arcs / 255;
    double min_w = cfg::RING_MIN_EXTENT_DEG / 360.0 * W;
    std::vector<std::pair<double, double>> found;
    cv::Mat labels;
    for (auto& c : components(arcs, labels)) {
        if (c.w >= min_w && c.h <= 0.15 * H) {
            double rho = (c.cy + 0.5) / H;
            if (has_c && std::abs(rho - c_rho) < 0.05) continue;
            found.push_back({rho, double(c.w) / W * 360.0});
        }
    }
    std::sort(found.begin(), found.end());
    std::vector<std::pair<double, double>> rings;   // (rho rounded, extent)
    for (auto& f : found) {
        if (!rings.empty() && std::abs(rings.back().first - f.first) < 0.06)
            rings.back().second = std::nearbyint(std::min(360.0, rings.back().second + f.second));
        else
            rings.push_back({std::nearbyint(f.first * 1000) / 1000, std::nearbyint(f.second)});
    }
    Json arr = Json::array();
    for (auto& r : rings) arr.push(Json::object().set("rho", Json::number(r.first, 3)).set("extent_deg", Json::number(r.second, 1)));
    return Json::object().set("count", Json::integer(long(rings.size()))).set("rings", arr);
}

Json radii_solaris(const cv::Mat& L, const cv::Mat& valid) {
    const int H = L.rows, W = L.cols;
    cv::Mat hp = highpass(L, valid);
    cv::blur(hp, hp, {1, odd(std::max(3, H / 8))});
    auto vals = masked_values(hp, valid);
    double thr = vals.empty() ? 4.0 : std::max(4.0, 2.5 * std_of(vals));
    cv::Mat lines = (hp < -thr) & (valid > 0);
    lines = lines / 255;
    std::vector<double> found;
    cv::Mat labels;
    for (auto& c : components(lines, labels))
        if (c.h >= cfg::RADIUS_MIN_HEIGHT * H && c.w <= 0.02 * W && c.h >= 4 * c.w) found.push_back(col_to_clock(c.cx, W));
    std::sort(found.begin(), found.end());
    Json arr = Json::array();
    for (double c : found) arr.push(Json::number(c, 1));
    return Json::object().set("count", Json::integer(long(found.size()))).set("at_clock", arr);
}

double radial_coherence(const cv::Mat& L, const cv::Mat& valid) {
    const int W = L.cols;
    cv::Mat hp = L - masked_blur(L, valid, {odd(std::max(3, W / 64)), 1});
    cv::GaussianBlur(hp, hp, {0, 0}, 1.0);
    cv::Mat gx, gy, m;
    cv::Sobel(hp, gx, CV_32F, 1, 0, 3);
    cv::Sobel(hp, gy, CV_32F, 0, 1, 3);
    cv::erode(valid, m, cv::Mat::ones(7, 7, CV_8U));
    double ex = 0, ey = 0;
    bool any = false;
    for (int i = 0; i < L.rows; ++i)
        for (int j = 0; j < W; ++j)
            if (m.at<uchar>(i, j)) {
                any = true;
                double a = gx.at<float>(i, j), b = gy.at<float>(i, j);
                ex += a * a; ey += b * b;
            }
    if (!any) return 0;
    return (ex - ey) / std::max(ex + ey, 1e-6);
}

Json limbus_ring(const cv::Mat& L, const cv::Mat& valid) {
    const int H = L.rows;
    std::vector<double> outer, mid;
    for (int i = 0; i < H; ++i)
        for (int j = 0; j < L.cols; ++j) {
            if (!valid.at<uchar>(i, j)) continue;
            if (i >= int(0.9 * H)) outer.push_back(L.at<float>(i, j));
            else if (i >= int(0.6 * H) && i < int(0.85 * H)) mid.push_back(L.at<float>(i, j));
        }
    if (outer.size() < 50 || mid.size() < 50) return Json::object().set("present", Json::boolean(false));
    double d = median_of(mid) - median_of(outer);
    return Json::object().set("present", Json::boolean(d > 6.0)).set("darkening_L", Json::number(d, 1));
}

Json rayid_type(int n_lac, double lac_area, int n_pig, double coh) {
    double f = 0.6 * std::min(1.0, n_lac / 4.0) + 0.4 * std::min(1.0, lac_area / 0.03);
    double j = std::min(1.0, n_pig / 4.0);
    double s = std::max(0.0, std::min(1.0, (coh - 0.3) / 0.5)) * (1 - std::max(f, j));
    double sh = (f >= 0.5 && j >= 0.5) ? std::min(f, j) + 0.2 : 0.0;
    std::vector<std::pair<std::string, double>> sc = {{"flower", f}, {"jewel", j}, {"stream", s}, {"shaker", sh}};
    double mx = 0;
    for (auto& p : sc) mx = std::max(mx, p.second);
    if (mx < 0.15) sc[2].second = 0.15;
    size_t bi = 0;
    for (size_t i = 1; i < sc.size(); ++i) if (sc[i].second > sc[bi].second) bi = i;
    double total = 0;
    for (auto& p : sc) total += p.second;
    Json scores = Json::object();
    for (auto& p : sc) scores.set(p.first, Json::number(p.second, 2));
    return Json::object().set("value", Json::string(sc[bi].first)).set("label_uk", Json::string(RAYID_UK.at(sc[bi].first)))
        .set("confidence", Json::number(total > 0 ? sc[bi].second / total : 0.0, 2)).set("scores", scores);
}

Json extract(const cv::Mat& strip, const cv::Mat& valid, const std::string& level) {
    cv::Mat lab = to_lab(strip);
    cv::Mat L;
    cv::extractChannel(lab, L, 0);
    double c_rho = 0; bool has_c = false;
    Json col = collarette(L, valid, c_rho, has_c);
    Json feats = color_features(lab, valid, has_c && c_rho != 0 ? c_rho : 0.33);
    if (level == "color_only") {
        feats.set("level_note", Json::string("iris too small in frame: only colour is measured"));
        return feats;
    }
    int nlac = 0, npig = 0; double lac_area = 0;
    Json lac = lacunae(L, valid, nlac, lac_area);
    Json pig = pigment_spots(lab, valid, npig);
    double coh = radial_coherence(L, valid);
    feats.set("collarette", col).set("lacunae", lac).set("pigment_spots", pig)
        .set("nerve_rings", nerve_rings(L, valid, has_c, c_rho)).set("radii_solaris", radii_solaris(L, valid))
        .set("limbus_ring", limbus_ring(L, valid)).set("radial_fiber_coherence", Json::number(coh, 3));
    feats.set("rayid_type", rayid_type(nlac, lac_area, npig, coh));
    return feats;
}

void norm_size(const std::string& level, int& W, int& H) {
    if (level == "detailed") { W = cfg::NORM_W_DETAILED; H = cfg::NORM_H_DETAILED; }
    else if (level == "color_only") { W = cfg::NORM_W_COLOR; H = cfg::NORM_H_COLOR; }
    else { W = cfg::NORM_W_BASIC; H = cfg::NORM_H_BASIC; }
}

}  // namespace

// ---------------------------------------------------------------- pipeline.py
struct Analyzer::Impl {
    struct Side {
        std::vector<cv::Mat> strips, valids;
        std::vector<double> ratios, diameters, sharpness;
        std::vector<std::vector<std::string>> rejected;
        std::string level;
        bool has_wb = false;
        WhiteBalance wb;
        cv::Mat fused, fused_valid;
        Json passport;
        bool built = false;
    };
    std::map<std::string, Side> sides;   // keys "left" / "right"
    std::vector<std::string> order;      // first-seen order of sides (like Python dict)
};

Analyzer::Analyzer() : impl_(new Impl) {}
Analyzer::~Analyzer() { delete impl_; }
void Analyzer::reset() { delete impl_; impl_ = new Impl; }

FrameReport Analyzer::add_frame(const cv::Mat& bgr, const std::string& side, const std::vector<cv::Point2f>* iris5,
                                const std::vector<cv::Point2f>* eyelid) {
    FrameReport rep;
    EyeLocation eye;
    if (iris5 && iris5->size() == 5) {
        cv::Point2f c = (*iris5)[0];
        double r = 0;
        for (int i = 1; i < 5; ++i) r += cv::norm((*iris5)[i] - c);
        eye = {side, c.x, c.y, r / 4, eyelid ? *eyelid : std::vector<cv::Point2f>{}, "landmarks"};
    } else if (!locate_closeup(bgr, side, eye)) {
        rep.hints = {"iris_not_found"};
        if (!impl_->sides.count(side)) impl_->order.push_back(side);
        impl_->sides[side].rejected.push_back(rep.hints);
        impl_->sides[side].built = false;
        return rep;
    }
    if (!impl_->sides.count(side)) impl_->order.push_back(side);
    auto& b = impl_->sides[side];
    b.built = false;

    Segmentation sg = segment(bgr, eye);
    rep.hints = quality_gate(sg);
    std::string lvl = level_for(sg.iris_diameter_src);
    rep.iris_diameter_px = sg.iris_diameter_src;
    rep.sharpness = sg.sharpness;
    rep.iris_in_image = {(sg.iris.cx - sg.M.at<double>(0, 2)) / sg.crop_scale,
                         (sg.iris.cy - sg.M.at<double>(1, 2)) / sg.crop_scale, sg.iris.r / sg.crop_scale};
    if (!rep.hints.empty() || lvl.empty()) {
        if (rep.hints.empty()) rep.hints = {"closer"};
        b.rejected.push_back(rep.hints);
        return rep;
    }
    if (b.level.empty()) b.level = lvl;
    WhiteBalance wb;
    cv::Mat balanced = sclera_white_balance(sg, wb);
    if (!b.has_wb) { b.wb = wb; b.has_wb = true; }
    int W, H;
    norm_size(b.level, W, H);
    cv::Mat strip, valid;
    unwrap(sg, balanced, W, H, strip, valid);
    if (!sg.eyelid_from_landmarks) valid = strip_eyelid_mask(strip, valid);
    b.strips.push_back(strip);
    b.valids.push_back(valid);
    b.ratios.push_back(sg.pupil.r / sg.iris.r);
    b.diameters.push_back(sg.iris_diameter_src);
    b.sharpness.push_back(std::nearbyint(sg.sharpness * 10) / 10);
    rep.accepted = true;
    rep.level = b.level;
    return rep;
}

static double quality_score(double sharp, double diam, double occl, int frames) {
    double s = std::min(1.0, sharp / (3 * cfg::MIN_SHARPNESS));
    double z = std::min(1.0, diam / 600);
    double o = 1.0 - std::min(1.0, occl / 0.5);
    double f = std::min(1.0, frames / 5.0);
    return 0.3 * s + 0.3 * z + 0.25 * o + 0.15 * f;
}

std::string Analyzer::build_passport_json(int indent) {
    Json pp = Json::object();
    pp.set("schema", Json::string(cfg::SCHEMA)).set("pipeline_version", Json::string(cfg::PIPELINE_VERSION))
        .set("clock_convention", Json::string("12 at top, clockwise as seen on the photo (viewer facing the person)"))
        .set("zones", Json::integer(cfg::N_ZONES));
    Json rejected = Json::object();
    std::vector<double> scores;
    for (const std::string& side : impl_->order) {
        auto& b = impl_->sides[side];
        if (!b.strips.empty()) {
            if (!b.built) {
                fuse(b.strips, b.valids, b.fused, b.fused_valid);
                Json e = Json::object();
                e.set("level", Json::string(b.level));
                Json f = extract(b.fused, b.fused_valid, b.level);
                // copy feature keys in order
                for (const char* k : {"base_color", "palette", "central_heterochromia", "level_note", "collarette",
                                      "lacunae", "pigment_spots", "nerve_rings", "radii_solaris", "limbus_ring",
                                      "radial_fiber_coherence", "rayid_type"})
                    if (f.has(k)) e.set(k, f.get(k));
                double occl = 1.0 - double(cv::countNonZero(b.fused_valid)) / double(b.fused_valid.total());
                double diam = std::nearbyint(median_of(b.diameters) * 10) / 10;
                double sharp = std::nearbyint(median_of(b.sharpness) * 10) / 10;
                double occl_r = std::nearbyint(occl * 1000) / 1000;
                Json wb = Json::object().set("method", Json::string(b.wb.method));
                if (b.wb.method == "sclera") {
                    Json g = Json::array();
                    for (double v : b.wb.gains) g.push(Json::number(v, 3));
                    wb.set("gains_bgr", g).set("sclera_px", Json::integer(b.wb.sclera_px));
                } else {
                    wb.set("reason", Json::string(b.wb.reason));
                }
                double score = quality_score(sharp, diam, occl_r, int(b.strips.size()));
                e.set("pupil_iris_ratio", Json::number(median_of(b.ratios), 3));
                e.set("quality", Json::object().set("frames_used", Json::integer(long(b.strips.size())))
                                     .set("frames_rejected", Json::integer(long(b.rejected.size())))
                                     .set("iris_diameter_px", Json::number(diam, 1)).set("sharpness", Json::number(sharp, 1))
                                     .set("occlusion", Json::number(occl_r, 3)).set("white_balance", wb)
                                     .set("score", Json::number(score, 2)));
                b.passport = e;
                b.built = true;
            }
            pp.set(side, b.passport);
            scores.push_back(b.passport.get("quality").get("score").num());
        }
        if (!b.rejected.empty()) {
            Json arr = Json::array();
            for (auto& h : b.rejected) {
                Json a = Json::array();
                for (auto& s : h) a.push(Json::string(s));
                arr.push(a);
            }
            rejected.set(side, arr);
        }
    }
    double cq = 0;
    for (double s : scores) cq += s;
    pp.set("capture_quality", Json::number(scores.empty() ? 0.0 : cq / scores.size(), 2));
    if (pp.has("left") && pp.has("right")) {
        const Json &l = pp.get("left"), &r = pp.get("right");
        auto rnd = [](double v, int d) { double p = std::pow(10.0, d); return std::nearbyint(v * p) / p; };
        double d2 = 0;
        for (size_t i = 0; i < 3; ++i) {   // stored values are already rounded to 0.1, like Python
            double t = rnd(l.get("base_color").get("lab").at(i).num(), 1) - rnd(r.get("base_color").get("lab").at(i).num(), 1);
            d2 += t * t;
        }
        Json asym = Json::object().set("color_delta_e", Json::number(std::sqrt(d2), 1));
        if (l.has("rayid_type") && r.has("rayid_type")) {
            asym.set("rayid_type_differs", Json::boolean(l.get("rayid_type").get("value").str() != r.get("rayid_type").get("value").str()));
            asym.set("lacunae_count_diff", Json::integer(long(l.get("lacunae").size()) - long(r.get("lacunae").size())));
        }
        asym.set("pupil_ratio_diff", Json::number(rnd(l.get("pupil_iris_ratio").num(), 3) - rnd(r.get("pupil_iris_ratio").num(), 3), 3));
        pp.set("asymmetry", asym);
    }
    if (rejected.size()) pp.set("rejected_frames_hints", rejected);
    return pp.dump(indent);
}

bool Analyzer::debug_strip(const std::string& side, cv::Mat& strip, cv::Mat& valid) {
    auto it = impl_->sides.find(side);
    if (it == impl_->sides.end() || !it->second.built) return false;
    strip = it->second.fused;
    valid = it->second.fused_valid;
    return true;
}

bool find_iris(const cv::Mat& bgr, const std::string& side, const std::vector<cv::Point2f>* iris5,
               const std::vector<cv::Point2f>* eyelid, IrisCircles& out) {
    EyeLocation eye;
    if (iris5 && iris5->size() == 5) {
        cv::Point2f c = (*iris5)[0];
        double r = 0;
        for (int i = 1; i < 5; ++i) r += cv::norm((*iris5)[i] - c);
        eye = {side, c.x, c.y, r / 4, eyelid ? *eyelid : std::vector<cv::Point2f>{}, "landmarks"};
    } else if (!locate_closeup(bgr, side, eye)) {
        return false;
    }
    if (!(eye.r > 0)) return false;
    Segmentation sg = segment(bgr, eye);
    out.iris = {(sg.iris.cx - sg.M.at<double>(0, 2)) / sg.crop_scale, (sg.iris.cy - sg.M.at<double>(1, 2)) / sg.crop_scale,
                sg.iris.r / sg.crop_scale};
    out.pupil_r = sg.pupil.r / sg.crop_scale;
    return out.iris.r > 0;
}

const char* version() { return "0.1.0 (iris-passport/1)"; }

}  // namespace iris
