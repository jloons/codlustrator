#include "render/renderer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

namespace codlustrator::render {

namespace fs = std::filesystem;

namespace {

constexpr uint32_t pack_abgr(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) noexcept {
    return static_cast<uint32_t>(r) | (static_cast<uint32_t>(g) << 8) |
           (static_cast<uint32_t>(b) << 16) | (static_cast<uint32_t>(a) << 24);
}

void blend_pixel(uint32_t& dst, uint8_t sr, uint8_t sg, uint8_t sb, uint8_t sa) noexcept {
    if (sa == 0) return;
    if (sa == 255) {
        dst = pack_abgr(sr, sg, sb, 255);
        return;
    }
    const uint32_t dr = dst & 0xFFu;
    const uint32_t dg = (dst >> 8) & 0xFFu;
    const uint32_t db = (dst >> 16) & 0xFFu;
    const uint32_t inv = 255u - sa;
    const uint8_t r = static_cast<uint8_t>((sr * sa + dr * inv) / 255u);
    const uint8_t g = static_cast<uint8_t>((sg * sa + dg * inv) / 255u);
    const uint8_t b = static_cast<uint8_t>((sb * sa + db * inv) / 255u);
    dst = pack_abgr(r, g, b, 255);
}

// Compact 5x7 bitmap font for self-contained timestamp badges (0-9, '.', 's', 'm', ':').
std::array<uint8_t, 7> glyph_5x7(char c) noexcept {
    switch (c) {
        case '0': return {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E};
        case '1': return {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E};
        case '2': return {0x0E, 0x11, 0x01, 0x06, 0x08, 0x10, 0x1F};
        case '3': return {0x0E, 0x11, 0x01, 0x06, 0x01, 0x11, 0x0E};
        case '4': return {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02};
        case '5': return {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E};
        case '6': return {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E};
        case '7': return {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08};
        case '8': return {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E};
        case '9': return {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C};
        case '.': return {0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C};
        case 's': return {0x00, 0x00, 0x0F, 0x10, 0x0E, 0x01, 0x1E};
        case 'm': return {0x00, 0x00, 0x1A, 0x15, 0x15, 0x15, 0x15};
        case ':': return {0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x0C, 0x00};
        default: return {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    }
}

void draw_timestamp_badge(ImageBuffer& sheet, uint32_t cell_x, uint32_t cell_y, uint32_t cell_w,
                          uint32_t cell_h, double t_sec) {
    char label[32];
    std::snprintf(label, sizeof(label), "%.2fs", t_sec);
    const std::string text(label);

    const uint32_t char_w = 6;
    const uint32_t pad_x = 4;
    const uint32_t pad_y = 3;
    const uint32_t badge_w = std::min(cell_w, static_cast<uint32_t>(text.size()) * char_w + pad_x * 2);
    const uint32_t badge_h = std::min(cell_h, 7u + pad_y * 2);
    const uint32_t bx0 = cell_x + 4;
    const uint32_t by0 = cell_y + 4;

    for (uint32_t dy = 0; dy < badge_h && by0 + dy < cell_y + cell_h; ++dy) {
        for (uint32_t dx = 0; dx < badge_w && bx0 + dx < cell_x + cell_w; ++dx) {
            blend_pixel(sheet.pixels[static_cast<size_t>(by0 + dy) * sheet.width + (bx0 + dx)],
                        15, 18, 28, 200);
        }
    }

    uint32_t cx = bx0 + pad_x;
    const uint32_t cy = by0 + pad_y;
    for (char ch : text) {
        const auto rows = glyph_5x7(ch);
        for (uint32_t r = 0; r < 7; ++r) {
            for (uint32_t col = 0; col < 5; ++col) {
                if ((rows[r] & (1u << (4u - col))) != 0u) {
                    const uint32_t px = cx + col;
                    const uint32_t py = cy + r;
                    if (px < cell_x + cell_w && py < cell_y + cell_h) {
                        sheet.pixels[static_cast<size_t>(py) * sheet.width + px] =
                            pack_abgr(240, 244, 255, 255);
                    }
                }
            }
        }
        cx += char_w;
    }
}

} // namespace

Result<uint32_t> render_animation_storyboard(const RenderSession& session,
                                             const ir::ProjectIR& project,
                                             const eval::EvalOptions& base_eval_opts,
                                             const fs::path& output_png,
                                             const StoryboardOptions& sb_opts) {
    if (!session.is_ready()) {
        return Result<uint32_t>::err("E500", "RenderSession is not initialized", {});
    }
    if (sb_opts.cols == 0 || sb_opts.rows == 0 || sb_opts.cols * sb_opts.rows > 64 ||
        sb_opts.scale <= 0.0) {
        return Result<uint32_t>::err("E500", "invalid storyboard grid dimensions or scale", {});
    }

    eval::EvalOptions opts = base_eval_opts;
    opts.text_measurer = &session.text_measurer();
    opts.image_prober = &session.image_prober();
    opts.time_sec = 0.0;

    auto first_eval = eval::evaluate_project(project, opts);
    if (!first_eval.ok()) {
        return Result<uint32_t>::err(first_eval.take_diagnostics());
    }
    const double duration = first_eval.value().duration_sec;
    if (duration <= 0.0) {
        return Result<uint32_t>::err(
            "E505", "scene has no 'timeline' with positive duration for storyboard export", {});
    }

    double cell_scale = sb_opts.scale;
    if (!sb_opts.scale_explicit) {
        constexpr double kMaxSheetDim = 1920.0;
        const double max_w = kMaxSheetDim / static_cast<double>(sb_opts.cols);
        const double max_h = kMaxSheetDim / static_cast<double>(sb_opts.rows);
        const double fit_s = std::min(max_w / std::max(1.0, first_eval.value().artboard_w),
                                      max_h / std::max(1.0, first_eval.value().artboard_h));
        cell_scale = std::min(1.0, std::max(0.05, fit_s));
    }

    RenderOptions ropts;
    ropts.scale = cell_scale;
    ropts.debug = sb_opts.debug;

    auto first_img = render_scene(session, first_eval.value(), ropts);
    if (!first_img.ok()) {
        return Result<uint32_t>::err(first_img.take_diagnostics());
    }

    const uint32_t cell_w = first_img.value().width;
    const uint32_t cell_h = first_img.value().height;
    const uint32_t pad = 8;
    const uint32_t border = 1;
    const uint32_t stride_x = cell_w + border * 2 + pad;
    const uint32_t stride_y = cell_h + border * 2 + pad;
    const uint32_t sheet_w = pad + sb_opts.cols * stride_x;
    const uint32_t sheet_h = pad + sb_opts.rows * stride_y;

    ImageBuffer sheet;
    sheet.width = sheet_w;
    sheet.height = sheet_h;
    sheet.pixels.assign(static_cast<size_t>(sheet_w) * static_cast<size_t>(sheet_h),
                        pack_abgr(20, 22, 31, 255));

    const uint32_t total_cells = sb_opts.cols * sb_opts.rows;
    const uint32_t border_col = pack_abgr(58, 64, 88, 255);

    auto blit_cell = [&](uint32_t idx, const ImageBuffer& frame, double t_sec) {
        const uint32_t col = idx % sb_opts.cols;
        const uint32_t row = idx / sb_opts.cols;
        const uint32_t bx = pad + col * stride_x;
        const uint32_t by = pad + row * stride_y;
        const uint32_t cx = bx + border;
        const uint32_t cy = by + border;

        // Draw 1px border around cell
        for (uint32_t x = bx; x < bx + cell_w + border * 2; ++x) {
            sheet.pixels[static_cast<size_t>(by) * sheet_w + x] = border_col;
            sheet.pixels[static_cast<size_t>(by + cell_h + border) * sheet_w + x] = border_col;
        }
        for (uint32_t y = by; y < by + cell_h + border * 2; ++y) {
            sheet.pixels[static_cast<size_t>(y) * sheet_w + bx] = border_col;
            sheet.pixels[static_cast<size_t>(y) * sheet_w + (bx + cell_w + border)] = border_col;
        }

        // Composite frame pixels onto dark sheet background
        for (uint32_t y = 0; y < cell_h && y < frame.height; ++y) {
            for (uint32_t x = 0; x < cell_w && x < frame.width; ++x) {
                const uint32_t src = frame.pixels[static_cast<size_t>(y) * frame.width + x];
                const uint8_t sr = static_cast<uint8_t>(src & 0xFFu);
                const uint8_t sg = static_cast<uint8_t>((src >> 8) & 0xFFu);
                const uint8_t sb = static_cast<uint8_t>((src >> 16) & 0xFFu);
                const uint8_t sa = static_cast<uint8_t>((src >> 24) & 0xFFu);
                blend_pixel(sheet.pixels[static_cast<size_t>(cy + y) * sheet_w + (cx + x)], sr, sg,
                            sb, sa);
            }
        }

        draw_timestamp_badge(sheet, cx, cy, cell_w, cell_h, t_sec);
    };

    Diagnostics diags;
    diags.append(first_eval.take_diagnostics());
    blit_cell(0, first_img.value(), 0.0);

    for (uint32_t i = 1; i < total_cells; ++i) {
        const double t = (total_cells > 1)
                             ? (duration * static_cast<double>(i) /
                                static_cast<double>(total_cells - 1))
                             : 0.0;
        opts.time_sec = t;
        auto ev = eval::evaluate_project(project, opts);
        if (!ev.ok()) {
            diags.append(ev.take_diagnostics());
            return Result<uint32_t>::err(std::move(diags));
        }
        auto img = render_scene(session, ev.value(), ropts);
        if (!img.ok()) {
            diags.append(img.take_diagnostics());
            return Result<uint32_t>::err(std::move(diags));
        }
        blit_cell(i, img.value(), t);
    }

    auto saved = save_image_png(session, sheet, output_png);
    if (!saved.ok()) {
        diags.append(saved.take_diagnostics());
        return Result<uint32_t>::err(std::move(diags));
    }

    return Result<uint32_t>::ok(total_cells, std::move(diags));
}

} // namespace codlustrator::render
