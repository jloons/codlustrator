#pragma once

#include "eval/math2d.h"
#include "expr/value.h"
#include "ir/paint.h"

#include <cstdint>
#include <filesystem>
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
    double fx = 0.0, fy = 0.0, fr = 0.0;
    ir::GradientSpread spread = ir::GradientSpread::Pad;
    std::vector<EvaluatedColorStop> stops;

    bool operator==(const EvaluatedRadialGradient& o) const noexcept {
        return cx == o.cx && cy == o.cy && r == o.r && fx == o.fx && fy == o.fy && fr == o.fr &&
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

struct EvaluatedPaint {
    using Variant = std::variant<EvaluatedColor, EvaluatedLinearGradient, EvaluatedRadialGradient,
                                 EvaluatedConicGradient, EvaluatedFreeformGradient,
                                 EvaluatedMeshGradient>;

    Variant value = EvaluatedColor{};

    EvaluatedPaint() = default;
    EvaluatedPaint(EvaluatedColor c) : value(c) {}
    EvaluatedPaint(EvaluatedLinearGradient g) : value(std::move(g)) {}
    EvaluatedPaint(EvaluatedRadialGradient g) : value(std::move(g)) {}
    EvaluatedPaint(EvaluatedConicGradient g) : value(std::move(g)) {}
    EvaluatedPaint(EvaluatedFreeformGradient g) : value(std::move(g)) {}
    EvaluatedPaint(EvaluatedMeshGradient g) : value(std::move(g)) {}

    bool is_solid() const noexcept { return std::holds_alternative<EvaluatedColor>(value); }
    const EvaluatedColor* as_solid() const noexcept { return std::get_if<EvaluatedColor>(&value); }
    bool is_raster_gradient() const noexcept {
        return std::holds_alternative<EvaluatedFreeformGradient>(value) ||
               std::holds_alternative<EvaluatedMeshGradient>(value);
    }

    bool operator==(const EvaluatedPaint& o) const noexcept { return value == o.value; }
};

struct EvaluatedStroke {
    EvaluatedPaint color{EvaluatedColor{0, 0, 0, 255}};
    double width = 1.0;
    std::string cap = "butt";
    std::string join = "miter";
};

// Normalized concrete Bezier path command (M, L, C, Z).
struct EvaluatedPathCommand {
    char op = 'M';
    double x1 = 0.0, y1 = 0.0;
    double x2 = 0.0, y2 = 0.0;
    double x = 0.0, y = 0.0;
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
    std::optional<EvaluatedPaint> fill;
    std::optional<EvaluatedStroke> stroke;
};

struct EvaluatedText {
    std::string content;
    std::filesystem::path font_path;
    double size_px = 16.0;
    std::optional<EvaluatedPaint> fill;
    std::optional<EvaluatedStroke> stroke;
};

struct EvaluatedImage {
    std::filesystem::path src_path;
    double width = 0.0;
    double height = 0.0;
};

struct EvaluatedGroup {
    std::vector<EvaluatedNode> children;
};

struct EvaluatedAnchor {
    std::string name;
    Vec2 local_pos;
    Vec2 world_pos;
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
    std::vector<EvaluatedAnchor> anchors;
    Payload payload;

    const EvaluatedNode* find_by_id(std::string_view target_id) const noexcept {
        if (id == target_id) return this;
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
    double dpi = 96.0;
    double time_sec = 0.0;
    double duration_sec = 0.0;
    bool loop = false;
    std::string active_palette_id;
    std::optional<EvaluatedPaint> background;
    std::vector<EvaluatedNode> nodes;

    const EvaluatedNode* find_by_id(std::string_view target_id) const noexcept {
        for (const auto& n : nodes) {
            if (const auto* found = n.find_by_id(target_id)) {
                return found;
            }
        }
        return nullptr;
    }
};

} // namespace codlustrator::eval
