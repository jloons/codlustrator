#pragma once

#include "eval/math2d.h"
#include "expr/value.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace codelustrator::eval {

struct EvaluatedNode;

using EvaluatedColor = expr::ColorValue;

struct EvaluatedStroke {
    EvaluatedColor color{0, 0, 0, 255};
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
    std::optional<EvaluatedColor> fill;
    std::optional<EvaluatedStroke> stroke;
};

struct EvaluatedCircle {
    double r = 0.0;
    std::optional<EvaluatedColor> fill;
    std::optional<EvaluatedStroke> stroke;
};

struct EvaluatedEllipse {
    double rx = 0.0;
    double ry = 0.0;
    std::optional<EvaluatedColor> fill;
    std::optional<EvaluatedStroke> stroke;
};

struct EvaluatedLine {
    double x1 = 0.0, y1 = 0.0;
    double x2 = 0.0, y2 = 0.0;
    std::optional<EvaluatedStroke> stroke;
};

struct EvaluatedPolygon {
    std::vector<Vec2> points;
    std::optional<EvaluatedColor> fill;
    std::optional<EvaluatedStroke> stroke;
};

struct EvaluatedPath {
    std::vector<EvaluatedPathCommand> commands;
    std::optional<EvaluatedColor> fill;
    std::optional<EvaluatedStroke> stroke;
};

struct EvaluatedText {
    std::string content;
    std::filesystem::path font_path;
    double size_px = 16.0;
    std::optional<EvaluatedColor> fill;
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
    std::optional<EvaluatedColor> background;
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

} // namespace codelustrator::eval
