// Minimal ordered JSON builder (no dependencies). Numbers are rounded the same way
// the Python prototype does with round(x, n), so passports can be diffed directly.
#pragma once

#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace iris {

class Json {
public:
    enum Type { Null, Bool, Int, Num, Str, Arr, Obj };

    Json() : t_(Null) {}
    static Json boolean(bool b) { Json j; j.t_ = Bool; j.b_ = b; return j; }
    static Json integer(long long v) { Json j; j.t_ = Int; j.i_ = v; return j; }
    // number rounded to `decimals` digits, printed like Python's repr (always has a '.')
    static Json number(double v, int decimals = 6) {
        Json j; j.t_ = Num; j.d_ = v; j.dec_ = decimals; return j;
    }
    static Json string(std::string s) { Json j; j.t_ = Str; j.s_ = std::move(s); return j; }
    static Json array() { Json j; j.t_ = Arr; return j; }
    static Json object() { Json j; j.t_ = Obj; return j; }

    Json& push(Json v) { a_.push_back(std::move(v)); return *this; }
    Json& set(const std::string& k, Json v) {
        for (auto& kv : o_) if (kv.first == k) { kv.second = std::move(v); return *this; }
        o_.emplace_back(k, std::move(v));
        return *this;
    }
    bool has(const std::string& k) const {
        for (auto& kv : o_) if (kv.first == k) return true;
        return false;
    }
    const Json& get(const std::string& k) const {
        static Json null;
        for (auto& kv : o_) if (kv.first == k) return kv.second;
        return null;
    }
    const Json& at(size_t i) const { return a_.at(i); }
    Type type() const { return t_; }
    double num() const { return t_ == Int ? double(i_) : d_; }
    bool boolean_value() const { return b_; }
    const std::string& str() const { return s_; }
    size_t size() const { return t_ == Arr ? a_.size() : o_.size(); }

    std::string dump(int indent = 2) const { std::string out; write(out, indent, 0); return out; }

private:
    static void esc(std::string& out, const std::string& s) {
        out += '"';
        for (unsigned char c : s) {
            switch (c) {
                case '"': out += "\\\""; break;
                case '\\': out += "\\\\"; break;
                case '\n': out += "\\n"; break;
                case '\t': out += "\\t"; break;
                default:
                    if (c < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); out += b; }
                    else out += char(c);   // UTF-8 passes through (ensure_ascii=False)
            }
        }
        out += '"';
    }
    static void fmt_num(std::string& out, double v, int dec) {
        if (!std::isfinite(v)) { out += "null"; return; }
        double p = std::pow(10.0, dec);
        double r = std::nearbyint(v * p) / p;       // banker's rounding at .5, like Python
        if (r == 0) r = 0;                           // no "-0.0"
        char b[64];
        std::snprintf(b, sizeof b, "%.*f", dec, r);
        std::string s(b);
        if (s.find('.') != std::string::npos) {
            while (!s.empty() && s.back() == '0') s.pop_back();
            if (!s.empty() && s.back() == '.') s += '0';
        }
        out += s;
    }
    void write(std::string& out, int ind, int lvl) const {
        auto nl = [&](int l) { if (ind > 0) { out += '\n'; out.append(size_t(l * ind), ' '); } };
        switch (t_) {
            case Null: out += "null"; break;
            case Bool: out += b_ ? "true" : "false"; break;
            case Int: out += std::to_string(i_); break;
            case Num: fmt_num(out, d_, dec_); break;
            case Str: esc(out, s_); break;
            case Arr:
                if (a_.empty()) { out += "[]"; break; }
                out += '[';
                for (size_t i = 0; i < a_.size(); ++i) {
                    if (i) out += ',';
                    nl(lvl + 1); a_[i].write(out, ind, lvl + 1);
                }
                nl(lvl); out += ']';
                break;
            case Obj:
                if (o_.empty()) { out += "{}"; break; }
                out += '{';
                for (size_t i = 0; i < o_.size(); ++i) {
                    if (i) out += ',';
                    nl(lvl + 1); esc(out, o_[i].first); out += ind > 0 ? ": " : ":";
                    o_[i].second.write(out, ind, lvl + 1);
                }
                nl(lvl); out += '}';
                break;
        }
    }
    Type t_;
    bool b_ = false;
    long long i_ = 0;
    double d_ = 0;
    int dec_ = 6;
    std::string s_;
    std::vector<Json> a_;
    std::vector<std::pair<std::string, Json>> o_;
};

}  // namespace iris
