#pragma once

#include "common/result.h"

#include <cstddef>
#include <string>
#include <string_view>

namespace codlustrator::toon {

struct FormatOptions {
    bool fix_counts = false;
};

struct FormatResult {
    std::string formatted;
    bool changed = false;
    size_t fixed_count_headers = 0;
};

// Formats TOON source with canonical 2-space indentation, preserving '//' comments
// and single blank-line grouping. When fix_counts is true, recalculates '[N]' row/item
// counts on multiline tables, single-column multiline arrays, and inline primitive arrays.
// Always validates the formatted result via parse_string() so invalid TOON is never emitted.
Result<FormatResult> format_string(std::string_view source, std::string_view filename,
                                   const FormatOptions& options = {});

} // namespace codlustrator::toon
