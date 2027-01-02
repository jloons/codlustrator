#include "eval/deformer.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace codlustrator::eval {

namespace {

constexpr double kPi = std::numbers::pi;

Vec2 lerp_pt(Vec2 a, Vec2 b, double t) noexcept {
    return Vec2{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
}

Vec2 eval_cubic_pt(Vec2 p0, Vec2 p1, Vec2 p2, Vec2 p3, double t) noexcept {
    const double u = 1.0 - t;
    const double u2 = u * u;
    const double t2 = t * t;
    return Vec2{
        u2 * u * p0.x + 3.0 * u2 * t * p1.x + 3.0 * u * t2 * p2.x + t2 * t * p3.x,
        u2 * u * p0.y + 3.0 * u2 * t * p1.y + 3.0 * u * t2 * p2.y + t2 * t * p3.y,
    };
}

Vec2 eval_cubic_deriv(Vec2 p0, Vec2 p1, Vec2 p2, Vec2 p3, double t) noexcept {
    const double u = 1.0 - t;
    return Vec2{
        3.0 * u * u * (p1.x - p0.x) + 6.0 * u * t * (p2.x - p1.x) + 3.0 * t * t * (p3.x - p2.x),
        3.0 * u * u * (p1.y - p0.y) + 6.0 * u * t * (p2.y - p1.y) + 3.0 * t * t * (p3.y - p2.y),
    };
}

Vec2 normalize_or_default(Vec2 v, Vec2 fallback) noexcept {
    const double len = std::hypot(v.x, v.y);
    if (len < 1e-12) return fallback;
    return Vec2{v.x / len, v.y / len};
}

// Deterministic 2D hash & smooth gradient noise in [-1, 1] for watertight `roughen`.
uint32_t hash_u32(uint32_t x) noexcept {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

double grad2d(int ix, int iy, double fx, double fy, int seed) noexcept {
    const uint32_t h = hash_u32(static_cast<uint32_t>(ix) * 374761393u +
                                static_cast<uint32_t>(iy) * 668265263u +
                                static_cast<uint32_t>(seed) * 2147483647u);
    const double ang = (static_cast<double>(h & 0xFFFFu) / 65536.0) * 2.0 * kPi;
    return std::cos(ang) * fx + std::sin(ang) * fy;
}

double smoothstep5(double t) noexcept {
    return t * t * t * (t * (t * 6.0 - 15.0) + 10.0);
}

double noise2d(double x, double y, int seed) noexcept {
    const int ix = static_cast<int>(std::floor(x));
    const int iy = static_cast<int>(std::floor(y));
    const double fx = x - static_cast<double>(ix);
    const double fy = y - static_cast<double>(iy);
    const double u = smoothstep5(fx);
    const double v = smoothstep5(fy);

    const double n00 = grad2d(ix, iy, fx, fy, seed);
    const double n10 = grad2d(ix + 1, iy, fx - 1.0, fy, seed);
    const double n01 = grad2d(ix, iy + 1, fx, fy - 1.0, seed);
    const double n11 = grad2d(ix + 1, iy + 1, fx - 1.0, fy - 1.0, seed);

    const double nx0 = n00 + (n10 - n00) * u;
    const double nx1 = n01 + (n11 - n01) * u;
    return std::clamp((nx0 + (nx1 - nx0) * v) * 1.41421356, -1.0, 1.0);
}

double catmull_rom_1d(double p0, double p1, double p2, double p3, double t) noexcept {
    const double t2 = t * t;
    const double t3 = t2 * t;
    return 0.5 * ((2.0 * p1) + (-p0 + p2) * t + (2.0 * p0 - 5.0 * p1 + 4.0 * p2 - p3) * t2 +
                  (-p0 + 3.0 * p1 - 3.0 * p2 + p3) * t3);
}

Vec2 eval_lattice(const EvaluatedLatticeDeform& lat, const WorldBounds& b, Vec2 p) noexcept {
    if (lat.rows < 2 || lat.cols < 2 ||
        lat.points.size() != static_cast<size_t>(lat.rows) * static_cast<size_t>(lat.cols)) {
        return p;
    }
    const double u = (b.w > 1e-9) ? (p.x - b.x) / b.w : 0.0;
    const double v = (b.h > 1e-9) ? (p.y - b.y) / b.h : 0.0;

    const double gx = u * static_cast<double>(lat.cols - 1);
    const double gy = v * static_cast<double>(lat.rows - 1);

    const int c0 = std::clamp(static_cast<int>(std::floor(gx)), 0, static_cast<int>(lat.cols) - 2);
    const int r0 = std::clamp(static_cast<int>(std::floor(gy)), 0, static_cast<int>(lat.rows) - 2);
    const double tx = gx - static_cast<double>(c0);
    const double ty = gy - static_cast<double>(r0);

    auto raw_pt = [&](int r, int c) -> Vec2 {
        return lat.points[static_cast<size_t>(r) * lat.cols + static_cast<size_t>(c)];
    };

    auto grid_pt = [&](int r, int c) -> Vec2 {
        const int rc = std::clamp(r, 0, static_cast<int>(lat.rows) - 1);
        const int cc = std::clamp(c, 0, static_cast<int>(lat.cols) - 1);
        return raw_pt(rc, cc);
    };

    if (lat.interpolation == ir::DeformInterpolation::Linear) {
        const Vec2 p00 = grid_pt(r0, c0);
        const Vec2 p10 = grid_pt(r0, c0 + 1);
        const Vec2 p01 = grid_pt(r0 + 1, c0);
        const Vec2 p11 = grid_pt(r0 + 1, c0 + 1);
        const Vec2 top = lerp_pt(p00, p10, tx);
        const Vec2 bot = lerp_pt(p01, p11, tx);
        return lerp_pt(top, bot, ty);
    }

    // Smooth bicubic Catmull-Rom tensor product (passes through every control point).
    // Use natural linear phantom-point reflection at boundaries so uniform rest grids
    // evaluate strictly as the identity transform (unit Jacobian at edges).
    const int max_r = static_cast<int>(lat.rows) - 1;
    const int max_c = static_cast<int>(lat.cols) - 1;
    auto extrap_row_pt = [&](int r, int c) -> Vec2 {
        if (c < 0) {
            const Vec2 a = raw_pt(r, 0);
            const Vec2 b_pt = raw_pt(r, 1);
            return Vec2{2.0 * a.x - b_pt.x, 2.0 * a.y - b_pt.y};
        }
        if (c > max_c) {
            const Vec2 a = raw_pt(r, max_c);
            const Vec2 b_pt = raw_pt(r, max_c - 1);
            return Vec2{2.0 * a.x - b_pt.x, 2.0 * a.y - b_pt.y};
        }
        return raw_pt(r, c);
    };
    auto smooth_pt = [&](int r, int c) -> Vec2 {
        if (r < 0) {
            const Vec2 a = extrap_row_pt(0, c);
            const Vec2 b_pt = extrap_row_pt(1, c);
            return Vec2{2.0 * a.x - b_pt.x, 2.0 * a.y - b_pt.y};
        }
        if (r > max_r) {
            const Vec2 a = extrap_row_pt(max_r, c);
            const Vec2 b_pt = extrap_row_pt(max_r - 1, c);
            return Vec2{2.0 * a.x - b_pt.x, 2.0 * a.y - b_pt.y};
        }
        return extrap_row_pt(r, c);
    };
    auto row_eval = [&](int r) -> Vec2 {
        const Vec2 q0 = smooth_pt(r, c0 - 1);
        const Vec2 q1 = smooth_pt(r, c0);
        const Vec2 q2 = smooth_pt(r, c0 + 1);
        const Vec2 q3 = smooth_pt(r, c0 + 2);
        return Vec2{catmull_rom_1d(q0.x, q1.x, q2.x, q3.x, tx),
                    catmull_rom_1d(q0.y, q1.y, q2.y, q3.y, tx)};
    };
    const Vec2 s0 = row_eval(r0 - 1);
    const Vec2 s1 = row_eval(r0);
    const Vec2 s2 = row_eval(r0 + 1);
    const Vec2 s3 = row_eval(r0 + 2);
    return Vec2{catmull_rom_1d(s0.x, s1.x, s2.x, s3.x, ty),
                catmull_rom_1d(s0.y, s1.y, s2.y, s3.y, ty)};
}

Vec2 eval_pins(const EvaluatedPinsDeform& pd, Vec2 p) noexcept {
    const size_t n = pd.pins.size();
    if (n == 0) return p;

    // Exact interpolation check when very close to a pin's rest position.
    for (const auto& pin : pd.pins) {
        const double d = std::hypot(p.x - pin.rest.x, p.y - pin.rest.y);
        if (d < 1e-6) {
            return pin.target;
        }
    }

    if (n == 1) {
        const auto& pin = pd.pins[0];
        const double dx = p.x - pin.rest.x;
        const double dy = p.y - pin.rest.y;
        const double d2 = dx * dx + dy * dy;
        double falloff = 1.0;
        if (pin.radius > 1e-6) {
            falloff = std::exp(-d2 / (2.0 * pin.radius * pin.radius));
        }
        const double rad = (pin.rotate_deg * falloff) * kPi / 180.0;
        const double c = std::cos(rad);
        const double s = std::sin(rad);
        const double rx = c * dx - s * dy;
        const double ry = s * dx + c * dy;
        return Vec2{pin.rest.x + rx + (pin.target.x - pin.rest.x) * falloff,
                    pin.rest.y + ry + (pin.target.y - pin.rest.y) * falloff};
    }

    // Moving Least Squares (Similarity MLS) with optional per-pin radius falloff & local rotation.
    std::vector<double> w(n, 0.0);
    double w_sum = 0.0;
    Vec2 p_star{0.0, 0.0};
    Vec2 q_star{0.0, 0.0};
    for (size_t i = 0; i < n; ++i) {
        const auto& pin = pd.pins[i];
        const double dx = p.x - pin.rest.x;
        const double dy = p.y - pin.rest.y;
        const double d2 = dx * dx + dy * dy;
        double wi = std::max(1e-6, pin.weight) / (d2 + 1e-6);
        if (pin.radius > 1e-6) {
            wi *= std::exp(-d2 / (2.0 * pin.radius * pin.radius)) + 1e-6;
        }
        w[i] = wi;
        w_sum += wi;
        p_star.x += wi * pin.rest.x;
        p_star.y += wi * pin.rest.y;
        q_star.x += wi * pin.target.x;
        q_star.y += wi * pin.target.y;
    }
    if (w_sum <= 1e-12) return p;
    p_star.x /= w_sum;
    p_star.y /= w_sum;
    q_star.x /= w_sum;
    q_star.y /= w_sum;

    double mu_s = 0.0;
    double a11 = 0.0, a12 = 0.0, a21 = 0.0, a22 = 0.0;
    for (size_t i = 0; i < n; ++i) {
        const Vec2 ph{pd.pins[i].rest.x - p_star.x, pd.pins[i].rest.y - p_star.y};
        const Vec2 qh{pd.pins[i].target.x - q_star.x, pd.pins[i].target.y - q_star.y};
        mu_s += w[i] * (ph.x * ph.x + ph.y * ph.y);
        // Similarity MLS accumulator: sum w_i * [ph_x, ph_y; ph_y, -ph_x] * [qh_x, -qh_y; qh_y, qh_x]
        a11 += w[i] * (ph.x * qh.x + ph.y * qh.y);
        a12 += w[i] * (ph.y * qh.x - ph.x * qh.y);
        a21 += w[i] * (ph.x * qh.y - ph.y * qh.x);
        a22 += w[i] * (ph.y * qh.y + ph.x * qh.x);
    }

    const Vec2 dp{p.x - p_star.x, p.y - p_star.y};
    Vec2 res = q_star;
    if (mu_s > 1e-9) {
        const double inv_mu = 1.0 / mu_s;
        res.x += inv_mu * (a11 * dp.x + a12 * dp.y);
        res.y += inv_mu * (a21 * dp.x + a22 * dp.y);
    } else {
        res.x += dp.x;
        res.y += dp.y;
    }

    // Apply weighted local pin rotations smoothly around each pin's target position.
    double total_rot_deg = 0.0;
    for (size_t i = 0; i < n; ++i) {
        if (std::fabs(pd.pins[i].rotate_deg) > 1e-6) {
            total_rot_deg += (w[i] / w_sum) * pd.pins[i].rotate_deg;
        }
    }
    if (std::fabs(total_rot_deg) > 1e-6) {
        const double rad = total_rot_deg * kPi / 180.0;
        const double c = std::cos(rad);
        const double s = std::sin(rad);
        const Vec2 rel{res.x - q_star.x, res.y - q_star.y};
        res = Vec2{q_star.x + c * rel.x - s * rel.y, q_star.y + s * rel.x + c * rel.y};
    }

    return res;
}

Vec2 eval_point_deform(const EvaluatedDeform& deform, const WorldBounds& b, Vec2 p, double t_arc,
                       Vec2 curve_normal, bool use_arc) noexcept {
    const double bw = std::max(b.w, 1e-6);
    const double bh = std::max(b.h, 1e-6);
    const double u_x = (p.x - b.x) / bw;
    const double u_y = (p.y - b.y) / bh;

    if (const auto* sw = std::get_if<EvaluatedSwayDeform>(&deform.value)) {
        const double t = use_arc ? t_arc : ((sw->axis == ir::DeformAxis::Y) ? u_x : u_y);
        const double pw = std::max(0.01, sw->power);
        double factor = 0.0;
        if (sw->anchor == ir::DeformAnchor::Start) {
            factor = std::pow(std::clamp(t, 0.0, 1.0), pw);
        } else if (sw->anchor == ir::DeformAnchor::End) {
            factor = std::pow(std::clamp(1.0 - t, 0.0, 1.0), pw);
        } else {
            const double d = 2.0 * std::clamp(t, 0.0, 1.0) - 1.0;
            factor = (d >= 0.0 ? 1.0 : -1.0) * std::pow(std::fabs(d), pw);
        }
        const double disp = sw->amplitude * factor;
        if (sw->axis == ir::DeformAxis::X) return Vec2{p.x + disp, p.y};
        if (sw->axis == ir::DeformAxis::Y) return Vec2{p.x, p.y + disp};
        return Vec2{p.x + curve_normal.x * disp, p.y + curve_normal.y * disp};
    }

    if (const auto* wv = std::get_if<EvaluatedWaveDeform>(&deform.value)) {
        const double t = use_arc ? t_arc : ((wv->axis == ir::DeformAxis::X) ? u_y : u_x);
        const double tc = std::clamp(t, 0.0, 1.0);
        double env = 1.0;
        if (wv->fade == ir::DeformFade::Start) env = tc;
        else if (wv->fade == ir::DeformFade::End) env = 1.0 - tc;
        else if (wv->fade == ir::DeformFade::Both) env = std::sin(kPi * tc);
        const double disp = wv->amplitude * env *
                            std::sin(2.0 * kPi * wv->frequency * t + wv->phase_deg * kPi / 180.0);
        if (wv->axis == ir::DeformAxis::X) return Vec2{p.x + disp, p.y};
        if (wv->axis == ir::DeformAxis::Y) return Vec2{p.x, p.y + disp};
        return Vec2{p.x + curve_normal.x * disp, p.y + curve_normal.y * disp};
    }

    if (const auto* bd = std::get_if<EvaluatedBendDeform>(&deform.value)) {
        const double theta = bd->angle_deg * kPi / 180.0;
        if (std::fabs(theta) < 1e-6) return p;
        const double a0 = (bd->anchor == ir::DeformAnchor::Start)
                              ? 0.0
                              : ((bd->anchor == ir::DeformAnchor::End) ? 1.0 : 0.5);
        if (bd->axis == ir::DeformAxis::X) {
            const double R = bw / theta;
            const double phi = (u_x - a0) * theta;
            const double cy = b.y + 0.5 * bh;
            const double v = p.y - cy;
            const double rad = R - v;
            const double nx = b.x + a0 * bw + rad * std::sin(phi);
            const double ny = cy + R - rad * std::cos(phi);
            return Vec2{nx, ny};
        } else {
            const double R = bh / theta;
            const double phi = (u_y - a0) * theta;
            const double cx = b.x + 0.5 * bw;
            const double v = p.x - cx;
            const double rad = R - v;
            const double ny = b.y + a0 * bh + rad * std::sin(phi);
            const double nx = cx + R - rad * std::cos(phi);
            return Vec2{nx, ny};
        }
    }

    if (const auto* bg = std::get_if<EvaluatedBulgeDeform>(&deform.value)) {
        const double t = std::clamp((bg->axis == ir::DeformAxis::Y) ? u_y : u_x, 0.0, 1.0);
        const double c = std::clamp(bg->center, 0.01, 0.99);
        const double s = (t <= c) ? (t / c) : ((1.0 - t) / (1.0 - c));
        const double k = std::sin(0.5 * kPi * s);
        const double scale = std::max(0.0, 1.0 + bg->amount * k * k);
        if (bg->axis == ir::DeformAxis::Y) {
            const double cx = b.x + 0.5 * bw;
            return Vec2{cx + (p.x - cx) * scale, p.y};
        } else {
            const double cy = b.y + 0.5 * bh;
            return Vec2{p.x, cy + (p.y - cy) * scale};
        }
    }

    if (const auto* tp = std::get_if<EvaluatedTaperDeform>(&deform.value)) {
        const double t = std::clamp((tp->axis == ir::DeformAxis::Y) ? u_y : u_x, 0.0, 1.0);
        double factor = t;
        if (tp->center.has_value()) {
            const double c = std::clamp(*tp->center, 0.0, 1.0);
            factor = std::fabs(t - c) / std::max(c, 1.0 - c);
        } else if (tp->anchor == ir::DeformAnchor::End) {
            factor = 1.0 - t;
        } else if (tp->anchor == ir::DeformAnchor::Center) {
            factor = std::fabs(2.0 * t - 1.0);
        }
        const double scale = std::max(0.0, 1.0 + tp->amount * factor);
        if (tp->axis == ir::DeformAxis::Y) {
            const double cx = b.x + 0.5 * bw;
            return Vec2{cx + (p.x - cx) * scale, p.y};
        } else {
            const double cy = b.y + 0.5 * bh;
            return Vec2{p.x, cy + (p.y - cy) * scale};
        }
    }

    if (const auto* tw = std::get_if<EvaluatedTwistDeform>(&deform.value)) {
        const double t = (tw->axis == ir::DeformAxis::Y) ? u_y : u_x;
        const double a0 = (tw->anchor == ir::DeformAnchor::Start)
                              ? 0.0
                              : ((tw->anchor == ir::DeformAnchor::End) ? 1.0 : 0.5);
        const double rad = (tw->angle_deg * (t - a0)) * kPi / 180.0;
        const double c = std::cos(rad);
        const double s = std::sin(rad);
        const Vec2 pivot =
            (tw->axis == ir::DeformAxis::Y) ? Vec2{b.x + 0.5 * bw, b.y + a0 * bh}
                                            : Vec2{b.x + a0 * bw, b.y + 0.5 * bh};
        const double dx = p.x - pivot.x;
        const double dy = p.y - pivot.y;
        return Vec2{pivot.x + c * dx - s * dy, pivot.y + s * dx + c * dy};
    }

    if (const auto* sk = std::get_if<EvaluatedSkewDeform>(&deform.value)) {
        const double clamped_deg = std::clamp(sk->angle_deg, -89.0, 89.0);
        const double k = std::tan(clamped_deg * kPi / 180.0);
        const double a0 = (sk->anchor == ir::DeformAnchor::Start)
                              ? 0.0
                              : ((sk->anchor == ir::DeformAnchor::End) ? 1.0 : 0.5);
        if (sk->axis == ir::DeformAxis::X) {
            const double y0 = b.y + a0 * bh;
            return Vec2{p.x + (p.y - y0) * k, p.y};
        } else {
            const double x0 = b.x + a0 * bw;
            return Vec2{p.x, p.y + (p.x - x0) * k};
        }
    }

    if (const auto* rg = std::get_if<EvaluatedRoughenDeform>(&deform.value)) {
        const double freq = std::max(0.01, rg->detail) / 100.0;
        const double nx = noise2d(p.x * freq, p.y * freq, rg->seed);
        const double ny = noise2d(p.x * freq + 17.31, p.y * freq + 43.17, rg->seed ^ 0x5bd1e995);
        return Vec2{p.x + rg->amount * nx, p.y + rg->amount * ny};
    }

    if (const auto* lat = std::get_if<EvaluatedLatticeDeform>(&deform.value)) {
        return eval_lattice(*lat, b, p);
    }

    if (const auto* pd = std::get_if<EvaluatedPinsDeform>(&deform.value)) {
        return eval_pins(*pd, p);
    }

    if (const auto* sp = std::get_if<EvaluatedSpineDeform>(&deform.value)) {
        if (!sp->guide || sp->guide->empty()) return p;
        const double guide_len = sp->guide->total_length();
        double s = 0.0;
        double v = 0.0;
        if (sp->rest_axis == ir::DeformAxis::Y) {
            s = sp->stretch ? (u_y * guide_len) : (p.y - b.y);
            v = p.x - (b.x + 0.5 * bw);
        } else {
            s = sp->stretch ? (u_x * guide_len) : (p.x - b.x);
            v = p.y - (b.y + 0.5 * bh);
        }
        bool vis = false;
        const PathSample ps = sp->guide->sample(s, ir::TextPathOverflow::Extend, vis);
        // Preserve orientation handedness for both rest_axis: y and rest_axis: x.
        const Vec2 normal = (sp->rest_axis == ir::DeformAxis::Y)
                                ? Vec2{ps.tangent.y, -ps.tangent.x}
                                : Vec2{-ps.tangent.y, ps.tangent.x};
        return Vec2{ps.pos.x + normal.x * v, ps.pos.y + normal.y * v};
    }

    return p;
}

struct CubicSeg {
    Vec2 p0, p1, p2, p3;
    double s0 = 0.0;
    double s1 = 0.0;
};

void split_cubic_half(Vec2 p0, Vec2 p1, Vec2 p2, Vec2 p3, Vec2& l1, Vec2& l2, Vec2& mid, Vec2& r1,
                      Vec2& r2) noexcept {
    const Vec2 a = lerp_pt(p0, p1, 0.5);
    const Vec2 b = lerp_pt(p1, p2, 0.5);
    const Vec2 c = lerp_pt(p2, p3, 0.5);
    const Vec2 d = lerp_pt(a, b, 0.5);
    const Vec2 e = lerp_pt(b, c, 0.5);
    const Vec2 f = lerp_pt(d, e, 0.5);
    l1 = a;
    l2 = d;
    mid = f;
    r1 = e;
    r2 = c;
}

template <typename MapFn>
void emit_adaptive_cubic(Vec2 p0, Vec2 p1, Vec2 p2, Vec2 p3, double t0, double t1,
                         const MapFn& map_fn, double tol_px, int depth, int min_depth,
                         std::vector<EvaluatedPathCommand>& out) {
    auto sample_at = [&](double u) -> Vec2 {
        const Vec2 pt = eval_cubic_pt(p0, p1, p2, p3, u);
        const Vec2 deriv = eval_cubic_deriv(p0, p1, p2, p3, u);
        const Vec2 tang = normalize_or_default(deriv, Vec2{1.0, 0.0});
        const Vec2 norm{-tang.y, tang.x};
        const double t_arc = t0 + (t1 - t0) * u;
        return map_fn(pt, t_arc, norm);
    };

    const Vec2 q0 = sample_at(0.0);
    const Vec2 q1 = sample_at(1.0 / 3.0);
    const Vec2 q2 = sample_at(2.0 / 3.0);
    const Vec2 q3 = sample_at(1.0);

    // Exact 4-point cubic Bezier interpolation through q0, q1, q2, q3 at u = 0, 1/3, 2/3, 1.
    const Vec2 c1{(-5.0 * q0.x + 18.0 * q1.x - 9.0 * q2.x + 2.0 * q3.x) / 6.0,
                  (-5.0 * q0.y + 18.0 * q1.y - 9.0 * q2.y + 2.0 * q3.y) / 6.0};
    const Vec2 c2{(2.0 * q0.x - 9.0 * q1.x + 18.0 * q2.x - 5.0 * q3.x) / 6.0,
                  (2.0 * q0.y - 9.0 * q1.y + 18.0 * q2.y - 5.0 * q3.y) / 6.0};

    constexpr int kMaxDepth = 6;
    bool need_split = (depth < min_depth);
    if (!need_split && depth < kMaxDepth) {
        static constexpr double kCheckU[3] = {1.0 / 6.0, 0.5, 5.0 / 6.0};
        for (double u : kCheckU) {
            const Vec2 exact = sample_at(u);
            const Vec2 fitted = eval_cubic_pt(q0, c1, c2, q3, u);
            if (std::hypot(exact.x - fitted.x, exact.y - fitted.y) > tol_px) {
                need_split = true;
                break;
            }
        }
    }

    if (need_split && depth < kMaxDepth) {
        Vec2 l1, l2, mid, r1, r2;
        split_cubic_half(p0, p1, p2, p3, l1, l2, mid, r1, r2);
        const double tmid = 0.5 * (t0 + t1);
        emit_adaptive_cubic(p0, l1, l2, mid, t0, tmid, map_fn, tol_px, depth + 1, min_depth, out);
        emit_adaptive_cubic(mid, r1, r2, p3, tmid, t1, map_fn, tol_px, depth + 1, min_depth, out);
        return;
    }

    out.push_back(EvaluatedPathCommand{'C', c1.x, c1.y, c2.x, c2.y, q3.x, q3.y});
}

double approx_cubic_len(Vec2 p0, Vec2 p1, Vec2 p2, Vec2 p3) noexcept {
    Vec2 prev = p0;
    double len = 0.0;
    constexpr int kSteps = 12;
    for (int i = 1; i <= kSteps; ++i) {
        const Vec2 cur =
            eval_cubic_pt(p0, p1, p2, p3, static_cast<double>(i) / static_cast<double>(kSteps));
        len += std::hypot(cur.x - prev.x, cur.y - prev.y);
        prev = cur;
    }
    return len;
}

int compute_min_subdiv_depth(const EvaluatedDeform& deform, double seg_len,
                             double total_len) noexcept {
    if (const auto* wv = std::get_if<EvaluatedWaveDeform>(&deform.value)) {
        const double seg_cycles =
            std::fabs(wv->frequency) * (total_len > 1e-6 ? (seg_len / total_len) : 1.0);
        if (seg_cycles > 0.25) {
            const int needed = static_cast<int>(std::ceil(std::log2(seg_cycles * 4.0)));
            return std::clamp(needed, 1, 5);
        }
    } else if (const auto* rg = std::get_if<EvaluatedRoughenDeform>(&deform.value)) {
        const double bumps = seg_len * (std::max(0.1, rg->detail) / 100.0);
        if (bumps > 0.5) {
            const int needed = static_cast<int>(std::ceil(std::log2(bumps * 2.0)));
            return std::clamp(needed, 1, 5);
        }
    } else if (std::holds_alternative<EvaluatedSpineDeform>(deform.value)) {
        if (seg_len > 40.0) return 2;
        return 1;
    }
    return 0;
}

template <typename MapFn>
std::vector<EvaluatedPathCommand>
deform_commands_impl(const std::vector<EvaluatedPathCommand>& cmds, const EvaluatedDeform& deform,
                     const MapFn& map_fn, double tolerance_px) {
    if (cmds.empty()) return {};

    // First pass: collect cubic segments per subpath and compute total arc length.
    struct RawSub {
        Vec2 start{};
        std::vector<CubicSeg> segs;
        bool closed = false;
    };
    std::vector<RawSub> subs;
    Vec2 cur{0.0, 0.0};
    Vec2 sub_start{0.0, 0.0};
    bool active = false;
    double total_len = 0.0;

    for (const auto& c : cmds) {
        if (c.op == 'M') {
            subs.push_back(RawSub{Vec2{c.x, c.y}, {}, false});
            cur = sub_start = Vec2{c.x, c.y};
            active = true;
        } else if (c.op == 'L' && active) {
            const Vec2 end{c.x, c.y};
            const Vec2 c1 = lerp_pt(cur, end, 1.0 / 3.0);
            const Vec2 c2 = lerp_pt(cur, end, 2.0 / 3.0);
            const double len = std::hypot(end.x - cur.x, end.y - cur.y);
            subs.back().segs.push_back(CubicSeg{cur, c1, c2, end, total_len, total_len + len});
            total_len += len;
            cur = end;
        } else if (c.op == 'C' && active) {
            const Vec2 p1{c.x1, c.y1};
            const Vec2 p2{c.x2, c.y2};
            const Vec2 p3{c.x, c.y};
            const double len = approx_cubic_len(cur, p1, p2, p3);
            subs.back().segs.push_back(CubicSeg{cur, p1, p2, p3, total_len, total_len + len});
            total_len += len;
            cur = p3;
        } else if (c.op == 'Z' && active) {
            if (std::hypot(sub_start.x - cur.x, sub_start.y - cur.y) > 1e-6) {
                const Vec2 c1 = lerp_pt(cur, sub_start, 1.0 / 3.0);
                const Vec2 c2 = lerp_pt(cur, sub_start, 2.0 / 3.0);
                const double len = std::hypot(sub_start.x - cur.x, sub_start.y - cur.y);
                subs.back().segs.push_back(
                    CubicSeg{cur, c1, c2, sub_start, total_len, total_len + len});
                total_len += len;
            }
            subs.back().closed = true;
            cur = sub_start;
        }
    }

    const double inv_total = (total_len > 1e-9) ? (1.0 / total_len) : 0.0;
    std::vector<EvaluatedPathCommand> out;

    for (const auto& sub : subs) {
        if (sub.segs.empty()) {
            const Vec2 mp = map_fn(sub.start, 0.0, Vec2{0.0, 1.0});
            out.push_back(EvaluatedPathCommand{'M', 0, 0, 0, 0, mp.x, mp.y});
            if (sub.closed) {
                out.push_back(EvaluatedPathCommand{'Z', 0, 0, 0, 0, mp.x, mp.y});
            }
            continue;
        }
        const Vec2 first_deriv = eval_cubic_deriv(sub.segs[0].p0, sub.segs[0].p1, sub.segs[0].p2,
                                                  sub.segs[0].p3, 0.0);
        const Vec2 first_tang = normalize_or_default(first_deriv, Vec2{1.0, 0.0});
        const Vec2 first_norm{-first_tang.y, first_tang.x};
        const Vec2 m_pt = map_fn(sub.start, sub.segs[0].s0 * inv_total, first_norm);
        out.push_back(EvaluatedPathCommand{'M', 0, 0, 0, 0, m_pt.x, m_pt.y});

        for (const auto& seg : sub.segs) {
            const double t0 = seg.s0 * inv_total;
            const double t1 = seg.s1 * inv_total;
            const int min_d = compute_min_subdiv_depth(deform, seg.s1 - seg.s0, total_len);
            emit_adaptive_cubic(seg.p0, seg.p1, seg.p2, seg.p3, t0, t1, map_fn, tolerance_px, 0,
                                min_d, out);
        }

        if (sub.closed) {
            out.push_back(EvaluatedPathCommand{'Z', 0, 0, 0, 0, m_pt.x, m_pt.y});
        }
    }

    return out;
}

bool is_single_open_subpath(const std::vector<EvaluatedPathCommand>& cmds) noexcept {
    int m_count = 0;
    for (const auto& c : cmds) {
        if (c.op == 'M') ++m_count;
        if (c.op == 'Z') return false;
    }
    return m_count == 1;
}

} // namespace

std::vector<EvaluatedPathCommand>
apply_deform_to_path(const std::vector<EvaluatedPathCommand>& cmds, const WorldBounds& ref_bounds,
                     const EvaluatedDeform& deform, bool prefer_arc_param, double tolerance_px) {
    const bool use_arc = prefer_arc_param && is_single_open_subpath(cmds);
    auto map_fn = [&](Vec2 p, double t_arc, Vec2 norm) -> Vec2 {
        return eval_point_deform(deform, ref_bounds, p, t_arc, norm, use_arc);
    };
    return deform_commands_impl(cmds, deform, map_fn, tolerance_px);
}

std::vector<EvaluatedPathCommand>
apply_deforms_to_path(const std::vector<EvaluatedPathCommand>& cmds,
                      const std::vector<EvaluatedDeform>& deforms, bool prefer_arc_param,
                      double tolerance_px) {
    std::vector<EvaluatedPathCommand> cur = cmds;
    for (const auto& d : deforms) {
        const WorldBounds b = compute_path_commands_bounds(cur);
        cur = apply_deform_to_path(cur, b, d, prefer_arc_param, tolerance_px);
    }
    return cur;
}

Vec2 eval_deform_point(Vec2 p, const WorldBounds& ref_bounds, const EvaluatedDeform& deform) {
    return eval_point_deform(deform, ref_bounds, p, 0.0, Vec2{0.0, 1.0}, false);
}

Vec2 apply_deform_to_point_in_space(Vec2 local_pt, const Matrix3x3& to_deform_space,
                                    const WorldBounds& deform_space_bounds,
                                    const EvaluatedDeform& deform) {
    const Vec2 p_def = to_deform_space.transform_point(local_pt);
    const Vec2 out_def = eval_deform_point(p_def, deform_space_bounds, deform);
    return to_deform_space.inverse().transform_point(out_def);
}

std::vector<EvaluatedPathCommand>
apply_deform_to_path_in_space(const std::vector<EvaluatedPathCommand>& local_cmds,
                              const Matrix3x3& to_deform_space,
                              const WorldBounds& deform_space_bounds, const EvaluatedDeform& deform,
                              double tolerance_px) {
    const Matrix3x3 inv = to_deform_space.inverse();
    auto map_fn = [&](Vec2 p_local, double t_arc, Vec2 norm_local) -> Vec2 {
        const Vec2 p_def = to_deform_space.transform_point(p_local);
        const Vec2 n_def = normalize_or_default(
            Vec2{to_deform_space.e11 * norm_local.x + to_deform_space.e12 * norm_local.y,
                 to_deform_space.e21 * norm_local.x + to_deform_space.e22 * norm_local.y},
            Vec2{0.0, 1.0});
        const Vec2 out_def =
            eval_point_deform(deform, deform_space_bounds, p_def, t_arc, n_def, false);
        return inv.transform_point(out_def);
    };
    return deform_commands_impl(local_cmds, deform, map_fn, tolerance_px);
}

} // namespace codlustrator::eval
