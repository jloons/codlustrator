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
                out_error = "expected numeric coordinate in SVG path";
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
            out_error = std::string("unexpected token '") + d[i] + "' (expected SVG path command)";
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

} // namespace codlustrator::eval
