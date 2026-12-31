#pragma once

#include "common/diagnostics.h"
#include "eval/evaluated_scene.h"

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
};

std::string inspect_scene(const eval::EvaluatedScene& scene, const InspectOptions& options = {});

// Checks visible unclipped nodes against artboard bounds [0, 0, artboard_w, artboard_h].
// Emits W410 warnings (or E410 errors when strict == true).
void check_scene_bounds(const eval::EvaluatedScene& scene, Diagnostics& diags, bool strict = false);

} // namespace codlustrator::inspect
