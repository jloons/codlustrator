#pragma once

#include <cstdint>
#include <string>

namespace codelustrator {

struct SourceSpan {
    std::string file;
    uint32_t line = 0;   // 1-based; 0 = unknown/synthetic
    uint32_t col = 0;    // 1-based; 0 = unknown
    uint32_t length = 0;

    bool is_valid() const noexcept { return !file.empty() || line > 0; }
};

} // namespace codelustrator
