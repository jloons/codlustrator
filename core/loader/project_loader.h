#pragma once

#include "common/result.h"
#include "ir/project.h"

#include <filesystem>

namespace codelustrator::loader {

Result<ir::ProjectIR> load_project(const std::filesystem::path& project_dir);

} // namespace codelustrator::loader
