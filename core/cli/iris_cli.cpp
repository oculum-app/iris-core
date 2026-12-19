// iris_cli — local test tool for the C++ core. Goes through the same C API the apps use.
//
//   iris_cli --right r1.jpg r2.jpg --left l1.jpg [-o passport.json] [--mirrored]
//            [--landmarks lm.json]
//
// --landmarks: JSON produced by tools/landmarks_to_json.py (MediaPipe on the desktop),
// so face photos can be tested without a phone. Without it, frames are treated as
// eye close-ups (pupil seed + Daugman), exactly like the app's macro mode.
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "iris/iris_core.hpp"
#include "iris/iris_passport.h"

namespace {

// Tiny reader for the landmarks file: {"<file name>": {"left": {"iris": [[x,y]*5], "eyelid": [[x,y]*16]}, "right": {...}}}
struct LM { IrisLandmarks lm{}; bool ok = false; };

std::vector<float> numbers_after(const std::string& s, size_t pos, size_t count) {
    std::vector<float> v;
    while (v.size() < count && pos < s.size()) {
        while (pos < s.size() && !(isdigit((unsigned char)s[pos]) || s[pos] == '-' || s[pos] == '.')) ++pos;
        size_t end = pos;
        while (end < s.size() && (isdigit((unsigned char)s[end]) || s[end] == '-' || s[end] == '.' || s[end] == 'e' || s[end] == 'E')) ++end;
        if (end > pos) v.push_back(std::stof(s.substr(pos, end - pos)));
        pos = end;
    }
    return v;
}

LM find_landmarks(const std::string& json, const std::string& file, const std::string& side) {
    LM out;
    std::string base = file.substr(file.find_last_of("/\\") + 1);
    size_t f = json.find("\"" + base + "\"");
    if (f == std::string::npos) return out;
    size_t sd = json.find("\"" + side + "\"", f);
    if (sd == std::string::npos) return out;
    size_t ir = json.find("\"iris\"", sd), el = json.find("\"eyelid\"", sd);
    if (ir == std::string::npos) return out;
    auto a = numbers_after(json, ir + 6, 10);
    if (a.size() < 10) return out;
    for (int i = 0; i < 5; ++i) { out.lm.iris_xy[i][0] = a[2 * i]; out.lm.iris_xy[i][1] = a[2 * i + 1]; }
    if (el != std::string::npos) {
        auto b = numbers_after(json, el + 8, 32);
        if (b.size() == 32) {
            for (int i = 0; i < 16; ++i) { out.lm.eyelid_xy[i][0] = b[2 * i]; out.lm.eyelid_xy[i][1] = b[2 * i + 1]; }
            out.lm.eyelid_count = 16;
        }
    }
    out.ok = true;
    return out;
}

std::string hints_str(int h) {
    std::string s;
    const char* names[] = {"closer", "hold_still", "less_light", "open_eye_wider", "iris_not_found"};
    for (int i = 0; i < 5; ++i) if (h & (1 << i)) { if (!s.empty()) s += ","; s += names[i]; }
    return s;
}

}  // namespace

int main(int argc, char** argv) {
    std::vector<std::string> left, right;
    std::string out_path, lm_path;
    bool mirrored = false;
    std::vector<std::string>* cur = nullptr;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--left") cur = &left;
        else if (a == "--right") cur = &right;
        else if (a == "-o" && i + 1 < argc) { out_path = argv[++i]; cur = nullptr; }
        else if (a == "--landmarks" && i + 1 < argc) { lm_path = argv[++i]; cur = nullptr; }
        else if (a == "--mirrored") { mirrored = true; cur = nullptr; }
        else if (a == "--version") { std::cout << iris_version() << "\n"; return 0; }
        else if (cur) cur->push_back(a);
        else { std::cerr << "unknown argument: " << a << "\n"; return 2; }
    }
    if (left.empty() && right.empty()) {
        std::cerr << "usage: iris_cli --right r1.jpg [r2.jpg ...] --left l1.jpg [...] [-o passport.json]\n"
                     "                [--mirrored] [--landmarks lm.json]\n";
        return 2;
    }
    std::string lm_json;
    if (!lm_path.empty()) { std::ifstream f(lm_path); std::stringstream ss; ss << f.rdbuf(); lm_json = ss.str(); }

    IrisSession* s = iris_session_create();
    for (auto& [side, files] : std::vector<std::pair<int, std::vector<std::string>*>>{{IRIS_EYE_RIGHT, &right}, {IRIS_EYE_LEFT, &left}}) {
        for (auto& path : *files) {
            cv::Mat img = cv::imread(path, cv::IMREAD_COLOR);
            if (img.empty()) { std::cerr << "cannot read " << path << "\n"; continue; }
            IrisImage im{img.data, img.cols, img.rows, int32_t(img.step[0]), IRIS_FMT_BGR};
            LM lm;
            if (!lm_json.empty()) lm = find_landmarks(lm_json, path, side == IRIS_EYE_LEFT ? "left" : "right");
            IrisFrameResult r{};
            int rc = iris_session_add_frame(s, &im, side, lm.ok ? &lm.lm : nullptr, mirrored ? 1 : 0, &r);
            if (rc != 0) { std::cerr << path << ": error " << iris_last_error(s) << "\n"; continue; }
            std::cerr << path << ": " << (r.accepted ? "accepted" : "rejected (" + hints_str(r.hints) + ")")
                      << "  iris d=" << int(r.iris_diameter_px) << "px sharp=" << int(r.sharpness) << "\n";
        }
    }
    const char* json = iris_session_build_passport(s);
    if (out_path.empty()) std::cout << json << "\n";
    else { std::ofstream(out_path) << json; std::cerr << "wrote " << out_path << "\n"; }
    iris_session_destroy(s);
    return 0;
}
