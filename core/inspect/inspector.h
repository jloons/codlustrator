#pragma once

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
};

std::string inspect_scene(const eval::EvaluatedScene& scene, const InspectOptions& options = {});

} // namespace codlustrator::inspect
