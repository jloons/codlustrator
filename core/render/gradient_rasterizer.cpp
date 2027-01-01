#include "render/gradient_rasterizer.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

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
                // Smooth fallback for pixels outside a warped mesh boundary: project onto the
                // nearest outer perimeter edge and evaluate the cell color along that edge.
                double best_d2 = std::numeric_limits<double>::max();
                uint32_t best_r = 0;
                uint32_t best_c = 0;
                double best_u = 0.0;
                double best_v = 0.0;

                auto test_edge = [&](const eval::Vec2& a, const eval::Vec2& b, uint32_t cr,
                                     uint32_t cc, bool along_u, double fixed_coord) {
                    const double ex = b.x - a.x;
                    const double ey = b.y - a.y;
                    const double len2 = ex * ex + ey * ey;
                    const double t = (len2 > 1e-12)
                                         ? std::clamp(((px - a.x) * ex + (py - a.y) * ey) / len2,
                                                      0.0, 1.0)
                                         : 0.0;
                    const double cx = a.x + ex * t;
                    const double cy = a.y + ey * t;
                    const double dx = px - cx;
                    const double dy = py - cy;
                    const double d2 = dx * dx + dy * dy;
                    if (d2 < best_d2) {
                        best_d2 = d2;
                        best_r = cr;
                        best_c = cc;
                        if (along_u) {
                            best_u = t;
                            best_v = fixed_coord;
                        } else {
                            best_u = fixed_coord;
                            best_v = t;
                        }
                    }
                };

                for (uint32_t c = 0; c + 1 < cols; ++c) {
                    test_edge(grid_pos(0, c), grid_pos(0, c + 1), 0, c, true, 0.0);
                    test_edge(grid_pos(rows - 1, c), grid_pos(rows - 1, c + 1), rows - 2, c, true,
                              1.0);
                }
                for (uint32_t r = 0; r + 1 < rows; ++r) {
                    test_edge(grid_pos(r, 0), grid_pos(r + 1, 0), r, 0, false, 0.0);
                    test_edge(grid_pos(r, cols - 1), grid_pos(r + 1, cols - 1), r, cols - 2, false,
                              1.0);
                }

                col = sample_cell_color(best_r, best_c, best_u, best_v);
            }

            out.pixels[row_off + x] = pack_abgr8888(col);
        }
    }

    return out;
}

namespace {

uint32_t splitmix32(uint32_t x) noexcept {
    x += 0x9E3779B9u;
    x = (x ^ (x >> 16)) * 0x85EBCA6Bu;
    x = (x ^ (x >> 13)) * 0xC2B2AE35u;
    return x ^ (x >> 16);
}

uint32_t hash_3(int64_t a, int64_t b, uint32_t seed) noexcept {
    uint32_t h = splitmix32(static_cast<uint32_t>(a) ^ seed);
    h = splitmix32(h ^ static_cast<uint32_t>(b));
    return h;
}

double hash_u01(uint32_t h) noexcept {
    return static_cast<double>(h >> 8) * (1.0 / 16777216.0);
}

// Smooth 1D value noise in [-1, 1] keyed deterministically by line index and seed.
double smooth_noise_1d(double t, int64_t line_k, uint32_t seed) noexcept {
    const double fl = std::floor(t);
    const int64_t i0 = static_cast<int64_t>(fl);
    const double f = t - fl;
    const double s = f * f * (3.0 - 2.0 * f);
    const double v0 = hash_u01(hash_3(i0, line_k, seed)) * 2.0 - 1.0;
    const double v1 = hash_u01(hash_3(i0 + 1, line_k, seed)) * 2.0 - 1.0;
    return v0 + (v1 - v0) * s;
}

PremulColor composite_over(PremulColor src, PremulColor dst) noexcept {
    const double inv_sa = 1.0 - src.a;
    return PremulColor{
        src.r + dst.r * inv_sa,
        src.g + dst.g * inv_sa,
        src.b + dst.b * inv_sa,
        src.a + dst.a * inv_sa,
    };
}

double blend_overlay(double d, double s) noexcept {
    return (d < 0.5) ? (2.0 * d * s) : (1.0 - 2.0 * (1.0 - d) * (1.0 - s));
}

double blend_soft_light(double d, double s) noexcept {
    if (s <= 0.5) {
        return d - (1.0 - 2.0 * s) * d * (1.0 - d);
    }
    const double g = (d <= 0.25) ? (((16.0 * d - 12.0) * d + 4.0) * d) : std::sqrt(d);
    return d + (2.0 * s - 1.0) * (g - d);
}

double hatch_line_set_sd(double lx, double ly, double angle_deg, double spacing, double half_lw,
                         double jitter, uint32_t seed_u32) noexcept {
    const double rad = -angle_deg * std::numbers::pi / 180.0;
    const double c = std::cos(rad);
    const double s = std::sin(rad);
    const double u = lx * c - ly * s;
    const double v = lx * s + ly * c;

    const double k0_d = std::floor(v / spacing + 0.5);
    const int64_t k0 = static_cast<int64_t>(k0_d);

    const double max_shift = (jitter > 0.0) ? std::min(jitter * 0.75, 0.2 * spacing) : 0.0;
    const double max_wobble = (jitter > 0.0) ? std::min(jitter * 1.2, 0.35 * spacing) : 0.0;
    const int nbr =
        (jitter > 0.0 || half_lw > 0.5 * spacing)
            ? std::min(2, std::max(1, static_cast<int>(
                                          std::ceil((half_lw + max_shift + max_wobble) / spacing))))
            : 0;

    double min_sd = std::numeric_limits<double>::max();
    const double freq_inv = 1.0 / std::max(spacing * 3.0, 4.0);
    for (int dk = -nbr; dk <= nbr; ++dk) {
        const int64_t k = k0 + dk;
        double line_v = static_cast<double>(k) * spacing;
        double local_half_lw = half_lw;
        if (jitter > 0.0) {
            const double shift = (hash_u01(hash_3(k, 17, seed_u32)) * 2.0 - 1.0) * max_shift;
            const double wobble =
                smooth_noise_1d(u * freq_inv, k, splitmix32(seed_u32 ^ 0xA5A5A5A5u)) * max_wobble;
            const double lw_mod =
                1.0 +
                smooth_noise_1d(u * freq_inv * 1.3, k, splitmix32(seed_u32 ^ 0x5A5A5A5Au)) *
                    std::min(jitter * 0.2, 0.35);
            line_v += shift + wobble;
            local_half_lw = std::max(0.0, half_lw * lw_mod);
        }
        const double sd = std::fabs(v - line_v) - local_half_lw;
        if (sd < min_sd) min_sd = sd;
    }
    return min_sd;
}

} // namespace

RasterizedGradient rasterize_halftone_fill(const eval::EvaluatedHalftoneFill& hf,
                                           const eval::WorldBounds& local_bounds, double scale) {
    RasterizedGradient out;
    if (hf.spacing <= 0.0 || !std::isfinite(hf.spacing)) return out;
    if (!compute_raster_dims(local_bounds, scale, out.width, out.height)) return out;

    const PremulColor dot_pm = to_premul(hf.color);
    const PremulColor bg_pm = hf.background ? to_premul(*hf.background) : PremulColor{};
    const double step_x = local_bounds.w / static_cast<double>(out.width);
    const double step_y = local_bounds.h / static_cast<double>(out.height);
    const double aa_w = std::max(std::max(step_x, step_y), 1e-4);

    const double rad = -hf.angle_deg * std::numbers::pi / 180.0;
    const double cos_a = std::cos(rad);
    const double sin_a = std::sin(rad);

    const double spacing = hf.spacing;
    const double inv_spacing = 1.0 / spacing;
    const double max_r =
        hf.has_fade ? std::max(hf.radius_from, hf.radius_to) : hf.radius;
    const int nbr = (max_r > 0.5 * spacing - aa_w) ? 1 : 0;

    const double fx_vec = hf.x2 - hf.x1;
    const double fy_vec = hf.y2 - hf.y1;
    const double f_len2 = fx_vec * fx_vec + fy_vec * fy_vec;
    const double inv_fade_r = 1.0 / std::max(hf.fade_r, 1e-6);

    auto eval_fade_radius = [&](double lx, double ly) -> double {
        if (!hf.has_fade) return hf.radius;
        double t = 0.0;
        if (hf.fade == ir::HalftoneFadeMode::Radial) {
            t = std::clamp(std::hypot(lx - hf.cx, ly - hf.cy) * inv_fade_r, 0.0, 1.0);
        } else {
            if (f_len2 > 1e-9) {
                t = std::clamp(((lx - hf.x1) * fx_vec + (ly - hf.y1) * fy_vec) / f_len2, 0.0, 1.0);
            }
        }
        return std::max(0.0, hf.radius_from + (hf.radius_to - hf.radius_from) * t);
    };

    out.pixels.resize(static_cast<size_t>(out.width) * static_cast<size_t>(out.height), 0u);
    constexpr double kInvSqrt2 = 0.7071067811865475;

    for (uint32_t y = 0; y < out.height; ++y) {
        const double py = local_bounds.y + (static_cast<double>(y) + 0.5) * step_y;
        const double rel_y = py - local_bounds.y;
        const size_t row_off = static_cast<size_t>(y) * out.width;

        for (uint32_t x = 0; x < out.width; ++x) {
            const double px = local_bounds.x + (static_cast<double>(x) + 0.5) * step_x;
            const double rel_x = px - local_bounds.x;

            const double gx = rel_x * cos_a - rel_y * sin_a;
            const double gy = rel_x * sin_a + rel_y * cos_a;

            const int64_t ix0 = static_cast<int64_t>(std::floor(gx * inv_spacing + 0.5));
            const int64_t iy0 = static_cast<int64_t>(std::floor(gy * inv_spacing + 0.5));

            double min_sd = std::numeric_limits<double>::max();
            for (int oy = -nbr; oy <= nbr; ++oy) {
                const double cgy = static_cast<double>(iy0 + oy) * spacing;
                for (int ox = -nbr; ox <= nbr; ++ox) {
                    const double cgx = static_cast<double>(ix0 + ox) * spacing;
                    const double clx = local_bounds.x + cgx * cos_a + cgy * sin_a;
                    const double cly = local_bounds.y - cgx * sin_a + cgy * cos_a;
                    const double r = eval_fade_radius(clx, cly);
                    if (r <= 0.0) continue;

                    const double dx = gx - cgx;
                    const double dy = gy - cgy;
                    double sd = 0.0;
                    switch (hf.shape) {
                        case ir::HalftoneShape::Circle:
                            sd = std::hypot(dx, dy) - r;
                            break;
                        case ir::HalftoneShape::Diamond:
                            sd = (std::fabs(dx) + std::fabs(dy) - r) * kInvSqrt2;
                            break;
                        case ir::HalftoneShape::Square:
                            sd = std::max(std::fabs(dx), std::fabs(dy)) - r;
                            break;
                    }
                    if (sd < min_sd) min_sd = sd;
                }
            }

            const double cov = (min_sd < std::numeric_limits<double>::max())
                                   ? std::clamp(0.5 - min_sd / aa_w, 0.0, 1.0)
                                   : 0.0;
            const PremulColor src{dot_pm.r * cov, dot_pm.g * cov, dot_pm.b * cov, dot_pm.a * cov};
            out.pixels[row_off + x] = pack_abgr8888(composite_over(src, bg_pm));
        }
    }
    return out;
}

RasterizedGradient rasterize_hatch_fill(const eval::EvaluatedHatchFill& ht,
                                        const eval::WorldBounds& local_bounds, double scale) {
    RasterizedGradient out;
    if (ht.spacing <= 0.0 || !std::isfinite(ht.spacing)) return out;
    if (!compute_raster_dims(local_bounds, scale, out.width, out.height)) return out;

    const PremulColor ink_pm = to_premul(ht.color);
    const PremulColor bg_pm = ht.background ? to_premul(*ht.background) : PremulColor{};
    const double step_x = local_bounds.w / static_cast<double>(out.width);
    const double step_y = local_bounds.h / static_cast<double>(out.height);
    const double aa_w = std::max(std::max(step_x, step_y), 1e-4);
    const double half_lw = std::max(0.0, ht.line_width * 0.5);
    const uint32_t seed_u32 = static_cast<uint32_t>(static_cast<uint64_t>(ht.seed));
    const uint32_t seed_a = splitmix32(seed_u32 ^ 0x13579BDFu);
    const uint32_t seed_b = splitmix32(seed_u32 ^ 0x2468ACE1u);

    out.pixels.resize(static_cast<size_t>(out.width) * static_cast<size_t>(out.height), 0u);

    for (uint32_t y = 0; y < out.height; ++y) {
        const double ly = static_cast<double>(y + 0.5) * step_y;
        const size_t row_off = static_cast<size_t>(y) * out.width;
        for (uint32_t x = 0; x < out.width; ++x) {
            const double lx = static_cast<double>(x + 0.5) * step_x;
            double min_sd =
                hatch_line_set_sd(lx, ly, ht.angle_deg, ht.spacing, half_lw, ht.jitter, seed_a);
            if (ht.cross_angle_deg.has_value()) {
                const double sd2 = hatch_line_set_sd(lx, ly, *ht.cross_angle_deg, ht.spacing,
                                                     half_lw, ht.jitter, seed_b);
                if (sd2 < min_sd) min_sd = sd2;
            }
            const double cov = std::clamp(0.5 - min_sd / aa_w, 0.0, 1.0);
            const PremulColor src{ink_pm.r * cov, ink_pm.g * cov, ink_pm.b * cov, ink_pm.a * cov};
            out.pixels[row_off + x] = pack_abgr8888(composite_over(src, bg_pm));
        }
    }
    return out;
}

void apply_grain_to_buffer(std::vector<uint32_t>& pixels, uint32_t width, uint32_t height,
                           const eval::WorldBounds& box, const eval::EvaluatedGrain& grain) {
    if (width == 0 || height == 0 || grain.amount <= 0.0 || grain.scale <= 0.0) return;
    if (pixels.size() != static_cast<size_t>(width) * static_cast<size_t>(height)) return;

    const double amount = std::clamp(grain.amount, 0.0, 1.0);
    const double inv_scale = 1.0 / grain.scale;
    const double step_x = box.w / static_cast<double>(width);
    const double step_y = box.h / static_cast<double>(height);
    const uint32_t seed_u32 = static_cast<uint32_t>(static_cast<uint64_t>(grain.seed));

    auto sample_noise = [&](int64_t tx, int64_t ty, uint32_t ch_salt) -> double {
        const uint32_t h1 = hash_3(tx, ty, splitmix32(seed_u32 ^ ch_salt));
        const uint32_t h2 = hash_3(tx, ty, splitmix32(seed_u32 ^ ch_salt ^ 0x9E3779B9u));
        return (hash_u01(h1) + hash_u01(h2)) * 0.5;
    };

    auto apply_blend = [&](double d, double s) -> double {
        double blended = d;
        switch (grain.blend) {
            case ir::GrainBlend::Overlay:
                blended = blend_overlay(d, s);
                break;
            case ir::GrainBlend::SoftLight:
                blended = blend_soft_light(d, s);
                break;
            case ir::GrainBlend::Multiply:
                blended = d * s;
                break;
        }
        return std::clamp(d + (blended - d) * amount, 0.0, 1.0);
    };

    for (uint32_t y = 0; y < height; ++y) {
        const double ly = box.y + (static_cast<double>(y) + 0.5) * step_y;
        const int64_t ty = static_cast<int64_t>(std::floor(ly * inv_scale));
        const size_t row_off = static_cast<size_t>(y) * width;

        for (uint32_t x = 0; x < width; ++x) {
            const uint32_t px = pixels[row_off + x];
            const uint32_t a_u8 = (px >> 24) & 0xFFu;
            if (a_u8 == 0u) continue;

            const double lx = box.x + (static_cast<double>(x) + 0.5) * step_x;
            const int64_t tx = static_cast<int64_t>(std::floor(lx * inv_scale));

            const double a = static_cast<double>(a_u8) / 255.0;
            const double inv_a = 1.0 / a;
            const double r = std::clamp((static_cast<double>(px & 0xFFu) / 255.0) * inv_a, 0.0, 1.0);
            const double g =
                std::clamp((static_cast<double>((px >> 8) & 0xFFu) / 255.0) * inv_a, 0.0, 1.0);
            const double b =
                std::clamp((static_cast<double>((px >> 16) & 0xFFu) / 255.0) * inv_a, 0.0, 1.0);

            double nr = sample_noise(tx, ty, 0x11111111u);
            double ng = nr;
            double nb = nr;
            if (!grain.monochrome) {
                ng = sample_noise(tx, ty, 0x22222222u);
                nb = sample_noise(tx, ty, 0x33333333u);
            }

            const double ro = apply_blend(r, nr) * a;
            const double go = apply_blend(g, ng) * a;
            const double bo = apply_blend(b, nb) * a;

            const uint32_t ru =
                std::min(a_u8, static_cast<uint32_t>(std::lround(std::clamp(ro, 0.0, a) * 255.0)));
            const uint32_t gu =
                std::min(a_u8, static_cast<uint32_t>(std::lround(std::clamp(go, 0.0, a) * 255.0)));
            const uint32_t bu =
                std::min(a_u8, static_cast<uint32_t>(std::lround(std::clamp(bo, 0.0, a) * 255.0)));
            pixels[row_off + x] = (a_u8 << 24) | (bu << 16) | (gu << 8) | ru;
        }
    }
}

} // namespace codlustrator::render
