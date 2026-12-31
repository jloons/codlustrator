#pragma once

#include <algorithm>
#include <cmath>
#include <numbers>

namespace codelustrator::eval {

struct Vec2 {
    double x = 0.0;
    double y = 0.0;
};

struct WorldBounds {
    double x = 0.0;
    double y = 0.0;
    double w = 0.0;
    double h = 0.0;

    bool empty() const noexcept { return w <= 0.0 && h <= 0.0; }
};

// Row-major 2D affine matrix matching ThorVG's tvg::Matrix layout:
// | e11 e12 e13 |
// | e21 e22 e23 |
// |  0   0   1  |
struct Matrix3x3 {
    double e11 = 1.0, e12 = 0.0, e13 = 0.0;
    double e21 = 0.0, e22 = 1.0, e23 = 0.0;

    static Matrix3x3 identity() noexcept { return Matrix3x3{}; }

    static Matrix3x3 translate(double tx, double ty) noexcept {
        return Matrix3x3{1.0, 0.0, tx, 0.0, 1.0, ty};
    }

    static Matrix3x3 scale(double sx, double sy) noexcept {
        return Matrix3x3{sx, 0.0, 0.0, 0.0, sy, 0.0};
    }

    static Matrix3x3 rotate_deg(double degrees) noexcept {
        const double rad = degrees * std::numbers::pi / 180.0;
        const double c = std::cos(rad);
        const double s = std::sin(rad);
        return Matrix3x3{c, -s, 0.0, s, c, 0.0};
    }

    static Matrix3x3 multiply(const Matrix3x3& a, const Matrix3x3& b) noexcept {
        return Matrix3x3{
            a.e11 * b.e11 + a.e12 * b.e21,
            a.e11 * b.e12 + a.e12 * b.e22,
            a.e11 * b.e13 + a.e12 * b.e23 + a.e13,
            a.e21 * b.e11 + a.e22 * b.e21,
            a.e21 * b.e12 + a.e22 * b.e22,
            a.e21 * b.e13 + a.e22 * b.e23 + a.e23,
        };
    }

    Vec2 transform_point(Vec2 p) const noexcept {
        return Vec2{
            e11 * p.x + e12 * p.y + e13,
            e21 * p.x + e22 * p.y + e23,
        };
    }

    WorldBounds transform_bounds(const WorldBounds& b) const noexcept {
        const Vec2 c0 = transform_point(Vec2{b.x, b.y});
        const Vec2 c1 = transform_point(Vec2{b.x + b.w, b.y});
        const Vec2 c2 = transform_point(Vec2{b.x, b.y + b.h});
        const Vec2 c3 = transform_point(Vec2{b.x + b.w, b.y + b.h});
        const double min_x = std::min({c0.x, c1.x, c2.x, c3.x});
        const double max_x = std::max({c0.x, c1.x, c2.x, c3.x});
        const double min_y = std::min({c0.y, c1.y, c2.y, c3.y});
        const double max_y = std::max({c0.y, c1.y, c2.y, c3.y});
        return WorldBounds{min_x, min_y, max_x - min_x, max_y - min_y};
    }
};

inline WorldBounds union_bounds(const WorldBounds& a, const WorldBounds& b) noexcept {
    if (a.empty()) return b;
    if (b.empty()) return a;
    const double min_x = std::min(a.x, b.x);
    const double min_y = std::min(a.y, b.y);
    const double max_x = std::max(a.x + a.w, b.x + b.w);
    const double max_y = std::max(a.y + a.h, b.y + b.h);
    return WorldBounds{min_x, min_y, max_x - min_x, max_y - min_y};
}

} // namespace codelustrator::eval
