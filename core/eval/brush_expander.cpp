#include "eval/brush_expander.h"

#include "eval/path_utils.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace codlustrator::eval {

namespace {

constexpr double kEps = 1e-9;

double vlen(Vec2 v) noexcept {
    return std::hypot(v.x, v.y);
}

Vec2 vnorm(Vec2 v, Vec2 fallback = {1.0, 0.0}) noexcept {
    const double l = vlen(v);
    if (l <= kEps) return fallback;
    return Vec2{v.x / l, v.y / l};
}

Vec2 vlerp(Vec2 a, Vec2 b, double t) noexcept {
    return Vec2{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
}

Vec2 left_normal(Vec2 t) noexcept {
    // Screen space (+Y down): left of +X (1,0) is UP (0,-1).
    return Vec2{t.y, -t.x};
}

double vdot(Vec2 a, Vec2 b) noexcept {
    return a.x * b.x + a.y * b.y;
}

double vcross(Vec2 a, Vec2 b) noexcept {
    return a.x * b.y - a.y * b.x;
}

void flatten_cubic_adaptive(Vec2 p0, Vec2 p1, Vec2 p2, Vec2 p3, double tol, int depth,
                            std::vector<Vec2>& out) {
    if (depth >= 9) {
        out.push_back(p3);
        return;
    }
    const double dx = p3.x - p0.x;
    const double dy = p3.y - p0.y;
    const double len = std::hypot(dx, dy);
    double flat = 0.0;
    if (len > kEps) {
        const double d1 = std::fabs((p1.x - p0.x) * dy - (p1.y - p0.y) * dx) / len;
        const double d2 = std::fabs((p2.x - p0.x) * dy - (p2.y - p0.y) * dx) / len;
        flat = std::max(d1, d2);
    } else {
        flat = std::max(std::hypot(p1.x - p0.x, p1.y - p0.y),
                        std::hypot(p2.x - p0.x, p2.y - p0.y));
    }
    if (flat <= tol) {
        out.push_back(p3);
        return;
    }
    const Vec2 p01 = vlerp(p0, p1, 0.5);
    const Vec2 p12 = vlerp(p1, p2, 0.5);
    const Vec2 p23 = vlerp(p2, p3, 0.5);
    const Vec2 p012 = vlerp(p01, p12, 0.5);
    const Vec2 p123 = vlerp(p12, p23, 0.5);
    const Vec2 mid = vlerp(p012, p123, 0.5);
    flatten_cubic_adaptive(p0, p01, p012, mid, tol, depth + 1, out);
    flatten_cubic_adaptive(mid, p123, p23, p3, tol, depth + 1, out);
}

struct RawSubpath {
    std::vector<EvaluatedPathCommand> cmds;
    bool closed = false;
};

std::vector<RawSubpath> split_subpaths(const std::vector<EvaluatedPathCommand>& cmds) {
    std::vector<RawSubpath> out;
    for (const auto& c : cmds) {
        if (c.op == 'M') {
            RawSubpath sp;
            sp.cmds.push_back(c);
            out.push_back(std::move(sp));
        } else if (!out.empty()) {
            out.back().cmds.push_back(c);
            if (c.op == 'Z') out.back().closed = true;
        }
    }
    return out;
}

struct SpinePolyline {
    std::vector<Vec2> pts;
    std::vector<double> cum_s;
    std::vector<bool> is_corner; // true at original vertex joins between segments
    double total_len = 0.0;
    bool closed = false;
    bool is_cw = true;

    bool valid() const noexcept { return pts.size() >= 2 && total_len > kEps; }

    void sample_at(double s, Vec2& out_pos, Vec2& out_tan,
                   double corner_smooth_len = 0.0) const noexcept {
        if (pts.empty()) {
            out_pos = {};
            out_tan = {1.0, 0.0};
            return;
        }
        const size_t n = pts.size();
        if (n == 1 || total_len <= kEps) {
            out_pos = pts.front();
            out_tan = {1.0, 0.0};
            return;
        }
        if (closed) {
            s = std::fmod(s, total_len);
            if (s < 0.0) s += total_len;
        } else {
            s = std::clamp(s, 0.0, total_len);
        }

        size_t seg_idx = 0;
        size_t next_idx = 1;
        double s0 = 0.0;
        double s1 = total_len;
        if (closed && s >= cum_s.back()) {
            seg_idx = n - 1;
            next_idx = 0;
            s0 = cum_s.back();
            s1 = total_len;
        } else {
            auto it = std::lower_bound(cum_s.begin(), cum_s.end(), s);
            size_t idx = static_cast<size_t>(std::distance(cum_s.begin(), it));
            if (idx == 0) idx = 1;
            if (idx >= n) idx = n - 1;
            seg_idx = idx - 1;
            next_idx = idx;
            s0 = cum_s[seg_idx];
            s1 = cum_s[next_idx];
        }

        const Vec2 pa = pts[seg_idx];
        const Vec2 pb = pts[next_idx];
        const double ds = s1 - s0;
        const double f = (ds > kEps) ? std::clamp((s - s0) / ds, 0.0, 1.0) : 0.0;
        out_pos = vlerp(pa, pb, f);
        const Vec2 cur_tan = vnorm(Vec2{pb.x - pa.x, pb.y - pa.y});
        out_tan = cur_tan;

        if (corner_smooth_len > kEps && ds > kEps) {
            const double d_start = s - s0;
            const double d_end = s1 - s;
            if (d_start <= d_end && is_corner[seg_idx] && (closed || seg_idx > 0)) {
                const size_t prev_idx = closed ? (seg_idx + n - 1) % n : (seg_idx - 1);
                const Vec2 prev_vec{pa.x - pts[prev_idx].x, pa.y - pts[prev_idx].y};
                const double prev_len = vlen(prev_vec);
                const double win = std::min(corner_smooth_len, 0.45 * std::min(prev_len, ds));
                if (win > kEps && d_start < win) {
                    const Vec2 prev_tan = vnorm(prev_vec, cur_tan);
                    const Vec2 t_mid = vnorm(Vec2{prev_tan.x + cur_tan.x, prev_tan.y + cur_tan.y},
                                             cur_tan);
                    const double u = std::clamp(d_start / win, 0.0, 1.0);
                    out_tan = vnorm(vlerp(t_mid, cur_tan, u), cur_tan);
                }
            } else if (d_end < d_start && is_corner[next_idx] && (closed || next_idx + 1 < n)) {
                const size_t nn_idx = (next_idx + 1) % n;
                const Vec2 next_vec{pts[nn_idx].x - pb.x, pts[nn_idx].y - pb.y};
                const double next_len = vlen(next_vec);
                const double win = std::min(corner_smooth_len, 0.45 * std::min(next_len, ds));
                if (win > kEps && d_end < win) {
                    const Vec2 next_tan = vnorm(next_vec, cur_tan);
                    const Vec2 t_mid = vnorm(Vec2{cur_tan.x + next_tan.x, cur_tan.y + next_tan.y},
                                             cur_tan);
                    const double u = std::clamp(d_end / win, 0.0, 1.0);
                    out_tan = vnorm(vlerp(t_mid, cur_tan, u), cur_tan);
                }
            }
        }
    }
};

SpinePolyline flatten_subpath(const RawSubpath& sp, double tol, double max_seg_len) {
    SpinePolyline poly;
    poly.closed = sp.closed;

    Vec2 cur{};
    Vec2 start{};
    bool has_cur = false;
    auto push_pt = [&](Vec2 p, bool corner) {
        if (poly.pts.empty()) {
            poly.pts.push_back(p);
            poly.cum_s.push_back(0.0);
            poly.is_corner.push_back(corner);
            return;
        }
        const double d = std::hypot(p.x - poly.pts.back().x, p.y - poly.pts.back().y);
        if (d < 1e-5) {
            if (corner) poly.is_corner.back() = true;
            return;
        }
        poly.total_len += d;
        poly.pts.push_back(p);
        poly.cum_s.push_back(poly.total_len);
        poly.is_corner.push_back(corner);
    };

    auto push_line_subdiv = [&](Vec2 a, Vec2 b) {
        const double len = std::hypot(b.x - a.x, b.y - a.y);
        if (len < 1e-5) return;
        const int steps =
            (max_seg_len > 0.0 && len > max_seg_len)
                ? std::max(1, static_cast<int>(std::ceil(len / max_seg_len)))
                : 1;
        for (int i = 1; i <= steps; ++i) {
            const double t = static_cast<double>(i) / static_cast<double>(steps);
            push_pt(vlerp(a, b, t), i == steps);
        }
    };

    for (const auto& c : sp.cmds) {
        if (c.op == 'M') {
            cur = start = Vec2{c.x, c.y};
            has_cur = true;
            push_pt(cur, true);
        } else if (c.op == 'L' && has_cur) {
            Vec2 nxt{c.x, c.y};
            push_line_subdiv(cur, nxt);
            cur = nxt;
        } else if (c.op == 'C' && has_cur) {
            std::vector<Vec2> tmp;
            flatten_cubic_adaptive(cur, Vec2{c.x1, c.y1}, Vec2{c.x2, c.y2}, Vec2{c.x, c.y}, tol,
                                   0, tmp);
            Vec2 prev = cur;
            for (size_t i = 0; i < tmp.size(); ++i) {
                const double seg_l = std::hypot(tmp[i].x - prev.x, tmp[i].y - prev.y);
                if (max_seg_len > 0.0 && seg_l > max_seg_len) {
                    push_line_subdiv(prev, tmp[i]);
                    poly.is_corner.back() = (i + 1 == tmp.size());
                } else {
                    push_pt(tmp[i], i + 1 == tmp.size());
                }
                prev = tmp[i];
            }
            cur = Vec2{c.x, c.y};
        } else if (c.op == 'Z' && has_cur) {
            if (std::hypot(start.x - cur.x, start.y - cur.y) > 1e-4) {
                push_line_subdiv(cur, start);
            }
            cur = start;
        }
    }

    // For closed polylines, drop duplicated closing vertex so wrap-around indexing is clean.
    if (poly.closed && poly.pts.size() >= 3 &&
        std::hypot(poly.pts.back().x - poly.pts.front().x,
                   poly.pts.back().y - poly.pts.front().y) < 1e-3) {
        poly.pts.pop_back();
        poly.cum_s.pop_back();
        poly.is_corner.pop_back();
    }

    if (poly.closed && poly.pts.size() >= 3) {
        double area2 = 0.0;
        const size_t n = poly.pts.size();
        for (size_t i = 0; i < n; ++i) {
            const Vec2 a = poly.pts[i];
            const Vec2 b = poly.pts[(i + 1) % n];
            area2 += a.x * b.y - b.x * a.y;
        }
        poly.is_cw = (area2 >= 0.0);
    }
    return poly;
}

void emit_polygon(const std::vector<Vec2>& pts, bool reverse,
                  std::vector<EvaluatedPathCommand>& out) {
    if (pts.size() < 3) return;
    if (!reverse) {
        out.push_back(EvaluatedPathCommand{'M', 0, 0, 0, 0, pts[0].x, pts[0].y});
        for (size_t i = 1; i < pts.size(); ++i) {
            out.push_back(EvaluatedPathCommand{'L', 0, 0, 0, 0, pts[i].x, pts[i].y});
        }
    } else {
        const size_t n = pts.size();
        out.push_back(EvaluatedPathCommand{'M', 0, 0, 0, 0, pts[n - 1].x, pts[n - 1].y});
        for (size_t i = n - 1; i > 0; --i) {
            out.push_back(EvaluatedPathCommand{'L', 0, 0, 0, 0, pts[i - 1].x, pts[i - 1].y});
        }
    }
    out.push_back(EvaluatedPathCommand{'Z', 0, 0, 0, 0, 0, 0});
}

// Monotone cubic Hermite (Fritsch-Carlson) evaluator for non-negative smooth profiles.
class ProfileCurve {
public:
    ProfileCurve(std::vector<double> ts, std::vector<double> vs, ir::BrushInterpolation interp)
        : ts_(std::move(ts)), vs_(std::move(vs)), interp_(interp) {
        if (ts_.empty()) {
            ts_ = {0.0, 1.0};
            vs_ = {0.5, 0.5};
        } else if (ts_.size() == 1) {
            ts_.push_back(1.0);
            vs_.push_back(vs_[0]);
        }
        if (interp_ == ir::BrushInterpolation::Smooth && ts_.size() >= 2) {
            const size_t n = ts_.size();
            std::vector<double> dx(n - 1), d(n - 1);
            for (size_t i = 0; i + 1 < n; ++i) {
                dx[i] = ts_[i + 1] - ts_[i];
                d[i] = (dx[i] > kEps) ? ((vs_[i + 1] - vs_[i]) / dx[i]) : 0.0;
            }
            m_.assign(n, 0.0);
            m_[0] = d[0];
            m_[n - 1] = d[n - 2];
            for (size_t i = 1; i + 1 < n; ++i) {
                if (d[i - 1] * d[i] <= 0.0) {
                    m_[i] = 0.0;
                } else {
                    m_[i] = 0.5 * (d[i - 1] + d[i]);
                }
            }
            for (size_t i = 0; i + 1 < n; ++i) {
                if (std::fabs(d[i]) <= kEps) {
                    m_[i] = 0.0;
                    m_[i + 1] = 0.0;
                } else {
                    const double a = m_[i] / d[i];
                    const double b = m_[i + 1] / d[i];
                    const double s2 = a * a + b * b;
                    if (s2 > 9.0) {
                        const double tau = 3.0 / std::sqrt(s2);
                        m_[i] = tau * a * d[i];
                        m_[i + 1] = tau * b * d[i];
                    }
                }
            }
        }
    }

    double eval(double t) const noexcept {
        t = std::clamp(t, ts_.front(), ts_.back());
        auto it = std::lower_bound(ts_.begin(), ts_.end(), t);
        size_t idx = static_cast<size_t>(std::distance(ts_.begin(), it));
        if (idx == 0) return std::max(0.0, vs_.front());
        if (idx >= ts_.size()) return std::max(0.0, vs_.back());
        const size_t i = idx - 1;
        const double h = ts_[i + 1] - ts_[i];
        if (h <= kEps) return std::max(0.0, vs_[i + 1]);
        const double u = std::clamp((t - ts_[i]) / h, 0.0, 1.0);
        if (interp_ == ir::BrushInterpolation::Linear || m_.size() != ts_.size()) {
            return std::max(0.0, vs_[i] + (vs_[i + 1] - vs_[i]) * u);
        }
        const double u2 = u * u;
        const double u3 = u2 * u;
        const double h00 = 2.0 * u3 - 3.0 * u2 + 1.0;
        const double h10 = u3 - 2.0 * u2 + u;
        const double h01 = -2.0 * u3 + 3.0 * u2;
        const double h11 = u3 - u2;
        return std::max(0.0, h00 * vs_[i] + h10 * h * m_[i] + h01 * vs_[i + 1] +
                                 h11 * h * m_[i + 1]);
    }

private:
    std::vector<double> ts_;
    std::vector<double> vs_;
    std::vector<double> m_;
    ir::BrushInterpolation interp_;
};

void map_offsets_for_align(double left_m, double right_m, double width, ir::StrokeAlign align,
                           bool closed, bool is_cw, double& out_l, double& out_r) noexcept {
    ir::StrokeAlign eff = align;
    if (eff == ir::StrokeAlign::Outside) {
        eff = closed ? (is_cw ? ir::StrokeAlign::Left : ir::StrokeAlign::Right)
                     : ir::StrokeAlign::Center;
    } else if (eff == ir::StrokeAlign::Inside) {
        eff = closed ? (is_cw ? ir::StrokeAlign::Right : ir::StrokeAlign::Left)
                     : ir::StrokeAlign::Center;
    }
    const double sum_m = left_m + right_m;
    switch (eff) {
        case ir::StrokeAlign::Left:
            out_l = sum_m * width;
            out_r = 0.0;
            break;
        case ir::StrokeAlign::Right:
            out_l = 0.0;
            out_r = sum_m * width;
            break;
        case ir::StrokeAlign::Center:
        case ir::StrokeAlign::Inside:
        case ir::StrokeAlign::Outside:
            out_l = left_m * width;
            out_r = right_m * width;
            break;
    }
}

double map_v_for_align(double v, double width, ir::StrokeAlign align, bool closed,
                       bool is_cw) noexcept {
    ir::StrokeAlign eff = align;
    if (eff == ir::StrokeAlign::Outside) {
        eff = closed ? (is_cw ? ir::StrokeAlign::Left : ir::StrokeAlign::Right)
                     : ir::StrokeAlign::Center;
    } else if (eff == ir::StrokeAlign::Inside) {
        eff = closed ? (is_cw ? ir::StrokeAlign::Right : ir::StrokeAlign::Left)
                     : ir::StrokeAlign::Center;
    }
    switch (eff) {
        case ir::StrokeAlign::Left: return (v + 1.0) * 0.5 * width;
        case ir::StrokeAlign::Right: return (v - 1.0) * 0.5 * width;
        case ir::StrokeAlign::Center:
        case ir::StrokeAlign::Inside:
        case ir::StrokeAlign::Outside: return v * 0.5 * width;
    }
    return v * 0.5 * width;
}

void append_round_arc(Vec2 center, Vec2 from_pt, Vec2 to_pt, int max_segs, std::vector<Vec2>& out) {
    const double r = std::hypot(from_pt.x - center.x, from_pt.y - center.y);
    if (r <= 0.1) {
        out.push_back(to_pt);
        return;
    }
    const double a0 = std::atan2(from_pt.y - center.y, from_pt.x - center.x);
    double a1 = std::atan2(to_pt.y - center.y, to_pt.x - center.x);
    double diff = a1 - a0;
    while (diff > std::numbers::pi) diff -= 2.0 * std::numbers::pi;
    while (diff < -std::numbers::pi) diff += 2.0 * std::numbers::pi;
    const int steps = std::max(2, std::min(max_segs, static_cast<int>(std::ceil(std::fabs(diff) * 6.0))));
    for (int i = 1; i <= steps; ++i) {
        const double a = a0 + diff * (static_cast<double>(i) / static_cast<double>(steps));
        out.push_back(Vec2{center.x + std::cos(a) * r, center.y + std::sin(a) * r});
    }
}

void append_join_vertex(Vec2 p, Vec2 t_prev, Vec2 t_next, double off_prev, double off_next,
                        bool is_left_side, std::string_view join_style, double miter_limit,
                        std::vector<Vec2>& out) {
    const Vec2 n_prev = is_left_side ? left_normal(t_prev) : Vec2{-left_normal(t_prev).x, -left_normal(t_prev).y};
    const Vec2 n_next = is_left_side ? left_normal(t_next) : Vec2{-left_normal(t_next).x, -left_normal(t_next).y};
    const Vec2 p_prev{p.x + n_prev.x * off_prev, p.y + n_prev.y * off_prev};
    const Vec2 p_next{p.x + n_next.x * off_next, p.y + n_next.y * off_next};

    const double off = 0.5 * (off_prev + off_next);
    if (off <= kEps) {
        out.push_back(p);
        return;
    }

    const double cross = vcross(t_prev, t_next);
    const double dot = std::clamp(vdot(t_prev, t_next), -1.0, 1.0);
    // Small turn -> smooth average normal.
    if (dot > 0.985) {
        const Vec2 navg = vnorm(Vec2{n_prev.x + n_next.x, n_prev.y + n_next.y}, n_next);
        out.push_back(Vec2{p.x + navg.x * off, p.y + navg.y * off});
        return;
    }

    // Screen space (+Y down): cross > 0 means turning RIGHT, so LEFT side is outer.
    const bool is_outer = is_left_side ? (cross > 0.0) : (cross < 0.0);
    if (!is_outer) {
        // Inner side: intersect offset lines, clamped near vertex to avoid bowties.
        const double denom = vcross(t_prev, t_next);
        if (std::fabs(denom) > 1e-4) {
            const Vec2 diff{p_next.x - p_prev.x, p_next.y - p_prev.y};
            const double u = vcross(diff, t_next) / denom;
            const Vec2 inter{p_prev.x + t_prev.x * u, p_prev.y + t_prev.y * u};
            if (std::hypot(inter.x - p.x, inter.y - p.y) <= off * 2.5) {
                out.push_back(inter);
                return;
            }
        }
        out.push_back(vlerp(p_prev, p_next, 0.5));
        return;
    }

    // Outer corner join.
    if (join_style == "round") {
        out.push_back(p_prev);
        append_round_arc(p, p_prev, p_next, 12, out);
        return;
    }
    if (join_style == "miter") {
        const double denom = vcross(t_prev, t_next);
        if (std::fabs(denom) > 1e-4) {
            const Vec2 diff{p_next.x - p_prev.x, p_next.y - p_prev.y};
            const double u = vcross(diff, t_next) / denom;
            const Vec2 inter{p_prev.x + t_prev.x * u, p_prev.y + t_prev.y * u};
            const double ratio = std::hypot(inter.x - p.x, inter.y - p.y) / off;
            if (ratio <= std::max(0.0, miter_limit)) {
                out.push_back(inter);
                return;
            }
        }
    }
    // Bevel fallback.
    out.push_back(p_prev);
    out.push_back(p_next);
}

void append_open_cap(Vec2 end_pt, Vec2 outward_tan, Vec2 start_pt, Vec2 end_side_pt,
                     double half_w, std::string_view cap_style, bool is_chisel,
                     Vec2 chisel_dir, std::vector<Vec2>& out) {
    if (half_w <= 0.125) return;
    if (is_chisel) {
        // Broad-nib chisel tip cut is simply the straight edge between start_pt and end_side_pt.
        (void)chisel_dir;
        return;
    }
    if (cap_style == "round") {
        const Vec2 mid = vlerp(start_pt, end_side_pt, 0.5);
        const Vec2 apex{mid.x + outward_tan.x * half_w, mid.y + outward_tan.y * half_w};
        append_round_arc(mid, start_pt, apex, 8, out);
        append_round_arc(mid, apex, end_side_pt, 8, out);
    } else if (cap_style == "square") {
        const double ext = half_w;
        out.push_back(Vec2{start_pt.x + outward_tan.x * ext, start_pt.y + outward_tan.y * ext});
        out.push_back(
            Vec2{end_side_pt.x + outward_tan.x * ext, end_side_pt.y + outward_tan.y * ext});
    }
    (void)end_pt;
}

template <typename SampleWidthFn>
void emit_variable_ribbon_for_subpath(const SpinePolyline& poly, const StrokeExpandParams& params,
                                      SampleWidthFn&& sample_lr, bool is_chisel,
                                      Vec2 chisel_dir, std::vector<EvaluatedPathCommand>& out) {
    if (!poly.valid()) return;
    const size_t n = poly.pts.size();
    std::vector<double> off_l(n, 0.0), off_r(n, 0.0);
    for (size_t i = 0; i < n; ++i) {
        const double t_norm = (poly.total_len > kEps) ? (poly.cum_s[i] / poly.total_len) : 0.0;
        Vec2 tan_i{1.0, 0.0};
        if (poly.closed) {
            const Vec2 prev = poly.pts[(i + n - 1) % n];
            const Vec2 next = poly.pts[(i + 1) % n];
            tan_i = vnorm(Vec2{next.x - prev.x, next.y - prev.y});
        } else if (i == 0) {
            tan_i = vnorm(Vec2{poly.pts[1].x - poly.pts[0].x, poly.pts[1].y - poly.pts[0].y});
        } else if (i + 1 == n) {
            tan_i = vnorm(Vec2{poly.pts[n - 1].x - poly.pts[n - 2].x,
                               poly.pts[n - 1].y - poly.pts[n - 2].y});
        } else {
            tan_i = vnorm(Vec2{poly.pts[i + 1].x - poly.pts[i - 1].x,
                               poly.pts[i + 1].y - poly.pts[i - 1].y});
        }
        double lm = 0.5, rm = 0.5;
        sample_lr(t_norm, tan_i, lm, rm);
        map_offsets_for_align(lm, rm, params.width, params.align, poly.closed, poly.is_cw,
                              off_l[i], off_r[i]);
    }

    std::vector<Vec2> left_pts;
    std::vector<Vec2> right_pts;
    left_pts.reserve(n * 2);
    right_pts.reserve(n * 2);

    if (poly.closed) {
        for (size_t i = 0; i < n; ++i) {
            const Vec2 prev = poly.pts[(i + n - 1) % n];
            const Vec2 cur = poly.pts[i];
            const Vec2 next = poly.pts[(i + 1) % n];
            const Vec2 tp = vnorm(Vec2{cur.x - prev.x, cur.y - prev.y});
            const Vec2 tn = vnorm(Vec2{next.x - cur.x, next.y - cur.y});
            append_join_vertex(cur, tp, tn, off_l[i], off_l[i], true, params.join,
                               params.miter_limit, left_pts);
            append_join_vertex(cur, tp, tn, off_r[i], off_r[i], false, params.join,
                               params.miter_limit, right_pts);
        }
        // Opposite winding creates a clean hollow ring under ThorVG FillRule::NonZero.
        emit_polygon(left_pts, false, out);
        emit_polygon(right_pts, true, out);
        return;
    }

    // Open subpath.
    const Vec2 t_start = vnorm(Vec2{poly.pts[1].x - poly.pts[0].x, poly.pts[1].y - poly.pts[0].y});
    const Vec2 n_start = left_normal(t_start);
    left_pts.push_back(
        Vec2{poly.pts[0].x + n_start.x * off_l[0], poly.pts[0].y + n_start.y * off_l[0]});
    right_pts.push_back(
        Vec2{poly.pts[0].x - n_start.x * off_r[0], poly.pts[0].y - n_start.y * off_r[0]});

    for (size_t i = 1; i + 1 < n; ++i) {
        const Vec2 tp = vnorm(Vec2{poly.pts[i].x - poly.pts[i - 1].x,
                                   poly.pts[i].y - poly.pts[i - 1].y});
        const Vec2 tn = vnorm(Vec2{poly.pts[i + 1].x - poly.pts[i].x,
                                   poly.pts[i + 1].y - poly.pts[i].y});
        append_join_vertex(poly.pts[i], tp, tn, off_l[i], off_l[i], true, params.join,
                           params.miter_limit, left_pts);
        append_join_vertex(poly.pts[i], tp, tn, off_r[i], off_r[i], false, params.join,
                           params.miter_limit, right_pts);
    }

    const Vec2 t_end = vnorm(Vec2{poly.pts[n - 1].x - poly.pts[n - 2].x,
                                  poly.pts[n - 1].y - poly.pts[n - 2].y});
    const Vec2 n_end = left_normal(t_end);
    left_pts.push_back(Vec2{poly.pts[n - 1].x + n_end.x * off_l[n - 1],
                            poly.pts[n - 1].y + n_end.y * off_l[n - 1]});
    right_pts.push_back(Vec2{poly.pts[n - 1].x - n_end.x * off_r[n - 1],
                             poly.pts[n - 1].y - n_end.y * off_r[n - 1]});

    std::vector<Vec2> contour;
    contour.reserve(left_pts.size() + right_pts.size() + 24);
    for (const auto& p : left_pts) contour.push_back(p);

    const double end_half = 0.5 * (off_l[n - 1] + off_r[n - 1]);
    append_open_cap(poly.pts[n - 1], t_end, left_pts.back(), right_pts.back(), end_half,
                    params.cap, is_chisel, chisel_dir, contour);

    for (auto it = right_pts.rbegin(); it != right_pts.rend(); ++it) contour.push_back(*it);

    const double start_half = 0.5 * (off_l[0] + off_r[0]);
    append_open_cap(poly.pts[0], Vec2{-t_start.x, -t_start.y}, right_pts.front(), left_pts.front(),
                    start_half, params.cap, is_chisel, chisel_dir, contour);

    emit_polygon(contour, false, out);
}

// Samples upper and lower v-envelopes of a closed polygon in normalized (u, v) space.
void sample_envelope_at_u(const std::vector<Vec2>& poly, double u, double& out_v_top,
                          double& out_v_bot) noexcept {
    double vmin = std::numeric_limits<double>::infinity();
    double vmax = -std::numeric_limits<double>::infinity();
    const size_t n = poly.size();
    for (size_t i = 0; i < n; ++i) {
        const Vec2 a = poly[i];
        const Vec2 b = poly[(i + 1) % n];
        if ((a.x <= u && b.x >= u) || (b.x <= u && a.x >= u)) {
            const double dx = b.x - a.x;
            if (std::fabs(dx) <= kEps) {
                vmin = std::min({vmin, a.y, b.y});
                vmax = std::max({vmax, a.y, b.y});
            } else {
                const double f = std::clamp((u - a.x) / dx, 0.0, 1.0);
                const double v = a.y + (b.y - a.y) * f;
                vmin = std::min(vmin, v);
                vmax = std::max(vmax, v);
            }
        }
    }
    if (!std::isfinite(vmin) || !std::isfinite(vmax)) {
        out_v_top = 0.0;
        out_v_bot = 0.0;
    } else {
        out_v_top = vmax;
        out_v_bot = vmin;
    }
}

std::vector<Vec2> flatten_silhouette_subpath(const RawSubpath& sp) {
    std::vector<Vec2> pts;
    Vec2 cur{};
    Vec2 start{};
    bool has_cur = false;
    auto push_uv = [&](Vec2 p) {
        if (pts.empty() || std::hypot(p.x - pts.back().x, p.y - pts.back().y) > 1e-5) {
            pts.push_back(p);
        }
    };
    for (const auto& c : sp.cmds) {
        if (c.op == 'M') {
            cur = start = Vec2{c.x, c.y};
            has_cur = true;
            push_uv(cur);
        } else if (c.op == 'L' && has_cur) {
            cur = Vec2{c.x, c.y};
            push_uv(cur);
        } else if (c.op == 'C' && has_cur) {
            std::vector<Vec2> tmp;
            flatten_cubic_adaptive(cur, Vec2{c.x1, c.y1}, Vec2{c.x2, c.y2}, Vec2{c.x, c.y}, 0.005,
                                   0, tmp);
            for (const auto& p : tmp) push_uv(p);
            cur = Vec2{c.x, c.y};
        } else if (c.op == 'Z' && has_cur) {
            cur = start;
        }
    }
    if (pts.size() >= 3 &&
        std::hypot(pts.back().x - pts.front().x, pts.back().y - pts.front().y) < 1e-5) {
        pts.pop_back();
    }
    return pts;
}

void expand_art_brush_subpath(const SpinePolyline& spine, const StrokeExpandParams& params,
                              const ir::BrushVariantIR& var,
                              std::vector<EvaluatedPathCommand>& out) {
    const auto sil_cmds = parse_svg_path_d(var.silhouette_d);
    const auto sil_sps = split_subpaths(sil_cmds);
    if (sil_sps.empty()) return;

    const double corner_smooth = std::max(0.0, params.width * 0.45);
    auto warp_pt = [&](double s_pos, double v) -> Vec2 {
        Vec2 pos{}, tan{};
        spine.sample_at(s_pos, pos, tan, corner_smooth);
        const Vec2 n = left_normal(tan);
        const double off = map_v_for_align(v, params.width, params.align, spine.closed, spine.is_cw);
        return Vec2{pos.x + n.x * off, pos.y + n.y * off};
    };

    if (var.body_mode == ir::ArtBrushBodyMode::Stretch) {
        for (const auto& sp : sil_sps) {
            const auto uv_pts = flatten_silhouette_subpath(sp);
            if (uv_pts.size() < 3) continue;
            std::vector<Vec2> warped;
            warped.reserve(uv_pts.size() * 2);
            const size_t n = uv_pts.size();
            for (size_t i = 0; i < n; ++i) {
                const Vec2 a = uv_pts[i];
                const Vec2 b = uv_pts[(i + 1) % n];
                const double du = std::fabs(b.x - a.x);
                const int steps = std::max(1, static_cast<int>(std::ceil(du / 0.035)));
                for (int k = 0; k < steps; ++k) {
                    const double f = static_cast<double>(k) / static_cast<double>(steps);
                    const Vec2 uv = vlerp(a, b, f);
                    warped.push_back(warp_pt(std::clamp(uv.x, 0.0, 1.0) * spine.total_len, uv.y));
                }
            }
            emit_polygon(warped, false, out);
        }
        return;
    }

    // Repeat mode: 3-band seamless ping-pong tiling (start cap + K body tiles + end cap).
    // On closed contours, omit caps and force even K >= 2 so the loop wraps continuously.
    const auto main_poly = flatten_silhouette_subpath(sil_sps[0]);
    if (main_poly.size() < 3) return;

    const double c0 = std::clamp(var.cap_start, 0.0, 0.45);
    const double c1 = std::clamp(var.cap_end, 0.0, 0.45);
    const double body_u = std::max(0.05, 1.0 - c0 - c1);
    const double ref_len = std::max(1e-3, params.width * 8.0 * std::max(0.05, var.grain_scale));
    const double l_start = spine.closed ? 0.0 : std::min(c0 * ref_len, spine.total_len * 0.45);
    const double l_end = spine.closed ? 0.0 : std::min(c1 * ref_len, spine.total_len * 0.45);
    const double l_body = std::max(0.0, spine.total_len - l_start - l_end);
    const double tile_len = std::max(1e-3, body_u * ref_len);
    int k_tiles = spine.closed
                      ? std::max(2, static_cast<int>(std::lround(l_body / tile_len)))
                      : std::max(1, static_cast<int>(std::lround(l_body / tile_len)));
    if (spine.closed && (k_tiles % 2 != 0)) {
        ++k_tiles;
    }
    const double actual_tile_span = l_body / static_cast<double>(k_tiles);

    // Build ordered (s_pos, u_sil) samples across the full spine.
    struct SampleSU {
        double s;
        double u;
    };
    std::vector<SampleSU> samples;
    const int cap_steps = 8;
    const int tile_steps = 20;

    if (l_start > kEps && c0 > kEps) {
        for (int i = 0; i < cap_steps; ++i) {
            const double f = static_cast<double>(i) / static_cast<double>(cap_steps);
            samples.push_back(SampleSU{f * l_start, f * c0});
        }
    }
    for (int k = 0; k < k_tiles; ++k) {
        const bool flip = (k % 2 == 1);
        const double s_base = l_start + static_cast<double>(k) * actual_tile_span;
        for (int i = 0; i < tile_steps; ++i) {
            const double f = static_cast<double>(i) / static_cast<double>(tile_steps);
            const double u = flip ? (1.0 - c1 - f * body_u) : (c0 + f * body_u);
            samples.push_back(SampleSU{s_base + f * actual_tile_span, u});
        }
    }
    if (!spine.closed) {
        if (l_end > kEps && c1 > kEps) {
            for (int i = 0; i <= cap_steps; ++i) {
                const double f = static_cast<double>(i) / static_cast<double>(cap_steps);
                samples.push_back(SampleSU{l_start + l_body + f * l_end, 1.0 - c1 + f * c1});
            }
        } else {
            const bool last_flip = ((k_tiles - 1) % 2 == 1);
            samples.push_back(SampleSU{spine.total_len, last_flip ? c0 : (1.0 - c1)});
        }
    }

    std::vector<Vec2> top_pts;
    std::vector<Vec2> bot_pts;
    top_pts.reserve(samples.size());
    bot_pts.reserve(samples.size());
    for (const auto& sm : samples) {
        double vt = 0.0, vb = 0.0;
        sample_envelope_at_u(main_poly, sm.u, vt, vb);
        top_pts.push_back(warp_pt(sm.s, vt));
        bot_pts.push_back(warp_pt(sm.s, vb));
    }

    if (spine.closed) {
        emit_polygon(top_pts, false, out);
        emit_polygon(bot_pts, true, out);
    } else {
        std::vector<Vec2> contour;
        contour.reserve(top_pts.size() + bot_pts.size());
        for (const auto& p : top_pts) contour.push_back(p);
        for (auto it = bot_pts.rbegin(); it != bot_pts.rend(); ++it) contour.push_back(*it);
        emit_polygon(contour, false, out);
    }

    // Repeat detached secondary subpaths (e.g., dry-brush flecks/streaks) across each body tile,
    // subdividing along u so flecks follow curved and cornered spines without stray straight chords.
    for (size_t si = 1; si < sil_sps.size(); ++si) {
        const auto uv_pts = flatten_silhouette_subpath(sil_sps[si]);
        if (uv_pts.size() < 3) continue;
        const size_t nv = uv_pts.size();
        for (int k = 0; k < k_tiles; ++k) {
            const bool flip = (k % 2 == 1);
            const double s_base = l_start + static_cast<double>(k) * actual_tile_span;
            std::vector<Vec2> warped;
            warped.reserve(nv * 4);
            for (size_t i = 0; i < nv; ++i) {
                const Vec2 a = uv_pts[i];
                const Vec2 b = uv_pts[(i + 1) % nv];
                const double du = std::fabs(b.x - a.x);
                const int steps = std::max(1, static_cast<int>(std::ceil(du / 0.035)));
                for (int j = 0; j < steps; ++j) {
                    const double ef = static_cast<double>(j) / static_cast<double>(steps);
                    const Vec2 uv = vlerp(a, b, ef);
                    const double local_f = std::clamp((uv.x - c0) / body_u, 0.0, 1.0);
                    const double f = flip ? (1.0 - local_f) : local_f;
                    warped.push_back(warp_pt(s_base + f * actual_tile_span, uv.y));
                }
            }
            emit_polygon(warped, false, out);
        }
    }
}

} // namespace

uint64_t deterministic_brush_hash(std::string_view qualified_node_id, int64_t seed) noexcept {
    // FNV-1a 64-bit
    uint64_t h = 14695981039346656037ULL;
    for (unsigned char c : qualified_node_id) {
        h ^= static_cast<uint64_t>(c);
        h *= 1099511628211ULL;
    }
    h ^= static_cast<uint64_t>(seed);
    // SplitMix64 finalizer for strong bit avalanche across sequential IDs / seeds.
    h += 0x9e3779b97f4a7c15ULL;
    h = (h ^ (h >> 30U)) * 0xbf58476d1ce4e5b9ULL;
    h = (h ^ (h >> 27U)) * 0x94d049bb133111ebULL;
    h = h ^ (h >> 31U);
    return h;
}

size_t select_modulo_index(int64_t value, size_t count) noexcept {
    if (count == 0) return 0;
    const int64_t n = static_cast<int64_t>(count);
    int64_t r = value % n;
    if (r < 0) r += n;
    return static_cast<size_t>(r);
}

std::vector<EvaluatedPathCommand>
expand_stroke_ribbon(const std::vector<EvaluatedPathCommand>& spine_cmds,
                     const StrokeExpandParams& params, const ir::BrushIR* brush,
                     size_t variant_index) {
    if (spine_cmds.empty() || params.width <= 0.0 ||
        params.trim_end_frac <= params.trim_start_frac + 1e-6) {
        return {};
    }

    const bool has_trim =
        params.trim_start_frac > 1e-6 || params.trim_end_frac < 1.0 - 1e-6;
    const auto raw_subpaths = split_subpaths(spine_cmds);
    std::vector<EvaluatedPathCommand> out;

    const ir::BrushVariantIR* variant = nullptr;
    if (brush && !brush->variants.empty()) {
        variant = &brush->variants[variant_index % brush->variants.size()];
    }

    for (const auto& raw_sp : raw_subpaths) {
        RawSubpath sp = raw_sp;
        if (has_trim) {
            const ArcLengthPath tmp_arc(sp.cmds);
            const double len = tmp_arc.total_length();
            if (len <= kEps) continue;
            sp.cmds = slice_path_commands(sp.cmds, std::clamp(params.trim_start_frac, 0.0, 1.0) * len,
                                          std::clamp(params.trim_end_frac, 0.0, 1.0) * len);
            sp.closed = false;
            if (sp.cmds.empty()) continue;
        }

        const double max_seg =
            (!brush) ? 0.0 : std::max(4.0, params.width * 1.5);
        const SpinePolyline poly = flatten_subpath(sp, 0.35, max_seg);
        if (!poly.valid()) continue;

        if (!brush || !variant) {
            emit_variable_ribbon_for_subpath(
                poly, params,
                [](double, Vec2, double& lm, double& rm) {
                    lm = 0.5;
                    rm = 0.5;
                },
                /*is_chisel=*/false, Vec2{}, out);
            continue;
        }

        if (brush->type == ir::BrushType::WidthProfile) {
            std::vector<double> ts, ls, rs;
            ts.reserve(variant->profile.size());
            ls.reserve(variant->profile.size());
            rs.reserve(variant->profile.size());
            for (const auto& s : variant->profile) {
                ts.push_back(s.t);
                if (s.width.has_value()) {
                    ls.push_back(*s.width * 0.5);
                    rs.push_back(*s.width * 0.5);
                } else {
                    ls.push_back(s.left.value_or(0.0));
                    rs.push_back(s.right.value_or(0.0));
                }
            }
            ProfileCurve left_curve(ts, ls, variant->interpolation);
            ProfileCurve right_curve(ts, rs, variant->interpolation);

            // On closed contours, remap tapered profiles smoothly across their non-tapered
            // interior span via periodic cosine ping-pong so t=0/t=1 joins cleanly without pinches.
            bool closed_remap = false;
            double remap_ta = 0.0;
            double remap_tb = 1.0;
            if (poly.closed) {
                double w_max = 0.0;
                for (size_t i = 0; i < ls.size(); ++i) {
                    w_max = std::max(w_max, ls[i] + rs[i]);
                }
                const double w0 = left_curve.eval(0.0) + right_curve.eval(0.0);
                const double w1 = left_curve.eval(1.0) + right_curve.eval(1.0);
                if (w_max > kEps && (w0 < 0.5 * w_max || w1 < 0.5 * w_max)) {
                    closed_remap = true;
                    const double thresh = 0.5 * w_max;
                    bool found_a = false;
                    constexpr int kScan = 64;
                    for (int i = 0; i <= kScan; ++i) {
                        const double ti = static_cast<double>(i) / static_cast<double>(kScan);
                        const double wi = left_curve.eval(ti) + right_curve.eval(ti);
                        if (wi >= thresh) {
                            if (!found_a) {
                                remap_ta = ti;
                                found_a = true;
                            }
                            remap_tb = ti;
                        }
                    }
                    if (!found_a || remap_ta >= remap_tb) {
                        remap_ta = 0.15;
                        remap_tb = 0.85;
                    }
                }
            }

            emit_variable_ribbon_for_subpath(
                poly, params,
                [&](double t, Vec2, double& lm, double& rm) {
                    double tm = t;
                    if (closed_remap) {
                        const double u = 0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * t);
                        tm = remap_ta + (remap_tb - remap_ta) * u;
                    }
                    lm = left_curve.eval(tm);
                    rm = right_curve.eval(tm);
                },
                /*is_chisel=*/false, Vec2{}, out);
        } else if (brush->type == ir::BrushType::Calligraphic) {
            const double theta = variant->nib_angle_deg * std::numbers::pi / 180.0;
            const double rnd = std::clamp(variant->roundness, 0.05, 1.0);
            const Vec2 nib_dir{std::cos(theta), std::sin(theta)};
            const bool is_chisel = (params.cap == "butt");
            emit_variable_ribbon_for_subpath(
                poly, params,
                [theta, rnd](double, Vec2 tan, double& lm, double& rm) {
                    const double alpha = std::atan2(tan.y, tan.x);
                    const double d = alpha - theta;
                    const double sd = std::sin(d);
                    const double cd = std::cos(d);
                    const double eff = std::sqrt(sd * sd + (rnd * cd) * (rnd * cd));
                    lm = 0.5 * eff;
                    rm = 0.5 * eff;
                },
                is_chisel, nib_dir, out);
        } else if (brush->type == ir::BrushType::ArtBrush) {
            expand_art_brush_subpath(poly, params, *variant, out);
        }
    }

    return out;
}

} // namespace codlustrator::eval
