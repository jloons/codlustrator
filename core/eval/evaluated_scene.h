#pragma once

#include "common/source_span.h"
#include "eval/math2d.h"
#include "expr/value.h"
#include "ir/effects.h"
#include "ir/paint.h"
#include "ir/resources.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace codlustrator::eval {

struct EvaluatedNode;

using EvaluatedColor = expr::ColorValue;

struct EvaluatedColorStop {
    double offset = 0.0;
    EvaluatedColor color{};

    bool operator==(const EvaluatedColorStop& o) const noexcept {
        return offset == o.offset && color == o.color;
    }
};

struct EvaluatedLinearGradient {
    double x1 = 0.0, y1 = 0.0, x2 = 0.0, y2 = 0.0;
    ir::GradientSpread spread = ir::GradientSpread::Pad;
    std::vector<EvaluatedColorStop> stops;

    bool operator==(const EvaluatedLinearGradient& o) const noexcept {
        return x1 == o.x1 && y1 == o.y1 && x2 == o.x2 && y2 == o.y2 && spread == o.spread &&
               stops == o.stops;
    }
};

struct EvaluatedRadialGradient {
    double cx = 0.0, cy = 0.0, r = 0.0;
    bool elliptical = false;
    double rx = 0.0, ry = 0.0;
    double angle_deg = 0.0;
    double fx = 0.0, fy = 0.0, fr = 0.0;
    ir::GradientSpread spread = ir::GradientSpread::Pad;
    std::vector<EvaluatedColorStop> stops;

    bool operator==(const EvaluatedRadialGradient& o) const noexcept {
        return cx == o.cx && cy == o.cy && r == o.r && elliptical == o.elliptical && rx == o.rx &&
               ry == o.ry && angle_deg == o.angle_deg && fx == o.fx && fy == o.fy && fr == o.fr &&
               spread == o.spread && stops == o.stops;
    }
};

struct EvaluatedConicGradient {
    double cx = 0.0, cy = 0.0;
    double angle_deg = 0.0;
    std::vector<EvaluatedColorStop> stops;

    bool operator==(const EvaluatedConicGradient& o) const noexcept {
        return cx == o.cx && cy == o.cy && angle_deg == o.angle_deg && stops == o.stops;
    }
};

struct EvaluatedFreeformPoint {
    double x = 0.0, y = 0.0;
    EvaluatedColor color{};
    double weight = 1.0;
    double radius = 0.0;

    bool operator==(const EvaluatedFreeformPoint& o) const noexcept {
        return x == o.x && y == o.y && color == o.color && weight == o.weight && radius == o.radius;
    }
};

struct EvaluatedFreeformGradient {
    double power = 2.0;
    std::optional<EvaluatedColor> background;
    std::vector<EvaluatedFreeformPoint> points;

    bool operator==(const EvaluatedFreeformGradient& o) const noexcept {
        return power == o.power && background == o.background && points == o.points;
    }
};

struct EvaluatedMeshPoint {
    double x = 0.0, y = 0.0;
    EvaluatedColor color{};

    bool operator==(const EvaluatedMeshPoint& o) const noexcept {
        return x == o.x && y == o.y && color == o.color;
    }
};

struct EvaluatedMeshGradient {
    uint32_t rows = 0;
    uint32_t cols = 0;
    ir::MeshInterpolation interpolation = ir::MeshInterpolation::Smooth;
    std::vector<EvaluatedMeshPoint> points;

    bool operator==(const EvaluatedMeshGradient& o) const noexcept {
        return rows == o.rows && cols == o.cols && interpolation == o.interpolation &&
               points == o.points;
    }
};

struct EvaluatedImageFill {
    std::filesystem::path src_path;
    double natural_w = 0.0;
    double natural_h = 0.0;
    ir::ImageFit fit = ir::ImageFit::Cover;
    double align_x = 0.5;
    double align_y = 0.5;
    double offset_x = 0.0;
    double offset_y = 0.0;
    double scale = 1.0;
    double rotate_deg = 0.0;
    ir::ImageFilter filter = ir::ImageFilter::Bilinear;

    bool operator==(const EvaluatedImageFill& o) const noexcept {
        return src_path == o.src_path && natural_w == o.natural_w && natural_h == o.natural_h &&
               fit == o.fit && align_x == o.align_x && align_y == o.align_y &&
               offset_x == o.offset_x && offset_y == o.offset_y && scale == o.scale &&
               rotate_deg == o.rotate_deg && filter == o.filter;
    }
};

struct EvaluatedHalftoneFill {
    EvaluatedColor color{};
    std::optional<EvaluatedColor> background;
    double spacing = 8.0;
    double angle_deg = 45.0;
    ir::HalftoneShape shape = ir::HalftoneShape::Circle;
    bool has_fade = false;
    double radius = 2.0;      // used when !has_fade
    double radius_from = 2.0; // used when has_fade
    double radius_to = 0.0;   // used when has_fade
    ir::HalftoneFadeMode fade = ir::HalftoneFadeMode::Linear;
    double x1 = 0.0, y1 = 0.0, x2 = 0.0, y2 = 0.0; // linear fade endpoints in local coords
    double cx = 0.0, cy = 0.0, fade_r = 0.0;       // radial fade center & radius in local coords

    bool operator==(const EvaluatedHalftoneFill& o) const noexcept {
        return color == o.color && background == o.background && spacing == o.spacing &&
               angle_deg == o.angle_deg && shape == o.shape && has_fade == o.has_fade &&
               radius == o.radius && radius_from == o.radius_from && radius_to == o.radius_to &&
               fade == o.fade && x1 == o.x1 && y1 == o.y1 && x2 == o.x2 && y2 == o.y2 &&
               cx == o.cx && cy == o.cy && fade_r == o.fade_r;
    }
};

struct EvaluatedHatchFill {
    EvaluatedColor color{};
    std::optional<EvaluatedColor> background;
    double spacing = 8.0;
    double line_width = 1.5;
    double angle_deg = 45.0;
    std::optional<double> cross_angle_deg;
    double jitter = 0.0;
    int64_t seed = 0;

    bool operator==(const EvaluatedHatchFill& o) const noexcept {
        return color == o.color && background == o.background && spacing == o.spacing &&
               line_width == o.line_width && angle_deg == o.angle_deg &&
               cross_angle_deg == o.cross_angle_deg && jitter == o.jitter && seed == o.seed;
    }
};

struct EvaluatedPaint {
    using Variant = std::variant<EvaluatedColor, EvaluatedLinearGradient, EvaluatedRadialGradient,
                                 EvaluatedConicGradient, EvaluatedFreeformGradient,
                                 EvaluatedMeshGradient, EvaluatedImageFill, EvaluatedHalftoneFill,
                                 EvaluatedHatchFill>;

    Variant value = EvaluatedColor{};

    EvaluatedPaint() = default;
    EvaluatedPaint(EvaluatedColor c) : value(c) {}
    EvaluatedPaint(EvaluatedLinearGradient g) : value(std::move(g)) {}
    EvaluatedPaint(EvaluatedRadialGradient g) : value(std::move(g)) {}
    EvaluatedPaint(EvaluatedConicGradient g) : value(std::move(g)) {}
    EvaluatedPaint(EvaluatedFreeformGradient g) : value(std::move(g)) {}
    EvaluatedPaint(EvaluatedMeshGradient g) : value(std::move(g)) {}
    EvaluatedPaint(EvaluatedImageFill i) : value(std::move(i)) {}
    EvaluatedPaint(EvaluatedHalftoneFill h) : value(std::move(h)) {}
    EvaluatedPaint(EvaluatedHatchFill h) : value(std::move(h)) {}

    bool is_solid() const noexcept { return std::holds_alternative<EvaluatedColor>(value); }
    const EvaluatedColor* as_solid() const noexcept { return std::get_if<EvaluatedColor>(&value); }
    bool is_procedural_raster() const noexcept {
        return std::holds_alternative<EvaluatedFreeformGradient>(value) ||
               std::holds_alternative<EvaluatedMeshGradient>(value) ||
               std::holds_alternative<EvaluatedHalftoneFill>(value) ||
               std::holds_alternative<EvaluatedHatchFill>(value);
    }
    bool is_image_fill() const noexcept {
        return std::holds_alternative<EvaluatedImageFill>(value);
    }

    bool operator==(const EvaluatedPaint& o) const noexcept { return value == o.value; }
};

// Normalized concrete Bezier path command (M, L, C, Z).
struct EvaluatedPathCommand {
    char op = 'M';
    double x1 = 0.0, y1 = 0.0;
    double x2 = 0.0, y2 = 0.0;
    double x = 0.0, y = 0.0;
};

struct EvaluatedStroke {
    EvaluatedPaint color{EvaluatedColor{0, 0, 0, 255}};
    double width = 1.0;
    std::string cap = "butt";
    std::string join = "miter";
    std::vector<double> dash;
    double dash_offset = 0.0;
    double miter_limit = 4.0;
    ir::StrokeOrder order = ir::StrokeOrder::Over;
    ir::StrokeAlign align = ir::StrokeAlign::Center;
    double trim_start = 0.0; // normalized [0..1]
    double trim_end = 1.0;   // normalized [0..1]
    std::string brush_ref;
    size_t resolved_variant = 0;
    bool has_expanded_path = false;
    std::vector<EvaluatedPathCommand> expanded_commands;
};

struct EvaluatedRect {
    double width = 0.0;
    double height = 0.0;
    double rx = 0.0;
    double ry = 0.0;
    std::optional<EvaluatedPaint> fill;
    std::optional<EvaluatedStroke> stroke;
};

struct EvaluatedCircle {
    double r = 0.0;
    std::optional<EvaluatedPaint> fill;
    std::optional<EvaluatedStroke> stroke;
};

struct EvaluatedEllipse {
    double rx = 0.0;
    double ry = 0.0;
    std::optional<EvaluatedPaint> fill;
    std::optional<EvaluatedStroke> stroke;
};

struct EvaluatedLine {
    double x1 = 0.0, y1 = 0.0;
    double x2 = 0.0, y2 = 0.0;
    std::optional<EvaluatedStroke> stroke;
};

struct EvaluatedPolygon {
    std::vector<Vec2> points;
    std::optional<EvaluatedPaint> fill;
    std::optional<EvaluatedStroke> stroke;
};

struct EvaluatedPath {
    std::vector<EvaluatedPathCommand> commands;
    ir::FillRule fill_rule = ir::FillRule::NonZero;
    std::optional<EvaluatedPaint> fill;
    std::optional<EvaluatedStroke> stroke;
};

struct EvaluatedPlacedGlyph {
    std::string utf8;
    double x = 0.0;
    double y = 0.0;
    double angle_deg = 0.0;
    double advance = 0.0;
    double baseline_y = 0.0;
};

struct EvaluatedText {
    std::string content;
    std::filesystem::path font_path;
    std::string font_ref;
    SourceSpan source_span;
    double size_px = 16.0;
    std::optional<EvaluatedPaint> fill;
    std::optional<EvaluatedStroke> stroke;
    ir::TextAlign text_align = ir::TextAlign::Left;
    double max_width = 0.0;
    double max_height = 0.0;
    double measured_height = 0.0;
    ir::TextWrapMode wrap = ir::TextWrapMode::None;
    double line_height = 1.0;
    double line_advance_px = 16.0;
    double letter_spacing = 1.0;
    double italic = 0.0;
    ir::TextBoxMode text_box = ir::TextBoxMode::Cap;
    double text_offset_y = 0.0;
    bool on_path = false;
    double start_offset_px = 0.0;
    double path_length = 0.0;
    ir::TextPathOverflow path_overflow_mode = ir::TextPathOverflow::Clip;
    bool path_clipped = false;
    std::vector<EvaluatedPlacedGlyph> placed_glyphs;
};

struct EvaluatedImage {
    std::filesystem::path src_path;
    double natural_w = 0.0;
    double natural_h = 0.0;
    double width = 0.0;
    double height = 0.0;
    ir::ImageFit fit = ir::ImageFit::Contain;
    double align_x = 0.5;
    double align_y = 0.5;
    ir::ImageFilter filter = ir::ImageFilter::Bilinear;
};

struct EvaluatedGroup {
    double rx = 0.0;
    double ry = 0.0;
    bool clip_to_bounds = false;
    double clip_w = 0.0;
    double clip_h = 0.0;
    std::vector<EvaluatedNode> children;
};

struct EvaluatedDropShadow {
    EvaluatedColor color{0, 0, 0, 255};
    double opacity = 0.5;
    double offset_x = 0.0;
    double offset_y = 8.0;
    double blur = 12.0;
    int quality = 50;
};

struct EvaluatedInnerShadow {
    EvaluatedColor color{0, 0, 0, 255};
    double opacity = 0.5;
    double offset_x = 0.0;
    double offset_y = 4.0;
    double blur = 10.0;
    int quality = 50;
};

struct EvaluatedOuterGlow {
    bool self_color = true;
    EvaluatedColor color{255, 255, 255, 255};
    double opacity = 0.8;
    double blur = 16.0;
    int quality = 50;
};

struct EvaluatedInnerGlow {
    EvaluatedColor color{255, 255, 255, 255};
    double opacity = 0.6;
    double blur = 14.0;
    int quality = 50;
};

struct EvaluatedBlur {
    double sigma = 0.0;
    ir::BlurDirection direction = ir::BlurDirection::Both;
    int quality = 50;
};

struct EvaluatedGrain {
    double amount = 0.15;
    double scale = 1.0;
    bool monochrome = true;
    ir::GrainBlend blend = ir::GrainBlend::Overlay;
    int64_t seed = 0;
};

struct EvaluatedEffect {
    using Variant = std::variant<EvaluatedDropShadow, EvaluatedInnerShadow, EvaluatedOuterGlow,
                                 EvaluatedInnerGlow, EvaluatedBlur, EvaluatedGrain>;
    Variant value;
};

struct EvaluatedMask {
    ir::MaskMethod method = ir::MaskMethod::Alpha;
    std::shared_ptr<EvaluatedNode> node;
};

struct EvaluatedAnchor {
    std::string name;
    Vec2 local_pos;
    Vec2 world_pos;
};

struct EvaluatedPathSample {
    double distance_px = 0.0;
    Vec2 local_point{};
    Vec2 world_point{};
    double local_tangent_deg = 0.0;
    double world_tangent_deg = 0.0;
};

struct EvaluatedMeshVertex {
    std::string id;
    Vec2 local_pos{};
    Vec2 world_pos{};
};

struct BakeProvenance {
    std::string canonical_use_ref;     // Canonical "@art/..." or "@dep/..." ref for `use` nodes
    std::string source_stem;           // Clean stem for naming extracted components (e.g. "leaf")
    bool has_explicit_bounds = false;  // Component declared explicit `bounds: { width, height }`
    bool has_own_deform = false;       // Node itself declared `deform:`
    bool deformed_by_ancestor = false; // An ancestor `deform:` mutated this subtree
    bool has_use_overrides = false;    // `use:` passed `with:` or `slots:`
    bool has_dynamic_subtree = false;  // Subtree contains deform, pattern, overrides, or dynamics
    bool has_expanded_brush = false;   // Subtree contains an expanded brush stroke
};

struct EvaluatedNode {
    using Payload =
        std::variant<EvaluatedRect, EvaluatedCircle, EvaluatedEllipse, EvaluatedLine,
                     EvaluatedPolygon, EvaluatedPath, EvaluatedText, EvaluatedImage, EvaluatedGroup>;

    std::string id;
    std::string type_name;
    Matrix3x3 local_transform;
    Matrix3x3 world_transform;
    WorldBounds local_bounds;
    WorldBounds world_bounds;
    double opacity = 1.0;
    bool visible = true;
    ir::BlendMode blend = ir::BlendMode::Normal;
    std::shared_ptr<EvaluatedNode> clip_node;
    std::optional<EvaluatedMask> mask;
    std::vector<EvaluatedEffect> effects;
    std::vector<EvaluatedAnchor> anchors;
    std::optional<EvaluatedPathSample> path_sample;
    std::vector<EvaluatedMeshVertex> mesh_vertices;
    BakeProvenance provenance;
    Payload payload;

    const EvaluatedNode* find_by_id(std::string_view target_id) const noexcept {
        if (id == target_id) return this;
        if (clip_node) {
            if (const auto* found = clip_node->find_by_id(target_id)) return found;
        }
        if (mask && mask->node) {
            if (const auto* found = mask->node->find_by_id(target_id)) return found;
        }
        if (const auto* g = std::get_if<EvaluatedGroup>(&payload)) {
            for (const auto& child : g->children) {
                if (const auto* found = child.find_by_id(target_id)) {
                    return found;
                }
            }
        }
        return nullptr;
    }
};

struct EvaluatedScene {
    double artboard_w = 0.0;
    double artboard_h = 0.0;
    bool artboard_clip = false;
    double dpi = 96.0;
    double time_sec = 0.0;
    double duration_sec = 0.0;
    bool loop = false;
    std::string active_palette_id;
    std::optional<EvaluatedPaint> background;
    std::vector<std::string> animated_spatial_nodes;
    std::vector<EvaluatedNode> nodes;

    const EvaluatedNode* find_by_id(std::string_view target_id) const noexcept {
        if (const size_t dot = target_id.find('.'); dot != std::string_view::npos) {
            // Dotted paths must resolve strictly from root to match runtime `find_track`.
            const std::string_view head = target_id.substr(0, dot);
            const EvaluatedNode* cur = nullptr;
            for (const auto& n : nodes) {
                if (n.id == head) {
                    cur = &n;
                    break;
                }
            }
            if (!cur) return nullptr;
            std::string_view rest = target_id.substr(dot + 1);
            while (!rest.empty()) {
                const size_t nd = rest.find('.');
                const std::string_view seg =
                    (nd == std::string_view::npos) ? rest : rest.substr(0, nd);
                const EvaluatedNode* next = nullptr;
                if (const auto* g = std::get_if<EvaluatedGroup>(&cur->payload)) {
                    for (const auto& ch : g->children) {
                        if (ch.id == seg) {
                            next = &ch;
                            break;
                        }
                    }
                }
                if (!next && cur->clip_node && cur->clip_node->id == seg) {
                    next = cur->clip_node.get();
                }
                if (!next && cur->mask && cur->mask->node && cur->mask->node->id == seg) {
                    next = cur->mask->node.get();
                }
                if (!next) return nullptr;
                cur = next;
                if (nd == std::string_view::npos) return cur;
                rest = rest.substr(nd + 1);
            }
            return cur;
        }
        for (const auto& n : nodes) {
            if (const auto* found = n.find_by_id(target_id)) {
                return found;
            }
        }
        return nullptr;
    }

    std::optional<std::string> suggest_qualified_id(std::string_view suffix) const {
        if (suffix.empty()) return std::nullopt;
        const std::string dot_suffix = "." + std::string(suffix);
        std::optional<std::string> match;
        auto visit = [&](auto&& self, const std::vector<EvaluatedNode>& list,
                         const std::string& prefix) -> void {
            for (const auto& n : list) {
                if (match.has_value()) return;
                const std::string qid =
                    n.id.empty() ? prefix : (prefix.empty() ? n.id : (prefix + "." + n.id));
                if (!n.id.empty() && qid.size() > dot_suffix.size() &&
                    qid.ends_with(dot_suffix)) {
                    match = qid;
                    return;
                }
                if (const auto* g = std::get_if<EvaluatedGroup>(&n.payload)) {
                    self(self, g->children, qid);
                }
            }
        };
        visit(visit, nodes, "");
        return match;
    }
};

} // namespace codlustrator::eval
