#include "bake/baker.h"

#include "eval/path_utils.h"
#include "expr/evaluator.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace codlustrator::bake {

namespace {

std::string ind(int depth) {
    return std::string(static_cast<size_t>(depth) * 2u, ' ');
}

std::string fmt_num(double v) {
    if (!std::isfinite(v) || std::fabs(v) < 0.005)
        return "0";
    char buf[64];
    const int n = std::snprintf(buf, sizeof(buf), "%.2f", v);
    if (n <= 0)
        return "0";
    std::string s(buf, static_cast<size_t>(n));
    if (s.find('.') != std::string::npos) {
        while (!s.empty() && s.back() == '0')
            s.pop_back();
        if (!s.empty() && s.back() == '.')
            s.pop_back();
    }
    if (s == "-0")
        return "0";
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
        if (c == '\\')
            out += "\\\\";
        else if (c == '"')
            out += "\\\"";
        else if (c == '\n')
            out += "\\n";
        else if (c == '\r')
            out += "\\r";
        else if (c == '\t')
            out += "\\t";
        else
            out.push_back(c);
    }
    out.push_back('"');
    return out;
}

bool needs_quotes_scalar(std::string_view s) {
    if (s.empty())
        return true;
    if (s == "true" || s == "false" || s == "null")
        return true;
    bool all_num_chars = true;
    for (char c : s) {
        if (!(std::isdigit(static_cast<unsigned char>(c)) || c == '.' || c == '-' || c == '+')) {
            all_num_chars = false;
        }
        if (c == ' ' || c == '\t' || c == ':' || c == ',' || c == '"' || c == '[' || c == ']' ||
            c == '{' || c == '}' || c == '\n' || c == '\r') {
            return true;
        }
    }
    return all_num_chars;
}

std::string fmt_scalar_str(std::string_view s) {
    return needs_quotes_scalar(s) ? quote_str(s) : std::string(s);
}

std::string sanitize_stem(std::string_view raw) {
    std::string out;
    out.reserve(raw.size());
    bool prev_us = false;
    for (char c : raw) {
        const unsigned char uc = static_cast<unsigned char>(c);
        if (std::isalnum(uc) || c == '-') {
            out.push_back(static_cast<char>(std::tolower(uc)));
            prev_us = false;
        } else if (!prev_us && !out.empty()) {
            out.push_back('_');
            prev_us = true;
        }
    }
    while (!out.empty() && (out.back() == '_' || out.back() == '-'))
        out.pop_back();
    if (out.empty())
        return "part";
    return out;
}

std::string_view spread_name(ir::GradientSpread sp) noexcept {
    switch (sp) {
    case ir::GradientSpread::Pad:
        return "pad";
    case ir::GradientSpread::Reflect:
        return "reflect";
    case ir::GradientSpread::Repeat:
        return "repeat";
    }
    return "pad";
}

std::string_view blend_name(ir::BlendMode b) noexcept {
    switch (b) {
    case ir::BlendMode::Normal:
        return "normal";
    case ir::BlendMode::Multiply:
        return "multiply";
    case ir::BlendMode::Screen:
        return "screen";
    case ir::BlendMode::Overlay:
        return "overlay";
    case ir::BlendMode::Darken:
        return "darken";
    case ir::BlendMode::Lighten:
        return "lighten";
    case ir::BlendMode::ColorDodge:
        return "color-dodge";
    case ir::BlendMode::ColorBurn:
        return "color-burn";
    case ir::BlendMode::HardLight:
        return "hard-light";
    case ir::BlendMode::SoftLight:
        return "soft-light";
    case ir::BlendMode::Difference:
        return "difference";
    case ir::BlendMode::Exclusion:
        return "exclusion";
    case ir::BlendMode::Hue:
        return "hue";
    case ir::BlendMode::Saturation:
        return "saturation";
    case ir::BlendMode::Color:
        return "color";
    case ir::BlendMode::Luminosity:
        return "luminosity";
    case ir::BlendMode::Add:
        return "add";
    }
    return "normal";
}

std::string_view mask_method_name(ir::MaskMethod m) noexcept {
    switch (m) {
    case ir::MaskMethod::Alpha:
        return "alpha";
    case ir::MaskMethod::InvAlpha:
        return "inv-alpha";
    case ir::MaskMethod::Luma:
        return "luma";
    case ir::MaskMethod::InvLuma:
        return "inv-luma";
    case ir::MaskMethod::Add:
        return "add";
    case ir::MaskMethod::Subtract:
        return "subtract";
    case ir::MaskMethod::Intersect:
        return "intersect";
    case ir::MaskMethod::Difference:
        return "difference";
    case ir::MaskMethod::Lighten:
        return "lighten";
    case ir::MaskMethod::Darken:
        return "darken";
    }
    return "alpha";
}

std::string_view image_fit_name(ir::ImageFit f) noexcept {
    switch (f) {
    case ir::ImageFit::Cover:
        return "cover";
    case ir::ImageFit::Contain:
        return "contain";
    case ir::ImageFit::Stretch:
        return "stretch";
    }
    return "contain";
}

std::string_view image_filter_name(ir::ImageFilter f) noexcept {
    switch (f) {
    case ir::ImageFilter::Bilinear:
        return "bilinear";
    case ir::ImageFilter::Nearest:
        return "nearest";
    }
    return "bilinear";
}

std::string_view text_align_name(ir::TextAlign a) noexcept {
    switch (a) {
    case ir::TextAlign::Left:
        return "left";
    case ir::TextAlign::Center:
        return "center";
    case ir::TextAlign::Right:
        return "right";
    }
    return "left";
}

std::string_view text_wrap_name(ir::TextWrapMode w) noexcept {
    switch (w) {
    case ir::TextWrapMode::None:
        return "none";
    case ir::TextWrapMode::Word:
        return "word";
    case ir::TextWrapMode::Character:
        return "character";
    case ir::TextWrapMode::Smart:
        return "smart";
    case ir::TextWrapMode::Ellipsis:
        return "ellipsis";
    }
    return "none";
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
    if (st.cap != "butt")
        out << ind(d) << "cap: " << st.cap << "\n";
    if (st.join != "miter")
        out << ind(d) << "join: " << st.join << "\n";
    if (!st.dash.empty()) {
        out << ind(d) << "dash: [";
        for (size_t i = 0; i < st.dash.size(); ++i) {
            if (i > 0)
                out << ", ";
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
        case ir::StrokeAlign::Inside:
            out << "inside\n";
            break;
        case ir::StrokeAlign::Outside:
            out << "outside\n";
            break;
        case ir::StrokeAlign::Left:
            out << "left\n";
            break;
        case ir::StrokeAlign::Right:
            out << "right\n";
            break;
        case ir::StrokeAlign::Center:
            break;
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
    if (effects.empty())
        return;
    out << ind(depth) << "effects:\n";
    const int d = depth + 1;
    for (const auto& ef : effects) {
        if (const auto* ds = std::get_if<eval::EvaluatedDropShadow>(&ef.value)) {
            out << ind(d) << "- type: drop_shadow\n";
            out << ind(d + 1) << "color: " << expr::format_color_hex(ds->color) << "\n";
            out << ind(d + 1) << "opacity: " << fmt_num(ds->opacity) << "\n";
            out << ind(d + 1) << "offset: [" << fmt_px(ds->offset_x) << ", " << fmt_px(ds->offset_y)
                << "]\n";
            out << ind(d + 1) << "blur: " << fmt_px(ds->blur) << "\n";
        } else if (const auto* is = std::get_if<eval::EvaluatedInnerShadow>(&ef.value)) {
            out << ind(d) << "- type: inner_shadow\n";
            out << ind(d + 1) << "color: " << expr::format_color_hex(is->color) << "\n";
            out << ind(d + 1) << "opacity: " << fmt_num(is->opacity) << "\n";
            out << ind(d + 1) << "offset: [" << fmt_px(is->offset_x) << ", " << fmt_px(is->offset_y)
                << "]\n";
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

void write_anchors(std::ostringstream& out, int depth,
                   const std::vector<eval::EvaluatedAnchor>& anchors,
                   const eval::WorldBounds& eff_bounds, const eval::Matrix3x3& anchor_xform) {
    if (anchors.empty())
        return;
    std::unordered_set<std::string> seen;
    out << ind(depth) << "anchors:\n";
    for (const auto& a : anchors) {
        if (a.name.empty() || !seen.insert(a.name).second)
            continue;
        const eval::Vec2 pt = anchor_xform.transform_point(a.local_pos);
        out << ind(depth + 1) << a.name << ": [" << fmt_px(pt.x - eff_bounds.x) << ", "
            << fmt_px(pt.y - eff_bounds.y) << "]\n";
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
    if (det < 0.0)
        d.sy = -d.sy;
    d.rotate_deg = std::atan2(m.e21, m.e11) * 180.0 / std::numbers::pi;
    d.uniform_scale = std::fabs(std::fabs(d.sx) - std::fabs(d.sy)) < 1e-3;
    return d;
}

void write_transform(std::ostringstream& out, int depth, const DecomposedTransform& dt) {
    if (std::fabs(dt.tx) > 0.005)
        out << ind(depth) << "x: " << fmt_px(dt.tx) << "\n";
    if (std::fabs(dt.ty) > 0.005)
        out << ind(depth) << "y: " << fmt_px(dt.ty) << "\n";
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
                         ir::FillRule& out_fill_rule, std::optional<eval::EvaluatedPaint>& out_fill,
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

struct BakeContext {
    BakeOptions opts;
    double time_sec = 0.0;
    std::string parts_dir;
    std::unordered_map<std::string, std::string> content_to_comp;
    std::unordered_map<std::string, size_t> stem_counters;
    std::vector<BakedFile> extra_files;

    std::string register_component(std::string_view preferred_stem,
                                   const std::string& comp_content) {
        if (auto it = content_to_comp.find(comp_content); it != content_to_comp.end()) {
            return it->second;
        }
        const std::string base = sanitize_stem(preferred_stem);
        size_t& counter = stem_counters[base];
        std::string name;
        do {
            ++counter;
            name = (counter == 1) ? base : (base + "_" + std::to_string(counter));
        } while (std::any_of(extra_files.begin(), extra_files.end(), [&](const BakedFile& f) {
            return f.rel_path == parts_dir + "/" + name + ".toon";
        }));

        content_to_comp.emplace(comp_content, name);
        extra_files.push_back(BakedFile{parts_dir + "/" + name + ".toon", comp_content});
        return name;
    }

    std::string ref_for_component(std::string_view comp_name, bool in_parts_dir) const {
        if (in_parts_dir) {
            return "./" + std::string(comp_name);
        }
        return "./" + parts_dir + "/" + std::string(comp_name);
    }
};

bool is_purely_numeric(std::string_view s) noexcept {
    if (s.empty()) return false;
    for (char c : s) {
        if (c < '0' || c > '9') return false;
    }
    return true;
}

std::string allocate_unique_id(std::string_view desired, std::string_view parent_hint,
                               std::unordered_set<std::string>& used_ids) {
    if (desired.empty())
        return "";
    if (!parent_hint.empty() && is_purely_numeric(desired)) {
        std::string prefixed = std::string(parent_hint) + "_" + std::string(desired);
        if (used_ids.insert(prefixed).second)
            return prefixed;
        for (size_t n = 2;; ++n) {
            std::string numbered = prefixed + "_" + std::to_string(n);
            if (used_ids.insert(numbered).second)
                return numbered;
        }
    }
    std::string cand(desired);
    if (used_ids.insert(cand).second)
        return cand;
    if (!parent_hint.empty()) {
        std::string prefixed = std::string(parent_hint) + "_" + std::string(desired);
        if (used_ids.insert(prefixed).second)
            return prefixed;
        for (size_t n = 2;; ++n) {
            std::string numbered = prefixed + "_" + std::to_string(n);
            if (used_ids.insert(numbered).second)
                return numbered;
        }
    }
    for (size_t n = 2;; ++n) {
        std::string numbered = std::string(desired) + "_" + std::to_string(n);
        if (used_ids.insert(numbered).second)
            return numbered;
    }
}

bool is_unmodified_use_for_keep_refs(const eval::EvaluatedNode& node,
                                     const BakeOptions& opts) noexcept {
    if (!opts.keep_refs || opts.flat)
        return false;
    if (node.type_name != "use")
        return false;
    const auto& p = node.provenance;
    if (p.canonical_use_ref.empty())
        return false;
    if (p.has_own_deform || p.deformed_by_ancestor || p.has_use_overrides ||
        p.has_dynamic_subtree) {
        return false;
    }
    if (opts.bake_strokes && p.has_expanded_brush)
        return false;
    return true;
}

void write_node_body(std::ostringstream& out, int depth, const eval::EvaluatedNode& node,
                     const eval::Matrix3x3& eff_transform, bool as_list_item, BakeContext& ctx,
                     bool in_parts_dir, std::unordered_set<std::string>& used_ids,
                     std::string_view parent_hint, bool allow_extract_self = true,
                     bool emit_outer_attrs = true);

void write_node_common_tail(std::ostringstream& out, int d, const eval::EvaluatedNode& node,
                            const eval::WorldBounds& eff_bounds,
                            const eval::Matrix3x3& anchor_xform, BakeContext& ctx,
                            bool in_parts_dir, std::unordered_set<std::string>& used_ids,
                            std::string_view parent_hint) {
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
        write_node_body(out, d + 1, *node.clip_node, node.clip_node->local_transform, false, ctx,
                        in_parts_dir, used_ids, parent_hint, /*allow_extract_self=*/false,
                        /*emit_outer_attrs=*/true);
    }
    if (node.mask && node.mask->node) {
        out << ind(d) << "mask:\n";
        out << ind(d + 1) << "method: " << mask_method_name(node.mask->method) << "\n";
        out << ind(d + 1) << "node:\n";
        write_node_body(out, d + 2, *node.mask->node, node.mask->node->local_transform, false, ctx,
                        in_parts_dir, used_ids, parent_hint, /*allow_extract_self=*/false,
                        /*emit_outer_attrs=*/true);
    }
    write_effects(out, d, node.effects);
    write_anchors(out, d, node.anchors, eff_bounds, anchor_xform);
}

std::string serialize_component_from_group(const eval::EvaluatedNode& node,
                                           const eval::EvaluatedGroup& g, BakeContext& ctx) {
    std::ostringstream comp;
    comp << "// Baked component by codlustrator bake (t=" << fmt_num(ctx.time_sec) << "s)\n";
    comp << "kind: component\n";
    if (node.provenance.has_explicit_bounds) {
        comp << "bounds:\n";
        comp << "  width: " << fmt_px(std::max(1.0, node.local_bounds.w)) << "\n";
        comp << "  height: " << fmt_px(std::max(1.0, node.local_bounds.h)) << "\n";
    } else {
        comp << "bounds: auto\n";
    }
    comp << "nodes:\n";
    std::unordered_set<std::string> comp_used_ids;
    for (const auto& ch : g.children) {
        write_node_body(comp, 1, ch, ch.local_transform, true, ctx, /*in_parts_dir=*/true,
                        comp_used_ids, "", /*allow_extract_self=*/true, /*emit_outer_attrs=*/true);
    }
    return comp.str();
}

std::string serialize_component_from_pattern_item(const eval::EvaluatedNode& ch, BakeContext& ctx) {
    std::ostringstream comp;
    comp << "// Baked component by codlustrator bake (t=" << fmt_num(ctx.time_sec) << "s)\n";
    comp << "kind: component\n";
    comp << "bounds: auto\n";
    comp << "nodes:\n";
    std::unordered_set<std::string> comp_used_ids;

    // If the pattern item is a plain unclipped group/pattern/polymesh, emit its children directly
    // inside the component (which avoids an unnecessary wrapper group while preserving nested
    // modular extraction).
    if (const auto* g = std::get_if<eval::EvaluatedGroup>(&ch.payload); g && !g->clip_to_bounds) {
        if (ch.type_name == "pattern" && g->children.size() >= 2) {
            for (const auto& sub : g->children) {
                if (sub.type_name == "use") {
                    write_node_body(comp, 1, sub, sub.local_transform, true, ctx,
                                    /*in_parts_dir=*/true, comp_used_ids, "",
                                    /*allow_extract_self=*/true, /*emit_outer_attrs=*/true);
                } else {
                    const std::string sub_content = serialize_component_from_pattern_item(sub, ctx);
                    const std::string sub_stem =
                        !sub.provenance.source_stem.empty()
                            ? sub.provenance.source_stem
                            : (!sub.type_name.empty() ? sub.type_name + "_item" : "item");
                    const std::string comp_name = ctx.register_component(sub_stem, sub_content);
                    const std::string sid = allocate_unique_id(sub.id, ch.id, comp_used_ids);
                    if (!sid.empty()) {
                        comp << "  - id: " << fmt_scalar_str(sid) << "\n";
                        comp << "    type: use\n";
                    } else {
                        comp << "  - type: use\n";
                    }
                    comp << "    ref: " << ctx.ref_for_component(comp_name, true) << "\n";
                    write_transform(comp, 2, decompose_matrix(sub.local_transform));
                    write_node_common_tail(comp, 2, sub, sub.local_bounds,
                                           eval::Matrix3x3::identity(), ctx, /*in_parts_dir=*/true,
                                           comp_used_ids, sid);
                }
            }
            return comp.str();
        }
        for (const auto& sub : g->children) {
            write_node_body(comp, 1, sub, sub.local_transform, true, ctx, /*in_parts_dir=*/true,
                            comp_used_ids, "", /*allow_extract_self=*/true,
                            /*emit_outer_attrs=*/true);
        }
        return comp.str();
    }

    // Leaf primitive or clipped group: emit once at identity transform without outer instance
    // attributes (those live on the instantiating `type: use` node so identical geometries dedup).
    write_node_body(comp, 1, ch, eval::Matrix3x3::identity(), true, ctx, /*in_parts_dir=*/true,
                    comp_used_ids, "", /*allow_extract_self=*/false, /*emit_outer_attrs=*/false);
    return comp.str();
}

void write_node_body(std::ostringstream& out, int depth, const eval::EvaluatedNode& node,
                     const eval::Matrix3x3& eff_transform, bool as_list_item, BakeContext& ctx,
                     bool in_parts_dir, std::unordered_set<std::string>& used_ids,
                     std::string_view parent_hint, bool allow_extract_self, bool emit_outer_attrs) {
    const std::string first_prefix = as_list_item ? (ind(depth) + "- ") : ind(depth);
    const int d = as_list_item ? (depth + 1) : depth;
    const std::string nid =
        emit_outer_attrs ? allocate_unique_id(node.id, parent_hint, used_ids) : std::string{};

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
        write_field_head("id", fmt_scalar_str(nid));
    }

    // Modular `use:` preservation or extraction (default mode, `!opts.flat`).
    if (allow_extract_self && !ctx.opts.flat && node.type_name == "use") {
        if (is_unmodified_use_for_keep_refs(node, ctx.opts)) {
            write_field_head("type", "use");
            out << ind(d) << "ref: " << fmt_scalar_str(node.provenance.canonical_use_ref) << "\n";
            write_transform(out, d, dt);
            if (emit_outer_attrs) {
                write_node_common_tail(out, d, node, node.local_bounds, eval::Matrix3x3::identity(),
                                       ctx, in_parts_dir, used_ids, nid);
            }
            return;
        }
        if (const auto* g = std::get_if<eval::EvaluatedGroup>(&node.payload)) {
            const std::string comp_content = serialize_component_from_group(node, *g, ctx);
            const std::string stem = !node.provenance.source_stem.empty()
                                         ? node.provenance.source_stem
                                         : (!node.id.empty() ? node.id : "part");
            const std::string comp_name = ctx.register_component(stem, comp_content);
            write_field_head("type", "use");
            out << ind(d) << "ref: " << ctx.ref_for_component(comp_name, in_parts_dir) << "\n";
            write_transform(out, d, dt);
            if (emit_outer_attrs) {
                write_node_common_tail(out, d, node, node.local_bounds, eval::Matrix3x3::identity(),
                                       ctx, in_parts_dir, used_ids, nid);
            }
            return;
        }
    }

    std::vector<eval::EvaluatedPathCommand> cmds;
    ir::FillRule fill_rule = ir::FillRule::NonZero;
    std::optional<eval::EvaluatedPaint> fill;
    std::optional<eval::EvaluatedStroke> stroke;
    const bool is_vec = extract_vector_path(node.payload, cmds, fill_rule, fill, stroke);

    eval::WorldBounds eff_anchor_bounds = node.local_bounds;
    eval::Matrix3x3 anchor_xform = eval::Matrix3x3::identity();

    if (is_vec) {
        const bool expand_stroke_node = ctx.opts.bake_strokes && stroke.has_value() &&
                                        stroke->has_expanded_path &&
                                        !stroke->expanded_commands.empty();

        if (expand_stroke_node && !fill.has_value()) {
            write_field_head("type", "path");
            const bool can_bake_xform = !node.clip_node && !node.mask.has_value() &&
                                        node.effects.empty() && stroke->color.is_solid();
            if (can_bake_xform) {
                const auto baked_cmds =
                    eval::transform_path_commands(stroke->expanded_commands, eff_transform);
                out << ind(d) << "d: " << quote_str(eval::format_svg_path_d(baked_cmds)) << "\n";
                eff_anchor_bounds = eval::compute_path_commands_bounds(baked_cmds);
                anchor_xform = eff_transform;
            } else {
                write_transform(out, d, dt);
                out << ind(d)
                    << "d: " << quote_str(eval::format_svg_path_d(stroke->expanded_commands))
                    << "\n";
            }
            write_paint(out, d, "fill", stroke->color);
        } else if (expand_stroke_node && fill.has_value()) {
            write_field_head("type", "group");
            write_transform(out, d, dt);
            out << ind(d) << "nodes:\n";
            const std::string base_id = nid.empty() ? "shape" : nid;
            auto write_fill_child = [&]() {
                const std::string fid = allocate_unique_id(base_id + "_fill", "", used_ids);
                out << ind(d + 1) << "- id: " << fmt_scalar_str(fid) << "\n";
                out << ind(d + 2) << "type: path\n";
                out << ind(d + 2) << "d: " << quote_str(eval::format_svg_path_d(cmds)) << "\n";
                if (fill_rule == ir::FillRule::EvenOdd) {
                    out << ind(d + 2) << "fill_rule: evenodd\n";
                }
                write_paint(out, d + 2, "fill", *fill);
            };
            auto write_stroke_child = [&]() {
                const std::string sid = allocate_unique_id(base_id + "_stroke", "", used_ids);
                out << ind(d + 1) << "- id: " << fmt_scalar_str(sid) << "\n";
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
                eff_anchor_bounds = eval::compute_path_commands_bounds(baked_cmds);
                anchor_xform = eff_transform;
                if (fill_rule == ir::FillRule::EvenOdd) {
                    out << ind(d) << "fill_rule: evenodd\n";
                }
                if (fill.has_value())
                    write_paint(out, d, "fill", *fill);
                if (stroke.has_value()) {
                    write_stroke(out, d, *stroke, std::max(0.001, std::fabs(dt.sx)));
                }
            } else {
                write_transform(out, d, dt);
                out << ind(d) << "d: " << quote_str(eval::format_svg_path_d(cmds)) << "\n";
                if (fill_rule == ir::FillRule::EvenOdd) {
                    out << ind(d) << "fill_rule: evenodd\n";
                }
                if (fill.has_value())
                    write_paint(out, d, "fill", *fill);
                if (stroke.has_value())
                    write_stroke(out, d, *stroke, 1.0);
            }
        }
    } else if (const auto* g = std::get_if<eval::EvaluatedGroup>(&node.payload)) {
        write_field_head("type", "group");
        write_transform(out, d, dt);
        if (g->clip_to_bounds) {
            out << ind(d) << "width: " << fmt_px(g->clip_w) << "\n";
            out << ind(d) << "height: " << fmt_px(g->clip_h) << "\n";
            if (g->rx > 0.005)
                out << ind(d) << "rx: " << fmt_px(g->rx) << "\n";
            if (g->ry > 0.005)
                out << ind(d) << "ry: " << fmt_px(g->ry) << "\n";
            out << ind(d) << "clip: true\n";
        }
        if (!g->children.empty()) {
            out << ind(d) << "nodes:\n";
            const std::string child_hint = !nid.empty() ? nid : std::string(parent_hint);
            const bool modular_pattern =
                !ctx.opts.flat && node.type_name == "pattern" && g->children.size() >= 2;
            for (const auto& ch : g->children) {
                if (modular_pattern && ch.type_name != "use") {
                    const std::string item_content = serialize_component_from_pattern_item(ch, ctx);
                    const std::string base_stem =
                        !node.id.empty()
                            ? (node.id + "_item")
                            : (!ch.type_name.empty() ? (ch.type_name + "_item") : "item");
                    const std::string comp_name = ctx.register_component(base_stem, item_content);
                    const std::string cid = allocate_unique_id(ch.id, child_hint, used_ids);
                    if (!cid.empty()) {
                        out << ind(d + 1) << "- id: " << fmt_scalar_str(cid) << "\n";
                        out << ind(d + 2) << "type: use\n";
                    } else {
                        out << ind(d + 1) << "- type: use\n";
                    }
                    out << ind(d + 2) << "ref: " << ctx.ref_for_component(comp_name, in_parts_dir)
                        << "\n";
                    write_transform(out, d + 2, decompose_matrix(ch.local_transform));
                    write_node_common_tail(out, d + 2, ch, ch.local_bounds,
                                           eval::Matrix3x3::identity(), ctx, in_parts_dir, used_ids,
                                           cid);
                } else {
                    write_node_body(out, d + 1, ch, ch.local_transform, true, ctx, in_parts_dir,
                                    used_ids, child_hint, /*allow_extract_self=*/true,
                                    /*emit_outer_attrs=*/true);
                }
            }
        }
    } else if (const auto* txt = std::get_if<eval::EvaluatedText>(&node.payload)) {
        write_field_head("type", "text");
        write_transform(out, d, dt);
        out << ind(d) << "content: " << quote_str(txt->content) << "\n";
        if (!txt->font_ref.empty()) {
            out << ind(d) << "font: " << fmt_scalar_str(txt->font_ref) << "\n";
        }
        out << ind(d) << "size: " << fmt_px(txt->size_px) << "\n";
        if (txt->text_align != ir::TextAlign::Left) {
            out << ind(d) << "text_align: " << text_align_name(txt->text_align) << "\n";
        }
        if (txt->wrap != ir::TextWrapMode::None) {
            out << ind(d) << "wrap: " << text_wrap_name(txt->wrap) << "\n";
        }
        if (std::fabs(txt->line_height - 1.0) > 1e-4) {
            out << ind(d) << "line_height: " << fmt_num(txt->line_height) << "\n";
        }
        if (std::fabs(txt->letter_spacing - 1.0) > 1e-4) {
            out << ind(d) << "letter_spacing: " << fmt_num(txt->letter_spacing) << "\n";
        }
        if (txt->italic > 1e-4) {
            out << ind(d) << "italic: " << fmt_num(txt->italic) << "\n";
        }
        if (txt->text_box == ir::TextBoxMode::Ascent) {
            out << ind(d) << "text_box: ascent\n";
        } else if (txt->text_box == ir::TextBoxMode::Tight) {
            out << ind(d) << "text_box: tight\n";
        }
        if (txt->max_width > 0.005)
            out << ind(d) << "max_width: " << fmt_px(txt->max_width) << "\n";
        if (txt->max_height > 0.005) {
            out << ind(d) << "max_height: " << fmt_px(txt->max_height) << "\n";
        }
        if (txt->fill.has_value())
            write_paint(out, d, "fill", *txt->fill);
        if (txt->stroke.has_value())
            write_stroke(out, d, *txt->stroke, 1.0);
    } else if (const auto* img = std::get_if<eval::EvaluatedImage>(&node.payload)) {
        write_field_head("type", "image");
        write_transform(out, d, dt);
        out << ind(d) << "src: " << quote_str(img->src_path.string()) << "\n";
        out << ind(d) << "width: " << fmt_px(img->width) << "\n";
        out << ind(d) << "height: " << fmt_px(img->height) << "\n";
        out << ind(d) << "fit: " << image_fit_name(img->fit) << "\n";
        out << ind(d) << "filter: " << image_filter_name(img->filter) << "\n";
    }

    if (emit_outer_attrs) {
        write_node_common_tail(out, d, node, eff_anchor_bounds, anchor_xform, ctx, in_parts_dir,
                               used_ids, nid);
    }
}

} // namespace

Result<BakeResult> bake_scene(const eval::EvaluatedScene& scene, const BakeOptions& opts) {
    BakeContext ctx;
    ctx.opts = opts;
    ctx.time_sec = scene.time_sec;
    ctx.parts_dir = opts.parts_dir_name.empty() ? "parts" : sanitize_stem(opts.parts_dir_name);

    std::ostringstream out;
    out << "// Baked by codlustrator bake (t=" << fmt_num(scene.time_sec) << "s)\n";
    std::unordered_set<std::string> root_used_ids;

    if (opts.node_id.has_value() && !opts.node_id->empty()) {
        const eval::EvaluatedNode* target = scene.find_by_id(*opts.node_id);
        if (!target) {
            std::string msg = "unknown node '" + *opts.node_id + "' for bake --node";
            if (auto qid = scene.suggest_qualified_id(*opts.node_id)) {
                msg += " (did you mean '" + *qid + "'?)";
            }
            return Result<BakeResult>::err("E405", std::move(msg), SourceSpan{});
        }

        const eval::WorldBounds wb = target->world_bounds;
        out << "kind: component\n";
        out << "bounds:\n";
        out << "  width: " << fmt_px(std::max(1.0, wb.w)) << "\n";
        out << "  height: " << fmt_px(std::max(1.0, wb.h)) << "\n";
        out << "nodes:\n";
        const eval::Matrix3x3 shifted = eval::Matrix3x3::multiply(
            eval::Matrix3x3::translate(-wb.x, -wb.y), target->world_transform);
        // Do not wrap the root `--node` itself into a single external component; emit its body
        // directly while still extracting nested `use:`/`pattern:` subcomponents modularly.
        write_node_body(out, 1, *target, shifted, true, ctx, /*in_parts_dir=*/false, root_used_ids,
                        "", /*allow_extract_self=*/false, /*emit_outer_attrs=*/true);
        return Result<BakeResult>::ok(BakeResult{out.str(), std::move(ctx.extra_files)});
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
        write_node_body(out, 1, n, n.local_transform, true, ctx, /*in_parts_dir=*/false,
                        root_used_ids, "", /*allow_extract_self=*/true, /*emit_outer_attrs=*/true);
    }
    return Result<BakeResult>::ok(BakeResult{out.str(), std::move(ctx.extra_files)});
}

} // namespace codlustrator::bake
