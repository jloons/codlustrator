#pragma once

#include <string_view>

namespace codelustrator {

inline constexpr std::string_view kVersion = "0.1.0-dev";

std::string_view version_string() noexcept;

} // namespace codelustrator
