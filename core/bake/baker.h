#pragma once

#include "common/result.h"
#include "eval/evaluated_scene.h"

#include <optional>
#include <string>

namespace codlustrator::bake {

struct BakeOptions {
    std::optional<std::string> node_id; // Qualified node ID to emit as `kind: component`.
    bool bake_strokes = false;          // Materialize expanded brush strokes as filled `path` nodes.
};

// Evaluates and serializes a scene (or subtree when `opts.node_id` is set) into standalone,
// round-trip parseable `.toon` with deformed/parametric geometry baked to compact cubic `path`
// nodes (`d: "M ... C ... Z"`) and `deform:` stripped.
Result<std::string> bake_scene_to_toon(const eval::EvaluatedScene& scene,
                                       const BakeOptions& opts = {});

} // namespace codlustrator::bake
