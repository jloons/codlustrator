#pragma once

#include "common/result.h"
#include "eval/evaluated_scene.h"

#include <optional>
#include <string>
#include <vector>

namespace codlustrator::bake {

struct BakeOptions {
    std::optional<std::string> node_id; // Qualified node ID to emit as `kind: component`.
    bool bake_strokes = false;  // Materialize expanded brush strokes as filled `path` nodes.
    bool flat = false;          // Emit a single monolithic `.toon` file.
    bool keep_refs = false;     // Opt-in: keep original `use:` refs for unmodified components.
    std::string parts_dir_name; // Subdirectory name for extracted components (default: "parts").
};

struct BakedFile {
    std::string rel_path; // Relative to main output file's directory (e.g. "vine/leaf.toon").
    std::string content;
};

struct BakeResult {
    std::string main_content;
    std::vector<BakedFile> extra_files;
};

// Evaluates and serializes a scene (or subtree when `opts.node_id` is set) into standalone,
// round-trip parseable `.toon` with deformed/parametric geometry baked to compact cubic `path`
// nodes (`d: "M ... C ... Z"`) and `deform:` stripped. By default (`!opts.flat`), preserves
// modular component boundaries (`use:` and multi-instance `pattern:` items) as deduplicated
// `kind: component` files under `<parts_dir_name>/`.
Result<BakeResult> bake_scene(const eval::EvaluatedScene& scene, const BakeOptions& opts = {});

} // namespace codlustrator::bake
