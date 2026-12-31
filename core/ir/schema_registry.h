#pragma once

#include "common/diagnostics.h"
#include "ir/graphic.h"
#include "toon/doc_node.h"

#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace codlustrator::ir {

struct FieldSpec {
    std::string_view name;
    std::string_view type_desc;
    bool required = false;
    bool animatable = false;
};

struct ObjectSchema {
    std::string_view context_name;
    std::span<const FieldSpec> fields;
};

const ObjectSchema& manifest_schema() noexcept;
const ObjectSchema& manifest_paths_schema() noexcept;
const ObjectSchema& manifest_defaults_schema() noexcept;
const ObjectSchema& palette_schema() noexcept;
const ObjectSchema& palette_row_schema() noexcept;
const ObjectSchema& style_schema() noexcept;
const ObjectSchema& style_collection_schema() noexcept;
const ObjectSchema& style_entry_schema() noexcept;
const ObjectSchema& style_row_schema() noexcept;
const ObjectSchema& stroke_schema() noexcept;
const ObjectSchema& font_file_schema() noexcept;
const ObjectSchema& font_collection_schema() noexcept;
const ObjectSchema& font_row_schema() noexcept;
const ObjectSchema& graphic_schema(GraphicKind kind) noexcept;
const ObjectSchema& artboard_schema() noexcept;
const ObjectSchema& bounds_schema() noexcept;
const ObjectSchema& param_decl_schema() noexcept;
const ObjectSchema& anchor_link_schema() noexcept;
const ObjectSchema& path_command_row_schema() noexcept;
const ObjectSchema& point_object_schema() noexcept;
const ObjectSchema& timeline_schema() noexcept;
const ObjectSchema& track_schema() noexcept;
const ObjectSchema& keyframe_schema() noexcept;

const ObjectSchema* node_schema(std::string_view node_type) noexcept;

// Animatable property registry (single source of truth for loader and evaluator).
bool is_known_animatable_property(std::string_view prop) noexcept;
bool is_animatable_on_node(std::string_view node_type, std::string_view prop) noexcept;
std::vector<std::pair<std::string_view, std::string_view>> all_animatable_pairs();

// Validates that every key in `obj` exists in `schema`. Emits E220 errors with
// actionable "did you mean ...?" hints for unknown keys.
void validate_object_keys(const toon::DocNode& obj, const ObjectSchema& schema, Diagnostics& diags);

} // namespace codlustrator::ir
