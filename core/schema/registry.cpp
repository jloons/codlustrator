#include "schema/registry.h"

#include "expr/evaluator.h"
#include "ir/brush_catalog.h"
#include "schema/codecs.h"
#include "schema/enums.h"

#include <array>
#include <charconv>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace codlustrator::schema {

namespace {

// Compile-time exhaustive switch guard: adding a new enumerator in core/ir/*.h
// triggers a -Wswitch compiler warning until registered in core/schema/enums.h.
template <typename E, size_t N>
constexpr bool check_enum_entry(const toon::EnumSpec<E, N>& spec, E v) noexcept {
    return !spec.name_of(v).empty();
}

[[maybe_unused]] constexpr bool verify_enum_coverage(
    ir::GraphicKind gk, ir::ParamType pt, ir::BlendMode bm, ir::MaskMethod mm,
    ir::BlurDirection bd, ir::GrainBlend gb, ir::GradientSpread gs, ir::MeshInterpolation mi,
    ir::ImageFit imf, ir::ImageFilter imfl, ir::HalftoneShape hs, ir::HalftoneFadeMode hf,
    ir::FillRule fr, ir::TextAlign ta, ir::TextWrapMode tw, ir::TextPathSide tps,
    ir::TextPathOverflow tpo, ir::TextBaseline tb, ir::TextBoxMode tbx, ir::StrokeOrder so,
    ir::StrokeAlign sa, ir::BrushType bt, ir::BrushMedium bmed, ir::BrushInterpolation bi,
    ir::ArtBrushBodyMode abm, ir::PathCurveMode pcm, ir::PatternMode pm, ir::DeformAnchor da,
    ir::DeformAxis dx, ir::DeformFade df, ir::DeformInterpolation di, ir::FontSource fs) noexcept {
    bool ok = true;
    switch (gk) {
        case ir::GraphicKind::Scene:
        case ir::GraphicKind::Template:
        case ir::GraphicKind::Component: ok &= check_enum_entry(kGraphicKindSpec, gk); break;
    }
    switch (pt) {
        case ir::ParamType::Length:
        case ir::ParamType::Number:
        case ir::ParamType::String:
        case ir::ParamType::Color:
        case ir::ParamType::Bool:
        case ir::ParamType::Palette:
        case ir::ParamType::Font:
        case ir::ParamType::Style:
        case ir::ParamType::Brush: ok &= check_enum_entry(kParamTypeSpec, pt); break;
    }
    switch (bm) {
        case ir::BlendMode::Normal:
        case ir::BlendMode::Multiply:
        case ir::BlendMode::Screen:
        case ir::BlendMode::Overlay:
        case ir::BlendMode::Darken:
        case ir::BlendMode::Lighten:
        case ir::BlendMode::ColorDodge:
        case ir::BlendMode::ColorBurn:
        case ir::BlendMode::HardLight:
        case ir::BlendMode::SoftLight:
        case ir::BlendMode::Difference:
        case ir::BlendMode::Exclusion:
        case ir::BlendMode::Hue:
        case ir::BlendMode::Saturation:
        case ir::BlendMode::Color:
        case ir::BlendMode::Luminosity:
        case ir::BlendMode::Add: ok &= check_enum_entry(kBlendModeSpec, bm); break;
    }
    switch (mm) {
        case ir::MaskMethod::Alpha:
        case ir::MaskMethod::InvAlpha:
        case ir::MaskMethod::Luma:
        case ir::MaskMethod::InvLuma:
        case ir::MaskMethod::Add:
        case ir::MaskMethod::Subtract:
        case ir::MaskMethod::Intersect:
        case ir::MaskMethod::Difference:
        case ir::MaskMethod::Lighten:
        case ir::MaskMethod::Darken: ok &= check_enum_entry(kMaskMethodSpec, mm); break;
    }
    switch (bd) {
        case ir::BlurDirection::Both:
        case ir::BlurDirection::Horizontal:
        case ir::BlurDirection::Vertical: ok &= check_enum_entry(kBlurDirectionSpec, bd); break;
    }
    switch (gb) {
        case ir::GrainBlend::Overlay:
        case ir::GrainBlend::SoftLight:
        case ir::GrainBlend::Multiply: ok &= check_enum_entry(kGrainBlendSpec, gb); break;
    }
    switch (gs) {
        case ir::GradientSpread::Pad:
        case ir::GradientSpread::Reflect:
        case ir::GradientSpread::Repeat: ok &= check_enum_entry(kGradientSpreadSpec, gs); break;
    }
    switch (mi) {
        case ir::MeshInterpolation::Smooth:
        case ir::MeshInterpolation::Linear:
            ok &= check_enum_entry(kMeshInterpolationSpec, mi);
            break;
    }
    switch (imf) {
        case ir::ImageFit::Contain:
        case ir::ImageFit::Cover:
        case ir::ImageFit::Stretch: ok &= check_enum_entry(kImageFitSpec, imf); break;
    }
    switch (imfl) {
        case ir::ImageFilter::Bilinear:
        case ir::ImageFilter::Nearest: ok &= check_enum_entry(kImageFilterSpec, imfl); break;
    }
    switch (hs) {
        case ir::HalftoneShape::Circle:
        case ir::HalftoneShape::Diamond:
        case ir::HalftoneShape::Square: ok &= check_enum_entry(kHalftoneShapeSpec, hs); break;
    }
    switch (hf) {
        case ir::HalftoneFadeMode::Linear:
        case ir::HalftoneFadeMode::Radial:
            ok &= check_enum_entry(kHalftoneFadeModeSpec, hf);
            break;
    }
    switch (fr) {
        case ir::FillRule::NonZero:
        case ir::FillRule::EvenOdd: ok &= check_enum_entry(kFillRuleSpec, fr); break;
    }
    switch (ta) {
        case ir::TextAlign::Left:
        case ir::TextAlign::Center:
        case ir::TextAlign::Right: ok &= check_enum_entry(kTextAlignSpec, ta); break;
    }
    switch (tw) {
        case ir::TextWrapMode::None:
        case ir::TextWrapMode::Word:
        case ir::TextWrapMode::Character:
        case ir::TextWrapMode::Smart:
        case ir::TextWrapMode::Ellipsis: ok &= check_enum_entry(kTextWrapModeSpec, tw); break;
    }
    switch (tps) {
        case ir::TextPathSide::Left:
        case ir::TextPathSide::Right: ok &= check_enum_entry(kTextPathSideSpec, tps); break;
    }
    switch (tpo) {
        case ir::TextPathOverflow::Auto: break; // internal sentinel
        case ir::TextPathOverflow::Clip:
        case ir::TextPathOverflow::Wrap:
        case ir::TextPathOverflow::Extend:
            ok &= check_enum_entry(kTextPathOverflowSpec, tpo);
            break;
    }
    switch (tb) {
        case ir::TextBaseline::Alphabetic:
        case ir::TextBaseline::Middle:
        case ir::TextBaseline::Top:
        case ir::TextBaseline::Bottom: ok &= check_enum_entry(kTextBaselineSpec, tb); break;
    }
    switch (tbx) {
        case ir::TextBoxMode::Cap:
        case ir::TextBoxMode::Ascent:
        case ir::TextBoxMode::Tight: ok &= check_enum_entry(kTextBoxModeSpec, tbx); break;
    }
    switch (so) {
        case ir::StrokeOrder::Over:
        case ir::StrokeOrder::Under: ok &= check_enum_entry(kStrokeOrderSpec, so); break;
    }
    switch (sa) {
        case ir::StrokeAlign::Center:
        case ir::StrokeAlign::Inside:
        case ir::StrokeAlign::Outside:
        case ir::StrokeAlign::Left:
        case ir::StrokeAlign::Right: ok &= check_enum_entry(kStrokeAlignSpec, sa); break;
    }
    switch (bt) {
        case ir::BrushType::WidthProfile:
        case ir::BrushType::Calligraphic:
        case ir::BrushType::ArtBrush: ok &= check_enum_entry(kBrushTypeSpec, bt); break;
    }
    switch (bmed) {
        case ir::BrushMedium::Ink:
        case ir::BrushMedium::Pen:
        case ir::BrushMedium::Marker:
        case ir::BrushMedium::Pencil:
        case ir::BrushMedium::Charcoal:
        case ir::BrushMedium::Paint:
        case ir::BrushMedium::Pastel:
        case ir::BrushMedium::Geometric: ok &= check_enum_entry(kBrushMediumSpec, bmed); break;
    }
    switch (bi) {
        case ir::BrushInterpolation::Smooth:
        case ir::BrushInterpolation::Linear:
            ok &= check_enum_entry(kBrushInterpolationSpec, bi);
            break;
    }
    switch (abm) {
        case ir::ArtBrushBodyMode::Stretch:
        case ir::ArtBrushBodyMode::Repeat:
            ok &= check_enum_entry(kArtBrushBodyModeSpec, abm);
            break;
    }
    switch (pcm) {
        case ir::PathCurveMode::Smooth:
        case ir::PathCurveMode::Polyline: ok &= check_enum_entry(kPathCurveModeSpec, pcm); break;
    }
    switch (pm) {
        case ir::PatternMode::Linear:
        case ir::PatternMode::Polar:
        case ir::PatternMode::Grid:
        case ir::PatternMode::Path:
        case ir::PatternMode::Items: ok &= check_enum_entry(kPatternModeSpec, pm); break;
    }
    switch (da) {
        case ir::DeformAnchor::Start:
        case ir::DeformAnchor::Center:
        case ir::DeformAnchor::End: ok &= check_enum_entry(kDeformAnchorSpec, da); break;
    }
    switch (dx) {
        case ir::DeformAxis::X:
        case ir::DeformAxis::Y:
        case ir::DeformAxis::Normal: ok &= check_enum_entry(kDeformAxisSpec, dx); break;
    }
    switch (df) {
        case ir::DeformFade::None:
        case ir::DeformFade::Start:
        case ir::DeformFade::End:
        case ir::DeformFade::Both: ok &= check_enum_entry(kDeformFadeSpec, df); break;
    }
    switch (di) {
        case ir::DeformInterpolation::Smooth:
        case ir::DeformInterpolation::Linear:
            ok &= check_enum_entry(kDeformInterpolationSpec, di);
            break;
    }
    switch (fs) {
        case ir::FontSource::File:
        case ir::FontSource::System: ok &= check_enum_entry(kFontSourceSpec, fs); break;
    }
    return ok;
}

std::string join_csv(const std::vector<std::string_view>& items) {
    std::string out;
    for (size_t i = 0; i < items.size(); ++i) {
        if (i > 0) out += ", ";
        out += "`";
        out += items[i];
        out += "`";
    }
    return out;
}

std::string join_csv_unique(const std::vector<std::string>& items) {
    std::string out;
    for (size_t i = 0; i < items.size(); ++i) {
        if (i > 0) out += ", ";
        out += "`";
        out += items[i];
        out += "`";
    }
    return out;
}

void push_unique(std::vector<std::string>& vec, const std::string& val) {
    for (const auto& existing : vec) {
        if (existing == val) return;
    }
    vec.push_back(val);
}

void collect_animatable_fields(const ObjectSchema& s, std::string_view prefix,
                               std::vector<std::string>& out,
                               std::initializer_list<std::string_view> skip = {}) {
    for (const auto& f : s.fields) {
        if (!f.animatable) continue;
        bool skipped = false;
        for (std::string_view sk : skip) {
            if (f.name == sk) {
                skipped = true;
                break;
            }
        }
        if (skipped) continue;
        push_unique(out, std::string(prefix) + std::string(f.name));
    }
}

} // namespace

ObjectSchema manifest_schema() noexcept { return manifest_codec().schema(); }
ObjectSchema manifest_paths_schema() noexcept { return manifest_paths_codec().schema(); }
ObjectSchema manifest_defaults_schema() noexcept { return manifest_defaults_codec().schema(); }
ObjectSchema palette_schema() noexcept { return palette_codec().schema(); }
ObjectSchema palette_row_schema() noexcept { return palette_row_codec().schema(); }
ObjectSchema style_schema() noexcept { return style_codec().schema(); }
ObjectSchema style_collection_schema() noexcept { return style_collection_codec().schema(); }
ObjectSchema style_entry_schema() noexcept { return style_entry_codec().schema(); }
ObjectSchema style_row_schema() noexcept { return style_row_codec().schema(); }
ObjectSchema stroke_schema() noexcept { return stroke_codec().schema(); }
ObjectSchema brush_schema() noexcept { return brush_codec().schema(); }
ObjectSchema brush_collection_schema() noexcept { return brush_collection_codec().schema(); }
ObjectSchema brush_entry_schema() noexcept { return brush_entry_codec().schema(); }
ObjectSchema brush_variant_schema() noexcept { return brush_variant_codec().schema(); }
ObjectSchema brush_profile_row_schema() noexcept { return brush_profile_row_codec().schema(); }
ObjectSchema brush_group_schema() noexcept { return brush_group_codec().schema(); }
ObjectSchema font_file_schema() noexcept { return font_file_codec().schema(); }
ObjectSchema font_collection_schema() noexcept { return font_collection_codec().schema(); }
ObjectSchema font_row_schema() noexcept { return font_row_codec().schema(); }
ObjectSchema graphic_schema(ir::GraphicKind kind) noexcept { return graphic_codec(kind).schema(); }
ObjectSchema artboard_schema() noexcept { return artboard_codec().schema(); }
ObjectSchema bounds_schema() noexcept { return bounds_codec().schema(); }
ObjectSchema param_decl_schema() noexcept { return param_decl_codec().schema(); }
ObjectSchema anchor_link_schema() noexcept { return anchor_link_codec().schema(); }
ObjectSchema path_command_row_schema() noexcept { return path_command_row_codec().schema(); }
ObjectSchema path_point_row_schema() noexcept { return path_point_row_codec().schema(); }
ObjectSchema path_segment_schema() noexcept { return path_segment_codec().schema(); }
ObjectSchema sway_deform_schema() noexcept { return sway_deform_codec().schema(); }
ObjectSchema wave_deform_schema() noexcept { return wave_deform_codec().schema(); }
ObjectSchema bend_deform_schema() noexcept { return bend_deform_codec().schema(); }
ObjectSchema bulge_deform_schema() noexcept { return bulge_deform_codec().schema(); }
ObjectSchema taper_deform_schema() noexcept { return taper_deform_codec().schema(); }
ObjectSchema twist_deform_schema() noexcept { return twist_deform_codec().schema(); }
ObjectSchema skew_deform_schema() noexcept { return skew_deform_codec().schema(); }
ObjectSchema roughen_deform_schema() noexcept { return roughen_deform_codec().schema(); }
ObjectSchema lattice_deform_schema() noexcept { return lattice_deform_codec().schema(); }
ObjectSchema lattice_point_row_schema() noexcept { return lattice_point_row_codec().schema(); }
ObjectSchema pins_deform_schema() noexcept { return pins_deform_codec().schema(); }
ObjectSchema pin_row_schema() noexcept { return pin_row_codec().schema(); }
ObjectSchema spine_deform_schema() noexcept { return spine_deform_codec().schema(); }
ObjectSchema point_object_schema() noexcept { return point_object_codec().schema(); }
ObjectSchema timeline_schema() noexcept { return timeline_codec().schema(); }
ObjectSchema track_schema() noexcept { return track_codec().schema(); }
ObjectSchema keyframe_schema() noexcept { return keyframe_codec().schema(); }
ObjectSchema linear_gradient_schema() noexcept { return linear_gradient_codec().schema(); }
ObjectSchema radial_gradient_schema() noexcept { return radial_gradient_codec().schema(); }
ObjectSchema conic_gradient_schema() noexcept { return conic_gradient_codec().schema(); }
ObjectSchema gradient_stop_row_schema() noexcept { return gradient_stop_row_codec().schema(); }
ObjectSchema freeform_gradient_schema() noexcept { return freeform_gradient_codec().schema(); }
ObjectSchema freeform_point_row_schema() noexcept { return freeform_point_row_codec().schema(); }
ObjectSchema mesh_gradient_schema() noexcept { return mesh_gradient_codec().schema(); }
ObjectSchema mesh_point_row_schema() noexcept { return mesh_point_row_codec().schema(); }
ObjectSchema image_fill_schema() noexcept { return image_fill_codec().schema(); }
ObjectSchema halftone_fill_schema() noexcept { return halftone_fill_codec().schema(); }
ObjectSchema hatch_fill_schema() noexcept { return hatch_fill_codec().schema(); }
ObjectSchema mask_schema() noexcept { return mask_codec().schema(); }
ObjectSchema drop_shadow_effect_schema() noexcept { return drop_shadow_effect_codec().schema(); }
ObjectSchema inner_shadow_effect_schema() noexcept { return inner_shadow_effect_codec().schema(); }
ObjectSchema outer_glow_effect_schema() noexcept { return outer_glow_effect_codec().schema(); }
ObjectSchema inner_glow_effect_schema() noexcept { return inner_glow_effect_codec().schema(); }
ObjectSchema blur_effect_schema() noexcept { return blur_effect_codec().schema(); }
ObjectSchema grain_effect_schema() noexcept { return grain_effect_codec().schema(); }
ObjectSchema pattern_override_schema() noexcept { return pattern_override_codec().schema(); }
ObjectSchema polymesh_vertex_row_schema() noexcept { return polymesh_vertex_row_codec().schema(); }
ObjectSchema polymesh_face_row_schema() noexcept { return polymesh_face_row_codec().schema(); }

std::optional<ObjectSchema> node_schema(std::string_view node_type) noexcept {
    if (node_type == "rect") return rect_node_codec().schema();
    if (node_type == "circle") return circle_node_codec().schema();
    if (node_type == "ellipse") return ellipse_node_codec().schema();
    if (node_type == "line") return line_node_codec().schema();
    if (node_type == "polygon") return polygon_node_codec().schema();
    if (node_type == "path") return path_node_codec().schema();
    if (node_type == "text") return text_node_codec().schema();
    if (node_type == "image") return image_node_codec().schema();
    if (node_type == "group") return group_node_codec().schema();
    if (node_type == "use") return use_node_codec().schema();
    if (node_type == "slot") return slot_node_codec().schema();
    if (node_type == "pattern") return pattern_node_codec().schema();
    if (node_type == "polymesh") return polymesh_node_codec().schema();
    return std::nullopt;
}

std::optional<ParsedGradientTrackProp> parse_gradient_track_prop(std::string_view prop) noexcept {
    GradientTrackTarget target = GradientTrackTarget::Fill;
    std::string_view rest;
    if (prop.starts_with("fill.")) {
        target = GradientTrackTarget::Fill;
        rest = prop.substr(5);
    } else if (prop.starts_with("stroke.color.")) {
        target = GradientTrackTarget::StrokeColor;
        rest = prop.substr(13);
    } else {
        return std::nullopt;
    }

    if (rest == "angle") return ParsedGradientTrackProp{target, GradientTrackField::Angle, 0};
    if (rest == "from.x") return ParsedGradientTrackProp{target, GradientTrackField::FromX, 0};
    if (rest == "from.y") return ParsedGradientTrackProp{target, GradientTrackField::FromY, 0};
    if (rest == "to.x") return ParsedGradientTrackProp{target, GradientTrackField::ToX, 0};
    if (rest == "to.y") return ParsedGradientTrackProp{target, GradientTrackField::ToY, 0};
    if (rest == "center.x") return ParsedGradientTrackProp{target, GradientTrackField::CenterX, 0};
    if (rest == "center.y") return ParsedGradientTrackProp{target, GradientTrackField::CenterY, 0};
    if (rest == "r") return ParsedGradientTrackProp{target, GradientTrackField::R, 0};
    if (rest == "rx") return ParsedGradientTrackProp{target, GradientTrackField::Rx, 0};
    if (rest == "ry") return ParsedGradientTrackProp{target, GradientTrackField::Ry, 0};
    if (rest == "focal.x") return ParsedGradientTrackProp{target, GradientTrackField::FocalX, 0};
    if (rest == "focal.y") return ParsedGradientTrackProp{target, GradientTrackField::FocalY, 0};
    if (rest == "fr") return ParsedGradientTrackProp{target, GradientTrackField::Fr, 0};
    if (target == GradientTrackTarget::Fill) {
        if (rest == "offset_x") return ParsedGradientTrackProp{target, GradientTrackField::OffsetX, 0};
        if (rest == "offset_y") return ParsedGradientTrackProp{target, GradientTrackField::OffsetY, 0};
        if (rest == "scale") return ParsedGradientTrackProp{target, GradientTrackField::Scale, 0};
        if (rest == "rotate") return ParsedGradientTrackProp{target, GradientTrackField::Rotate, 0};
        if (rest == "spacing") return ParsedGradientTrackProp{target, GradientTrackField::Spacing, 0};
        if (rest == "radius") return ParsedGradientTrackProp{target, GradientTrackField::Radius, 0};
        if (rest == "radius_from") {
            return ParsedGradientTrackProp{target, GradientTrackField::RadiusFrom, 0};
        }
        if (rest == "radius_to") {
            return ParsedGradientTrackProp{target, GradientTrackField::RadiusTo, 0};
        }
        if (rest == "fade_angle") {
            return ParsedGradientTrackProp{target, GradientTrackField::FadeAngle, 0};
        }
        if (rest == "line_width") {
            return ParsedGradientTrackProp{target, GradientTrackField::LineWidth, 0};
        }
        if (rest == "cross_angle") {
            return ParsedGradientTrackProp{target, GradientTrackField::CrossAngle, 0};
        }
        if (rest == "color") return ParsedGradientTrackProp{target, GradientTrackField::Color, 0};
        if (rest == "background") {
            return ParsedGradientTrackProp{target, GradientTrackField::Background, 0};
        }
    }

    auto parse_indexed = [&](std::string_view prefix, size_t& out_idx,
                             std::string_view& out_member) -> bool {
        if (!rest.starts_with(prefix)) return false;
        std::string_view tail = rest.substr(prefix.size());
        const size_t rbrack = tail.find("].");
        if (rbrack == std::string_view::npos || rbrack == 0) return false;
        std::string_view idx_sv = tail.substr(0, rbrack);
        size_t idx = 0;
        const auto res = std::from_chars(idx_sv.data(), idx_sv.data() + idx_sv.size(), idx);
        if (res.ec != std::errc{} || res.ptr != idx_sv.data() + idx_sv.size()) return false;
        out_idx = idx;
        out_member = tail.substr(rbrack + 2);
        return true;
    };

    size_t idx = 0;
    std::string_view member;
    if (parse_indexed("stops[", idx, member)) {
        if (member == "color") {
            return ParsedGradientTrackProp{target, GradientTrackField::StopColor, idx};
        }
        if (member == "offset") {
            return ParsedGradientTrackProp{target, GradientTrackField::StopOffset, idx};
        }
        return std::nullopt;
    }

    if (target == GradientTrackTarget::Fill && parse_indexed("points[", idx, member)) {
        if (member == "color") {
            return ParsedGradientTrackProp{target, GradientTrackField::PointColor, idx};
        }
        if (member == "x") return ParsedGradientTrackProp{target, GradientTrackField::PointX, idx};
        if (member == "y") return ParsedGradientTrackProp{target, GradientTrackField::PointY, idx};
        if (member == "weight") {
            return ParsedGradientTrackProp{target, GradientTrackField::PointWeight, idx};
        }
        return std::nullopt;
    }
    return std::nullopt;
}

std::optional<ParsedEffectTrackProp> parse_effect_track_prop(std::string_view prop) noexcept {
    constexpr std::string_view kPrefix = "effects[";
    if (!prop.starts_with(kPrefix)) return std::nullopt;
    std::string_view tail = prop.substr(kPrefix.size());
    const size_t rbrack = tail.find("].");
    if (rbrack == std::string_view::npos || rbrack == 0) return std::nullopt;
    std::string_view idx_sv = tail.substr(0, rbrack);
    size_t idx = 0;
    const auto res = std::from_chars(idx_sv.data(), idx_sv.data() + idx_sv.size(), idx);
    if (res.ec != std::errc{} || res.ptr != idx_sv.data() + idx_sv.size()) return std::nullopt;

    std::string_view member = tail.substr(rbrack + 2);
    if (member == "blur") return ParsedEffectTrackProp{idx, EffectTrackField::Blur};
    if (member == "sigma") return ParsedEffectTrackProp{idx, EffectTrackField::Sigma};
    if (member == "opacity") return ParsedEffectTrackProp{idx, EffectTrackField::Opacity};
    if (member == "color") return ParsedEffectTrackProp{idx, EffectTrackField::Color};
    if (member == "offset_x") return ParsedEffectTrackProp{idx, EffectTrackField::OffsetX};
    if (member == "offset_y") return ParsedEffectTrackProp{idx, EffectTrackField::OffsetY};
    if (member == "distance") return ParsedEffectTrackProp{idx, EffectTrackField::Distance};
    if (member == "angle") return ParsedEffectTrackProp{idx, EffectTrackField::Angle};
    if (member == "amount") return ParsedEffectTrackProp{idx, EffectTrackField::Amount};
    if (member == "scale") return ParsedEffectTrackProp{idx, EffectTrackField::Scale};
    if (member == "seed") return ParsedEffectTrackProp{idx, EffectTrackField::Seed};
    return std::nullopt;
}

std::optional<ParsedPolyMeshTrackProp> parse_polymesh_track_prop(std::string_view prop) {
    if (!prop.starts_with("vertices.")) return std::nullopt;
    std::string_view rest = prop.substr(9);
    const size_t dot = rest.rfind('.');
    if (dot == std::string_view::npos || dot == 0 || dot + 1 >= rest.size()) return std::nullopt;
    const std::string_view vid = rest.substr(0, dot);
    const std::string_view axis = rest.substr(dot + 1);
    if (axis != "x" && axis != "y") return std::nullopt;
    return ParsedPolyMeshTrackProp{std::string(vid), axis == "y"};
}

std::optional<ParsedPathPointTrackProp> parse_path_point_track_prop(std::string_view prop) {
    if (!prop.starts_with("points.")) return std::nullopt;
    std::string_view rest = prop.substr(7);
    const size_t dot = rest.rfind('.');
    if (dot == std::string_view::npos || dot == 0 || dot + 1 >= rest.size()) return std::nullopt;
    const std::string_view pid = rest.substr(0, dot);
    const std::string_view member = rest.substr(dot + 1);
    if (member == "x") return ParsedPathPointTrackProp{std::string(pid), PathPointTrackField::X};
    if (member == "y") return ParsedPathPointTrackProp{std::string(pid), PathPointTrackField::Y};
    if (member == "in_x") {
        return ParsedPathPointTrackProp{std::string(pid), PathPointTrackField::InX};
    }
    if (member == "in_y") {
        return ParsedPathPointTrackProp{std::string(pid), PathPointTrackField::InY};
    }
    if (member == "out_x") {
        return ParsedPathPointTrackProp{std::string(pid), PathPointTrackField::OutX};
    }
    if (member == "out_y") {
        return ParsedPathPointTrackProp{std::string(pid), PathPointTrackField::OutY};
    }
    return std::nullopt;
}

std::optional<ParsedDeformTrackProp> parse_deform_track_prop(std::string_view prop) {
    constexpr std::string_view kPrefix = "deform[";
    if (!prop.starts_with(kPrefix)) return std::nullopt;
    std::string_view tail = prop.substr(kPrefix.size());
    const size_t rbrack = tail.find("].");
    if (rbrack == std::string_view::npos || rbrack == 0) return std::nullopt;
    std::string_view idx_sv = tail.substr(0, rbrack);
    size_t idx = 0;
    const auto res = std::from_chars(idx_sv.data(), idx_sv.data() + idx_sv.size(), idx);
    if (res.ec != std::errc{} || res.ptr != idx_sv.data() + idx_sv.size()) return std::nullopt;

    std::string_view member = tail.substr(rbrack + 2);
    if (member == "amplitude") return ParsedDeformTrackProp{idx, DeformTrackField::Amplitude, ""};
    if (member == "power") return ParsedDeformTrackProp{idx, DeformTrackField::Power, ""};
    if (member == "frequency") return ParsedDeformTrackProp{idx, DeformTrackField::Frequency, ""};
    if (member == "phase") return ParsedDeformTrackProp{idx, DeformTrackField::Phase, ""};
    if (member == "angle") return ParsedDeformTrackProp{idx, DeformTrackField::Angle, ""};
    if (member == "amount") return ParsedDeformTrackProp{idx, DeformTrackField::Amount, ""};
    if (member == "center") return ParsedDeformTrackProp{idx, DeformTrackField::Center, ""};
    if (member == "detail") return ParsedDeformTrackProp{idx, DeformTrackField::Detail, ""};

    if (member.starts_with("points.")) {
        std::string_view rest = member.substr(7);
        const size_t dot = rest.rfind('.');
        if (dot == std::string_view::npos || dot == 0 || dot + 1 >= rest.size()) {
            return std::nullopt;
        }
        const std::string_view pid = rest.substr(0, dot);
        const std::string_view axis = rest.substr(dot + 1);
        if (axis == "x") return ParsedDeformTrackProp{idx, DeformTrackField::PointX, std::string(pid)};
        if (axis == "y") return ParsedDeformTrackProp{idx, DeformTrackField::PointY, std::string(pid)};
        return std::nullopt;
    }
    if (member.starts_with("pins.")) {
        std::string_view rest = member.substr(5);
        const size_t dot = rest.rfind('.');
        if (dot == std::string_view::npos || dot == 0 || dot + 1 >= rest.size()) {
            return std::nullopt;
        }
        const std::string_view pid = rest.substr(0, dot);
        const std::string_view sub = rest.substr(dot + 1);
        if (sub == "x") return ParsedDeformTrackProp{idx, DeformTrackField::PinX, std::string(pid)};
        if (sub == "y") return ParsedDeformTrackProp{idx, DeformTrackField::PinY, std::string(pid)};
        if (sub == "rotate") {
            return ParsedDeformTrackProp{idx, DeformTrackField::PinRotate, std::string(pid)};
        }
        return std::nullopt;
    }
    return std::nullopt;
}

bool is_known_animatable_property(std::string_view prop) noexcept {
    if (prop == "x" || prop == "y" || prop == "rotate" || prop == "scale" || prop == "scale_x" ||
        prop == "scale_y" || prop == "opacity" || prop == "width" || prop == "height" ||
        prop == "r" || prop == "rx" || prop == "ry" || prop == "fill" || prop == "stroke.color" ||
        prop == "stroke.width" || prop == "stroke.dash_offset" || prop == "stroke.trim_start" ||
        prop == "stroke.trim_end" || prop == "start_offset" || prop == "end_offset" ||
        prop == "baseline_offset" || prop == "line_height" || prop == "letter_spacing" ||
        prop == "radius" || prop == "start_angle" || prop == "sweep" || prop == "step_x" ||
        prop == "step_y") {
        return true;
    }
    return parse_gradient_track_prop(prop).has_value() ||
           parse_effect_track_prop(prop).has_value() ||
           parse_polymesh_track_prop(prop).has_value() ||
           parse_path_point_track_prop(prop).has_value() ||
           parse_deform_track_prop(prop).has_value();
}

bool is_animatable_on_node(std::string_view node_type, std::string_view prop) noexcept {
    const auto schema = node_schema(node_type);
    if (!schema) return false;
    if (parse_effect_track_prop(prop).has_value()) return true;
    if (parse_polymesh_track_prop(prop).has_value()) return node_type == "polymesh";
    if (parse_path_point_track_prop(prop).has_value()) return node_type == "path";
    if (parse_deform_track_prop(prop).has_value()) {
        for (const auto& f : schema->fields) {
            if (f.name == "deform") return true;
        }
        return false;
    }
    if (node_type == "pattern" && (prop == "step_x" || prop == "step_y")) return true;
    if (auto gprop = parse_gradient_track_prop(prop)) {
        const std::string_view required_field =
            (gprop->target == GradientTrackTarget::Fill) ? "fill" : "stroke";
        for (const auto& f : schema->fields) {
            if (f.name == required_field) return true;
        }
        return false;
    }
    if (prop == "stroke.color" || prop == "stroke.width" || prop == "stroke.dash_offset" ||
        prop == "stroke.trim_start" || prop == "stroke.trim_end") {
        if ((prop == "stroke.trim_start" || prop == "stroke.trim_end") && node_type == "text") {
            return false;
        }
        for (const auto& f : schema->fields) {
            if (f.name == "stroke") return true;
        }
        return false;
    }
    for (const auto& f : schema->fields) {
        if (f.name == prop && f.animatable) return true;
    }
    return false;
}

std::vector<std::pair<std::string_view, std::string_view>> all_animatable_pairs() {
    static constexpr std::array<std::string_view, 12> kEvaluatedNodeTypes = {{
        "rect", "circle", "ellipse", "line",    "polygon",  "path",
        "text", "image",  "group",   "use",     "pattern",  "polymesh",
    }};
    std::vector<std::pair<std::string_view, std::string_view>> out;
    for (std::string_view ntype : kEvaluatedNodeTypes) {
        const auto schema = node_schema(ntype);
        if (!schema) continue;
        bool has_stroke = false;
        for (const auto& f : schema->fields) {
            if (f.animatable) out.emplace_back(ntype, f.name);
            if (f.name == "stroke") has_stroke = true;
        }
        if (has_stroke) {
            for (const auto& sf : stroke_schema().fields) {
                if (!sf.animatable) continue;
                if (ntype == "text" &&
                    (sf.name == "trim_start" || sf.name == "trim_end")) {
                    continue;
                }
                if (sf.name == "color") out.emplace_back(ntype, "stroke.color");
                else if (sf.name == "width") out.emplace_back(ntype, "stroke.width");
                else if (sf.name == "dash_offset") out.emplace_back(ntype, "stroke.dash_offset");
                else if (sf.name == "trim_start") out.emplace_back(ntype, "stroke.trim_start");
                else if (sf.name == "trim_end") out.emplace_back(ntype, "stroke.trim_end");
            }
        }
        if (ntype == "pattern") {
            out.emplace_back(ntype, "step_x");
            out.emplace_back(ntype, "step_y");
        }
    }
    return out;
}

void validate_object_keys(const toon::DocNode& obj, const ObjectSchema& schema,
                          Diagnostics& diags) {
    toon::validate_object_keys(obj, schema, diags, suggest_schema_key_hint);
}

std::vector<std::string_view> all_entity_kinds() {
    return {"palette", "style", "style_collection", "brush", "brush_collection", "brush_group",
            "font",    "font_collection", "scene",  "template", "component"};
}

std::vector<std::string_view> all_param_types() {
    return kParamTypeSpec.all_names();
}

std::vector<std::string_view> all_node_types() {
    return {"rect", "circle", "ellipse", "line", "polygon", "path",     "text",
            "image","group",  "use",     "slot", "pattern", "polymesh"};
}

std::vector<std::string_view> all_gradient_types() {
    return {"linear", "radial", "conic", "freeform", "mesh"};
}

std::vector<std::string_view> all_procedural_fill_types() {
    return {"image", "halftone", "hatch"};
}

std::vector<std::string_view> all_effect_types() {
    return {"drop_shadow", "inner_shadow", "outer_glow", "inner_glow", "blur", "grain"};
}

std::vector<std::string_view> all_deform_types() {
    return {"sway", "wave", "bend",    "bulge", "taper", "twist",
            "skew", "roughen", "lattice", "pins",  "spine"};
}

std::vector<std::string_view> all_mask_methods() {
    return kMaskMethodSpec.all_names();
}

std::vector<std::string_view> all_blend_modes() {
    return kBlendModeSpec.all_names();
}

std::vector<std::string_view> all_expression_functions() {
    const auto fns = expr::all_expression_functions();
    return std::vector<std::string_view>(fns.begin(), fns.end());
}

std::vector<std::string_view> all_schema_topics() {
    return {"project",    "palette",    "style",       "stroke",      "brush",       "font",
            "scene",      "template",   "component",   "timeline",    "pin",
            "rect",       "circle",     "ellipse",     "line",        "polygon",
            "path",       "text",       "image",       "group",       "use",
            "slot",       "pattern",    "polymesh",    "gradients",   "linear",
            "radial",     "conic",      "freeform",    "mesh",        "image_fill",
            "halftone",   "hatch",      "clip",        "mask",        "effects",     "drop_shadow",
            "inner_shadow","outer_glow","inner_glow",  "blur",        "grain",
            "deform",     "expr",       "cli"};
}

std::optional<ObjectSchema> schema_by_topic(std::string_view topic) noexcept {
    if (auto ns = node_schema(topic)) return ns;
    if (topic == "project" || topic == "manifest") return manifest_schema();
    if (topic == "palette") return palette_schema();
    if (topic == "style") return style_schema();
    if (topic == "stroke") return stroke_schema();
    if (topic == "brush") return brush_schema();
    if (topic == "font") return font_file_schema();
    if (topic == "scene") return graphic_schema(ir::GraphicKind::Scene);
    if (topic == "template") return graphic_schema(ir::GraphicKind::Template);
    if (topic == "component") return graphic_schema(ir::GraphicKind::Component);
    if (topic == "timeline") return timeline_schema();
    if (topic == "pin" || topic == "attach") return anchor_link_schema();
    if (topic == "linear") return linear_gradient_schema();
    if (topic == "radial") return radial_gradient_schema();
    if (topic == "conic") return conic_gradient_schema();
    if (topic == "freeform") return freeform_gradient_schema();
    if (topic == "mesh") return mesh_gradient_schema();
    if (topic == "image_fill") return image_fill_schema();
    if (topic == "halftone") return halftone_fill_schema();
    if (topic == "hatch") return hatch_fill_schema();
    if (topic == "mask") return mask_schema();
    if (topic == "drop_shadow") return drop_shadow_effect_schema();
    if (topic == "inner_shadow") return inner_shadow_effect_schema();
    if (topic == "outer_glow") return outer_glow_effect_schema();
    if (topic == "inner_glow") return inner_glow_effect_schema();
    if (topic == "blur") return blur_effect_schema();
    if (topic == "grain") return grain_effect_schema();
    return std::nullopt;
}

std::string format_schema_overview() {
    std::string out;
    out += "# codlustrator Live Schema Overview\n\n";
    out += "- **Entity `kind`s:** " + join_csv(all_entity_kinds()) + "\n";
    out += "- **`ParamType`s:** " + join_csv(all_param_types()) + "\n";
    out += "- **Node `type`s:** " + join_csv(all_node_types()) + "\n";
    out += "- **Gradient types:** " + join_csv(all_gradient_types()) + "\n";
    out += "- **Procedural fill types:** " + join_csv(all_procedural_fill_types()) + "\n";
    out += "- **Effect types:** " + join_csv(all_effect_types()) + "\n";
    out += "- **Deformer types:** " + join_csv(all_deform_types()) + "\n";
    out += "- **Mask methods:** " + join_csv(all_mask_methods()) + "\n";
    out += "- **Blend modes:** " + join_csv(all_blend_modes()) + "\n";
    out += "- **Expression functions:** " + join_csv(all_expression_functions()) + "\n\n";
    out += "Run `codlustrator schema <topic>` for full field tables.\n";
    out += "Topics: " + join_csv(all_schema_topics()) + "\n";
    return out;
}

std::optional<std::string> format_schema_topic(std::string_view topic) {
    using toon::format_object_schema_table;
    if (topic == "project" || topic == "manifest") {
        return format_object_schema_table(manifest_schema()) + "\n" +
               format_object_schema_table(manifest_paths_schema()) + "\n" +
               format_object_schema_table(manifest_defaults_schema());
    }
    if (topic == "palette") {
        return format_object_schema_table(palette_schema()) + "\n" +
               format_object_schema_table(palette_row_schema());
    }
    if (topic == "style") {
        std::string out = format_object_schema_table(style_schema()) + "\n";
        out += format_object_schema_table(style_collection_schema()) + "\n";
        out += format_object_schema_table(style_entry_schema()) + "\n";
        out += format_object_schema_table(style_row_schema()) + "\n";
        out += format_object_schema_table(stroke_schema()) + "\n";
        out += "Notes:\n"
               "- In tabular `style_collection` rows, `null` cells omit optional fields cleanly.\n"
               "- Nested object/list fields (`stroke`, `effects`) cannot be written as quoted "
               "strings inside tabular rows; use `kind: style` (or object-map `styles:`) instead.\n";
        return out;
    }
    if (topic == "brush") {
        std::string out = "## Brush Library Schemas (`brushes/` & `@std/brushes/*`)\n\n";
        std::vector<std::string_view> mediums(ir::all_brush_mediums().begin(),
                                              ir::all_brush_mediums().end());
        std::vector<std::string_view> tags(ir::all_brush_tags().begin(),
                                           ir::all_brush_tags().end());
        out += "- **Canonical `medium:`:** " + join_csv(mediums) + "\n";
        out += "- **Canonical `tags:`:** " + join_csv(tags) + "\n\n";
        out += format_object_schema_table(brush_schema()) + "\n";
        out += format_object_schema_table(brush_collection_schema()) + "\n";
        out += format_object_schema_table(brush_entry_schema()) + "\n";
        out += format_object_schema_table(brush_variant_schema()) + "\n";
        out += format_object_schema_table(brush_profile_row_schema()) + "\n";
        out += format_object_schema_table(brush_group_schema());
        return out;
    }
    if (topic == "font") {
        return format_object_schema_table(font_file_schema()) + "\n" +
               format_object_schema_table(font_collection_schema()) + "\n" +
               format_object_schema_table(font_row_schema());
    }
    if (topic == "scene") {
        return format_object_schema_table(graphic_schema(ir::GraphicKind::Scene)) + "\n" +
               format_object_schema_table(param_decl_schema()) + "\n" +
               format_object_schema_table(artboard_schema()) + "\n" +
               format_object_schema_table(bounds_schema());
    }
    if (topic == "template") {
        return format_object_schema_table(graphic_schema(ir::GraphicKind::Template)) + "\n" +
               format_object_schema_table(param_decl_schema()) + "\n" +
               format_object_schema_table(artboard_schema()) + "\n" +
               format_object_schema_table(bounds_schema());
    }
    if (topic == "component") {
        std::string out = format_object_schema_table(graphic_schema(ir::GraphicKind::Component)) +
                          "\n";
        out += format_object_schema_table(param_decl_schema()) + "\n";
        out += format_object_schema_table(bounds_schema()) + "\n";
        out += "Note: Component custom `anchors:` coordinates resolve relative to `local_bounds` "
               "top-left (not local `(0, 0)` when children have negative coordinates); use "
               "`[50%, 50%]` for center.\n";
        return out;
    }
    if (topic == "clip") {
        return "## `clip` Property Reference\n\n"
               "`clip` is available on all nodes (`group`, shapes, `text`, `image`, `use`, etc.) "
               "and accepts three forms:\n\n"
               "1. **Group bounds clip (`type: group` only):** `clip: true` (uses `width`, "
               "`height`, optional `rx`/`ry`).\n"
               "2. **Inline vector shape clip:** `clip: { type: rect|circle|ellipse|polygon|path, "
               "... }` in node-local coordinates.\n"
               "3. **Live node reference clip:** `clip: #node_id` (or `#parent.child`) clipping "
               "to the referenced shape's evaluated world-space fill silhouette (tracks transforms, "
               "animations, and `deform:`).\n";
    }
    if (topic == "polygon") {
        return format_object_schema_table(*node_schema("polygon")) + "\n" +
               format_object_schema_table(point_object_schema());
    }
    if (topic == "path") {
        std::string out = format_object_schema_table(*node_schema("path")) + "\n";
        out += format_object_schema_table(path_command_row_schema()) + "\n";
        out += format_object_schema_table(path_point_row_schema()) + "\n";
        out += format_object_schema_table(path_segment_schema()) + "\n";
        out += "Note: Bare `$var` works as a full-value reference (`d: $body_d`). Inside SVG path "
               "strings, wrap variables and expressions in `\"${...}\"` (e.g. `\"M ${$x} ${$y}\"`). "
               "`Length` values automatically serialize as unitless `px` numbers inside path "
               "strings.\n";
        return out;
    }
    if (topic == "deform") {
        std::string out = "## Vector Deformer Schemas (`deform:`)\n\n";
        out += format_object_schema_table(sway_deform_schema()) + "\n";
        out += format_object_schema_table(wave_deform_schema()) + "\n";
        out += format_object_schema_table(bend_deform_schema()) + "\n";
        out += format_object_schema_table(bulge_deform_schema()) + "\n";
        out += format_object_schema_table(taper_deform_schema()) + "\n";
        out += format_object_schema_table(twist_deform_schema()) + "\n";
        out += format_object_schema_table(skew_deform_schema()) + "\n";
        out += format_object_schema_table(roughen_deform_schema()) + "\n";
        out += format_object_schema_table(lattice_deform_schema()) + "\n";
        out += format_object_schema_table(lattice_point_row_schema()) + "\n";
        out += format_object_schema_table(pins_deform_schema()) + "\n";
        out += format_object_schema_table(pin_row_schema()) + "\n";
        out += format_object_schema_table(spine_deform_schema());
        return out;
    }
    if (topic == "pattern") {
        const ObjectSchema s = *node_schema("pattern");
        auto find_field = [&](std::string_view name) -> const FieldSpec* {
            for (const auto& f : s.fields) {
                if (f.name == name) return &f;
            }
            return nullptr;
        };
        auto append_subset_table = [&](std::string& dst, std::string_view heading,
                                       std::initializer_list<std::string_view> names) {
            dst += "### " + std::string(heading) + "\n\n";
            dst += "| Field | Type | Required | Animatable | Notes |\n";
            dst += "| --- | --- | --- | --- | --- |\n";
            for (std::string_view name : names) {
                const FieldSpec* f = find_field(name);
                if (!f) continue;
                dst += "| `" + std::string(f->name) + "` | `" + std::string(f->type_desc) +
                       "` | " + (f->required ? "yes" : "no") + " | " +
                       (f->animatable ? "yes" : "no") + " | " +
                       (f->notes.empty() ? "—" : std::string(f->notes)) + " |\n";
            }
            dst += "\n";
        };

        std::string out;
        out += "## `pattern` Node Schema (Grouped by Mode)\n\n";
        append_subset_table(out, "Core & Common Fields (all modes)",
                            {"id", "type", "mode", "node", "skip", "overrides", "align_origin",
                             "anchor", "x", "y", "origin", "rotate", "scale", "scale_x", "scale_y",
                             "opacity", "visible", "style", "clip", "mask", "effects", "blend",
                             "anchors", "pin", "attach", "deform"});
        append_subset_table(out, "Mode: `linear`", {"count", "step"});
        append_subset_table(out, "Mode: `polar`",
                            {"count", "items", "radius", "start_angle", "sweep", "align_rotation"});
        append_subset_table(out, "Mode: `grid`", {"rows", "cols", "step"});
        append_subset_table(out, "Mode: `path`",
                            {"count", "step", "offsets", "spacing_ease", "path", "start_offset",
                             "end_offset", "align_rotation"});
        append_subset_table(out, "Mode: `items`",
                            {"items", "path", "start_offset", "end_offset", "align_rotation"});
        append_subset_table(out, "Organic Jitter (all modes)",
                            {"jitter_x", "jitter_y", "jitter_rotate", "jitter_scale", "seed"});

        out += "### Loop Variables (available inside `node:` & `overrides:` expressions)\n\n";
        out += "| Variable | Type | Modes | Description |\n";
        out += "| --- | --- | --- | --- |\n";
        out += "| `$i` | `Number` | all | 0-based instance index (`0 .. count - 1`) |\n";
        out += "| `$kept_i` | `Number` | all | 0-based index incrementing only for non-skipped instances |\n";
        out += "| `$count` | `Number` | all | Total instance count before `skip` |\n";
        out += "| `$t` | `Number` | all | Normalized progress `0.0 .. 1.0` (`i / (count - 1)`; normalized path position `s / total_length` for `offsets` and `items`+`path`) |\n";
        out += "| `$step_x` | `Length` | all | Computed X layout offset for this instance (`px`) |\n";
        out += "| `$step_y` | `Length` | all | Computed Y layout offset for this instance (`px`) |\n";
        out += "| `$angle` | `Angle` | `polar`, `path`, `items`+`path` | Polar angle or sampled path tangent angle (`deg`) |\n";
        out += "| `$row` | `Number` | `grid` | 0-based grid row index |\n";
        out += "| `$col` | `Number` | `grid` | 0-based grid column index |\n";
        out += "| `$item.<col>` | `Expr` | `items`, `polar` | Column `<col>` value from the current `items` row |\n\n";

        out += format_object_schema_table(pattern_override_schema()) + "\n";
        out += "Notes:\n"
               "- `mode: polar` defaults to origin `(0, 0)` (top-left of parent/artboard); pass "
               "`x: 50%` and `y: 50%` to center a radial ring.\n"
               "- `overrides.<index>.x/y` replaces the prototype `x`/`y` **before** adding "
               "`$step_x`/`$step_y`.\n";
        out += "\nCentered `polar` example:\n```toon\n"
               "- id: petals\n"
               "  type: pattern\n"
               "  mode: polar\n"
               "  x: 50%\n"
               "  y: 50%\n"
               "  count: 8\n"
               "  radius: 60px\n"
               "  align_rotation: true\n"
               "  node:\n"
               "    type: ellipse\n"
               "    rx: 18px\n"
               "    ry: 8px\n"
               "    fill: #ff6699\n"
               "```\n";
        return out;
    }
    if (topic == "polymesh") {
        std::string out = format_object_schema_table(*node_schema("polymesh")) + "\n";
        out += format_object_schema_table(polymesh_vertex_row_schema()) + "\n";
        out += format_object_schema_table(polymesh_face_row_schema()) + "\n";
        out += "Example (note space-separated vertex IDs and inherited `style:` for seam sealing):\n";
        out += "```toon\n";
        out += "- id: gem\n";
        out += "  type: polymesh\n";
        out += "  style: @styles/seam_fix // e.g. stroke: { color: fill, width: 1.0px } (increase on dark bg)\n";
        out += "  vertices[4]{id,x,y}:\n";
        out += "    top,200px,40px\n";
        out += "    left,120px,160px\n";
        out += "    right,280px,160px\n";
        out += "    bot,200px,280px\n";
        out += "  faces[2]{vertices,fill}:\n";
        out += "    \"top left right\",#ff4488\n";
        out += "    \"left bot right\",#8822ff\n";
        out += "```\n";
        return out;
    }
    if (topic == "timeline") {
        std::string out = format_object_schema_table(timeline_schema()) + "\n";
        out += format_object_schema_table(track_schema()) + "\n";
        out += format_object_schema_table(keyframe_schema()) + "\n";
        out += "Note: Keyframe `value` expressions may reference `$base` for the property's "
               "statically evaluated (pre-timeline) value, including `pattern` loop expressions "
               "and `overrides` (e.g. `\"$base + 8deg\"`, `\"lighten($base, 0.2)\"`).\n";
        return out;
    }
    if (topic == "gradients") {
        return "## Gradient Schemas\n\n" + format_object_schema_table(linear_gradient_schema()) +
               "\n" + format_object_schema_table(radial_gradient_schema()) + "\n" +
               format_object_schema_table(conic_gradient_schema()) + "\n" +
               format_object_schema_table(gradient_stop_row_schema()) + "\n" +
               format_object_schema_table(freeform_gradient_schema()) + "\n" +
               format_object_schema_table(freeform_point_row_schema()) + "\n" +
               format_object_schema_table(mesh_gradient_schema()) + "\n" +
               format_object_schema_table(mesh_point_row_schema());
    }
    if (topic == "linear" || topic == "radial" || topic == "conic") {
        const auto s = schema_by_topic(topic);
        return format_object_schema_table(*s) + "\n" +
               format_object_schema_table(gradient_stop_row_schema());
    }
    if (topic == "freeform") {
        return format_object_schema_table(freeform_gradient_schema()) + "\n" +
               format_object_schema_table(freeform_point_row_schema());
    }
    if (topic == "mesh") {
        return format_object_schema_table(mesh_gradient_schema()) + "\n" +
               format_object_schema_table(mesh_point_row_schema());
    }
    if (topic == "effects") {
        return "## Visual Effects Schemas\n\n" +
               format_object_schema_table(drop_shadow_effect_schema()) + "\n" +
               format_object_schema_table(inner_shadow_effect_schema()) + "\n" +
               format_object_schema_table(outer_glow_effect_schema()) + "\n" +
               format_object_schema_table(inner_glow_effect_schema()) + "\n" +
               format_object_schema_table(blur_effect_schema()) + "\n" +
               format_object_schema_table(grain_effect_schema());
    }
    if (topic == "expr") {
        std::string out = "## Expression Functions & Constants\n\n";
        out += "- **Operators:** `+`, `-`, `*`, `/`, `%` (modulo on `Number`, `E303` on zero), "
               "`==`, `!=`, `<`, `<=`, `>`, `>=` (matching operand types, returns `Bool`)\n";
        out += "- **Literal-`0` Identity:** Exact numeric literal `0` acts as additive identity "
               "with `Length` (`0 - $rx` == `0px - $rx`) and `Angle` (`0 - $ang` == `0deg - $ang`).\n";
        out += "- **Constants & Context Vars:** `pi`, `$artboard.w`, `$artboard.h`, `$parent.w`, "
               "`$parent.h`, `$time` (seconds), `$progress` (0..1 timeline phase), `$base` (in "
               "`timeline.tracks` keyframes)\n";
        out += "- **Functions:** " + join_csv(all_expression_functions()) + "\n";
        out += "- **Conditionals & Cyclic Selection:** `if(cond, then_val, else_val)` and "
               "`choose(index, v0, v1, ...)` (wraps `floor(index)` modulo value count, handling "
               "negative indices cleanly).\n";
        out += "- **String interpolation:** Single-variable shorthand `\"${var}\"` omits `$`, "
               "whereas compound expressions require `$` on every variable (e.g. "
               "`\"${$w * 2}\"`). In SVG path strings (`path.d`, `pattern.path`, `text.path`), "
               "`Length` values serialize without the `px` suffix.\n";
        return out;
    }
    if (const auto s = schema_by_topic(topic)) {
        return format_object_schema_table(*s);
    }
    return std::nullopt;
}

std::string suggest_schema_topic(std::string_view unknown_topic) {
    const auto topics = all_schema_topics();
    if (unknown_topic.size() > 1 && unknown_topic.back() == 's') {
        const std::string_view singular = unknown_topic.substr(0, unknown_topic.size() - 1);
        for (std::string_view t : topics) {
            if (t == singular) return std::string(t);
        }
    }
    std::string_view best;
    size_t best_dist = 3;
    for (std::string_view t : topics) {
        const size_t d = toon::levenshtein_distance(unknown_topic, t);
        if (d < best_dist) {
            best_dist = d;
            best = t;
        }
    }
    return std::string(best);
}

std::string format_animatable_markdown_reference() {
    // Programmatically derived directly from ObjectCodecs' .animatable() fields + sub-targets.
    std::vector<std::string> transform_props;
    collect_animatable_fields(slot_node_codec().schema(), "", transform_props);

    std::vector<std::string> geom_props;
    collect_animatable_fields(rect_node_codec().schema(), "", geom_props,
                              {"x", "y", "rotate", "scale", "scale_x", "scale_y", "opacity", "fill"});
    collect_animatable_fields(circle_node_codec().schema(), "", geom_props,
                              {"x", "y", "rotate", "scale", "scale_x", "scale_y", "opacity", "fill"});
    collect_animatable_fields(ellipse_node_codec().schema(), "", geom_props,
                              {"x", "y", "rotate", "scale", "scale_x", "scale_y", "opacity", "fill"});

    std::vector<std::string> stroke_props;
    collect_animatable_fields(stroke_schema(), "stroke.", stroke_props);

    std::vector<std::string> text_props;
    collect_animatable_fields(text_node_codec().schema(), "", text_props,
                              {"x", "y", "rotate", "scale", "scale_x", "scale_y", "opacity", "fill"});

    std::vector<std::string> grad_props;
    push_unique(grad_props, "fill");
    collect_animatable_fields(linear_gradient_schema(), "fill.", grad_props);
    push_unique(grad_props, "fill.from.x/y");
    push_unique(grad_props, "fill.to.x/y");
    push_unique(grad_props, "fill.center.x/y");
    collect_animatable_fields(radial_gradient_schema(), "fill.", grad_props);
    push_unique(grad_props, "fill.focal.x/y");
    collect_animatable_fields(conic_gradient_schema(), "fill.", grad_props);
    collect_animatable_fields(gradient_stop_row_schema(), "fill.stops[i].", grad_props);
    collect_animatable_fields(freeform_point_row_schema(), "fill.points[i].", grad_props);
    collect_animatable_fields(mesh_point_row_schema(), "fill.points[i].", grad_props);
    push_unique(grad_props, "stroke.color.<angle/from/to/center/r/rx/ry/focal/fr/stops[i].*>");

    std::vector<std::string> image_fill_props;
    push_unique(image_fill_props, "fill.offset_x");
    push_unique(image_fill_props, "fill.offset_y");
    collect_animatable_fields(image_fill_schema(), "fill.", image_fill_props);

    std::vector<std::string> proc_fill_props;
    collect_animatable_fields(halftone_fill_schema(), "fill.", proc_fill_props);
    collect_animatable_fields(hatch_fill_schema(), "fill.", proc_fill_props);

    std::vector<std::string> effect_props;
    collect_animatable_fields(drop_shadow_effect_schema(), "effects[i].", effect_props);
    collect_animatable_fields(blur_effect_schema(), "effects[i].", effect_props);
    push_unique(effect_props, "effects[i].offset_x");
    push_unique(effect_props, "effects[i].offset_y");
    collect_animatable_fields(grain_effect_schema(), "effects[i].", effect_props);

    std::vector<std::string> pattern_props;
    collect_animatable_fields(pattern_node_codec().schema(), "", pattern_props,
                              {"x", "y", "rotate", "scale", "scale_x", "scale_y", "opacity"});
    push_unique(pattern_props, "step_x");
    push_unique(pattern_props, "step_y");
    push_unique(pattern_props, "<pattern_id>.<index>.<prop>");

    std::vector<std::string> polymesh_props;
    collect_animatable_fields(polymesh_vertex_row_schema(), "vertices.<vid>.", polymesh_props);

    std::vector<std::string> path_pt_props;
    collect_animatable_fields(path_point_row_schema(), "points.<pid>.", path_pt_props);

    std::vector<std::string> deform_props;
    collect_animatable_fields(sway_deform_schema(), "deform[i].", deform_props);
    collect_animatable_fields(wave_deform_schema(), "deform[i].", deform_props);
    collect_animatable_fields(bend_deform_schema(), "deform[i].", deform_props);
    collect_animatable_fields(bulge_deform_schema(), "deform[i].", deform_props);
    collect_animatable_fields(taper_deform_schema(), "deform[i].", deform_props);
    collect_animatable_fields(twist_deform_schema(), "deform[i].", deform_props);
    collect_animatable_fields(skew_deform_schema(), "deform[i].", deform_props);
    collect_animatable_fields(roughen_deform_schema(), "deform[i].", deform_props);
    collect_animatable_fields(lattice_point_row_schema(), "deform[i].points.<pid>.", deform_props);
    collect_animatable_fields(pin_row_schema(), "deform[i].pins.<pid>.", deform_props);

    std::string out;
    out += "| Category | Target Properties (Timeline Tracks) | Interpolation |\n";
    out += "| --- | --- | --- |\n";
    out += "| Transform & Opacity | " + join_csv_unique(transform_props) +
           " | Linear in resolved `px` / degrees / scalar after easing |\n";
    out += "| Geometry | " + join_csv_unique(geom_props) +
           " | Linear in resolved `px` after easing |\n";
    out += "| Stroke | " + join_csv_unique(stroke_props) +
           " | RGBA color / resolved `px` or `%` after easing |\n";
    out += "| Text | " + join_csv_unique(text_props) +
           " | Resolved `px` / scalar after easing |\n";
    out += "| Solid & Gradient Paint | " + join_csv_unique(grad_props) +
           " | RGBA color / resolved `px` / degrees / scalar |\n";
    out += "| Image Fill | " + join_csv_unique(image_fill_props) +
           " (offset sub-targets for static `offset: [dx, dy]`) | Resolved `px` / scalar / degrees |\n";
    out += "| Procedural Fills (`halftone`, `hatch`) | " + join_csv_unique(proc_fill_props) +
           " | Resolved `px` / `%` (of `spacing`) / degrees / RGBA |\n";
    out += "| Effects | " + join_csv_unique(effect_props) +
           " (offset sub-targets for static `offset: [dx, dy]`) | Resolved `px` / scalar / RGBA / degrees / int |\n";
    out += "| Patterns (`pattern`) | " + join_csv_unique(pattern_props) +
           " (step sub-targets for static `step: [dx, dy]`) | Resolved `px` / degrees / per-instance property |\n";
    out += "| PolyMesh (`polymesh`) | " + join_csv_unique(polymesh_props) +
           " | Watertight shared vertex `px` coordinates |\n";
    out += "| Path Points (`path`) | " + join_csv_unique(path_pt_props) +
           " | Control point & relative handle `px` coordinates |\n";
    out += "| Deformers (`deform`) | " + join_csv_unique(deform_props) +
           " | Resolved `px` / degrees / scalar after easing |\n";
    return out;
}

std::string format_schema_markdown_reference() {
    std::string out;
    out += "- **Entity `kind`s:** " + join_csv(all_entity_kinds()) + "\n";
    out += "- **`ParamType`s:** " + join_csv(all_param_types()) + "\n";
    out += "- **Node `type`s:** " + join_csv(all_node_types()) + "\n";
    out += "- **Gradient types:** " + join_csv(all_gradient_types()) + "\n";
    out += "- **Procedural fill types:** " + join_csv(all_procedural_fill_types()) + "\n";
    out += "- **Effect types:** " + join_csv(all_effect_types()) + "\n";
    out += "- **Deformer types:** " + join_csv(all_deform_types()) + "\n";
    out += "- **Mask methods:** " + join_csv(all_mask_methods()) + "\n";
    out += "- **Blend modes:** " + join_csv(all_blend_modes()) + "\n";
    {
        std::vector<std::string_view> meds(ir::all_brush_mediums().begin(),
                                           ir::all_brush_mediums().end());
        std::vector<std::string_view> tags(ir::all_brush_tags().begin(),
                                           ir::all_brush_tags().end());
        std::vector<std::string_view> std_ids;
        std_ids.reserve(ir::std_brushes().size());
        for (const auto& b : ir::std_brushes()) std_ids.push_back(b.id);
        out += "- **Brush `medium`s:** " + join_csv(meds) + "\n";
        out += "- **Brush `tags`:** " + join_csv(tags) + "\n";
        out += "- **Built-in `@std/brushes/*`:** " + join_csv(std_ids) + "\n";
    }
    out += "- **Expression functions:** " + join_csv(all_expression_functions()) + "\n\n";

    out += "| Node Type | Fields |\n";
    out += "| --- | --- |\n";
    for (std::string_view ntype : all_node_types()) {
        const auto s = node_schema(ntype);
        if (!s) continue;
        std::vector<std::string_view> names;
        names.reserve(s->fields.size());
        for (const auto& f : s->fields) names.push_back(f.name);
        out += "| `" + std::string(ntype) + "` | " + join_csv(names) + " |\n";
    }
    return out;
}

std::string format_subschema_markdown_reference() {
    auto append_schema_row = [](std::string& dst, std::string_view label, const ObjectSchema& s) {
        std::vector<std::string_view> names;
        names.reserve(s.fields.size());
        for (const auto& f : s.fields) names.push_back(f.name);
        dst += "| `" + std::string(label) + "` | " + join_csv(names) + " |\n";
    };
    auto append_enum_row = [](std::string& dst, std::string_view label,
                              const std::vector<std::string_view>& values) {
        dst += "| `" + std::string(label) + "` | " + join_csv(values) + " |\n";
    };

    std::string out;
    out += "| Sub-Object | Fields |\n";
    out += "| --- | --- |\n";
    append_schema_row(out, "project.toon", manifest_schema());
    append_schema_row(out, "project.paths", manifest_paths_schema());
    append_schema_row(out, "project.defaults", manifest_defaults_schema());
    append_schema_row(out, "artboard", artboard_schema());
    append_schema_row(out, "bounds", bounds_schema());
    append_schema_row(out, "param", param_decl_schema());
    append_schema_row(out, "pin / attach", anchor_link_schema());
    append_schema_row(out, "style", style_schema());
    append_schema_row(out, "stroke", stroke_schema());
    append_schema_row(out, "brush", brush_schema());
    append_schema_row(out, "brush.variants[]", brush_variant_schema());
    append_schema_row(out, "brush_group", brush_group_schema());
    append_schema_row(out, "font", font_file_schema());
    append_schema_row(out, "fill: linear", linear_gradient_schema());
    append_schema_row(out, "fill: radial", radial_gradient_schema());
    append_schema_row(out, "fill: conic", conic_gradient_schema());
    append_schema_row(out, "stops[]", gradient_stop_row_schema());
    append_schema_row(out, "fill: freeform", freeform_gradient_schema());
    append_schema_row(out, "freeform.points[]", freeform_point_row_schema());
    append_schema_row(out, "fill: mesh", mesh_gradient_schema());
    append_schema_row(out, "mesh.points[]", mesh_point_row_schema());
    append_schema_row(out, "fill: image", image_fill_schema());
    append_schema_row(out, "fill: halftone", halftone_fill_schema());
    append_schema_row(out, "fill: hatch", hatch_fill_schema());
    append_schema_row(out, "mask", mask_schema());
    append_schema_row(out, "effect: drop_shadow", drop_shadow_effect_schema());
    append_schema_row(out, "effect: inner_shadow", inner_shadow_effect_schema());
    append_schema_row(out, "effect: outer_glow", outer_glow_effect_schema());
    append_schema_row(out, "effect: inner_glow", inner_glow_effect_schema());
    append_schema_row(out, "effect: blur", blur_effect_schema());
    append_schema_row(out, "effect: grain", grain_effect_schema());
    append_schema_row(out, "deform: sway", sway_deform_schema());
    append_schema_row(out, "deform: wave", wave_deform_schema());
    append_schema_row(out, "deform: bend", bend_deform_schema());
    append_schema_row(out, "deform: bulge", bulge_deform_schema());
    append_schema_row(out, "deform: taper", taper_deform_schema());
    append_schema_row(out, "deform: twist", twist_deform_schema());
    append_schema_row(out, "deform: skew", skew_deform_schema());
    append_schema_row(out, "deform: roughen", roughen_deform_schema());
    append_schema_row(out, "deform: lattice", lattice_deform_schema());
    append_schema_row(out, "lattice.points[]", lattice_point_row_schema());
    append_schema_row(out, "deform: pins", pins_deform_schema());
    append_schema_row(out, "pins.pins[]", pin_row_schema());
    append_schema_row(out, "deform: spine", spine_deform_schema());
    append_schema_row(out, "path.commands[]", path_command_row_schema());
    append_schema_row(out, "path.points[]", path_point_row_schema());
    append_schema_row(out, "path.segments[]", path_segment_schema());
    append_schema_row(out, "pattern.overrides", pattern_override_schema());
    append_schema_row(out, "polymesh.vertices[]", polymesh_vertex_row_schema());
    append_schema_row(out, "polymesh.faces[]", polymesh_face_row_schema());
    append_schema_row(out, "timeline", timeline_schema());
    append_schema_row(out, "timeline.tracks[]", track_schema());
    append_schema_row(out, "keyframes[]", keyframe_schema());

    out += "\n| Enum / Field | Values |\n";
    out += "| --- | --- |\n";
    append_enum_row(out, "text_align", kTextAlignSpec.all_names());
    append_enum_row(out, "text.wrap", kTextWrapModeSpec.all_names());
    append_enum_row(out, "text.text_box", kTextBoxModeSpec.all_names());
    append_enum_row(out, "text.side", kTextPathSideSpec.all_names());
    append_enum_row(out, "text.path_overflow", kTextPathOverflowSpec.all_names());
    append_enum_row(out, "text.text_baseline", kTextBaselineSpec.all_names());
    append_enum_row(out, "stroke.order", kStrokeOrderSpec.all_names());
    append_enum_row(out, "stroke.align", kStrokeAlignSpec.all_names());
    append_enum_row(out, "path.fill_rule", kFillRuleSpec.all_names());
    append_enum_row(out, "path.curve", kPathCurveModeSpec.all_names());
    append_enum_row(out, "gradient.spread", kGradientSpreadSpec.all_names());
    append_enum_row(out, "mesh.interpolation", kMeshInterpolationSpec.all_names());
    append_enum_row(out, "image.fit", kImageFitSpec.all_names());
    append_enum_row(out, "image.filter", kImageFilterSpec.all_names());
    append_enum_row(out, "halftone.shape", kHalftoneShapeSpec.all_names());
    append_enum_row(out, "halftone.fade", kHalftoneFadeModeSpec.all_names());
    append_enum_row(out, "blur.direction", kBlurDirectionSpec.all_names());
    append_enum_row(out, "grain.blend", kGrainBlendSpec.all_names());
    append_enum_row(out, "brush.type", kBrushTypeSpec.all_names());
    append_enum_row(out, "brush.interpolation", kBrushInterpolationSpec.all_names());
    append_enum_row(out, "art_brush.body_mode", kArtBrushBodyModeSpec.all_names());
    append_enum_row(out, "pattern.mode", kPatternModeSpec.all_names());
    append_enum_row(out, "deform.anchor", kDeformAnchorSpec.all_names());
    append_enum_row(out, "deform.axis", kDeformAxisSpec.all_names());
    append_enum_row(out, "deform.rest_axis", kDeformAxisXYSpec.all_names());
    append_enum_row(out, "deform.fade", kDeformFadeSpec.all_names());
    append_enum_row(out, "deform.interpolation", kDeformInterpolationSpec.all_names());
    append_enum_row(out, "font.source", kFontSourceSpec.all_names());
    return out;
}

} // namespace codlustrator::schema
