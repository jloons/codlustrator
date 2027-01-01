#pragma once

#include "common/diagnostics.h"
#include "common/result.h"
#include "eval/evaluated_scene.h"
#include "eval/evaluator.h"
#include "ir/project.h"

#include <cstddef>
#include <optional>
#include <string>

namespace codlustrator::inspect {

enum class InspectFormat {
    Toon,
    Json,
};

struct InfoOptions {
    InspectFormat format = InspectFormat::Toon;
    std::string entry; // Empty = all declared entries in manifest.entries
    std::optional<std::string> palette_override;
};

struct InspectOptions {
    InspectFormat format = InspectFormat::Toon;
    bool include_anchors = false;
    bool include_details = false;
    size_t max_depth = 0; // 0 = unlimited; 1 = top-level nodes only
    std::string filter;   // glob (*, ?) or prefix on qualified node ID
    bool summary = false; // collapse expanded pattern/polymesh/use children
};

// Produces a compact, read-only project summary (valid TOON or JSON) listing project metadata,
// palettes, declared entries (or a single selected entry), artboards, timelines, top-level
// node counts, and declared params without expanding child trees or initializing ThorVG.
Result<std::string> inspect_project_info(const ir::ProjectIR& project,
                                         const InfoOptions& options = {});

std::string inspect_scene(const eval::EvaluatedScene& scene, const InspectOptions& options = {});

// Checks non-whitespace Unicode codepoints in evaluated text nodes against each assigned font's
// SFNT cmap table. Emits W311 warnings (or E311 errors when strict == true).
void check_scene_glyphs(const eval::EvaluatedScene& scene, Diagnostics& diags, bool strict = false);

// Checks visible unclipped nodes against artboard bounds [0, 0, artboard_w, artboard_h].
// Suppresses warnings when scene.artboard_clip is true.
// Emits W410 warnings (or E410 errors when strict == true).
void check_scene_bounds(const eval::EvaluatedScene& scene, Diagnostics& diags, bool strict = false);

// Animation-aware bounds check: samples evenly spaced timeline timestamps (0%, 25%, 50%, 75%,
// 100%) when animated spatial nodes are present, emitting N410 notes for nodes that start outside
// and animate into view, W410/E410 for static or persistently out-of-bounds nodes, and W410/E410
// annotated with exit timestamp(s) when an in-view node leaves artboard bounds during the timeline.
void check_project_bounds(const ir::ProjectIR& project, const eval::EvalOptions& base_eval_opts,
                          const eval::EvaluatedScene& scene, Diagnostics& diags,
                          bool strict = false);

} // namespace codlustrator::inspect
