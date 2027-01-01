#include "render/debug_overlay.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

#include <thorvg.h>

namespace codlustrator::render {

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
    const uint32_t da = (dst >> 24) & 0xFFu;
    const uint32_t inv = 255u - sa;
    const uint8_t r = static_cast<uint8_t>((sr * sa + dr * inv) / 255u);
    const uint8_t g = static_cast<uint8_t>((sg * sa + dg * inv) / 255u);
    const uint8_t b = static_cast<uint8_t>((sb * sa + db * inv) / 255u);
    const uint8_t a = static_cast<uint8_t>(std::min<uint32_t>(255u, sa + (da * inv) / 255u));
    dst = pack_abgr(r, g, b, a);
}

// Compact 5x7 ASCII bitmap font (uppercase/lowercase/digits/punctuation) for font-independent overlays.
std::array<uint8_t, 7> glyph_5x7(char raw) noexcept {
    char c = raw;
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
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
        case 'A': return {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11};
        case 'B': return {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E};
        case 'C': return {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E};
        case 'D': return {0x1C, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1C};
        case 'E': return {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F};
        case 'F': return {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10};
        case 'G': return {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F};
        case 'H': return {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11};
        case 'I': return {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E};
        case 'J': return {0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0C};
        case 'K': return {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11};
        case 'L': return {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F};
        case 'M': return {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11};
        case 'N': return {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11};
        case 'O': return {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E};
        case 'P': return {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10};
        case 'Q': return {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D};
        case 'R': return {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11};
        case 'S': return {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E};
        case 'T': return {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04};
        case 'U': return {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E};
        case 'V': return {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04};
        case 'W': return {0x11, 0x11, 0x11, 0x15, 0x15, 0x1B, 0x11};
        case 'X': return {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11};
        case 'Y': return {0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04};
        case 'Z': return {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F};
        case '.': return {0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C};
        case '_': return {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F};
        case '-': return {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00};
        case ':': return {0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x0C, 0x00};
        case '/': return {0x01, 0x02, 0x02, 0x04, 0x08, 0x08, 0x10};
        case '+': return {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00};
        case ',': return {0x00, 0x00, 0x00, 0x00, 0x04, 0x04, 0x08};
        case '#': return {0x0A, 0x0A, 0x1F, 0x0A, 0x1F, 0x0A, 0x0A};
        case '(': return {0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02};
        case ')': return {0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08};
        default: return {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    }
}

struct LabelRect {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;

    bool overlaps(const LabelRect& o) const noexcept {
        return x < o.x + o.w && x + w > o.x && y < o.y + o.h && y + h > o.y;
    }
};

void draw_pill_label(ImageBuffer& img, int anchor_x, int anchor_y, std::string_view text,
                     uint8_t fg_r, uint8_t fg_g, uint8_t fg_b, std::vector<LabelRect>& placed,
                     bool avoid_overlap = true) {
    if (text.empty() || img.width == 0 || img.height == 0) return;

    constexpr int kCharW = 6;
    constexpr int kPadX = 3;
    constexpr int kPadY = 2;
    const int w = static_cast<int>(text.size()) * kCharW + kPadX * 2 - 1;
    const int h = 7 + kPadY * 2;
    const int img_w = static_cast<int>(img.width);
    const int img_h = static_cast<int>(img.height);
    if (w <= 0 || h <= 0 || img_w < 4 || img_h < 4) return;

    auto clamp_rect = [&](int x, int y) -> LabelRect {
        const int cx = std::clamp(x, 0, std::max(0, img_w - w));
        const int cy = std::clamp(y, 0, std::max(0, img_h - h));
        return LabelRect{cx, cy, std::min(w, img_w), std::min(h, img_h)};
    };

    LabelRect box = clamp_rect(anchor_x, anchor_y);
    if (avoid_overlap) {
        const std::array<std::pair<int, int>, 5> offsets = {{
            {0, 0}, {0, h + 2}, {0, -(h + 2)}, {w + 4, 0}, {-(w + 4), 0},
        }};
        for (const auto& [dx, dy] : offsets) {
            const LabelRect cand = clamp_rect(anchor_x + dx, anchor_y + dy);
            bool hit = false;
            for (const auto& prev : placed) {
                if (cand.overlaps(prev)) {
                    hit = true;
                    break;
                }
            }
            if (!hit) {
                box = cand;
                break;
            }
        }
    }
    placed.push_back(box);

    // Translucent dark pill background for legibility on both light and dark canvases.
    for (int dy = 0; dy < box.h; ++dy) {
        const int py = box.y + dy;
        if (py < 0 || py >= img_h) continue;
        for (int dx = 0; dx < box.w; ++dx) {
            const int px = box.x + dx;
            if (px < 0 || px >= img_w) continue;
            blend_pixel(img.pixels[static_cast<size_t>(py) * img.width + static_cast<size_t>(px)],
                        14, 18, 28, 205);
        }
    }

    int cx = box.x + kPadX;
    const int cy = box.y + kPadY;
    for (char ch : text) {
        const auto rows = glyph_5x7(ch);
        for (int r = 0; r < 7; ++r) {
            const int py = cy + r;
            if (py < 0 || py >= img_h) continue;
            for (int col = 0; col < 5; ++col) {
                if ((rows[static_cast<size_t>(r)] & (1u << (4 - col))) != 0u) {
                    const int px = cx + col;
                    if (px >= 0 && px < img_w) {
                        img.pixels[static_cast<size_t>(py) * img.width + static_cast<size_t>(px)] =
                            pack_abgr(fg_r, fg_g, fg_b, 255);
                    }
                }
            }
        }
        cx += kCharW;
    }
}

void add_shape(tvg::Scene* scene, tvg::Shape* s) {
    if (!scene || !s) return;
    if (scene->add(s) != tvg::Result::Success) {
        tvg::Paint::rel(s);
    }
}

void build_grid_overlay(tvg::Scene* overlay, const eval::EvaluatedScene& scene, double step_px,
                        double scale) {
    const double step = std::max(1.0, step_px);
    const float w = static_cast<float>(scene.artboard_w * scale);
    const float h = static_cast<float>(scene.artboard_h * scale);

    auto* minor_lines = tvg::Shape::gen();
    auto* major_lines = tvg::Shape::gen();
    auto* major_shadow = tvg::Shape::gen();
    if (!minor_lines || !major_lines || !major_shadow) {
        if (minor_lines) tvg::Paint::rel(minor_lines);
        if (major_lines) tvg::Paint::rel(major_lines);
        if (major_shadow) tvg::Paint::rel(major_shadow);
        return;
    }

    int idx = 0;
    for (double x = 0.0; x <= scene.artboard_w + 1e-6; x += step, ++idx) {
        const float px = static_cast<float>(x * scale);
        const bool is_major = (idx % 2 == 0);
        if (is_major) {
            major_shadow->moveTo(px, 0.0f);
            major_shadow->lineTo(px, h);
            major_lines->moveTo(px, 0.0f);
            major_lines->lineTo(px, h);
        } else {
            minor_lines->moveTo(px, 0.0f);
            minor_lines->lineTo(px, h);
        }
    }

    idx = 0;
    for (double y = 0.0; y <= scene.artboard_h + 1e-6; y += step, ++idx) {
        const float py = static_cast<float>(y * scale);
        const bool is_major = (idx % 2 == 0);
        if (is_major) {
            major_shadow->moveTo(0.0f, py);
            major_shadow->lineTo(w, py);
            major_lines->moveTo(0.0f, py);
            major_lines->lineTo(w, py);
        } else {
            minor_lines->moveTo(0.0f, py);
            minor_lines->lineTo(w, py);
        }
    }

    minor_lines->strokeWidth(1.0f);
    minor_lines->strokeFill(0, 210, 255, 60);
    major_shadow->strokeWidth(2.0f);
    major_shadow->strokeFill(0, 0, 0, 65);
    major_lines->strokeWidth(1.0f);
    major_lines->strokeFill(0, 225, 255, 130);

    add_shape(overlay, minor_lines);
    add_shape(overlay, major_shadow);
    add_shape(overlay, major_lines);
}

void build_mesh_overlay_recursive(tvg::Scene* overlay, const std::vector<eval::EvaluatedNode>& nodes,
                                  double scale) {
    for (const auto& n : nodes) {
        if (!n.visible || n.opacity <= 0.0) continue;
        const auto* grp = std::get_if<eval::EvaluatedGroup>(&n.payload);
        if (n.type_name == "polymesh" && grp) {
            auto* wire_bg = tvg::Shape::gen();
            auto* wire_fg = tvg::Shape::gen();
            auto* verts = tvg::Shape::gen();
            if (wire_bg && wire_fg && verts) {
                for (const auto& face : grp->children) {
                    const auto* poly = std::get_if<eval::EvaluatedPolygon>(&face.payload);
                    if (!poly || poly->points.size() < 2) continue;
                    const eval::Vec2 p0 = face.world_transform.transform_point(poly->points[0]);
                    wire_bg->moveTo(static_cast<float>(p0.x * scale),
                                    static_cast<float>(p0.y * scale));
                    wire_fg->moveTo(static_cast<float>(p0.x * scale),
                                    static_cast<float>(p0.y * scale));
                    for (size_t i = 1; i < poly->points.size(); ++i) {
                        const eval::Vec2 pi = face.world_transform.transform_point(poly->points[i]);
                        wire_bg->lineTo(static_cast<float>(pi.x * scale),
                                        static_cast<float>(pi.y * scale));
                        wire_fg->lineTo(static_cast<float>(pi.x * scale),
                                        static_cast<float>(pi.y * scale));
                    }
                    wire_bg->close();
                    wire_fg->close();
                }
                wire_bg->strokeWidth(2.4f);
                wire_bg->strokeFill(0, 0, 0, 175);
                wire_fg->strokeWidth(1.2f);
                wire_fg->strokeFill(0, 240, 255, 235);

                for (const auto& mv : n.mesh_vertices) {
                    const float vx = static_cast<float>(mv.world_pos.x * scale);
                    const float vy = static_cast<float>(mv.world_pos.y * scale);
                    verts->appendCircle(vx, vy, 3.0f, 3.0f);
                }
                verts->fill(255, 59, 141, 240);
                verts->strokeWidth(1.0f);
                verts->strokeFill(15, 18, 28, 240);

                add_shape(overlay, wire_bg);
                add_shape(overlay, wire_fg);
                add_shape(overlay, verts);
            } else {
                if (wire_bg) tvg::Paint::rel(wire_bg);
                if (wire_fg) tvg::Paint::rel(wire_fg);
                if (verts) tvg::Paint::rel(verts);
            }
            continue;
        }
        if (grp) {
            build_mesh_overlay_recursive(overlay, grp->children, scale);
        }
    }
}

void build_anchors_overlay_recursive(tvg::Scene* overlay,
                                     const std::vector<eval::EvaluatedNode>& nodes, double scale) {
    for (const auto& n : nodes) {
        if (!n.visible || n.opacity <= 0.0) continue;
        const auto* grp = std::get_if<eval::EvaluatedGroup>(&n.payload);

        if (!n.world_bounds.empty()) {
            auto* box = tvg::Shape::gen();
            if (box) {
                box->appendRect(static_cast<float>(n.world_bounds.x * scale),
                                static_cast<float>(n.world_bounds.y * scale),
                                static_cast<float>(n.world_bounds.w * scale),
                                static_cast<float>(n.world_bounds.h * scale), 0.0f, 0.0f);
                box->strokeWidth(1.0f);
                if (grp) {
                    box->strokeFill(80, 235, 150, 170);
                } else {
                    box->strokeFill(255, 200, 0, 190);
                }
                const float dash[2] = {4.0f, 3.0f};
                box->strokeDash(dash, 2, 0.0f);
                add_shape(overlay, box);
            }
        }

        if (!n.anchors.empty()) {
            auto* cross_bg = tvg::Shape::gen();
            auto* cross_fg = tvg::Shape::gen();
            auto* dots = tvg::Shape::gen();
            if (cross_bg && cross_fg && dots) {
                constexpr float kArm = 6.0f;
                for (const auto& a : n.anchors) {
                    const float ax = static_cast<float>(a.world_pos.x * scale);
                    const float ay = static_cast<float>(a.world_pos.y * scale);
                    cross_bg->moveTo(ax - kArm, ay);
                    cross_bg->lineTo(ax + kArm, ay);
                    cross_bg->moveTo(ax, ay - kArm);
                    cross_bg->lineTo(ax, ay + kArm);

                    cross_fg->moveTo(ax - kArm, ay);
                    cross_fg->lineTo(ax + kArm, ay);
                    cross_fg->moveTo(ax, ay - kArm);
                    cross_fg->lineTo(ax, ay + kArm);

                    dots->appendCircle(ax, ay, 2.5f, 2.5f);
                }
                cross_bg->strokeWidth(3.0f);
                cross_bg->strokeFill(0, 0, 0, 190);
                cross_fg->strokeWidth(1.4f);
                cross_fg->strokeFill(255, 59, 141, 255);
                dots->fill(255, 59, 141, 255);

                add_shape(overlay, cross_bg);
                add_shape(overlay, cross_fg);
                add_shape(overlay, dots);
            } else {
                if (cross_bg) tvg::Paint::rel(cross_bg);
                if (cross_fg) tvg::Paint::rel(cross_fg);
                if (dots) tvg::Paint::rel(dots);
            }
        }

        // Skip individual polymesh polygon faces in --debug-anchors to avoid visual clutter.
        if (grp && n.type_name != "polymesh") {
            build_anchors_overlay_recursive(overlay, grp->children, scale);
        }
    }
}

void draw_mesh_labels_recursive(ImageBuffer& img, const std::vector<eval::EvaluatedNode>& nodes,
                                double scale, std::vector<LabelRect>& placed) {
    for (const auto& n : nodes) {
        if (!n.visible || n.opacity <= 0.0) continue;
        const auto* grp = std::get_if<eval::EvaluatedGroup>(&n.payload);
        if (n.type_name == "polymesh") {
            for (const auto& mv : n.mesh_vertices) {
                const int px = static_cast<int>(std::lround(mv.world_pos.x * scale)) + 5;
                const int py = static_cast<int>(std::lround(mv.world_pos.y * scale)) - 12;
                draw_pill_label(img, px, py, mv.id, 130, 245, 255, placed);
            }
            continue;
        }
        if (grp) {
            draw_mesh_labels_recursive(img, grp->children, scale, placed);
        }
    }
}

void draw_anchor_labels_recursive(ImageBuffer& img, const std::vector<eval::EvaluatedNode>& nodes,
                                  const std::string& prefix, double scale,
                                  std::vector<LabelRect>& placed) {
    for (const auto& n : nodes) {
        if (!n.visible || n.opacity <= 0.0) continue;
        const std::string qid =
            n.id.empty() ? prefix : (prefix.empty() ? n.id : (prefix + "." + n.id));
        const auto* grp = std::get_if<eval::EvaluatedGroup>(&n.payload);

        if (!n.id.empty() && !n.world_bounds.empty()) {
            const int bx = static_cast<int>(std::lround(n.world_bounds.x * scale)) + 2;
            const int by = static_cast<int>(std::lround(n.world_bounds.y * scale)) + 2;
            if (grp) {
                draw_pill_label(img, bx, by, n.id, 140, 245, 185, placed);
            } else {
                draw_pill_label(img, bx, by, n.id, 255, 220, 110, placed);
            }
        }

        for (const auto& a : n.anchors) {
            const int ax = static_cast<int>(std::lround(a.world_pos.x * scale)) + 6;
            const int ay = static_cast<int>(std::lround(a.world_pos.y * scale)) - 12;
            const std::string label = qid.empty() ? a.name : (qid + "." + a.name);
            draw_pill_label(img, ax, ay, label, 255, 145, 195, placed);
        }

        if (grp && n.type_name != "polymesh") {
            draw_anchor_labels_recursive(img, grp->children, qid, scale, placed);
        }
    }
}

} // namespace

tvg::Scene* build_debug_overlay_scene(const eval::EvaluatedScene& scene,
                                      const DebugOverlayOptions& debug, double render_scale) {
    if (!debug.any()) return nullptr;
    auto* overlay = tvg::Scene::gen();
    if (!overlay) return nullptr;

    if (debug.grid) {
        build_grid_overlay(overlay, scene, debug.grid_step_px, render_scale);
    }
    if (debug.mesh) {
        build_mesh_overlay_recursive(overlay, scene.nodes, render_scale);
    }
    if (debug.anchors) {
        build_anchors_overlay_recursive(overlay, scene.nodes, render_scale);
    }
    return overlay;
}

void draw_debug_overlay_labels(ImageBuffer& image, const eval::EvaluatedScene& scene,
                               const DebugOverlayOptions& debug, double render_scale) {
    if (!debug.any()) return;
    std::vector<LabelRect> placed;

    if (debug.grid) {
        const double step = std::max(1.0, debug.grid_step_px);
        int last_x = -1000;
        for (double x = 0.0; x <= scene.artboard_w + 1e-6; x += step) {
            const int px = static_cast<int>(std::lround(x * render_scale));
            if (px - last_x < 28) continue;
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%ld", std::lround(x));
            draw_pill_label(image, px + 2, 2, buf, 180, 240, 255, placed, /*avoid_overlap=*/false);
            last_x = px;
        }
        int last_y = -1000;
        for (double y = step; y <= scene.artboard_h + 1e-6; y += step) {
            const int py = static_cast<int>(std::lround(y * render_scale));
            if (py - last_y < 16) continue;
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%ld", std::lround(y));
            draw_pill_label(image, 2, py + 2, buf, 180, 240, 255, placed, /*avoid_overlap=*/false);
            last_y = py;
        }
    }

    if (debug.mesh) {
        draw_mesh_labels_recursive(image, scene.nodes, render_scale, placed);
    }
    if (debug.anchors) {
        draw_anchor_labels_recursive(image, scene.nodes, "", render_scale, placed);
    }
}

} // namespace codlustrator::render
