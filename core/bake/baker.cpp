#include "bake/baker.h"

#include "eval/path_utils.h"
#include "expr/evaluator.h"

#include <cmath>
#include <cstdio>
#include <numbers>
#include <sstream>
#include <string>
#include <string_view>

namespace codlustrator::bake {

namespace {

std::string ind(int depth) {
    return std::string(static_cast<size_t>(depth) * 2u, ' ');
}

std::string fmt_num(double v) {
    if (!std::isfinite(v) || std::fabs(v) < 0.005) return "0";
    char buf[64];
    const int n = std::snprintf(buf, sizeof(buf), "%.2f", v);
    if (n <= 0) return "0";
    std::string s(buf, static_cast<size_t>(n));
    if (s.find('.') != std::string::npos) {
        while (!s.empty() && s.back() == '0') s.pop_back();
        if (!s.empty() && s.back() == '.') s.pop_back();
    }
    if (s == "-0") return "0";
    return s;
}

std::string fmt_px(double v) {
    return fmt_num(v) + "px";
}

std::string fmt_deg(double v) {
    return fmt_num(v) + "deg";
}

std::string quote_str(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 2);
    out.push_back('"');
    for (char c : s) {
        if (c == '\\') out += "\\\\";
        else if (c == '"') out += "\\\"";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else out.push_back(c);
    }
    out.push_back('"');
    return out;
}

std::string_view spread_name(ir::GradientSpread sp) noexcept {
    switch (sp) {
        case ir::GradientSpread::Pad: return "pad";
        case ir::GradientSpread::Reflect: return "reflect";
        case ir::GradientSpread::Repeat: return "repeat";
    }
    return "pad";
}

std::string_view blend_name(ir::BlendMode b) noexcept {
    switch (b) {
        case ir::BlendMode::Normal: return "normal";
        case ir::BlendMode::Multiply: return "multiply";
        case ir::BlendMode::Screen: return "screen";
        case ir::BlendMode::Overlay: return "overlay";
        case ir::BlendMode::Darken: return "darken";
        case ir::BlendMode::Lighten: return "lighten";
        case ir::BlendMode::ColorDodge: return "color-dodge";
        case ir::BlendMode::ColorBurn: return "color-burn";
        case ir::BlendMode::HardLight: return "hard-light";
        case ir::BlendMode::SoftLight: return "soft-light";
        case ir::BlendMode::Difference: return "difference";
        case ir::BlendMode::Exclusion: return "exclusion";
        case ir::BlendMode::Hue: return "hue";
        case ir::BlendMode::Saturation: return "saturation";
        case ir::BlendMode::Color: return "color";
        case ir::BlendMode::Luminosity: return "luminosity";
        case ir::BlendMode::Add: return "add";
    }
    return "normal";
}

std::string_view mask_method_name(ir::MaskMethod m) noexcept {
    switch (m) {
        case ir::MaskMethod::Alpha: return "alpha";
        case ir::MaskMethod::InvAlpha: return "inv-alpha";
        case ir::MaskMethod::Luma: return "luma";
        case ir::MaskMethod::InvLuma: return "inv-luma";
        case ir::MaskMethod::Add: return "add";
        case ir::MaskMethod::Subtract: return "subtract";
        case ir::MaskMethod::Intersect: return "intersect";
        case ir::MaskMethod::Difference: return "difference";
        case ir::MaskMethod::Lighten: return "lighten";
        case ir::MaskMethod::Darken: return "darken";
    }
    return "alpha";
}

std::string_view image_fit_name(ir::ImageFit f) noexcept {
    switch (f) {
        case ir::ImageFit::Cover: return "cover";
        case ir::ImageFit::Contain: return "contain";
        case ir::ImageFit::Stretch: return "stretch";
    }
    return "contain";
}

std::string_view image_filter_name(ir::ImageFilter f) noexcept {
    switch (f) {
        case ir::ImageFilter::Bilinear: return "bilinear";
        case ir::ImageFilter::Nearest: return "nearest";
    }
    return "bilinear";
}

void write_paint(std::ostringstream& out, int depth, std::string_view key,
                 const eval::EvaluatedPaint& paint) {
    if (const auto* col = std::get_if<eval::EvaluatedColor>(&paint.value)) {
        out << ind(depth) << key << ": " << expr::format_color_hex(*col) << "\n";
        return;
    }
    out << ind(depth) << key << ":\n";
    const int d = depth + 1;
    if (const auto* lg = std::get_if<eval::EvaluatedLinearGradient>(&paint.value)) {
        out << ind(d) << "type: linear\n";
        out << ind(d) << "from: [" << fmt_px(lg->x1) << ", " << fmt_px(lg->y1) << "]\n";
        out << ind(d) << "to: [" << fmt_px(lg->x2) << ", " << fmt_px(lg->y2) << "]\n";
        if (lg->spread != ir::GradientSpread::Pad) {
            out << ind(d) << "spread: " << spread_name(lg->spread) << "\n";
        }
        out << ind(d) << "stops[" << lg->stops.size() << "]{offset,color}:\n";
        for (const auto& st : lg->stops) {
            out << ind(d + 1) << fmt_num(st.offset) << "," << expr::format_color_hex(st.color)
                << "\n";
        }
    } else if (const auto* rg = std::get_if<eval::EvaluatedRadialGradient>(&paint.value)) {
        out << ind(d) << "type: radial\n";
        out << ind(d) << "center: [" << fmt_px(rg->cx) << ", " << fmt_px(rg->cy) << "]\n";
        if (rg->elliptical) {
            out << ind(d) << "rx: " << fmt_px(rg->rx) << "\n";
            out << ind(d) << "ry: " << fmt_px(rg->ry) << "\n";
            if (std::abs(rg->angle_deg) > 1e-4) {
                out << ind(d) << "angle: " << fmt_deg(rg->angle_deg) << "\n";
            }
        } else {
            out << ind(d) << "r: " << fmt_px(rg->r) << "\n";
        }
        if (std::hypot(rg->fx - rg->cx, rg->fy - rg->cy) > 0.01) {
            out << ind(d) << "focal: [" << fmt_px(rg->fx) << ", " << fmt_px(rg->fy) << "]\n";
        }
        if (rg->fr > 0.01) {
            out << ind(d) << "fr: " << fmt_px(rg->fr) << "\n";
        }
        if (rg->spread != ir::GradientSpread::Pad) {
            out << ind(d) << "spread: " << spread_name(rg->spread) << "\n";
        }
        out << ind(d) << "stops[" << rg->stops.size() << "]{offset,color}:\n";
        for (const auto& st : rg->stops) {
            out << ind(d + 1) << fmt_num(st.offset) << "," << expr::format_color_hex(st.color)
                << "\n";
        }
    } else if (const auto* cg = std::get_if<eval::EvaluatedConicGradient>(&paint.value)) {
        out << ind(d) << "type: conic\n";
        out << ind(d) << "center: [" << fmt_px(cg->cx) << ", " << fmt_px(cg->cy) << "]\n";
        out << ind(d) << "angle: " << fmt_deg(cg->angle_deg) << "\n";
        out << ind(d) << "stops[" << cg->stops.size() << "]{offset,color}:\n";
        for (const auto& st : cg->stops) {
            out << ind(d + 1) << fmt_num(st.offset) << "," << expr::format_color_hex(st.color)
                << "\n";
        }
    } else if (const auto* fg = std::get_if<eval::EvaluatedFreeformGradient>(&paint.value)) {
        out << ind(d) << "type: freeform\n";
        out << ind(d) << "power: " << fmt_num(fg->power) << "\n";
        if (fg->background.has_value()) {
            out << ind(d) << "background: " << expr::format_color_hex(*fg->background) << "\n";
        }
        out << ind(d) << "points[" << fg->points.size() << "]{x,y,color,weight,radius}:\n";
        for (const auto& pt : fg->points) {
            out << ind(d + 1) << fmt_px(pt.x) << "," << fmt_px(pt.y) << ","
                << expr::format_color_hex(pt.color) << "," << fmt_num(pt.weight) << ","
                << fmt_px(pt.radius) << "\n";
        }
    } else if (const auto* mg = std::get_if<eval::EvaluatedMeshGradient>(&paint.value)) {
        out << ind(d) << "type: mesh\n";
        out << ind(d) << "rows: " << mg->rows << "\n";
        out << ind(d) << "cols: " << mg->cols << "\n";
        out << ind(d) << "interpolation: "
            << (mg->interpolation == ir::MeshInterpolation::Linear ? "linear" : "smooth") << "\n";
        out << ind(d) << "points[" << mg->points.size() << "]{x,y,color}:\n";
        for (const auto& pt : mg->points) {
            out << ind(d + 1) << fmt_px(pt.x) << "," << fmt_px(pt.y) << ","
                << expr::format_color_hex(pt.color) << "\n";
        }
    } else if (const auto* im = std::get_if<eval::EvaluatedImageFill>(&paint.value)) {
        out << ind(d) << "type: image\n";
        out << ind(d) << "src: " << quote_str(im->src_path.string()) << "\n";
        out << ind(d) << "fit: " << image_fit_name(im->fit) << "\n";
        out << ind(d) << "filter: " << image_filter_name(im->filter) << "\n";
    } else if (const auto* hf = std::get_if<eval::EvaluatedHalftoneFill>(&paint.value)) {
        out << ind(d) << "type: halftone\n";
        out << ind(d) << "color: " << expr::format_color_hex(hf->color) << "\n";
        if (hf->background.has_value()) {
            out << ind(d) << "background: " << expr::format_color_hex(*hf->background) << "\n";
        }
        out << ind(d) << "spacing: " << fmt_px(hf->spacing) << "\n";
        out << ind(d) << "angle: " << fmt_deg(hf->angle_deg) << "\n";
        if (hf->shape == ir::HalftoneShape::Diamond) {
            out << ind(d) << "shape: diamond\n";
        } else if (hf->shape == ir::HalftoneShape::Square) {
            out << ind(d) << "shape: square\n";
        }
        if (hf->has_fade) {
            out << ind(d) << "radius_from: " << fmt_px(hf->radius_from) << "\n";
            out << ind(d) << "radius_to: " << fmt_px(hf->radius_to) << "\n";
            if (hf->fade == ir::HalftoneFadeMode::Radial) {
                out << ind(d) << "fade: radial\n";
                out << ind(d) << "center: [" << fmt_px(hf->cx) << ", " << fmt_px(hf->cy) << "]\n";
                out << ind(d) << "fade_r: " << fmt_px(hf->fade_r) << "\n";
            } else {
                out << ind(d) << "from: [" << fmt_px(hf->x1) << ", " << fmt_px(hf->y1) << "]\n";
                out << ind(d) << "to: [" << fmt_px(hf->x2) << ", " << fmt_px(hf->y2) << "]\n";
            }
        } else {
            out << ind(d) << "radius: " << fmt_px(hf->radius) << "\n";
        }
    } else if (const auto* ht = std::get_if<eval::EvaluatedHatchFill>(&paint.value)) {
        out << ind(d) << "type: hatch\n";
        out << ind(d) << "color: " << expr::format_color_hex(ht->color) << "\n";
        if (ht->background.has_value()) {
            out << ind(d) << "background: " << expr::format_color_hex(*ht->background) << "\n";
        }
        out << ind(d) << "spacing: " << fmt_px(ht->spacing) << "\n";
        out << ind(d) << "line_width: " << fmt_px(ht->line_width) << "\n";
        out << ind(d) << "angle: " << fmt_deg(ht->angle_deg) << "\n";
        if (ht->cross_angle_deg.has_value()) {
            out << ind(d) << "cross_angle: " << fmt_deg(*ht->cross_angle_deg) << "\n";
        }
        if (ht->jitter > 0.0005) {
            out << ind(d) << "jitter: " << fmt_num(ht->jitter) << "\n";
        }
        if (ht->seed != 0) {
            out << ind(d) << "seed: " << ht->seed << "\n";
        }
    }
}

void write_stroke(std::ostringstream& out, int depth, const eval::EvaluatedStroke& st,
                  double width_scale = 1.0) {
    out << ind(depth) << "stroke:\n";
    const int d = depth + 1;
    write_paint(out, d, "color", st.color);
    out << ind(d) << "width: " << fmt_px(st.width * width_scale) << "\n";
    if (st.cap != "butt") out << ind(d) << "cap: " << st.cap << "\n";
    if (st.join != "miter") out << ind(d) << "join: " << st.join << "\n";
    if (!st.dash.empty()) {
        out << ind(d) << "dash: [";
        for (size_t i = 0; i < st.dash.size(); ++i) {
            if (i > 0) out << ", ";
            out << fmt_px(st.dash[i] * width_scale);
        }
        out << "]\n";
    }
    if (std::fabs(st.dash_offset) > 0.005) {
        out << ind(d) << "dash_offset: " << fmt_px(st.dash_offset * width_scale) << "\n";
    }
    if (std::fabs(st.miter_limit - 4.0) > 0.005) {
        out << ind(d) << "miter_limit: " << fmt_num(st.miter_limit) << "\n";
    }
    if (st.order == ir::StrokeOrder::Under) {
        out << ind(d) << "order: under\n";
    }
    if (st.align != ir::StrokeAlign::Center) {
        out << ind(d) << "align: ";
        switch (st.align) {
            case ir::StrokeAlign::Inside: out << "inside\n"; break;
            case ir::StrokeAlign::Outside: out << "outside\n"; break;
            case ir::StrokeAlign::Left: out << "left\n"; break;
            case ir::StrokeAlign::Right: out << "right\n"; break;
            case ir::StrokeAlign::Center: break;
        }
    }
    if (st.trim_start > 0.0005) {
        out << ind(d) << "trim_start: " << fmt_num(st.trim_start * 100.0) << "%\n";
    }
    if (st.trim_end < 0.9995) {
        out << ind(d) << "trim_end: " << fmt_num(st.trim_end * 100.0) << "%\n";
    }
    if (!st.brush_ref.empty()) {
        out << ind(d) << "brush: " << st.brush_ref << "\n";
    }
}

void write_effects(std::ostringstream& out, int depth,
                   const std::vector<eval::EvaluatedEffect>& effects) {
    if (effects.empty()) return;
    out << ind(depth) << "effects:\n";
    const int d = depth + 1;
    for (const auto& ef : effects) {
        if (const auto* ds = std::get_if<eval::EvaluatedDropShadow>(&ef.value)) {
            out << ind(d) << "- type: drop_shadow\n";
            out << ind(d + 1) << "color: " << expr::format_color_hex(ds->color) << "\n";
            out << ind(d + 1) << "opacity: " << fmt_num(ds->opacity) << "\n";
            out << ind(d + 1) << "offset: [" << fmt_px(ds->offset_x) << ", "
                << fmt_px(ds->offset_y) << "]\n";
            out << ind(d + 1) << "blur: " << fmt_px(ds->blur) << "\n";
        } else if (const auto* is = std::get_if<eval::EvaluatedInnerShadow>(&ef.value)) {
            out << ind(d) << "- type: inner_shadow\n";
            out << ind(d + 1) << "color: " << expr::format_color_hex(is->color) << "\n";
            out << ind(d + 1) << "opacity: " << fmt_num(is->opacity) << "\n";
            out << ind(d + 1) << "offset: [" << fmt_px(is->offset_x) << ", "
                << fmt_px(is->offset_y) << "]\n";
            out << ind(d + 1) << "blur: " << fmt_px(is->blur) << "\n";
        } else if (const auto* og = std::get_if<eval::EvaluatedOuterGlow>(&ef.value)) {
            out << ind(d) << "- type: outer_glow\n";
            out << ind(d + 1) << "color: "
                << (og->self_color ? std::string("self") : expr::format_color_hex(og->color))
                << "\n";
            out << ind(d + 1) << "opacity: " << fmt_num(og->opacity) << "\n";
            out << ind(d + 1) << "blur: " << fmt_px(og->blur) << "\n";
        } else if (const auto* ig = std::get_if<eval::EvaluatedInnerGlow>(&ef.value)) {
            out << ind(d) << "- type: inner_glow\n";
            out << ind(d + 1) << "color: " << expr::format_color_hex(ig->color) << "\n";
            out << ind(d + 1) << "opacity: " << fmt_num(ig->opacity) << "\n";
            out << ind(d + 1) << "blur: " << fmt_px(ig->blur) << "\n";
        } else if (const auto* bl = std::get_if<eval::EvaluatedBlur>(&ef.value)) {
            out << ind(d) << "- type: blur\n";
            out << ind(d + 1) << "sigma: " << fmt_px(bl->sigma) << "\n";
            if (bl->direction == ir::BlurDirection::Horizontal) {
                out << ind(d + 1) << "direction: horizontal\n";
            } else if (bl->direction == ir::BlurDirection::Vertical) {
                out << ind(d + 1) << "direction: vertical\n";
            }
        } else if (const auto* gr = std::get_if<eval::EvaluatedGrain>(&ef.value)) {
            out << ind(d) << "- type: grain\n";
            out << ind(d + 1) << "amount: " << fmt_num(gr->amount) << "\n";
            if (std::fabs(gr->scale - 1.0) > 0.001) {
                out << ind(d + 1) << "scale: " << fmt_num(gr->scale) << "\n";
            }
            if (!gr->monochrome) {
                out << ind(d + 1) << "monochrome: false\n";
            }
            if (gr->blend == ir::GrainBlend::SoftLight) {
                out << ind(d + 1) << "blend: soft-light\n";
            } else if (gr->blend == ir::GrainBlend::Multiply) {
                out << ind(d + 1) << "blend: multiply\n";
            }
            if (gr->seed != 0) {
                out << ind(d + 1) << "seed: " << gr->seed << "\n";
            }
        }
    }
}

struct DecomposedTransform {
    double tx = 0.0;
    double ty = 0.0;
    double rotate_deg = 0.0;
    double sx = 1.0;
    double sy = 1.0;
    bool uniform_scale = true;
};

DecomposedTransform decompose_matrix(const eval::Matrix3x3& m) noexcept {
    DecomposedTransform d;
    d.tx = m.e13;
    d.ty = m.e23;
    d.sx = std::hypot(m.e11, m.e21);
    d.sy = std::hypot(m.e12, m.e22);
    const double det = m.e11 * m.e22 - m.e12 * m.e21;
    if (det < 0.0) d.sy = -d.sy;
    d.rotate_deg = std::atan2(m.e21, m.e11) * 180.0 / std::numbers::pi;
    d.uniform_scale = std::fabs(std::fabs(d.sx) - std::fabs(d.sy)) < 1e-3;
    return d;
}

void write_transform(std::ostringstream& out, int depth, const DecomposedTransform& dt) {
    if (std::fabs(dt.tx) > 0.005) out << ind(depth) << "x: " << fmt_px(dt.tx) << "\n";
    if (std::fabs(dt.ty) > 0.005) out << ind(depth) << "y: " << fmt_px(dt.ty) << "\n";
    if (std::fabs(dt.rotate_deg) > 0.005) {
        out << ind(depth) << "rotate: " << fmt_deg(dt.rotate_deg) << "\n";
    }
    if (std::fabs(dt.sx - 1.0) > 0.001 || std::fabs(dt.sy - 1.0) > 0.001) {
        if (dt.uniform_scale && dt.sx > 0.0 && dt.sy > 0.0) {
            out << ind(depth) << "scale: " << fmt_num(dt.sx) << "\n";
        } else {
            out << ind(depth) << "scale_x: " << fmt_num(dt.sx) << "\n";
            out << ind(depth) << "scale_y: " << fmt_num(dt.sy) << "\n";
        }
    }
}

bool extract_vector_path(const eval::EvaluatedNode::Payload& payload,
                         std::vector<eval::EvaluatedPathCommand>& out_cmds,
                         ir::FillRule& out_fill_rule,
                         std::optional<eval::EvaluatedPaint>& out_fill,
                         std::optional<eval::EvaluatedStroke>& out_stroke) {
    out_fill_rule = ir::FillRule::NonZero;
    if (const auto* p = std::get_if<eval::EvaluatedPath>(&payload)) {
        out_cmds = p->commands;
        out_fill_rule = p->fill_rule;
        out_fill = p->fill;
        out_stroke = p->stroke;
        return true;
    }
    if (const auto* r = std::get_if<eval::EvaluatedRect>(&payload)) {
        out_cmds = eval::rect_to_path_commands(*r);
        out_fill = r->fill;
        out_stroke = r->stroke;
        return true;
    }
    if (const auto* c = std::get_if<eval::EvaluatedCircle>(&payload)) {
        out_cmds = eval::circle_to_path_commands(*c);
        out_fill = c->fill;
        out_stroke = c->stroke;
        return true;
    }
    if (const auto* e = std::get_if<eval::EvaluatedEllipse>(&payload)) {
        out_cmds = eval::ellipse_to_path_commands(*e);
        out_fill = e->fill;
        out_stroke = e->stroke;
        return true;
    }
    if (const auto* l = std::get_if<eval::EvaluatedLine>(&payload)) {
        out_cmds = eval::line_to_path_commands(*l);
        out_fill = std::nullopt;
        out_stroke = l->stroke;
        return true;
    }
    if (const auto* poly = std::get_if<eval::EvaluatedPolygon>(&payload)) {
        out_cmds = eval::polygon_to_path_commands(*poly);
        out_fill = poly->fill;
        out_stroke = poly->stroke;
        return true;
    }
    return false;
}

void write_node_body(std::ostringstream& out, int depth, const eval::EvaluatedNode& node,
                     const eval::Matrix3x3& eff_transform, bool as_list_item, bool bake_strokes,
                     const std::string& id_override = "") {
    const std::string first_prefix = as_list_item ? (ind(depth) + "- ") : ind(depth);
    const int d = as_list_item ? (depth + 1) : depth;
    const std::string nid = id_override.empty() ? node.id : id_override;

    std::vector<eval::EvaluatedPathCommand> cmds;
    ir::FillRule fill_rule = ir::FillRule::NonZero;
    std::optional<eval::EvaluatedPaint> fill;
    std::optional<eval::EvaluatedStroke> stroke;
    const bool is_vec = extract_vector_path(node.payload, cmds, fill_rule, fill, stroke);

    bool wrote_first = false;
    auto write_field_head = [&](std::string_view key, const std::string& val) {
        if (!wrote_first) {
            out << first_prefix << key << ": " << val << "\n";
            wrote_first = true;
        } else {
            out << ind(d) << key << ": " << val << "\n";
        }
    };

    const DecomposedTransform dt = decompose_matrix(eff_transform);

    if (!nid.empty()) {
        write_field_head("id", nid);
    }

    if (is_vec) {
        const bool expand_stroke_node =
            bake_strokes && stroke.has_value() && stroke->has_expanded_path &&
            !stroke->expanded_commands.empty();

        if (expand_stroke_node && !fill.has_value()) {
            write_field_head("type", "path");
            const bool can_bake_xform =
                !node.clip_node && !node.mask.has_value() && node.effects.empty() &&
                stroke->color.is_solid();
            if (can_bake_xform) {
                const auto baked_cmds =
                    eval::transform_path_commands(stroke->expanded_commands, eff_transform);
                out << ind(d) << "d: " << quote_str(eval::format_svg_path_d(baked_cmds)) << "\n";
            } else {
                write_transform(out, d, dt);
                out << ind(d) << "d: "
                    << quote_str(eval::format_svg_path_d(stroke->expanded_commands)) << "\n";
            }
            write_paint(out, d, "fill", stroke->color);
        } else if (expand_stroke_node && fill.has_value()) {
            write_field_head("type", "group");
            write_transform(out, d, dt);
            out << ind(d) << "nodes:\n";
            const std::string base_id = nid.empty() ? "shape" : nid;
            auto write_fill_child = [&]() {
                out << ind(d + 1) << "- id: " << base_id << "_fill\n";
                out << ind(d + 2) << "type: path\n";
                out << ind(d + 2) << "d: " << quote_str(eval::format_svg_path_d(cmds)) << "\n";
                if (fill_rule == ir::FillRule::EvenOdd) {
                    out << ind(d + 2) << "fill_rule: evenodd\n";
                }
                write_paint(out, d + 2, "fill", *fill);
            };
            auto write_stroke_child = [&]() {
                out << ind(d + 1) << "- id: " << base_id << "_stroke\n";
                out << ind(d + 2) << "type: path\n";
                out << ind(d + 2)
                    << "d: " << quote_str(eval::format_svg_path_d(stroke->expanded_commands))
                    << "\n";
                write_paint(out, d + 2, "fill", stroke->color);
            };
            if (stroke->order == ir::StrokeOrder::Under) {
                write_stroke_child();
                write_fill_child();
            } else {
                write_fill_child();
                write_stroke_child();
            }
        } else {
            write_field_head("type", "path");
            const bool can_bake_xform =
                !node.clip_node && !node.mask.has_value() && node.effects.empty() &&
                (!fill.has_value() || fill->is_solid()) &&
                (!stroke.has_value() || (stroke->color.is_solid() && dt.uniform_scale));

            if (can_bake_xform) {
                const auto baked_cmds = eval::transform_path_commands(cmds, eff_transform);
                out << ind(d) << "d: " << quote_str(eval::format_svg_path_d(baked_cmds)) << "\n";
                if (fill_rule == ir::FillRule::EvenOdd) {
                    out << ind(d) << "fill_rule: evenodd\n";
                }
                if (fill.has_value()) write_paint(out, d, "fill", *fill);
                if (stroke.has_value()) {
                    write_stroke(out, d, *stroke, std::max(0.001, std::fabs(dt.sx)));
                }
            } else {
                write_transform(out, d, dt);
                out << ind(d) << "d: " << quote_str(eval::format_svg_path_d(cmds)) << "\n";
                if (fill_rule == ir::FillRule::EvenOdd) {
                    out << ind(d) << "fill_rule: evenodd\n";
                }
                if (fill.has_value()) write_paint(out, d, "fill", *fill);
                if (stroke.has_value()) write_stroke(out, d, *stroke, 1.0);
            }
        }
    } else if (const auto* g = std::get_if<eval::EvaluatedGroup>(&node.payload)) {
        write_field_head("type", "group");
        write_transform(out, d, dt);
        if (g->clip_to_bounds) {
            out << ind(d) << "width: " << fmt_px(g->clip_w) << "\n";
            out << ind(d) << "height: " << fmt_px(g->clip_h) << "\n";
            if (g->rx > 0.005) out << ind(d) << "rx: " << fmt_px(g->rx) << "\n";
            if (g->ry > 0.005) out << ind(d) << "ry: " << fmt_px(g->ry) << "\n";
            out << ind(d) << "clip: true\n";
        }
        if (!g->children.empty()) {
            out << ind(d) << "nodes:\n";
            for (const auto& ch : g->children) {
                write_node_body(out, d + 1, ch, ch.local_transform, true, bake_strokes);
            }
        }
    } else if (const auto* txt = std::get_if<eval::EvaluatedText>(&node.payload)) {
        write_field_head("type", "text");
        write_transform(out, d, dt);
        out << ind(d) << "content: " << quote_str(txt->content) << "\n";
        out << ind(d) << "size: " << fmt_px(txt->size_px) << "\n";
        if (std::fabs(txt->line_height - 1.0) > 1e-4) {
            out << ind(d) << "line_height: " << fmt_num(txt->line_height) << "\n";
        }
        if (txt->text_box == ir::TextBoxMode::Ascent) {
            out << ind(d) << "text_box: ascent\n";
        } else if (txt->text_box == ir::TextBoxMode::Tight) {
            out << ind(d) << "text_box: tight\n";
        }
        if (txt->max_width > 0.005) out << ind(d) << "max_width: " << fmt_px(txt->max_width) << "\n";
        if (txt->max_height > 0.005) {
            out << ind(d) << "max_height: " << fmt_px(txt->max_height) << "\n";
        }
        if (txt->fill.has_value()) write_paint(out, d, "fill", *txt->fill);
        if (txt->stroke.has_value()) write_stroke(out, d, *txt->stroke, 1.0);
    } else if (const auto* img = std::get_if<eval::EvaluatedImage>(&node.payload)) {
        write_field_head("type", "image");
        write_transform(out, d, dt);
        out << ind(d) << "src: " << quote_str(img->src_path.string()) << "\n";
        out << ind(d) << "width: " << fmt_px(img->width) << "\n";
        out << ind(d) << "height: " << fmt_px(img->height) << "\n";
        out << ind(d) << "fit: " << image_fit_name(img->fit) << "\n";
        out << ind(d) << "filter: " << image_filter_name(img->filter) << "\n";
    }

    if (std::fabs(node.opacity - 1.0) > 0.001) {
        out << ind(d) << "opacity: " << fmt_num(node.opacity) << "\n";
    }
    if (!node.visible) {
        out << ind(d) << "visible: false\n";
    }
    if (node.blend != ir::BlendMode::Normal) {
        out << ind(d) << "blend: " << blend_name(node.blend) << "\n";
    }
    if (node.clip_node) {
        out << ind(d) << "clip:\n";
        write_node_body(out, d + 1, *node.clip_node, node.clip_node->local_transform, false,
                        bake_strokes);
    }
    if (node.mask && node.mask->node) {
        out << ind(d) << "mask:\n";
        out << ind(d + 1) << "method: " << mask_method_name(node.mask->method) << "\n";
        out << ind(d + 1) << "node:\n";
        write_node_body(out, d + 2, *node.mask->node, node.mask->node->local_transform, false,
                        bake_strokes);
    }
    write_effects(out, d, node.effects);
}

} // namespace

Result<std::string> bake_scene_to_toon(const eval::EvaluatedScene& scene,
                                       const BakeOptions& opts) {
    std::ostringstream out;
    out << "// Baked by codlustrator bake (t=" << fmt_num(scene.time_sec) << "s)\n";

    if (opts.node_id.has_value() && !opts.node_id->empty()) {
        const eval::EvaluatedNode* target = scene.find_by_id(*opts.node_id);
        if (!target) {
            std::string msg = "unknown node '" + *opts.node_id + "' for bake --node";
            if (auto qid = scene.suggest_qualified_id(*opts.node_id)) {
                msg += " (did you mean '" + *qid + "'?)";
            }
            return Result<std::string>::err("E405", std::move(msg), SourceSpan{});
        }

        const eval::WorldBounds wb = target->world_bounds;
        out << "kind: component\n";
        out << "bounds:\n";
        out << "  width: " << fmt_px(std::max(1.0, wb.w)) << "\n";
        out << "  height: " << fmt_px(std::max(1.0, wb.h)) << "\n";
        out << "nodes:\n";
        const eval::Matrix3x3 shifted = eval::Matrix3x3::multiply(
            eval::Matrix3x3::translate(-wb.x, -wb.y), target->world_transform);
        write_node_body(out, 1, *target, shifted, true, opts.bake_strokes);
        return Result<std::string>::ok(out.str());
    }

    out << "kind: scene\n";
    out << "artboard:\n";
    out << "  width: " << fmt_px(scene.artboard_w) << "\n";
    out << "  height: " << fmt_px(scene.artboard_h) << "\n";
    if (scene.background.has_value()) {
        write_paint(out, 1, "background", *scene.background);
    }
    if (scene.artboard_clip) {
        out << "  clip: true\n";
    }
    out << "nodes:\n";
    for (const auto& n : scene.nodes) {
        write_node_body(out, 1, n, n.local_transform, true, opts.bake_strokes);
    }
    return Result<std::string>::ok(out.str());
}

} // namespace codlustrator::bake
