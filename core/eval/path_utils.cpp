#include "eval/path_utils.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <numbers>
#include <string>

namespace codlustrator::eval {

namespace {

// Converts an SVG elliptical arc from (x1, y1) to (x2, y2) into 1..4 cubic Bezier segments
// following W3C SVG 1.1 Appendix F.6.5 & F.6.6.
void append_svg_arc_as_cubics(double x1, double y1, double rx_in, double ry_in,
                              double x_axis_rot_deg, bool large_arc, bool sweep, double x2,
                              double y2, std::vector<EvaluatedPathCommand>& out) {
    if (std::abs(x2 - x1) < 1e-9 && std::abs(y2 - y1) < 1e-9) {
        return;
    }
    double rx = std::abs(rx_in);
    double ry = std::abs(ry_in);
    if (rx < 1e-9 || ry < 1e-9) {
        out.push_back(EvaluatedPathCommand{'L', 0, 0, 0, 0, x2, y2});
        return;
    }

    const double phi = x_axis_rot_deg * std::numbers::pi / 180.0;
    const double cos_phi = std::cos(phi);
    const double sin_phi = std::sin(phi);

    // Step 1: Compute (x1', y1')
    const double dx2 = (x1 - x2) * 0.5;
    const double dy2 = (y1 - y2) * 0.5;
    const double x1p = cos_phi * dx2 + sin_phi * dy2;
    const double y1p = -sin_phi * dx2 + cos_phi * dy2;

    // Step 2: Ensure radii are large enough (F.6.6.3)
    const double rx2 = rx * rx;
    const double ry2 = ry * ry;
    const double x1p2 = x1p * x1p;
    const double y1p2 = y1p * y1p;
    const double lambda = x1p2 / rx2 + y1p2 / ry2;
    if (lambda > 1.0) {
        const double s = std::sqrt(lambda);
        rx *= s;
        ry *= s;
    }

    // Step 3: Compute (cx', cy')
    const double rx2_adj = rx * rx;
    const double ry2_adj = ry * ry;
    const double num = std::max(0.0, rx2_adj * ry2_adj - rx2_adj * y1p2 - ry2_adj * x1p2);
    const double den = rx2_adj * y1p2 + ry2_adj * x1p2;
    const double coef = ((large_arc == sweep) ? -1.0 : 1.0) *
                        (den > 1e-12 ? std::sqrt(num / den) : 0.0);
    const double cxp = coef * (rx * y1p / ry);
    const double cyp = coef * -(ry * x1p / rx);

    // Step 4: Compute (cx, cy)
    const double cx = cos_phi * cxp - sin_phi * cyp + (x1 + x2) * 0.5;
    const double cy = sin_phi * cxp + cos_phi * cyp + (y1 + y2) * 0.5;

    auto vec_angle = [](double ux, double uy, double vx, double vy) -> double {
        const double dot = ux * vx + uy * vy;
        const double len = std::hypot(ux, uy) * std::hypot(vx, vy);
        double c = (len > 1e-12) ? std::clamp(dot / len, -1.0, 1.0) : 1.0;
        double ang = std::acos(c);
        if (ux * vy - uy * vx < 0.0) ang = -ang;
        return ang;
    };

    const double ux = (x1p - cxp) / rx;
    const double uy = (y1p - cyp) / ry;
    const double vx = (-x1p - cxp) / rx;
    const double vy = (-y1p - cyp) / ry;

    const double theta1 = vec_angle(1.0, 0.0, ux, uy);
    double dtheta = vec_angle(ux, uy, vx, vy);
    if (!sweep && dtheta > 0.0) {
        dtheta -= 2.0 * std::numbers::pi;
    } else if (sweep && dtheta < 0.0) {
        dtheta += 2.0 * std::numbers::pi;
    }

    const int segs = std::max(1, static_cast<int>(std::ceil(std::abs(dtheta) / (std::numbers::pi * 0.5))));
    const double delta = dtheta / static_cast<double>(segs);
    const double alpha = (4.0 / 3.0) * std::tan(delta * 0.25);

    auto map_pt = [&](double ex, double ey) -> Vec2 {
        return Vec2{
            cos_phi * (rx * ex) - sin_phi * (ry * ey) + cx,
            sin_phi * (rx * ex) + cos_phi * (ry * ey) + cy,
        };
    };

    double t = theta1;
    for (int i = 0; i < segs; ++i) {
        const double t_next = t + delta;
        const double cos_t = std::cos(t);
        const double sin_t = std::sin(t);
        const double cos_n = std::cos(t_next);
        const double sin_n = std::sin(t_next);

        const Vec2 p1 = map_pt(cos_t - alpha * sin_t, sin_t + alpha * cos_t);
        const Vec2 p2 = map_pt(cos_n + alpha * sin_n, sin_n - alpha * cos_n);
        const Vec2 p3 = (i + 1 == segs) ? Vec2{x2, y2} : map_pt(cos_n, sin_n);

        out.push_back(EvaluatedPathCommand{'C', p1.x, p1.y, p2.x, p2.y, p3.x, p3.y});
        t = t_next;
    }
}

Vec2 eval_cubic(Vec2 p0, Vec2 p1, Vec2 p2, Vec2 p3, double t) noexcept {
    const double u = 1.0 - t;
    const double u2 = u * u;
    const double t2 = t * t;
    return Vec2{
        u2 * u * p0.x + 3.0 * u2 * t * p1.x + 3.0 * u * t2 * p2.x + t2 * t * p3.x,
        u2 * u * p0.y + 3.0 * u2 * t * p1.y + 3.0 * u * t2 * p2.y + t2 * t * p3.y,
    };
}

Vec2 normalize_vec(double dx, double dy) noexcept {
    const double len = std::hypot(dx, dy);
    if (len < 1e-12) return Vec2{1.0, 0.0};
    return Vec2{dx / len, dy / len};
}

} // namespace

std::vector<EvaluatedPathCommand> parse_svg_path_d_checked(std::string_view d,
                                                           std::string& out_error) {
    out_error.clear();
    std::vector<EvaluatedPathCommand> out;
    size_t i = 0;

    auto skip_ws = [&]() {
        while (i < d.size() && (d[i] == ' ' || d[i] == '\t' || d[i] == '\n' || d[i] == '\r' ||
                                d[i] == ',')) {
            ++i;
        }
    };

    auto has_number = [&]() -> bool {
        skip_ws();
        if (i >= d.size()) return false;
        const char c = d[i];
        return (c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.';
    };

    bool parse_failed = false;
    auto read_number = [&]() -> double {
        if (!has_number()) {
            if (!parse_failed) {
                std::string msg = "expected numeric coordinate in SVG path";
                if (i < d.size() && d[i] == '$') {
                    msg += " (hint: use \"${$var}\" for embedded expressions in SVG path strings; "
                           "bare $var works only as a full-value ref)";
                }
                out_error = std::move(msg);
                parse_failed = true;
            }
            return 0.0;
        }
        skip_ws();
        size_t start = i;
        if (i < d.size() && (d[i] == '+' || d[i] == '-')) ++i;
        while (i < d.size() && d[i] >= '0' && d[i] <= '9') ++i;
        if (i < d.size() && d[i] == '.') {
            ++i;
            while (i < d.size() && d[i] >= '0' && d[i] <= '9') ++i;
        }
        if (i < d.size() && (d[i] == 'e' || d[i] == 'E')) {
            ++i;
            if (i < d.size() && (d[i] == '+' || d[i] == '-')) ++i;
            while (i < d.size() && d[i] >= '0' && d[i] <= '9') ++i;
        }
        std::string tmp(d.substr(start, i - start));
        // Tolerate trailing canonical 'px' suffix (e.g. from Length-interpolated string vars).
        if (i + 1 < d.size() && d[i] == 'p' && d[i + 1] == 'x') {
            const bool next_is_alpha =
                (i + 2 < d.size()) &&
                ((d[i + 2] >= 'a' && d[i + 2] <= 'z') || (d[i + 2] >= 'A' && d[i + 2] <= 'Z'));
            if (!next_is_alpha) {
                i += 2;
            }
        }
        return std::strtod(tmp.c_str(), nullptr);
    };

    auto read_flag = [&]() -> bool {
        skip_ws();
        if (i < d.size() && (d[i] == '0' || d[i] == '1')) {
            return d[i++] == '1';
        }
        return read_number() != 0.0;
    };

    double cur_x = 0.0, cur_y = 0.0;
    double start_x = 0.0, start_y = 0.0;
    double last_cp_x = 0.0, last_cp_y = 0.0;
    char last_cmd = 0;
    char cmd = 0;

    while (i < d.size() && !parse_failed) {
        skip_ws();
        if (i >= d.size()) break;
        if ((d[i] >= 'A' && d[i] <= 'Z') || (d[i] >= 'a' && d[i] <= 'z')) {
            cmd = d[i++];
        } else if (cmd == 0) {
            std::string msg = std::string("unexpected token '") + d[i] +
                              "' (expected SVG path command)";
            if (d[i] == '$') {
                msg += " (hint: use \"${$var}\" for embedded expressions in SVG path strings; "
                       "bare $var works only as a full-value ref)";
            }
            out_error = std::move(msg);
            parse_failed = true;
            break;
        }

        if (cmd == 'Z' || cmd == 'z') {
            out.push_back(EvaluatedPathCommand{'Z', 0, 0, 0, 0, start_x, start_y});
            cur_x = start_x;
            cur_y = start_y;
            last_cmd = cmd;
            cmd = 0;
            continue;
        }

        bool rel = (cmd >= 'a' && cmd <= 'z');
        char up = rel ? static_cast<char>(cmd - 'a' + 'A') : cmd;

        if (up == 'M') {
            double x = read_number();
            double y = read_number();
            if (rel) {
                x += cur_x;
                y += cur_y;
            }
            out.push_back(EvaluatedPathCommand{'M', 0, 0, 0, 0, x, y});
            cur_x = start_x = x;
            cur_y = start_y = y;
            last_cmd = cmd;
            cmd = rel ? 'l' : 'L';
        } else if (up == 'L') {
            double x = read_number();
            double y = read_number();
            if (rel) {
                x += cur_x;
                y += cur_y;
            }
            out.push_back(EvaluatedPathCommand{'L', 0, 0, 0, 0, x, y});
            cur_x = x;
            cur_y = y;
            last_cmd = cmd;
        } else if (up == 'H') {
            double x = read_number();
            if (rel) x += cur_x;
            out.push_back(EvaluatedPathCommand{'L', 0, 0, 0, 0, x, cur_y});
            cur_x = x;
            last_cmd = cmd;
        } else if (up == 'V') {
            double y = read_number();
            if (rel) y += cur_y;
            out.push_back(EvaluatedPathCommand{'L', 0, 0, 0, 0, cur_x, y});
            cur_y = y;
            last_cmd = cmd;
        } else if (up == 'C') {
            double x1 = read_number(), y1 = read_number();
            double x2 = read_number(), y2 = read_number();
            double x = read_number(), y = read_number();
            if (rel) {
                x1 += cur_x;
                y1 += cur_y;
                x2 += cur_x;
                y2 += cur_y;
                x += cur_x;
                y += cur_y;
            }
            out.push_back(EvaluatedPathCommand{'C', x1, y1, x2, y2, x, y});
            last_cp_x = x2;
            last_cp_y = y2;
            cur_x = x;
            cur_y = y;
            last_cmd = cmd;
        } else if (up == 'S') {
            double x1 = cur_x, y1 = cur_y;
            if (last_cmd == 'C' || last_cmd == 'c' || last_cmd == 'S' || last_cmd == 's') {
                x1 = 2.0 * cur_x - last_cp_x;
                y1 = 2.0 * cur_y - last_cp_y;
            }
            double x2 = read_number(), y2 = read_number();
            double x = read_number(), y = read_number();
            if (rel) {
                x2 += cur_x;
                y2 += cur_y;
                x += cur_x;
                y += cur_y;
            }
            out.push_back(EvaluatedPathCommand{'C', x1, y1, x2, y2, x, y});
            last_cp_x = x2;
            last_cp_y = y2;
            cur_x = x;
            cur_y = y;
            last_cmd = cmd;
        } else if (up == 'Q') {
            double qx = read_number(), qy = read_number();
            double x = read_number(), y = read_number();
            if (rel) {
                qx += cur_x;
                qy += cur_y;
                x += cur_x;
                y += cur_y;
            }
            const double c1x = cur_x + (2.0 / 3.0) * (qx - cur_x);
            const double c1y = cur_y + (2.0 / 3.0) * (qy - cur_y);
            const double c2x = x + (2.0 / 3.0) * (qx - x);
            const double c2y = y + (2.0 / 3.0) * (qy - y);
            out.push_back(EvaluatedPathCommand{'C', c1x, c1y, c2x, c2y, x, y});
            last_cp_x = qx;
            last_cp_y = qy;
            cur_x = x;
            cur_y = y;
            last_cmd = cmd;
        } else if (up == 'T') {
            double qx = cur_x, qy = cur_y;
            if (last_cmd == 'Q' || last_cmd == 'q' || last_cmd == 'T' || last_cmd == 't') {
                qx = 2.0 * cur_x - last_cp_x;
                qy = 2.0 * cur_y - last_cp_y;
            }
            double x = read_number(), y = read_number();
            if (rel) {
                x += cur_x;
                y += cur_y;
            }
            const double c1x = cur_x + (2.0 / 3.0) * (qx - cur_x);
            const double c1y = cur_y + (2.0 / 3.0) * (qy - cur_y);
            const double c2x = x + (2.0 / 3.0) * (qx - x);
            const double c2y = y + (2.0 / 3.0) * (qy - y);
            out.push_back(EvaluatedPathCommand{'C', c1x, c1y, c2x, c2y, x, y});
            last_cp_x = qx;
            last_cp_y = qy;
            cur_x = x;
            cur_y = y;
            last_cmd = cmd;
        } else if (up == 'A') {
            const double rx = read_number();
            const double ry = read_number();
            const double x_rot = read_number();
            const bool large_arc = read_flag();
            const bool sweep = read_flag();
            double x = read_number();
            double y = read_number();
            if (rel) {
                x += cur_x;
                y += cur_y;
            }
            append_svg_arc_as_cubics(cur_x, cur_y, rx, ry, x_rot, large_arc, sweep, x, y, out);
            cur_x = x;
            cur_y = y;
            last_cp_x = cur_x;
            last_cp_y = cur_y;
            last_cmd = cmd;
        } else {
            out_error = std::string("unknown SVG path command '") + cmd + "'";
            parse_failed = true;
            break;
        }
    }
    if (!parse_failed && out.empty()) {
        out_error = "SVG path is empty";
    }
    return out;
}

std::vector<EvaluatedPathCommand> parse_svg_path_d(std::string_view d) {
    std::string ignored_err;
    return parse_svg_path_d_checked(d, ignored_err);
}

ArcLengthPath::ArcLengthPath(const std::vector<EvaluatedPathCommand>& cmds) {
    Vec2 cur{0.0, 0.0};
    Vec2 sub_start{0.0, 0.0};
    bool has_cur = false;

    auto push_pt = [&](Vec2 p) {
        if (pts_.empty()) {
            pts_.push_back(p);
            cum_len_.push_back(0.0);
            return;
        }
        const double d = std::hypot(p.x - pts_.back().x, p.y - pts_.back().y);
        if (d < 1e-9) return;
        total_length_ += d;
        pts_.push_back(p);
        cum_len_.push_back(total_length_);
    };

    for (const auto& c : cmds) {
        if (c.op == 'M') {
            cur = sub_start = Vec2{c.x, c.y};
            has_cur = true;
            if (pts_.empty()) {
                push_pt(cur);
            }
        } else if (c.op == 'L' && has_cur) {
            cur = Vec2{c.x, c.y};
            push_pt(cur);
        } else if (c.op == 'C' && has_cur) {
            const Vec2 p0 = cur;
            const Vec2 p1{c.x1, c.y1};
            const Vec2 p2{c.x2, c.y2};
            const Vec2 p3{c.x, c.y};
            constexpr int kSteps = 32;
            for (int step = 1; step <= kSteps; ++step) {
                const double t = static_cast<double>(step) / static_cast<double>(kSteps);
                push_pt(eval_cubic(p0, p1, p2, p3, t));
            }
            cur = p3;
        } else if (c.op == 'Z' && has_cur) {
            closed_ = true;
            push_pt(sub_start);
            cur = sub_start;
        }
    }

    if (pts_.size() >= 2) {
        start_tangent_ = normalize_vec(pts_[1].x - pts_[0].x, pts_[1].y - pts_[0].y);
        const size_t n = pts_.size();
        end_tangent_ = normalize_vec(pts_[n - 1].x - pts_[n - 2].x, pts_[n - 1].y - pts_[n - 2].y);
    }
}

PathSample ArcLengthPath::sample(double s, ir::TextPathOverflow overflow,
                                 bool& out_visible) const noexcept {
    if (empty()) {
        out_visible = false;
        return {};
    }

    ir::TextPathOverflow mode = overflow;
    if (mode == ir::TextPathOverflow::Auto) {
        mode = closed_ ? ir::TextPathOverflow::Wrap : ir::TextPathOverflow::Clip;
    }

    if (mode == ir::TextPathOverflow::Clip) {
        if (s < 0.0 || s > total_length_) {
            out_visible = false;
            return {};
        }
    } else if (mode == ir::TextPathOverflow::Wrap) {
        s = std::fmod(std::fmod(s, total_length_) + total_length_, total_length_);
    } else if (mode == ir::TextPathOverflow::Extend) {
        if (s < 0.0) {
            out_visible = true;
            const Vec2 p{pts_.front().x + start_tangent_.x * s,
                         pts_.front().y + start_tangent_.y * s};
            return PathSample{p, start_tangent_,
                              std::atan2(start_tangent_.y, start_tangent_.x) * 180.0 /
                                  std::numbers::pi};
        }
        if (s > total_length_) {
            out_visible = true;
            const double extra = s - total_length_;
            const Vec2 p{pts_.back().x + end_tangent_.x * extra,
                         pts_.back().y + end_tangent_.y * extra};
            return PathSample{p, end_tangent_,
                              std::atan2(end_tangent_.y, end_tangent_.x) * 180.0 /
                                  std::numbers::pi};
        }
    }

    out_visible = true;
    auto it = std::lower_bound(cum_len_.begin(), cum_len_.end(), s);
    size_t idx = static_cast<size_t>(std::distance(cum_len_.begin(), it));
    if (idx == 0) idx = 1;
    if (idx >= pts_.size()) idx = pts_.size() - 1;

    const double s0 = cum_len_[idx - 1];
    const double s1 = cum_len_[idx];
    const double seg_len = s1 - s0;
    const double t = (seg_len > 1e-12) ? std::clamp((s - s0) / seg_len, 0.0, 1.0) : 0.0;

    const Vec2 a = pts_[idx - 1];
    const Vec2 b = pts_[idx];
    const Vec2 pos{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
    const Vec2 tang = normalize_vec(b.x - a.x, b.y - a.y);
    return PathSample{pos, tang, std::atan2(tang.y, tang.x) * 180.0 / std::numbers::pi};
}

namespace {

struct SubpathSeg {
    char op = 'L'; // 'L' or 'C'
    Vec2 p0{};
    Vec2 p1{};
    Vec2 p2{};
    Vec2 p3{};
};

struct Subpath {
    Vec2 start{};
    std::vector<SubpathSeg> segs;
    bool closed = false;
};

std::vector<Subpath> extract_subpaths(const std::vector<EvaluatedPathCommand>& cmds) {
    std::vector<Subpath> out;
    Vec2 cur{0.0, 0.0};
    Vec2 sub_start{0.0, 0.0};
    bool active = false;

    for (const auto& c : cmds) {
        if (c.op == 'M') {
            Subpath sp;
            sp.start = Vec2{c.x, c.y};
            out.push_back(std::move(sp));
            cur = sub_start = Vec2{c.x, c.y};
            active = true;
        } else if (c.op == 'L' && active) {
            Vec2 end{c.x, c.y};
            out.back().segs.push_back(SubpathSeg{'L', cur, cur, end, end});
            cur = end;
        } else if (c.op == 'C' && active) {
            Vec2 p1{c.x1, c.y1};
            Vec2 p2{c.x2, c.y2};
            Vec2 p3{c.x, c.y};
            out.back().segs.push_back(SubpathSeg{'C', cur, p1, p2, p3});
            cur = p3;
        } else if (c.op == 'Z' && active) {
            if (std::hypot(sub_start.x - cur.x, sub_start.y - cur.y) > 1e-6) {
                out.back().segs.push_back(SubpathSeg{'L', cur, cur, sub_start, sub_start});
            }
            out.back().closed = true;
            cur = sub_start;
        }
    }
    return out;
}

Vec2 lerp_v(Vec2 a, Vec2 b, double t) noexcept {
    return Vec2{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
}

// Exact De Casteljau split of cubic (p0,p1,p2,p3) at parameter t in [0,1].
void split_cubic(Vec2 p0, Vec2 p1, Vec2 p2, Vec2 p3, double t, Vec2& l1, Vec2& l2, Vec2& mid,
                 Vec2& r1, Vec2& r2) noexcept {
    const Vec2 a = lerp_v(p0, p1, t);
    const Vec2 b = lerp_v(p1, p2, t);
    const Vec2 c = lerp_v(p2, p3, t);
    const Vec2 d = lerp_v(a, b, t);
    const Vec2 e = lerp_v(b, c, t);
    const Vec2 f = lerp_v(d, e, t);
    l1 = a;
    l2 = d;
    mid = f;
    r1 = e;
    r2 = c;
}

// Extracts sub-cubic for parameter interval [u0, u1] subset of [0, 1].
SubpathSeg slice_seg_param(const SubpathSeg& seg, double u0, double u1) noexcept {
    u0 = std::clamp(u0, 0.0, 1.0);
    u1 = std::clamp(u1, u0, 1.0);
    if (seg.op == 'L') {
        const Vec2 a = lerp_v(seg.p0, seg.p3, u0);
        const Vec2 b = lerp_v(seg.p0, seg.p3, u1);
        return SubpathSeg{'L', a, a, b, b};
    }
    Vec2 l1, l2, mid, r1, r2;
    split_cubic(seg.p0, seg.p1, seg.p2, seg.p3, u1, l1, l2, mid, r1, r2);
    // Now [0, u1] is (p0, l1, l2, mid). Split that at u0 / u1.
    if (u1 <= 1e-12) {
        return SubpathSeg{'C', seg.p0, seg.p0, seg.p0, seg.p0};
    }
    const double local_u0 = std::clamp(u0 / u1, 0.0, 1.0);
    Vec2 a1, a2, amid, b1, b2;
    split_cubic(seg.p0, l1, l2, mid, local_u0, a1, a2, amid, b1, b2);
    return SubpathSeg{'C', amid, b1, b2, mid};
}

// Builds piecewise arc-length table for one segment and returns total length.
double seg_arc_table(const SubpathSeg& seg, std::vector<double>& out_cum, int steps = 32) {
    out_cum.clear();
    out_cum.reserve(static_cast<size_t>(steps) + 1);
    out_cum.push_back(0.0);
    if (seg.op == 'L') {
        const double len = std::hypot(seg.p3.x - seg.p0.x, seg.p3.y - seg.p0.y);
        out_cum.push_back(len);
        return len;
    }
    Vec2 prev = seg.p0;
    double acc = 0.0;
    for (int i = 1; i <= steps; ++i) {
        const double u = static_cast<double>(i) / static_cast<double>(steps);
        const Vec2 cur = eval_cubic(seg.p0, seg.p1, seg.p2, seg.p3, u);
        acc += std::hypot(cur.x - prev.x, cur.y - prev.y);
        out_cum.push_back(acc);
        prev = cur;
    }
    return acc;
}

double invert_seg_arc(const std::vector<double>& cum, double local_s) noexcept {
    if (cum.size() < 2) return 0.0;
    const double total = cum.back();
    if (total <= 1e-12 || local_s <= 0.0) return 0.0;
    if (local_s >= total) return 1.0;
    auto it = std::lower_bound(cum.begin(), cum.end(), local_s);
    size_t idx = static_cast<size_t>(std::distance(cum.begin(), it));
    if (idx == 0) idx = 1;
    if (idx >= cum.size()) idx = cum.size() - 1;
    const double s0 = cum[idx - 1];
    const double s1 = cum[idx];
    const double frac = (s1 - s0 > 1e-12) ? std::clamp((local_s - s0) / (s1 - s0), 0.0, 1.0) : 0.0;
    const double steps = static_cast<double>(cum.size() - 1);
    return (static_cast<double>(idx - 1) + frac) / steps;
}

std::string fmt_coord(double v) {
    if (!std::isfinite(v) || std::fabs(v) < 0.005) return "0";
    char buf[64];
    const int n = std::snprintf(buf, sizeof(buf), "%.2f", v);
    if (n <= 0) return "0";
    std::string s(buf, static_cast<size_t>(n));
    if (s.find('.') != std::string::npos) {
        while (!s.empty() && s.back() == '0') s.pop_back();
        if (!s.empty() && s.back() == '.') s.pop_back();
    }
    if (s == "-0") return "0";
    return s;
}

} // namespace

std::vector<EvaluatedPathCommand>
build_spline_path_commands(const std::vector<EvaluatedSplinePoint>& points,
                           ir::PathCurveMode curve_mode, bool closed) {
    std::vector<EvaluatedPathCommand> out;
    const size_t n = points.size();
    if (n == 0) return out;

    out.push_back(EvaluatedPathCommand{'M', 0, 0, 0, 0, points[0].pos.x, points[0].pos.y});
    if (n == 1) {
        if (closed) {
            out.push_back(EvaluatedPathCommand{'Z', 0, 0, 0, 0, points[0].pos.x, points[0].pos.y});
        }
        return out;
    }

    if (curve_mode == ir::PathCurveMode::Polyline) {
        for (size_t i = 1; i < n; ++i) {
            out.push_back(EvaluatedPathCommand{'L', 0, 0, 0, 0, points[i].pos.x, points[i].pos.y});
        }
        if (closed) {
            out.push_back(EvaluatedPathCommand{'Z', 0, 0, 0, 0, points[0].pos.x, points[0].pos.y});
        }
        return out;
    }

    // Smooth centripetal Catmull-Rom (alpha = 0.5) converted to exact cubic Bezier segments.
    const size_t seg_count = closed ? n : (n - 1);
    auto get_pt = [&](int idx) -> Vec2 {
        if (closed) {
            const int m = static_cast<int>(n);
            const int w = ((idx % m) + m) % m;
            return points[static_cast<size_t>(w)].pos;
        }
        if (idx < 0) {
            return Vec2{2.0 * points[0].pos.x - points[1].pos.x,
                        2.0 * points[0].pos.y - points[1].pos.y};
        }
        if (idx >= static_cast<int>(n)) {
            return Vec2{2.0 * points[n - 1].pos.x - points[n - 2].pos.x,
                        2.0 * points[n - 1].pos.y - points[n - 2].pos.y};
        }
        return points[static_cast<size_t>(idx)].pos;
    };

    for (size_t i = 0; i < seg_count; ++i) {
        const size_t i1 = (i + 1) % n;
        const Vec2 pm1 = get_pt(static_cast<int>(i) - 1);
        const Vec2 p0 = points[i].pos;
        const Vec2 p1 = points[i1].pos;
        const Vec2 p2 = get_pt(static_cast<int>(i) + 2);

        const double len0 = std::hypot(p0.x - pm1.x, p0.y - pm1.y);
        const double len1 = std::hypot(p1.x - p0.x, p1.y - p0.y);
        const double len2 = std::hypot(p2.x - p1.x, p2.y - p1.y);

        const double d0 = std::max(1e-6, std::sqrt(len0));
        const double d1 = std::max(1e-6, std::sqrt(len1));
        const double d2 = std::max(1e-6, std::sqrt(len2));

        const double d0_2 = d0 * d0;
        const double d1_2 = d1 * d1;
        const double d2_2 = d2 * d2;

        Vec2 c1;
        if (points[i].out_rel.has_value()) {
            c1 = Vec2{p0.x + points[i].out_rel->x, p0.y + points[i].out_rel->y};
        } else {
            const double denom1 = 3.0 * d0 * (d0 + d1);
            c1 = Vec2{(d0_2 * p1.x - d1_2 * pm1.x + (2.0 * d0_2 + 3.0 * d0 * d1 + d1_2) * p0.x) /
                          denom1,
                      (d0_2 * p1.y - d1_2 * pm1.y + (2.0 * d0_2 + 3.0 * d0 * d1 + d1_2) * p0.y) /
                          denom1};
        }

        Vec2 c2;
        if (points[i1].in_rel.has_value()) {
            c2 = Vec2{p1.x + points[i1].in_rel->x, p1.y + points[i1].in_rel->y};
        } else {
            const double denom2 = 3.0 * d2 * (d2 + d1);
            c2 = Vec2{(d2_2 * p0.x - d1_2 * p2.x + (2.0 * d2_2 + 3.0 * d2 * d1 + d1_2) * p1.x) /
                          denom2,
                      (d2_2 * p0.y - d1_2 * p2.y + (2.0 * d2_2 + 3.0 * d2 * d1 + d1_2) * p1.y) /
                          denom2};
        }

        out.push_back(EvaluatedPathCommand{'C', c1.x, c1.y, c2.x, c2.y, p1.x, p1.y});
    }

    if (closed) {
        out.push_back(EvaluatedPathCommand{'Z', 0, 0, 0, 0, points[0].pos.x, points[0].pos.y});
    }
    return out;
}

std::vector<EvaluatedPathCommand>
reverse_path_commands(const std::vector<EvaluatedPathCommand>& cmds) {
    const auto subpaths = extract_subpaths(cmds);
    std::vector<EvaluatedPathCommand> out;
    for (auto it = subpaths.rbegin(); it != subpaths.rend(); ++it) {
        const Subpath& sp = *it;
        if (sp.segs.empty()) {
            out.push_back(EvaluatedPathCommand{'M', 0, 0, 0, 0, sp.start.x, sp.start.y});
            if (sp.closed) {
                out.push_back(EvaluatedPathCommand{'Z', 0, 0, 0, 0, sp.start.x, sp.start.y});
            }
            continue;
        }
        const Vec2 rev_start = sp.segs.back().p3;
        out.push_back(EvaluatedPathCommand{'M', 0, 0, 0, 0, rev_start.x, rev_start.y});
        for (auto sit = sp.segs.rbegin(); sit != sp.segs.rend(); ++sit) {
            if (sit->op == 'L') {
                out.push_back(EvaluatedPathCommand{'L', 0, 0, 0, 0, sit->p0.x, sit->p0.y});
            } else {
                out.push_back(EvaluatedPathCommand{'C', sit->p2.x, sit->p2.y, sit->p1.x, sit->p1.y,
                                                   sit->p0.x, sit->p0.y});
            }
        }
        if (sp.closed) {
            out.push_back(EvaluatedPathCommand{'Z', 0, 0, 0, 0, rev_start.x, rev_start.y});
        }
    }
    return out;
}

std::vector<EvaluatedPathCommand>
slice_path_commands(const std::vector<EvaluatedPathCommand>& cmds, double s0, double s1) {
    const auto subpaths = extract_subpaths(cmds);
    std::vector<SubpathSeg> all_segs;
    for (const auto& sp : subpaths) {
        for (const auto& seg : sp.segs) all_segs.push_back(seg);
    }
    if (all_segs.empty()) return {};

    bool reverse_after = false;
    if (s0 > s1) {
        std::swap(s0, s1);
        reverse_after = true;
    }

    std::vector<std::vector<double>> tables(all_segs.size());
    std::vector<double> seg_starts(all_segs.size(), 0.0);
    std::vector<double> seg_ends(all_segs.size(), 0.0);
    double total_len = 0.0;
    for (size_t i = 0; i < all_segs.size(); ++i) {
        seg_starts[i] = total_len;
        total_len += seg_arc_table(all_segs[i], tables[i]);
        seg_ends[i] = total_len;
    }
    if (total_len <= 1e-12) return {};

    s0 = std::clamp(s0, 0.0, total_len);
    s1 = std::clamp(s1, s0, total_len);
    if (s1 - s0 <= 1e-9) {
        return {};
    }

    std::vector<EvaluatedPathCommand> out;
    bool started = false;
    for (size_t i = 0; i < all_segs.size(); ++i) {
        if (seg_ends[i] <= s0 + 1e-12) continue;
        if (seg_starts[i] >= s1 - 1e-12) break;

        const double local_a = std::max(0.0, s0 - seg_starts[i]);
        const double local_b = std::min(seg_ends[i] - seg_starts[i], s1 - seg_starts[i]);
        const double u0 = invert_seg_arc(tables[i], local_a);
        const double u1 = invert_seg_arc(tables[i], local_b);
        const SubpathSeg piece = slice_seg_param(all_segs[i], u0, u1);
        if (!started) {
            out.push_back(EvaluatedPathCommand{'M', 0, 0, 0, 0, piece.p0.x, piece.p0.y});
            started = true;
        }
        if (piece.op == 'L') {
            out.push_back(EvaluatedPathCommand{'L', 0, 0, 0, 0, piece.p3.x, piece.p3.y});
        } else {
            out.push_back(EvaluatedPathCommand{'C', piece.p1.x, piece.p1.y, piece.p2.x, piece.p2.y,
                                               piece.p3.x, piece.p3.y});
        }
    }

    if (reverse_after && !out.empty()) {
        return reverse_path_commands(out);
    }
    return out;
}

std::vector<EvaluatedPathCommand>
stitch_path_segments(const std::vector<std::vector<EvaluatedPathCommand>>& segments, bool closed) {
    std::vector<EvaluatedPathCommand> out;
    bool has_cur = false;
    Vec2 cur{0.0, 0.0};
    Vec2 first_start{0.0, 0.0};

    for (size_t si = 0; si < segments.size(); ++si) {
        const auto& seg_cmds = segments[si];
        if (seg_cmds.empty()) continue;
        const bool is_last_seg = (si + 1 == segments.size());
        bool seg_started = false;
        Vec2 seg_sub_start{0.0, 0.0};
        for (size_t ci = 0; ci < seg_cmds.size(); ++ci) {
            const auto& c = seg_cmds[ci];
            if (c.op == 'M') {
                const Vec2 pt{c.x, c.y};
                if (!has_cur) {
                    out.push_back(EvaluatedPathCommand{'M', 0, 0, 0, 0, pt.x, pt.y});
                    first_start = pt;
                    has_cur = true;
                } else if (!seg_started) {
                    if (std::hypot(pt.x - cur.x, pt.y - cur.y) > 1e-3) {
                        out.push_back(EvaluatedPathCommand{'L', 0, 0, 0, 0, pt.x, pt.y});
                    }
                } else {
                    out.push_back(EvaluatedPathCommand{'M', 0, 0, 0, 0, pt.x, pt.y});
                }
                seg_sub_start = pt;
                cur = pt;
                seg_started = true;
            } else if (c.op == 'L') {
                out.push_back(c);
                cur = Vec2{c.x, c.y};
            } else if (c.op == 'C') {
                out.push_back(c);
                cur = Vec2{c.x, c.y};
            } else if (c.op == 'Z') {
                const bool is_final_cmd = is_last_seg && (ci + 1 == seg_cmds.size());
                // Inside a composed path, close only at the end if `closed: true` unless this
                // segment explicitly closes an internal loop before another segment.
                if (!(closed && is_final_cmd) &&
                    std::hypot(seg_sub_start.x - cur.x, seg_sub_start.y - cur.y) > 1e-6) {
                    out.push_back(
                        EvaluatedPathCommand{'L', 0, 0, 0, 0, seg_sub_start.x, seg_sub_start.y});
                    cur = seg_sub_start;
                }
            }
        }
    }

    if (closed && has_cur && (out.empty() || out.back().op != 'Z')) {
        out.push_back(EvaluatedPathCommand{'Z', 0, 0, 0, 0, first_start.x, first_start.y});
    }
    return out;
}

std::vector<EvaluatedPathCommand>
transform_path_commands(const std::vector<EvaluatedPathCommand>& cmds, const Matrix3x3& m) {
    std::vector<EvaluatedPathCommand> out;
    out.reserve(cmds.size());
    for (const auto& c : cmds) {
        if (c.op == 'M' || c.op == 'L') {
            const Vec2 p = m.transform_point(Vec2{c.x, c.y});
            out.push_back(EvaluatedPathCommand{c.op, 0, 0, 0, 0, p.x, p.y});
        } else if (c.op == 'C') {
            const Vec2 p1 = m.transform_point(Vec2{c.x1, c.y1});
            const Vec2 p2 = m.transform_point(Vec2{c.x2, c.y2});
            const Vec2 p = m.transform_point(Vec2{c.x, c.y});
            out.push_back(EvaluatedPathCommand{'C', p1.x, p1.y, p2.x, p2.y, p.x, p.y});
        } else if (c.op == 'Z') {
            const Vec2 p = m.transform_point(Vec2{c.x, c.y});
            out.push_back(EvaluatedPathCommand{'Z', 0, 0, 0, 0, p.x, p.y});
        }
    }
    return out;
}

std::vector<EvaluatedPathCommand> rect_to_path_commands(const EvaluatedRect& r) {
    const double w = std::max(0.0, r.width);
    const double h = std::max(0.0, r.height);
    double rx = std::max(0.0, r.rx);
    double ry = std::max(0.0, r.ry);
    if (rx > 0.0 && ry == 0.0) ry = rx;
    if (ry > 0.0 && rx == 0.0) rx = ry;
    rx = std::min(rx, w * 0.5);
    ry = std::min(ry, h * 0.5);

    std::vector<EvaluatedPathCommand> out;
    if (rx <= 1e-6 && ry <= 1e-6) {
        out.push_back(EvaluatedPathCommand{'M', 0, 0, 0, 0, 0.0, 0.0});
        out.push_back(EvaluatedPathCommand{'L', 0, 0, 0, 0, w, 0.0});
        out.push_back(EvaluatedPathCommand{'L', 0, 0, 0, 0, w, h});
        out.push_back(EvaluatedPathCommand{'L', 0, 0, 0, 0, 0.0, h});
        out.push_back(EvaluatedPathCommand{'Z', 0, 0, 0, 0, 0.0, 0.0});
        return out;
    }

    constexpr double kKappa = 0.5522847498307936;
    const double kx = rx * kKappa;
    const double ky = ry * kKappa;
    out.push_back(EvaluatedPathCommand{'M', 0, 0, 0, 0, rx, 0.0});
    out.push_back(EvaluatedPathCommand{'L', 0, 0, 0, 0, w - rx, 0.0});
    out.push_back(EvaluatedPathCommand{'C', w - rx + kx, 0.0, w, ry - ky, w, ry});
    out.push_back(EvaluatedPathCommand{'L', 0, 0, 0, 0, w, h - ry});
    out.push_back(EvaluatedPathCommand{'C', w, h - ry + ky, w - rx + kx, h, w - rx, h});
    out.push_back(EvaluatedPathCommand{'L', 0, 0, 0, 0, rx, h});
    out.push_back(EvaluatedPathCommand{'C', rx - kx, h, 0.0, h - ry + ky, 0.0, h - ry});
    out.push_back(EvaluatedPathCommand{'L', 0, 0, 0, 0, 0.0, ry});
    out.push_back(EvaluatedPathCommand{'C', 0.0, ry - ky, rx - kx, 0.0, rx, 0.0});
    out.push_back(EvaluatedPathCommand{'Z', 0, 0, 0, 0, rx, 0.0});
    return out;
}

std::vector<EvaluatedPathCommand> ellipse_to_path_commands(const EvaluatedEllipse& e) {
    const double rx = std::max(0.0, e.rx);
    const double ry = std::max(0.0, e.ry);
    const double cx = rx;
    const double cy = ry;
    constexpr double kKappa = 0.5522847498307936;
    const double kx = rx * kKappa;
    const double ky = ry * kKappa;

    std::vector<EvaluatedPathCommand> out;
    out.push_back(EvaluatedPathCommand{'M', 0, 0, 0, 0, cx + rx, cy});
    out.push_back(EvaluatedPathCommand{'C', cx + rx, cy + ky, cx + kx, cy + ry, cx, cy + ry});
    out.push_back(EvaluatedPathCommand{'C', cx - kx, cy + ry, cx - rx, cy + ky, cx - rx, cy});
    out.push_back(EvaluatedPathCommand{'C', cx - rx, cy - ky, cx - kx, cy - ry, cx, cy - ry});
    out.push_back(EvaluatedPathCommand{'C', cx + kx, cy - ry, cx + rx, cy - ky, cx + rx, cy});
    out.push_back(EvaluatedPathCommand{'Z', 0, 0, 0, 0, cx + rx, cy});
    return out;
}

std::vector<EvaluatedPathCommand> circle_to_path_commands(const EvaluatedCircle& c) {
    EvaluatedEllipse e;
    e.rx = c.r;
    e.ry = c.r;
    return ellipse_to_path_commands(e);
}

std::vector<EvaluatedPathCommand> line_to_path_commands(const EvaluatedLine& l) {
    return {
        EvaluatedPathCommand{'M', 0, 0, 0, 0, l.x1, l.y1},
        EvaluatedPathCommand{'L', 0, 0, 0, 0, l.x2, l.y2},
    };
}

std::vector<EvaluatedPathCommand> polygon_to_path_commands(const EvaluatedPolygon& p) {
    std::vector<EvaluatedPathCommand> out;
    if (p.points.empty()) return out;
    out.reserve(p.points.size() + 1);
    out.push_back(EvaluatedPathCommand{'M', 0, 0, 0, 0, p.points[0].x, p.points[0].y});
    for (size_t i = 1; i < p.points.size(); ++i) {
        out.push_back(EvaluatedPathCommand{'L', 0, 0, 0, 0, p.points[i].x, p.points[i].y});
    }
    out.push_back(EvaluatedPathCommand{'Z', 0, 0, 0, 0, p.points[0].x, p.points[0].y});
    return out;
}

WorldBounds compute_path_commands_bounds(const std::vector<EvaluatedPathCommand>& cmds) noexcept {
    bool any = false;
    double min_x = 0.0, max_x = 0.0, min_y = 0.0, max_y = 0.0;
    auto add_pt = [&](double x, double y) {
        if (!any) {
            min_x = max_x = x;
            min_y = max_y = y;
            any = true;
        } else {
            min_x = std::min(min_x, x);
            max_x = std::max(max_x, x);
            min_y = std::min(min_y, y);
            max_y = std::max(max_y, y);
        }
    };
    for (const auto& c : cmds) {
        if (c.op == 'Z') continue;
        add_pt(c.x, c.y);
        if (c.op == 'C') {
            add_pt(c.x1, c.y1);
            add_pt(c.x2, c.y2);
        }
    }
    return any ? WorldBounds{min_x, min_y, max_x - min_x, max_y - min_y} : WorldBounds{};
}

std::string format_svg_path_d(const std::vector<EvaluatedPathCommand>& cmds) {
    std::string out;
    for (size_t i = 0; i < cmds.size(); ++i) {
        if (i > 0) out.push_back(' ');
        const auto& c = cmds[i];
        if (c.op == 'M') {
            out += "M " + fmt_coord(c.x) + " " + fmt_coord(c.y);
        } else if (c.op == 'L') {
            out += "L " + fmt_coord(c.x) + " " + fmt_coord(c.y);
        } else if (c.op == 'C') {
            out += "C " + fmt_coord(c.x1) + " " + fmt_coord(c.y1) + " " + fmt_coord(c.x2) + " " +
                   fmt_coord(c.y2) + " " + fmt_coord(c.x) + " " + fmt_coord(c.y);
        } else if (c.op == 'Z') {
            out.push_back('Z');
        }
    }
    return out;
}

} // namespace codlustrator::eval
