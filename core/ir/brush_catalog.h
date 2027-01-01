#pragma once

#include "ir/resources.h"

#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace codlustrator::ir {

// Canonical brush medium enum strings (single source of truth).
std::span<const std::string_view> all_brush_mediums() noexcept;
std::optional<BrushMedium> parse_brush_medium(std::string_view name) noexcept;
std::string_view brush_medium_name(BrushMedium medium) noexcept;

// Canonical brush style & trait tags (single source of truth).
std::span<const std::string_view> all_brush_tags() noexcept;
bool is_canonical_brush_tag(std::string_view tag) noexcept;

// Helper names for brush types / modes.
std::string_view brush_type_name(BrushType type) noexcept;

// Built-in standard brush library (`@std/brushes/*`).
const std::vector<BrushIR>& std_brushes() noexcept;
const BrushIR* find_std_brush(std::string_view id) noexcept;

} // namespace codlustrator::ir
