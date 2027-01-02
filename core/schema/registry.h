#pragma once

#include "common/diagnostics.h"
#include "ir/graphic.h"
#include "toon/codec.h"
#include "toon/doc_node.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace codlustrator::schema {

using FieldSpec = toon::FieldMeta;
using ObjectSchema = toon::ObjectSchema;

// Authoritative ObjectSchema accessors derived directly from core/schema/codecs.
ObjectSchema manifest_schema() noexcept;
ObjectSchema manifest_paths_schema() noexcept;
ObjectSchema manifest_defaults_schema() noexcept;
ObjectSchema palette_schema() noexcept;
ObjectSchema palette_row_schema() noexcept;
ObjectSchema style_schema() noexcept;
ObjectSchema style_collection_schema() noexcept;
ObjectSchema style_entry_schema() noexcept;
ObjectSchema style_row_schema() noexcept;
ObjectSchema stroke_schema() noexcept;
ObjectSchema brush_schema() noexcept;
ObjectSchema brush_collection_schema() noexcept;
ObjectSchema brush_entry_schema() noexcept;
ObjectSchema brush_variant_schema() noexcept;
ObjectSchema brush_profile_row_schema() noexcept;
ObjectSchema brush_group_schema() noexcept;
ObjectSchema font_file_schema() noexcept;
ObjectSchema font_collection_schema() noexcept;
ObjectSchema font_row_schema() noexcept;
ObjectSchema graphic_schema(ir::GraphicKind kind) noexcept;
ObjectSchema artboard_schema() noexcept;
ObjectSchema bounds_schema() noexcept;
ObjectSchema param_decl_schema() noexcept;
ObjectSchema anchor_link_schema() noexcept;
ObjectSchema path_command_row_schema() noexcept;
ObjectSchema path_point_row_schema() noexcept;
ObjectSchema path_segment_schema() noexcept;
ObjectSchema sway_deform_schema() noexcept;
ObjectSchema wave_deform_schema() noexcept;
ObjectSchema bend_deform_schema() noexcept;
ObjectSchema bulge_deform_schema() noexcept;
ObjectSchema taper_deform_schema() noexcept;
ObjectSchema twist_deform_schema() noexcept;
ObjectSchema skew_deform_schema() noexcept;
ObjectSchema roughen_deform_schema() noexcept;
ObjectSchema lattice_deform_schema() noexcept;
ObjectSchema lattice_point_row_schema() noexcept;
ObjectSchema pins_deform_schema() noexcept;
ObjectSchema pin_row_schema() noexcept;
ObjectSchema spine_deform_schema() noexcept;
ObjectSchema point_object_schema() noexcept;
ObjectSchema timeline_schema() noexcept;
ObjectSchema track_schema() noexcept;
ObjectSchema keyframe_schema() noexcept;
ObjectSchema linear_gradient_schema() noexcept;
ObjectSchema radial_gradient_schema() noexcept;
ObjectSchema conic_gradient_schema() noexcept;
ObjectSchema gradient_stop_row_schema() noexcept;
ObjectSchema freeform_gradient_schema() noexcept;
ObjectSchema freeform_point_row_schema() noexcept;
ObjectSchema mesh_gradient_schema() noexcept;
ObjectSchema mesh_point_row_schema() noexcept;
ObjectSchema image_fill_schema() noexcept;
ObjectSchema halftone_fill_schema() noexcept;
ObjectSchema hatch_fill_schema() noexcept;
ObjectSchema mask_schema() noexcept;
ObjectSchema drop_shadow_effect_schema() noexcept;
ObjectSchema inner_shadow_effect_schema() noexcept;
ObjectSchema outer_glow_effect_schema() noexcept;
ObjectSchema inner_glow_effect_schema() noexcept;
ObjectSchema blur_effect_schema() noexcept;
ObjectSchema grain_effect_schema() noexcept;
ObjectSchema pattern_override_schema() noexcept;
ObjectSchema polymesh_vertex_row_schema() noexcept;
ObjectSchema polymesh_face_row_schema() noexcept;

std::optional<ObjectSchema> node_schema(std::string_view node_type) noexcept;

enum class GradientTrackTarget {
    Fill,
    StrokeColor,
};

enum class GradientTrackField {
    Angle,
    FromX,
    FromY,
    ToX,
    ToY,
    CenterX,
    CenterY,
    R,
    Rx,
    Ry,
    FocalX,
    FocalY,
    Fr,
    StopColor,
    StopOffset,
    PointColor,
    PointX,
    PointY,
    PointWeight,
    OffsetX,
    OffsetY,
    Scale,
    Rotate,
    Spacing,
    Radius,
    RadiusFrom,
    RadiusTo,
    FadeAngle,
    LineWidth,
    CrossAngle,
    Color,
    Background,
};

struct ParsedGradientTrackProp {
    GradientTrackTarget target = GradientTrackTarget::Fill;
    GradientTrackField field = GradientTrackField::Angle;
    size_t index = 0;
};

enum class EffectTrackField {
    Blur,
    Sigma,
    Opacity,
    Color,
    OffsetX,
    OffsetY,
    Distance,
    Angle,
    Amount,
    Scale,
    Seed,
};

struct ParsedEffectTrackProp {
    size_t index = 0;
    EffectTrackField field = EffectTrackField::Blur;
};

struct ParsedPolyMeshTrackProp {
    std::string vertex_id;
    bool is_y = false;
};

enum class PathPointTrackField {
    X,
    Y,
    InX,
    InY,
    OutX,
    OutY,
};

struct ParsedPathPointTrackProp {
    std::string point_id;
    PathPointTrackField field = PathPointTrackField::X;
};

enum class DeformTrackField {
    Amplitude,
    Power,
    Frequency,
    Phase,
    Angle,
    Amount,
    Center,
    Detail,
    PointX,
    PointY,
    PinX,
    PinY,
    PinRotate,
};

struct ParsedDeformTrackProp {
    size_t index = 0;
    DeformTrackField field = DeformTrackField::Amplitude;
    std::string item_id;
};

std::optional<ParsedGradientTrackProp> parse_gradient_track_prop(std::string_view prop) noexcept;
std::optional<ParsedEffectTrackProp> parse_effect_track_prop(std::string_view prop) noexcept;
std::optional<ParsedPolyMeshTrackProp> parse_polymesh_track_prop(std::string_view prop);
std::optional<ParsedPathPointTrackProp> parse_path_point_track_prop(std::string_view prop);
std::optional<ParsedDeformTrackProp> parse_deform_track_prop(std::string_view prop);

// Animatable property registry (single source of truth for loader and evaluator).
bool is_known_animatable_property(std::string_view prop) noexcept;
bool is_animatable_on_node(std::string_view node_type, std::string_view prop) noexcept;
std::vector<std::pair<std::string_view, std::string_view>> all_animatable_pairs();

// Programmatic introspection APIs (drives `codlustrator schema`, docs sync, and anti-drift tests).
std::vector<std::string_view> all_entity_kinds();
std::vector<std::string_view> all_param_types();
std::vector<std::string_view> all_node_types();
std::vector<std::string_view> all_gradient_types();
std::vector<std::string_view> all_procedural_fill_types();
std::vector<std::string_view> all_effect_types();
std::vector<std::string_view> all_deform_types();
std::vector<std::string_view> all_mask_methods();
std::vector<std::string_view> all_blend_modes();
std::vector<std::string_view> all_expression_functions();
std::vector<std::string_view> all_schema_topics();
std::optional<ObjectSchema> schema_by_topic(std::string_view topic) noexcept;

std::string format_schema_overview();
std::optional<std::string> format_schema_topic(std::string_view topic);
std::string suggest_schema_topic(std::string_view unknown_topic);
std::string format_schema_markdown_reference();
std::string format_subschema_markdown_reference();
std::string format_animatable_markdown_reference();

// Validates that every key in `obj` exists in `schema`. Emits E220 errors with
// actionable "did you mean ...?" hints for unknown keys.
void validate_object_keys(const toon::DocNode& obj, const ObjectSchema& schema, Diagnostics& diags);

} // namespace codlustrator::schema
