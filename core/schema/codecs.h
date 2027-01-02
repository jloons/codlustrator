#pragma once

#include "common/diagnostics.h"
#include "ir/anchor.h"
#include "ir/deform.h"
#include "ir/effects.h"
#include "ir/graphic.h"
#include "ir/node.h"
#include "ir/paint.h"
#include "ir/prop.h"
#include "ir/resources.h"
#include "ir/timeline.h"
#include "toon/codec.h"
#include "toon/doc_node.h"

#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace codlustrator::schema {

struct DecodeContext {
    std::unordered_map<std::string, SourceSpan>* seen_ids = nullptr;
    bool allow_raster_gradients = true;
    const std::unordered_set<std::string>* parent_custom_brush_tags = nullptr;
    ir::GraphicKind current_graphic_kind = ir::GraphicKind::Scene;
    bool has_flat_stroke = false;
    std::string_view current_brush_id;
    std::unordered_set<std::string> allowed_custom_brush_tags;
};

// Shared primitive decoders.
std::string node_to_raw_text(const toon::DocNode& node);
ir::LengthProp parse_length_prop(const toon::DocNode& node);
ir::NumberProp parse_number_prop(const toon::DocNode& node);
ir::AngleProp parse_angle_prop(const toon::DocNode& node);
ir::ColorProp parse_color_prop(const toon::DocNode& node);
ir::StringProp parse_string_prop(const toon::DocNode& node);
ir::BoolProp parse_bool_prop(const toon::DocNode& node);
ir::NumberProp parse_italic_prop(const toon::DocNode& node);
std::optional<double> parse_time_seconds(std::string_view sv) noexcept;
std::optional<ir::EasingIR> parse_easing_spec(std::string_view sv);
bool parse_vec2_length(const toon::DocNode& node, std::string_view label,
                       std::optional<ir::LengthProp>& out_x, std::optional<ir::LengthProp>& out_y,
                       Diagnostics& diags);
bool is_point_var_ref(const toon::DocNode& node) noexcept;

// High-level compound decoders used by core/loader/project_loader.cpp.
std::optional<ir::OriginIR> parse_origin(const toon::DocNode& n, Diagnostics& diags);
std::vector<ir::AnchorDeclIR> parse_anchors(const toon::DocNode& anchors_node, Diagnostics& diags);
std::optional<ir::AnchorLinkIR> parse_anchor_link(const toon::DocNode& link_node,
                                                  ir::AnchorMode mode, Diagnostics& diags);
std::vector<ir::ParamBindingIR> parse_with_bindings(const toon::DocNode& with_node,
                                                    Diagnostics& diags);
std::vector<ir::SlotBindingIR> parse_slot_bindings(const toon::DocNode& slots_node,
                                                   DecodeContext& ctx, Diagnostics& diags);
std::optional<ir::PaintIR> parse_paint_prop(const toon::DocNode& node, bool allow_raster_gradients,
                                            Diagnostics& diags);
ir::StrokeIR parse_stroke(const toon::DocNode& node, Diagnostics& diags);
ir::StrokeIR parse_flat_stroke_fields(const toon::DocNode& obj, bool& out_has_flat,
                                      Diagnostics& diags);
std::vector<ir::EffectIR> parse_effects_list(const toon::DocNode& list_node, Diagnostics& diags);
std::vector<ir::DeformIR> parse_deforms_list(const toon::DocNode& list_node, Diagnostics& diags);
std::optional<ir::PathDataIR> parse_path_data(const toon::DocNode& node, Diagnostics& diags);
std::optional<ir::NodeIR> parse_node(const toon::DocNode& obj, DecodeContext& ctx,
                                     Diagnostics& diags);
std::vector<ir::NodeIR> parse_node_list(const toon::DocNode& list_node, DecodeContext& ctx,
                                        Diagnostics& diags);
std::optional<ir::TimelineIR> parse_timeline(const toon::DocNode& tl_node, Diagnostics& diags);
ir::ManifestIR parse_manifest(const toon::DocNode& root, Diagnostics& diags);
ir::StyleIR parse_style_obj(std::string id, const toon::DocNode& obj,
                            const toon::ObjectCodec<ir::StyleIR, DecodeContext>& codec,
                            Diagnostics& diags);
std::optional<ir::BrushIR> parse_brush_obj(
    std::string id, const toon::DocNode& obj,
    const toon::ObjectCodec<ir::BrushIR, DecodeContext>& codec,
    const std::unordered_set<std::string>& parent_custom, Diagnostics& diags);
std::optional<ir::FontDeclIR> parse_font_entry(
    std::string id, const toon::DocNode& obj,
    const toon::ObjectCodec<ir::FontDeclIR, DecodeContext>& codec, Diagnostics& diags);
void validate_brush_tags(const std::vector<std::string>& tags,
                         const std::unordered_set<std::string>& allowed_custom,
                         const SourceSpan& span, Diagnostics& diags);
std::optional<std::pair<double, double>> parse_recommended_width(const toon::DocNode& node,
                                                                 Diagnostics& diags);
std::vector<std::string> parse_string_list(const toon::DocNode& node, std::string_view field_name,
                                           Diagnostics& diags);

// Placeholder tags for collection/schema-only contexts.
struct PaletteRowTarget {
    ir::PaletteColorIR row;
};
struct BrushProfileRowTarget {
    ir::WidthProfileSampleIR row;
};
struct MaskTarget {
    ir::MaskIR mask;
};

// ObjectCodec single-source-of-truth definitions (drive both decode() and schema()).
const toon::ObjectCodec<ir::ManifestIR, DecodeContext>& manifest_codec();
const toon::ObjectCodec<ir::PathsIR, DecodeContext>& manifest_paths_codec();
const toon::ObjectCodec<ir::DefaultsIR, DecodeContext>& manifest_defaults_codec();
const toon::ObjectCodec<ir::PaletteIR, DecodeContext>& palette_codec();
const toon::ObjectCodec<ir::PaletteColorIR, DecodeContext>& palette_row_codec();
const toon::ObjectCodec<ir::StyleIR, DecodeContext>& style_codec();
const toon::ObjectCodec<ir::StyleIR, DecodeContext>& style_collection_codec();
const toon::ObjectCodec<ir::StyleIR, DecodeContext>& style_entry_codec();
const toon::ObjectCodec<ir::StyleIR, DecodeContext>& style_row_codec();
const toon::ObjectCodec<ir::StrokeIR, DecodeContext>& stroke_codec();
const toon::ObjectCodec<ir::BrushIR, DecodeContext>& brush_codec();
const toon::ObjectCodec<ir::BrushIR, DecodeContext>& brush_collection_codec();
const toon::ObjectCodec<ir::BrushIR, DecodeContext>& brush_entry_codec();
const toon::ObjectCodec<ir::BrushVariantIR, DecodeContext>& brush_variant_codec();
const toon::ObjectCodec<ir::WidthProfileSampleIR, DecodeContext>& brush_profile_row_codec();
const toon::ObjectCodec<ir::BrushGroupIR, DecodeContext>& brush_group_codec();
const toon::ObjectCodec<ir::FontDeclIR, DecodeContext>& font_file_codec();
const toon::ObjectCodec<ir::FontDeclIR, DecodeContext>& font_collection_codec();
const toon::ObjectCodec<ir::FontDeclIR, DecodeContext>& font_row_codec();
const toon::ObjectCodec<ir::GraphicIR, DecodeContext>& graphic_codec(ir::GraphicKind kind);
const toon::ObjectCodec<ir::ArtboardIR, DecodeContext>& artboard_codec();
const toon::ObjectCodec<ir::BoundsIR, DecodeContext>& bounds_codec();
const toon::ObjectCodec<ir::ParamDeclIR, DecodeContext>& param_decl_codec();
const toon::ObjectCodec<ir::AnchorLinkIR, DecodeContext>& anchor_link_codec();
const toon::ObjectCodec<ir::PathCommandIR, DecodeContext>& path_command_row_codec();
const toon::ObjectCodec<ir::PathPointIR, DecodeContext>& path_point_row_codec();
const toon::ObjectCodec<ir::PathSegmentIR, DecodeContext>& path_segment_codec();
const toon::ObjectCodec<ir::SwayDeformIR, DecodeContext>& sway_deform_codec();
const toon::ObjectCodec<ir::WaveDeformIR, DecodeContext>& wave_deform_codec();
const toon::ObjectCodec<ir::BendDeformIR, DecodeContext>& bend_deform_codec();
const toon::ObjectCodec<ir::BulgeDeformIR, DecodeContext>& bulge_deform_codec();
const toon::ObjectCodec<ir::TaperDeformIR, DecodeContext>& taper_deform_codec();
const toon::ObjectCodec<ir::TwistDeformIR, DecodeContext>& twist_deform_codec();
const toon::ObjectCodec<ir::SkewDeformIR, DecodeContext>& skew_deform_codec();
const toon::ObjectCodec<ir::RoughenDeformIR, DecodeContext>& roughen_deform_codec();
const toon::ObjectCodec<ir::LatticeDeformIR, DecodeContext>& lattice_deform_codec();
const toon::ObjectCodec<ir::LatticePointIR, DecodeContext>& lattice_point_row_codec();
const toon::ObjectCodec<ir::PinsDeformIR, DecodeContext>& pins_deform_codec();
const toon::ObjectCodec<ir::PinControlIR, DecodeContext>& pin_row_codec();
const toon::ObjectCodec<ir::SpineDeformIR, DecodeContext>& spine_deform_codec();
const toon::ObjectCodec<ir::PointExprIR, DecodeContext>& point_object_codec();
const toon::ObjectCodec<ir::TimelineIR, DecodeContext>& timeline_codec();
const toon::ObjectCodec<ir::TrackIR, DecodeContext>& track_codec();
const toon::ObjectCodec<ir::KeyframeIR, DecodeContext>& keyframe_codec();
const toon::ObjectCodec<ir::LinearGradientIR, DecodeContext>& linear_gradient_codec();
const toon::ObjectCodec<ir::RadialGradientIR, DecodeContext>& radial_gradient_codec();
const toon::ObjectCodec<ir::ConicGradientIR, DecodeContext>& conic_gradient_codec();
const toon::ObjectCodec<ir::GradientStopIR, DecodeContext>& gradient_stop_row_codec();
const toon::ObjectCodec<ir::FreeformGradientIR, DecodeContext>& freeform_gradient_codec();
const toon::ObjectCodec<ir::FreeformPointIR, DecodeContext>& freeform_point_row_codec();
const toon::ObjectCodec<ir::MeshGradientIR, DecodeContext>& mesh_gradient_codec();
const toon::ObjectCodec<ir::MeshPointIR, DecodeContext>& mesh_point_row_codec();
const toon::ObjectCodec<ir::ImageFillIR, DecodeContext>& image_fill_codec();
const toon::ObjectCodec<ir::HalftoneFillIR, DecodeContext>& halftone_fill_codec();
const toon::ObjectCodec<ir::HatchFillIR, DecodeContext>& hatch_fill_codec();
const toon::ObjectCodec<ir::MaskIR, DecodeContext>& mask_codec();
const toon::ObjectCodec<ir::DropShadowEffectIR, DecodeContext>& drop_shadow_effect_codec();
const toon::ObjectCodec<ir::InnerShadowEffectIR, DecodeContext>& inner_shadow_effect_codec();
const toon::ObjectCodec<ir::OuterGlowEffectIR, DecodeContext>& outer_glow_effect_codec();
const toon::ObjectCodec<ir::InnerGlowEffectIR, DecodeContext>& inner_glow_effect_codec();
const toon::ObjectCodec<ir::BlurEffectIR, DecodeContext>& blur_effect_codec();
const toon::ObjectCodec<ir::GrainEffectIR, DecodeContext>& grain_effect_codec();
const toon::ObjectCodec<ir::PatternOverrideIR, DecodeContext>& pattern_override_codec();
const toon::ObjectCodec<ir::PolyMeshVertexIR, DecodeContext>& polymesh_vertex_row_codec();
const toon::ObjectCodec<ir::PolyMeshFaceIR, DecodeContext>& polymesh_face_row_codec();

// Per-node codecs (common node fields + payload fields).
const toon::ObjectCodec<ir::NodeIR, DecodeContext>& rect_node_codec();
const toon::ObjectCodec<ir::NodeIR, DecodeContext>& circle_node_codec();
const toon::ObjectCodec<ir::NodeIR, DecodeContext>& ellipse_node_codec();
const toon::ObjectCodec<ir::NodeIR, DecodeContext>& line_node_codec();
const toon::ObjectCodec<ir::NodeIR, DecodeContext>& polygon_node_codec();
const toon::ObjectCodec<ir::NodeIR, DecodeContext>& path_node_codec();
const toon::ObjectCodec<ir::NodeIR, DecodeContext>& text_node_codec();
const toon::ObjectCodec<ir::NodeIR, DecodeContext>& image_node_codec();
const toon::ObjectCodec<ir::NodeIR, DecodeContext>& group_node_codec();
const toon::ObjectCodec<ir::NodeIR, DecodeContext>& use_node_codec();
const toon::ObjectCodec<ir::NodeIR, DecodeContext>& slot_node_codec();
const toon::ObjectCodec<ir::NodeIR, DecodeContext>& pattern_node_codec();
const toon::ObjectCodec<ir::NodeIR, DecodeContext>& polymesh_node_codec();

// Contextual hint hook for unknown-key diagnostics (E220).
std::string suggest_schema_key_hint(std::string_view key, const toon::ObjectSchema& schema);

} // namespace codlustrator::schema
