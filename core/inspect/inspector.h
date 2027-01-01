#pragma once

#include "common/diagnostics.h"
#include "eval/evaluated_scene.h"
#include "eval/evaluator.h"
#include "ir/project.h"

#include <cstddef>
#include <string>

namespace codlustrator::inspect {

enum class InspectFormat {
    Toon,
    Json,
};

struct InspectOptions {
    InspectFormat format = InspectFormat::Toon;
    bool include_anchors = false;
    bool include_details = false;
    size_t max_depth = 0; // 0 = unlimited; 1 = top-level nodes only
    std::string filter;   // glob (*, ?) or prefix on qualified node ID
    bool summary = false; // collapse expanded pattern/polymesh/use children
};

std::string inspect_scene(const eval::EvaluatedScene& scene, const InspectOptions& options = {});

// Checks non-whitespace Unicode codepoints in evaluated text nodes against each assigned font's
// SFNT cmap table. Emits W311 warnings (or E311 errors when strict == true).
void check_scene_glyphs(const eval::EvaluatedScene& scene, Diagnostics& diags, bool strict = false);

// Checks visible unclipped nodes against artboard bounds [0, 0, artboard_w, artboard_h].
// Suppresses warnings when scene.artboard_clip is true.
// Emits W410 warnings (or E410 errors when strict == true).
void check_scene_bounds(const eval::EvaluatedScene& scene, Diagnostics& diags, bool strict = false);

// Animation-aware bounds check: samples timeline keyframes when animated nodes are out of bounds
// at the evaluated timestamp, emitting N410 notes for nodes that animate into view and W410/E410
// for static or persistently out-of-bounds nodes.
void check_project_bounds(const ir::ProjectIR& project, const eval::EvalOptions& base_eval_opts,
                          const eval::EvaluatedScene& scene, Diagnostics& diags,
                          bool strict = false);

} // namespace codlustrator::inspect
