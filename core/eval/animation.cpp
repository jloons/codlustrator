#include "eval/animation.h"

#include <algorithm>
#include <cmath>

namespace codelustrator::eval {

namespace {

// Cubic Bezier helper for 1D coordinate with P0 = 0, P3 = 1:
// B(t) = 3*(1-t)^2*t*p1 + 3*(1-t)*t^2*p2 + t^3
double bezier_coord(double t, double p1, double p2) noexcept {
    const double u = 1.0 - t;
    return 3.0 * u * u * t * p1 + 3.0 * u * t * t * p2 + t * t * t;
}

double bezier_deriv(double t, double p1, double p2) noexcept {
    const double u = 1.0 - t;
    return 3.0 * u * u * p1 + 6.0 * u * t * (p2 - p1) + 3.0 * t * t * (1.0 - p2);
}

double solve_cubic_bezier(double x1, double y1, double x2, double y2, double x) noexcept {
    if (x <= 0.0) return 0.0;
    if (x >= 1.0) return 1.0;

    // Fast Newton-Raphson iterations starting from t = x.
    double t = x;
    for (int i = 0; i < 6; ++i) {
        const double err = bezier_coord(t, x1, x2) - x;
        if (std::fabs(err) < 1e-7) {
            return bezier_coord(t, y1, y2);
        }
        const double d = bezier_deriv(t, x1, x2);
        if (std::fabs(d) < 1e-7) break;
        t = std::clamp(t - err / d, 0.0, 1.0);
    }

    // Guaranteed-convergence bisection fallback on [0, 1].
    double lo = 0.0;
    double hi = 1.0;
    t = x;
    for (int i = 0; i < 32; ++i) {
        const double cur = bezier_coord(t, x1, x2);
        if (std::fabs(cur - x) < 1e-7) break;
        if (cur < x) {
            lo = t;
        } else {
            hi = t;
        }
        t = 0.5 * (lo + hi);
    }
    return bezier_coord(t, y1, y2);
}

} // namespace

double evaluate_easing(const ir::EasingIR& ease, double u) noexcept {
    const double clamped = std::clamp(u, 0.0, 1.0);
    switch (ease.kind) {
        case ir::EaseKind::Linear:
            return clamped;
        case ir::EaseKind::Step:
            return clamped < 1.0 ? 0.0 : 1.0;
        case ir::EaseKind::EaseIn:
            return solve_cubic_bezier(0.42, 0.0, 1.0, 1.0, clamped);
        case ir::EaseKind::EaseOut:
            return solve_cubic_bezier(0.0, 0.0, 0.58, 1.0, clamped);
        case ir::EaseKind::EaseInOut:
            return solve_cubic_bezier(0.42, 0.0, 0.58, 1.0, clamped);
        case ir::EaseKind::CubicBezier:
            return solve_cubic_bezier(ease.x1, ease.y1, ease.x2, ease.y2, clamped);
    }
    return clamped;
}

double sample_timeline_time(double raw_time_sec, double duration_sec, bool loop) noexcept {
    if (duration_sec <= 0.0) {
        return std::max(0.0, raw_time_sec);
    }
    if (loop) {
        double t = std::fmod(raw_time_sec, duration_sec);
        if (t < 0.0) t += duration_sec;
        return t;
    }
    return std::clamp(raw_time_sec, 0.0, duration_sec);
}

KeyframeSample find_keyframe_sample(const ir::TrackIR& track, double sampled_time) noexcept {
    KeyframeSample out;
    if (track.keyframes.empty()) return out;

    const auto& kfs = track.keyframes;
    if (sampled_time <= kfs.front().time_sec || kfs.size() == 1) {
        out.a = &kfs.front();
        out.b = &kfs.front();
        out.eased_t = 0.0;
        return out;
    }
    if (sampled_time >= kfs.back().time_sec) {
        out.a = &kfs.back();
        out.b = &kfs.back();
        out.eased_t = 0.0;
        return out;
    }

    for (size_t i = 0; i + 1 < kfs.size(); ++i) {
        if (sampled_time >= kfs[i].time_sec && sampled_time <= kfs[i + 1].time_sec) {
            out.a = &kfs[i];
            out.b = &kfs[i + 1];
            const double span = out.b->time_sec - out.a->time_sec;
            const double u = (span > 1e-12) ? (sampled_time - out.a->time_sec) / span : 1.0;
            out.eased_t = evaluate_easing(out.a->ease, u);
            return out;
        }
    }

    out.a = &kfs.back();
    out.b = &kfs.back();
    out.eased_t = 0.0;
    return out;
}

} // namespace codelustrator::eval
