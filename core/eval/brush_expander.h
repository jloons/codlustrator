#pragma once

#include "eval/evaluated_scene.h"
#include "ir/resources.h"

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace codlustrator::eval {

// Deterministic cross-platform hash (FNV-1a 64-bit + SplitMix64 finalizer).
uint64_t deterministic_brush_hash(std::string_view qualified_node_id, int64_t seed) noexcept;

// Safe non-negative modulo index for arbitrary signed expression values.
size_t select_modulo_index(int64_t value, size_t count) noexcept;

struct StrokeExpandParams {
    double width = 1.0;
    std::string_view cap = "butt";
    std::string_view join = "miter";
    double miter_limit = 4.0;
    ir::StrokeAlign align = ir::StrokeAlign::Center;
    double trim_start_frac = 0.0; // normalized [0..1]
    double trim_end_frac = 1.0;   // normalized [0..1]
};

// Expands a normalized M/L/C/Z spine path into closed filled ribbon commands suitable for
// ThorVG FillRule::NonZero rendering. When `brush` is nullptr, uses a constant 1.0 width profile
// (used for uniform strokes with `align: left` or `align: right`).
std::vector<EvaluatedPathCommand>
expand_stroke_ribbon(const std::vector<EvaluatedPathCommand>& spine_cmds,
                     const StrokeExpandParams& params, const ir::BrushIR* brush,
                     size_t variant_index);

} // namespace codlustrator::eval
