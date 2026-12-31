#pragma once

#include "common/result.h"
#include "eval/evaluated_scene.h"
#include "eval/image_prober.h"
#include "eval/text_measurer.h"
#include "ir/project.h"

#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace codlustrator::eval {

struct EvalOptions {
    std::string entry; // Empty uses manifest.entries["default"]
    std::optional<double> dpi_override;
    std::optional<std::string> palette_override;
    std::vector<std::pair<std::string, std::string>> param_overrides;
    double time_sec = 0.0;
    bool strict = false;
    bool offline = false;
    std::optional<std::filesystem::path> cache_dir_override;
    const ITextMeasurer* text_measurer = nullptr;
    const IImageProber* image_prober = nullptr;
};

Result<EvaluatedScene> evaluate_project(const ir::ProjectIR& root_project,
                                        const EvalOptions& options = {});

} // namespace codlustrator::eval
