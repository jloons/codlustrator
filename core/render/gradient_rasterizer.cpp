#include "render/gradient_rasterizer.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace codlustrator::render {

namespace {

constexpr uint32_t kMaxRasterDim = 4096u;

struct PremulColor {
    double r = 0.0;
    double g = 0.0;
    double b = 0.0;
    double a = 0.0;
};

PremulColor to_premul(const eval::EvaluatedColor& c) noexcept {
    const double a = static_cast<double>(c.a) / 255.0;
    return PremulColor{
        (static_cast<double>(c.r) / 255.0) * a,
        (static_cast<double>(c.g) / 255.0) * a,
        (static_cast<double>(c.b) / 255.0) * a,
        a,
    };
}

uint32_t pack_abgr8888(PremulColor p) noexcept {
    const double a = std::clamp(p.a, 0.0, 1.0);
    // Enforce premultiplied invariant: RGB <= A.
    const double r = std::clamp(p.r, 0.0, a);
    const double g = std::clamp(p.g, 0.0, a);
    const double b = std::clamp(p.b, 0.0, a);

    const uint32_t ru = static_cast<uint32_t>(std::lround(r * 255.0));
    const uint32_t gu = static_cast<uint32_t>(std::lround(g * 255.0));
    const uint32_t bu = static_cast<uint32_t>(std::lround(b * 255.0));
    const uint32_t au = static_cast<uint32_t>(std::lround(a * 255.0));
    return (au << 24) | (bu << 16) | (gu << 8) | ru;
}

bool compute_raster_dims(const eval::WorldBounds& b, double scale, uint32_t& out_w,
                         uint32_t& out_h) noexcept {
    if (b.w <= 0.0 || b.h <= 0.0 || !std::isfinite(b.w) || !std::isfinite(b.h)) {
        return false;
    }
    const double eff_scale = (std::isfinite(scale) && scale > 0.0) ? scale : 1.0;
    double raw_w = std::ceil(b.w * eff_scale);
    double raw_h = std::ceil(b.h * eff_scale);
    const double max_raw = std::max(raw_w, raw_h);
    if (max_raw > static_cast<double>(kMaxRasterDim)) {
        const double shrink = static_cast<double>(kMaxRasterDim) / max_raw;
        raw_w *= shrink;
        raw_h *= shrink;
    }
    out_w = static_cast<uint32_t>(std::max<long>(1L, std::lround(raw_w)));
    out_h = static_cast<uint32_t>(std::max<long>(1L, std::lround(raw_h)));
    return true;
}

double cross2d(double ax, double ay, double bx, double by) noexcept {
    return ax * by - ay * bx;
}

// Inverse bilinear mapping for quad (p00, p10, p01, p11) -> (u, v) in [0, 1]^2.
bool inverse_bilinear(double px, double py, const eval::Vec2& p00, const eval::Vec2& p10,
                      const eval::Vec2& p01, const eval::Vec2& p11, double& out_u,
                      double& out_v) noexcept {
    const double ex = p10.x - p00.x;
    const double ey = p10.y - p00.y;
    const double fx = p01.x - p00.x;
    const double fy = p01.y - p00.y;
    const double gx = p00.x - p10.x + p11.x - p01.x;
    const double gy = p00.y - p10.y + p11.y - p01.y;
    const double hx = px - p00.x;
    const double hy = py - p00.y;

    const double k2 = cross2d(gx, gy, fx, fy);
    const double k1 = cross2d(ex, ey, fx, fy) + cross2d(hx, hy, gx, gy);
    const double k0 = cross2d(hx, hy, ex, ey);

    constexpr double kEps = 1e-4;

    auto compute_u = [&](double v) -> double {
        const double dx = ex + gx * v;
        const double dy = ey + gy * v;
        if (std::fabs(dx) >= std::fabs(dy)) {
            return (std::fabs(dx) > 1e-9) ? (hx - fx * v) / dx : -1.0;
        }
        return (std::fabs(dy) > 1e-9) ? (hy - fy * v) / dy : -1.0;
    };

    if (std::fabs(k2) < 1e-7) {
        if (std::fabs(k1) < 1e-9) return false;
        const double v = -k0 / k1;
        if (v < -kEps || v > 1.0 + kEps) return false;
        const double u = compute_u(v);
        if (u < -kEps || u > 1.0 + kEps) return false;
        out_u = std::clamp(u, 0.0, 1.0);
        out_v = std::clamp(v, 0.0, 1.0);
        return true;
    }

    const double disc = k1 * k1 - 4.0 * k2 * k0;
    if (disc < 0.0) return false;
    const double sq = std::sqrt(disc);
    const double inv_2k2 = 0.5 / k2;

    const double roots[2] = {(-k1 - sq) * inv_2k2, (-k1 + sq) * inv_2k2};
    for (double v : roots) {
        if (v >= -kEps && v <= 1.0 + kEps) {
            const double u = compute_u(v);
            if (u >= -kEps && u <= 1.0 + kEps) {
                out_u = std::clamp(u, 0.0, 1.0);
                out_v = std::clamp(v, 0.0, 1.0);
                return true;
            }
        }
    }
    return false;
}

double catmull_rom(double p0, double p1, double p2, double p3, double t) noexcept {
    const double t2 = t * t;
    const double t3 = t2 * t;
    return 0.5 * ((2.0 * p1) + (-p0 + p2) * t + (2.0 * p0 - 5.0 * p1 + 4.0 * p2 - p3) * t2 +
                  (-p0 + 3.0 * p1 - 3.0 * p2 + p3) * t3);
}

PremulColor catmull_rom_color(const PremulColor& c0, const PremulColor& c1, const PremulColor& c2,
                              const PremulColor& c3, double t) noexcept {
    return PremulColor{
        catmull_rom(c0.r, c1.r, c2.r, c3.r, t),
        catmull_rom(c0.g, c1.g, c2.g, c3.g, t),
        catmull_rom(c0.b, c1.b, c2.b, c3.b, t),
        catmull_rom(c0.a, c1.a, c2.a, c3.a, t),
    };
}

PremulColor bilerp_color(const PremulColor& c00, const PremulColor& c10, const PremulColor& c01,
                         const PremulColor& c11, double u, double v) noexcept {
    const double iu = 1.0 - u;
    const double iv = 1.0 - v;
    const double w00 = iu * iv;
    const double w10 = u * iv;
    const double w01 = iu * v;
    const double w11 = u * v;
    return PremulColor{
        c00.r * w00 + c10.r * w10 + c01.r * w01 + c11.r * w11,
        c00.g * w00 + c10.g * w10 + c01.g * w01 + c11.g * w11,
        c00.b * w00 + c10.b * w10 + c01.b * w01 + c11.b * w11,
        c00.a * w00 + c10.a * w10 + c01.a * w01 + c11.a * w11,
    };
}

} // namespace

RasterizedGradient rasterize_freeform_gradient(const eval::EvaluatedFreeformGradient& grad,
                                               const eval::WorldBounds& local_bounds,
                                               double scale) {
    RasterizedGradient out;
    if (grad.points.empty()) return out;
    if (!compute_raster_dims(local_bounds, scale, out.width, out.height)) return out;

    const size_t n = grad.points.size();
    std::vector<PremulColor> pcolors(n);
    bool all_localized = true;
    for (size_t i = 0; i < n; ++i) {
        pcolors[i] = to_premul(grad.points[i].color);
        if (grad.points[i].radius <= 0.0) {
            all_localized = false;
        }
    }

    const double power = (grad.power > 0.0 && std::isfinite(grad.power)) ? grad.power : 2.0;
    const bool fast_sq = std::fabs(power - 2.0) < 1e-9;
    const double half_power = 0.5 * power;
    const bool has_bg = grad.background.has_value();
    const PremulColor bg_premul = has_bg ? to_premul(*grad.background) : PremulColor{};

    out.pixels.resize(static_cast<size_t>(out.width) * static_cast<size_t>(out.height), 0u);

    const double step_x = local_bounds.w / static_cast<double>(out.width);
    const double step_y = local_bounds.h / static_cast<double>(out.height);

    for (uint32_t y = 0; y < out.height; ++y) {
        const double py = local_bounds.y + (static_cast<double>(y) + 0.5) * step_y;
        const size_t row_off = static_cast<size_t>(y) * out.width;

        for (uint32_t x = 0; x < out.width; ++x) {
            const double px = local_bounds.x + (static_cast<double>(x) + 0.5) * step_x;

            double sum_r = 0.0, sum_g = 0.0, sum_b = 0.0, sum_a = 0.0;
            double sum_w = 0.0;
            int snapped = -1;

            for (size_t i = 0; i < n; ++i) {
                const auto& pt = grad.points[i];
                const double w_pt = std::max(0.0, pt.weight);
                if (w_pt <= 0.0) continue;

                const double dx = px - pt.x;
                const double dy = py - pt.y;
                const double d2 = dx * dx + dy * dy;

                if (pt.radius > 0.0) {
                    const double sigma = pt.radius * 0.5;
                    const double w = w_pt * std::exp(-d2 / (2.0 * sigma * sigma));
                    sum_r += pcolors[i].r * w;
                    sum_g += pcolors[i].g * w;
                    sum_b += pcolors[i].b * w;
                    sum_a += pcolors[i].a * w;
                    sum_w += w;
                } else {
                    if (d2 < 1e-6) {
                        snapped = static_cast<int>(i);
                        break;
                    }
                    const double w = fast_sq ? (w_pt / d2) : (w_pt / std::pow(d2, half_power));
                    sum_r += pcolors[i].r * w;
                    sum_g += pcolors[i].g * w;
                    sum_b += pcolors[i].b * w;
                    sum_a += pcolors[i].a * w;
                    sum_w += w;
                }
            }

            PremulColor final_col{};
            if (snapped >= 0) {
                final_col = pcolors[static_cast<size_t>(snapped)];
            } else if (all_localized && has_bg && sum_w < 1.0) {
                const double bg_w = 1.0 - sum_w;
                final_col = PremulColor{
                    sum_r + bg_premul.r * bg_w,
                    sum_g + bg_premul.g * bg_w,
                    sum_b + bg_premul.b * bg_w,
                    sum_a + bg_premul.a * bg_w,
                };
            } else if (sum_w > 1e-12) {
                const double inv = 1.0 / sum_w;
                final_col = PremulColor{sum_r * inv, sum_g * inv, sum_b * inv, sum_a * inv};
            } else if (has_bg) {
                final_col = bg_premul;
            }

            out.pixels[row_off + x] = pack_abgr8888(final_col);
        }
    }

    return out;
}

RasterizedGradient rasterize_mesh_gradient(const eval::EvaluatedMeshGradient& grad,
                                           const eval::WorldBounds& local_bounds, double scale) {
    RasterizedGradient out;
    const uint32_t rows = grad.rows;
    const uint32_t cols = grad.cols;
    if (rows < 2 || cols < 2 || grad.points.size() != static_cast<size_t>(rows) * cols) {
        return out;
    }
    if (!compute_raster_dims(local_bounds, scale, out.width, out.height)) return out;

    std::vector<PremulColor> grid_colors(grad.points.size());
    for (size_t i = 0; i < grad.points.size(); ++i) {
        grid_colors[i] = to_premul(grad.points[i].color);
    }

    auto grid_color = [&](int r, int c) -> const PremulColor& {
        const int cr = std::clamp(r, 0, static_cast<int>(rows) - 1);
        const int cc = std::clamp(c, 0, static_cast<int>(cols) - 1);
        return grid_colors[static_cast<size_t>(cr) * cols + static_cast<size_t>(cc)];
    };

    auto grid_pos = [&](uint32_t r, uint32_t c) -> eval::Vec2 {
        const auto& pt = grad.points[static_cast<size_t>(r) * cols + c];
        return eval::Vec2{pt.x, pt.y};
    };

    auto sample_cell_color = [&](uint32_t r, uint32_t c, double u, double v) -> PremulColor {
        if (grad.interpolation == ir::MeshInterpolation::Linear) {
            return bilerp_color(grid_color(static_cast<int>(r), static_cast<int>(c)),
                                grid_color(static_cast<int>(r), static_cast<int>(c) + 1),
                                grid_color(static_cast<int>(r) + 1, static_cast<int>(c)),
                                grid_color(static_cast<int>(r) + 1, static_cast<int>(c) + 1), u, v);
        }
        PremulColor row_interp[4];
        for (int dr = -1; dr <= 2; ++dr) {
            const int rr = static_cast<int>(r) + dr;
            const int cc = static_cast<int>(c);
            row_interp[dr + 1] = catmull_rom_color(
                grid_color(rr, cc - 1), grid_color(rr, cc), grid_color(rr, cc + 1),
                grid_color(rr, cc + 2), u);
        }
        return catmull_rom_color(row_interp[0], row_interp[1], row_interp[2], row_interp[3], v);
    };

    struct CellBox {
        uint32_t r, c;
        eval::Vec2 p00, p10, p01, p11;
        double min_x, max_x, min_y, max_y;
    };

    std::vector<CellBox> cells;
    cells.reserve(static_cast<size_t>(rows - 1) * (cols - 1));
    for (uint32_t r = 0; r + 1 < rows; ++r) {
        for (uint32_t c = 0; c + 1 < cols; ++c) {
            const eval::Vec2 p00 = grid_pos(r, c);
            const eval::Vec2 p10 = grid_pos(r, c + 1);
            const eval::Vec2 p01 = grid_pos(r + 1, c);
            const eval::Vec2 p11 = grid_pos(r + 1, c + 1);
            cells.push_back(CellBox{
                r, c, p00, p10, p01, p11,
                std::min({p00.x, p10.x, p01.x, p11.x}) - 1e-3,
                std::max({p00.x, p10.x, p01.x, p11.x}) + 1e-3,
                std::min({p00.y, p10.y, p01.y, p11.y}) - 1e-3,
                std::max({p00.y, p10.y, p01.y, p11.y}) + 1e-3,
            });
        }
    }

    out.pixels.resize(static_cast<size_t>(out.width) * static_cast<size_t>(out.height), 0u);
    const double step_x = local_bounds.w / static_cast<double>(out.width);
    const double step_y = local_bounds.h / static_cast<double>(out.height);

    for (uint32_t y = 0; y < out.height; ++y) {
        const double py = local_bounds.y + (static_cast<double>(y) + 0.5) * step_y;
        const size_t row_off = static_cast<size_t>(y) * out.width;

        for (uint32_t x = 0; x < out.width; ++x) {
            const double px = local_bounds.x + (static_cast<double>(x) + 0.5) * step_x;

            bool hit = false;
            PremulColor col{};
            for (const auto& cell : cells) {
                if (px < cell.min_x || px > cell.max_x || py < cell.min_y || py > cell.max_y) {
                    continue;
                }
                double u = 0.0, v = 0.0;
                if (inverse_bilinear(px, py, cell.p00, cell.p10, cell.p01, cell.p11, u, v)) {
                    col = sample_cell_color(cell.r, cell.c, u, v);
                    hit = true;
                    break;
                }
            }

            if (!hit) {
                // Fallback for pixels outside a warped mesh boundary: clamp to nearest vertex color.
                double best_d2 = std::numeric_limits<double>::max();
                size_t best_idx = 0;
                for (size_t i = 0; i < grad.points.size(); ++i) {
                    const double dx = px - grad.points[i].x;
                    const double dy = py - grad.points[i].y;
                    const double d2 = dx * dx + dy * dy;
                    if (d2 < best_d2) {
                        best_d2 = d2;
                        best_idx = i;
                    }
                }
                col = grid_colors[best_idx];
            }

            out.pixels[row_off + x] = pack_abgr8888(col);
        }
    }

    return out;
}

} // namespace codlustrator::render
