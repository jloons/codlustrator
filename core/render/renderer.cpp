#include "render/renderer.h"

#include "render/debug_overlay.h"
#include "render/gradient_rasterizer.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <memory>
#include <numbers>
#include <string>

#if defined(_WIN32)
#include <process.h>
#else
#include <unistd.h>
#endif

#include <thorvg.h>

namespace codlustrator::render {

namespace fs = std::filesystem;

namespace {

uint8_t opacity_to_u8(double op) noexcept {
    const double clamped = std::clamp(op, 0.0, 1.0);
    return static_cast<uint8_t>(std::lround(clamped * 255.0));
}

tvg::Matrix to_tvg_matrix(const eval::Matrix3x3& m) noexcept {
    return tvg::Matrix{
        static_cast<float>(m.e11), static_cast<float>(m.e12), static_cast<float>(m.e13),
        static_cast<float>(m.e21), static_cast<float>(m.e22), static_cast<float>(m.e23),
        0.0f,                      0.0f,                      1.0f,
    };
}

tvg::StrokeCap to_tvg_cap(std::string_view cap) noexcept {
    if (cap == "round") return tvg::StrokeCap::Round;
    if (cap == "square") return tvg::StrokeCap::Square;
    return tvg::StrokeCap::Butt;
}

tvg::StrokeJoin to_tvg_join(std::string_view join) noexcept {
    if (join == "round") return tvg::StrokeJoin::Round;
    if (join == "bevel") return tvg::StrokeJoin::Bevel;
    return tvg::StrokeJoin::Miter;
}

tvg::FillSpread to_tvg_spread(ir::GradientSpread spread) noexcept {
    switch (spread) {
        case ir::GradientSpread::Pad: return tvg::FillSpread::Pad;
        case ir::GradientSpread::Reflect: return tvg::FillSpread::Reflect;
        case ir::GradientSpread::Repeat: return tvg::FillSpread::Repeat;
    }
    return tvg::FillSpread::Pad;
}

tvg::FilterMethod to_tvg_filter(ir::ImageFilter filter) noexcept {
    switch (filter) {
        case ir::ImageFilter::Bilinear: return tvg::FilterMethod::Bilinear;
        case ir::ImageFilter::Nearest: return tvg::FilterMethod::Nearest;
    }
    return tvg::FilterMethod::Bilinear;
}

tvg::FillRule to_tvg_fill_rule(ir::FillRule rule) noexcept {
    return (rule == ir::FillRule::EvenOdd) ? tvg::FillRule::EvenOdd : tvg::FillRule::NonZero;
}

tvg::TextWrap to_tvg_text_wrap(ir::TextWrapMode mode) noexcept {
    switch (mode) {
        case ir::TextWrapMode::None: return tvg::TextWrap::None;
        case ir::TextWrapMode::Word: return tvg::TextWrap::Word;
        case ir::TextWrapMode::Character: return tvg::TextWrap::Character;
        case ir::TextWrapMode::Smart: return tvg::TextWrap::Smart;
        case ir::TextWrapMode::Ellipsis: return tvg::TextWrap::Ellipsis;
    }
    return tvg::TextWrap::None;
}

float to_tvg_text_align_x(ir::TextAlign align) noexcept {
    switch (align) {
        case ir::TextAlign::Left: return 0.0f;
        case ir::TextAlign::Center: return 0.5f;
        case ir::TextAlign::Right: return 1.0f;
    }
    return 0.0f;
}

tvg::MaskMethod to_tvg_mask_method(ir::MaskMethod m) noexcept {
    switch (m) {
        case ir::MaskMethod::Alpha: return tvg::MaskMethod::Alpha;
        case ir::MaskMethod::InvAlpha: return tvg::MaskMethod::InvAlpha;
        case ir::MaskMethod::Luma: return tvg::MaskMethod::Luma;
        case ir::MaskMethod::InvLuma: return tvg::MaskMethod::InvLuma;
        case ir::MaskMethod::Add: return tvg::MaskMethod::Add;
        case ir::MaskMethod::Subtract: return tvg::MaskMethod::Subtract;
        case ir::MaskMethod::Intersect: return tvg::MaskMethod::Intersect;
        case ir::MaskMethod::Difference: return tvg::MaskMethod::Difference;
        case ir::MaskMethod::Lighten: return tvg::MaskMethod::Lighten;
        case ir::MaskMethod::Darken: return tvg::MaskMethod::Darken;
    }
    return tvg::MaskMethod::Alpha;
}

tvg::BlendMethod to_tvg_blend_method(ir::BlendMode b) noexcept {
    switch (b) {
        case ir::BlendMode::Normal: return tvg::BlendMethod::Normal;
        case ir::BlendMode::Multiply: return tvg::BlendMethod::Multiply;
        case ir::BlendMode::Screen: return tvg::BlendMethod::Screen;
        case ir::BlendMode::Overlay: return tvg::BlendMethod::Overlay;
        case ir::BlendMode::Darken: return tvg::BlendMethod::Darken;
        case ir::BlendMode::Lighten: return tvg::BlendMethod::Lighten;
        case ir::BlendMode::ColorDodge: return tvg::BlendMethod::ColorDodge;
        case ir::BlendMode::ColorBurn: return tvg::BlendMethod::ColorBurn;
        case ir::BlendMode::HardLight: return tvg::BlendMethod::HardLight;
        case ir::BlendMode::SoftLight: return tvg::BlendMethod::SoftLight;
        case ir::BlendMode::Difference: return tvg::BlendMethod::Difference;
        case ir::BlendMode::Exclusion: return tvg::BlendMethod::Exclusion;
        case ir::BlendMode::Hue: return tvg::BlendMethod::Hue;
        case ir::BlendMode::Saturation: return tvg::BlendMethod::Saturation;
        case ir::BlendMode::Color: return tvg::BlendMethod::Color;
        case ir::BlendMode::Luminosity: return tvg::BlendMethod::Luminosity;
        case ir::BlendMode::Add: return tvg::BlendMethod::Add;
    }
    return tvg::BlendMethod::Normal;
}

struct RenderContext {
    const RenderSession& session;
    double render_scale = 1.0;
    std::deque<std::vector<uint32_t>>& owned_buffers;
    Diagnostics& diags;
};

void apply_tvg_stops(tvg::Fill* fill, const std::vector<eval::EvaluatedColorStop>& stops) {
    if (!fill || stops.empty()) return;
    std::vector<tvg::Fill::ColorStop> tvg_stops;
    tvg_stops.reserve(stops.size());
    for (const auto& s : stops) {
        tvg_stops.push_back(tvg::Fill::ColorStop{
            static_cast<float>(s.offset),
            s.color.r,
            s.color.g,
            s.color.b,
            s.color.a,
        });
    }
    fill->colorStops(tvg_stops.data(), static_cast<uint32_t>(tvg_stops.size()));
}

tvg::Fill* build_tvg_fill(const eval::EvaluatedPaint& paint) {
    if (const auto* lg = std::get_if<eval::EvaluatedLinearGradient>(&paint.value)) {
        auto* g = tvg::LinearGradient::gen();
        if (!g) return nullptr;
        g->linear(static_cast<float>(lg->x1), static_cast<float>(lg->y1),
                  static_cast<float>(lg->x2), static_cast<float>(lg->y2));
        g->spread(to_tvg_spread(lg->spread));
        apply_tvg_stops(g, lg->stops);
        return g;
    }
    if (const auto* rg = std::get_if<eval::EvaluatedRadialGradient>(&paint.value)) {
        auto* g = tvg::RadialGradient::gen();
        if (!g) return nullptr;
        if (rg->elliptical) {
            if (rg->rx <= 1e-6 || rg->ry <= 1e-6) {
                g->radial(static_cast<float>(rg->cx), static_cast<float>(rg->cy), 0.0f,
                          static_cast<float>(rg->cx), static_cast<float>(rg->cy), 0.0f);
            } else {
                const double r_base = std::max(rg->rx, rg->ry);
                const eval::Matrix3x3 m = eval::Matrix3x3::multiply(
                    eval::Matrix3x3::translate(rg->cx, rg->cy),
                    eval::Matrix3x3::multiply(
                        eval::Matrix3x3::rotate_deg(rg->angle_deg),
                        eval::Matrix3x3::scale(rg->rx / r_base, rg->ry / r_base)));
                const eval::Vec2 gf = m.inverse().transform_point(eval::Vec2{rg->fx, rg->fy});
                g->radial(0.0f, 0.0f, static_cast<float>(r_base), static_cast<float>(gf.x),
                          static_cast<float>(gf.y), static_cast<float>(rg->fr));
                g->transform(to_tvg_matrix(m));
            }
        } else {
            g->radial(static_cast<float>(rg->cx), static_cast<float>(rg->cy),
                      static_cast<float>(rg->r), static_cast<float>(rg->fx),
                      static_cast<float>(rg->fy), static_cast<float>(rg->fr));
        }
        g->spread(to_tvg_spread(rg->spread));
        apply_tvg_stops(g, rg->stops);
        return g;
    }
    if (const auto* cg = std::get_if<eval::EvaluatedConicGradient>(&paint.value)) {
        auto* g = tvg::ConicGradient::gen();
        if (!g) return nullptr;
        g->conic(static_cast<float>(cg->cx), static_cast<float>(cg->cy),
                 static_cast<float>(cg->angle_deg));
        apply_tvg_stops(g, cg->stops);
        return g;
    }
    return nullptr;
}

double matrix_max_scale(const eval::Matrix3x3& m) noexcept {
    const double sx = std::hypot(m.e11, m.e21);
    const double sy = std::hypot(m.e12, m.e22);
    const double s = std::max(sx, sy);
    return (std::isfinite(s) && s > 1e-3) ? s : 1.0;
}

tvg::Picture* build_raster_gradient_picture(RenderContext& ctx, const eval::EvaluatedPaint& paint,
                                            const eval::WorldBounds& local_bounds,
                                            double extra_scale) {
    RasterizedGradient rg;
    const double total_scale = ctx.render_scale * extra_scale;
    if (const auto* fg = std::get_if<eval::EvaluatedFreeformGradient>(&paint.value)) {
        rg = rasterize_freeform_gradient(*fg, local_bounds, total_scale);
    } else if (const auto* mg = std::get_if<eval::EvaluatedMeshGradient>(&paint.value)) {
        rg = rasterize_mesh_gradient(*mg, local_bounds, total_scale);
    } else if (const auto* hf = std::get_if<eval::EvaluatedHalftoneFill>(&paint.value)) {
        rg = rasterize_halftone_fill(*hf, local_bounds, total_scale);
    } else if (const auto* ht = std::get_if<eval::EvaluatedHatchFill>(&paint.value)) {
        rg = rasterize_hatch_fill(*ht, local_bounds, total_scale);
    } else {
        return nullptr;
    }

    if (rg.width == 0 || rg.height == 0 || rg.pixels.empty()) return nullptr;

    ctx.owned_buffers.push_back(std::move(rg.pixels));
    const auto& buf = ctx.owned_buffers.back();

    auto* pic = tvg::Picture::gen();
    if (!pic) return nullptr;
    if (pic->load(buf.data(), rg.width, rg.width, rg.height, tvg::ColorSpace::ABGR8888,
                  /*userOwned=*/true) != tvg::Result::Success) {
        tvg::Paint::rel(pic);
        return nullptr;
    }

    const double sx = local_bounds.w / static_cast<double>(rg.width);
    const double sy = local_bounds.h / static_cast<double>(rg.height);
    pic->transform(tvg::Matrix{
        static_cast<float>(sx), 0.0f, static_cast<float>(local_bounds.x),
        0.0f, static_cast<float>(sy), static_cast<float>(local_bounds.y),
        0.0f, 0.0f, 1.0f,
    });
    return pic;
}

tvg::Picture* build_fitted_image_paint(RenderContext& ctx, const fs::path& src_path,
                                       double natural_w, double natural_h,
                                       const eval::WorldBounds& target_bounds, ir::ImageFit fit,
                                       double align_x, double align_y, double offset_x,
                                       double offset_y, double user_scale, double rotate_deg,
                                       ir::ImageFilter filter) {
    auto* pic = tvg::Picture::gen();
    if (!pic) return nullptr;
    if (pic->load(src_path.string().c_str()) != tvg::Result::Success) {
        ctx.diags.add_error("E503", "failed to load image '" + src_path.string() + "' in ThorVG",
                            {});
        tvg::Paint::rel(pic);
        return nullptr;
    }
    pic->filter(to_tvg_filter(filter));

    float pw = 0.0f;
    float ph = 0.0f;
    pic->size(&pw, &ph);
    double iw = (pw > 0.0f) ? static_cast<double>(pw) : natural_w;
    double ih = (ph > 0.0f) ? static_cast<double>(ph) : natural_h;
    if (iw <= 0.0) iw = (target_bounds.w > 0.0) ? target_bounds.w : 1.0;
    if (ih <= 0.0) ih = (target_bounds.h > 0.0) ? target_bounds.h : 1.0;

    const double tw = (target_bounds.w > 0.0) ? target_bounds.w : iw;
    const double th = (target_bounds.h > 0.0) ? target_bounds.h : ih;

    double sx = 1.0;
    double sy = 1.0;
    switch (fit) {
        case ir::ImageFit::Stretch:
            sx = tw / iw;
            sy = th / ih;
            break;
        case ir::ImageFit::Contain: {
            const double s = std::min(tw / iw, th / ih);
            sx = s;
            sy = s;
            break;
        }
        case ir::ImageFit::Cover: {
            const double s = std::max(tw / iw, th / ih);
            sx = s;
            sy = s;
            break;
        }
    }

    sx *= user_scale;
    sy *= user_scale;

    const double dw = iw * sx;
    const double dh = ih * sy;
    const double tx = target_bounds.x + (tw - dw) * align_x + offset_x;
    const double ty = target_bounds.y + (th - dh) * align_y + offset_y;

    eval::Matrix3x3 m = eval::Matrix3x3::scale(sx, sy);
    if (std::abs(rotate_deg) > 1e-9) {
        const double cx = dw * 0.5;
        const double cy = dh * 0.5;
        m = eval::Matrix3x3::multiply(eval::Matrix3x3::translate(-cx, -cy), m);
        m = eval::Matrix3x3::multiply(eval::Matrix3x3::rotate_deg(rotate_deg), m);
        m = eval::Matrix3x3::multiply(eval::Matrix3x3::translate(tx + cx, ty + cy), m);
    } else {
        m = eval::Matrix3x3::multiply(eval::Matrix3x3::translate(tx, ty), m);
    }
    pic->transform(to_tvg_matrix(m));
    return pic;
}

bool is_closed_shape_node(const eval::EvaluatedNode& node) noexcept {
    if (std::holds_alternative<eval::EvaluatedRect>(node.payload) ||
        std::holds_alternative<eval::EvaluatedCircle>(node.payload) ||
        std::holds_alternative<eval::EvaluatedEllipse>(node.payload) ||
        std::holds_alternative<eval::EvaluatedPolygon>(node.payload)) {
        return true;
    }
    if (const auto* path = std::get_if<eval::EvaluatedPath>(&node.payload)) {
        for (const auto& cmd : path->commands) {
            if (cmd.op == 'Z') return true;
        }
    }
    return false;
}

void apply_shape_stroke(tvg::Shape* shape, const std::optional<eval::EvaluatedStroke>& stroke,
                        double width_mult = 1.0, bool apply_trim = true) {
    if (!stroke.has_value() || stroke->width <= 0.0) return;
    shape->strokeWidth(static_cast<float>(stroke->width * width_mult));
    if (const auto* sc = stroke->color.as_solid()) {
        shape->strokeFill(sc->r, sc->g, sc->b, sc->a);
    } else if (tvg::Fill* sf = build_tvg_fill(stroke->color)) {
        shape->strokeFill(sf);
    }
    shape->strokeCap(to_tvg_cap(stroke->cap));
    shape->strokeJoin(to_tvg_join(stroke->join));
    shape->strokeMiterlimit(static_cast<float>(std::max(0.0, stroke->miter_limit)));
    if (!stroke->dash.empty()) {
        std::vector<float> dashes;
        dashes.reserve(stroke->dash.size());
        for (double d : stroke->dash) {
            dashes.push_back(static_cast<float>(d));
        }
        shape->strokeDash(dashes.data(), static_cast<uint32_t>(dashes.size()),
                          static_cast<float>(stroke->dash_offset));
    }
    if (apply_trim && (stroke->trim_start > 1e-6 || stroke->trim_end < 1.0 - 1e-6)) {
        shape->trimpath(static_cast<float>(std::clamp(stroke->trim_start, 0.0, 1.0)),
                        static_cast<float>(std::clamp(stroke->trim_end, 0.0, 1.0)), true);
    }
}

void apply_shape_paint(tvg::Shape* shape, const std::optional<eval::EvaluatedPaint>& fill,
                       const std::optional<eval::EvaluatedStroke>& stroke) {
    if (fill.has_value()) {
        if (const auto* c = fill->as_solid()) {
            shape->fill(c->r, c->g, c->b, c->a);
        } else if (tvg::Fill* gf = build_tvg_fill(*fill)) {
            shape->fill(gf);
        }
    }
    apply_shape_stroke(shape, stroke);
}

tvg::Shape* build_path_shape(const std::vector<eval::EvaluatedPathCommand>& commands) {
    if (commands.empty()) return nullptr;
    auto* shape = tvg::Shape::gen();
    if (!shape) return nullptr;
    for (const auto& cmd : commands) {
        switch (cmd.op) {
            case 'M':
                shape->moveTo(static_cast<float>(cmd.x), static_cast<float>(cmd.y));
                break;
            case 'L':
                shape->lineTo(static_cast<float>(cmd.x), static_cast<float>(cmd.y));
                break;
            case 'C':
                shape->cubicTo(static_cast<float>(cmd.x1), static_cast<float>(cmd.y1),
                               static_cast<float>(cmd.x2), static_cast<float>(cmd.y2),
                               static_cast<float>(cmd.x), static_cast<float>(cmd.y));
                break;
            case 'Z':
                shape->close();
                break;
            default:
                break;
        }
    }
    return shape;
}

tvg::Shape* build_shape_geometry(const eval::EvaluatedNode& node) {
    if (const auto* r = std::get_if<eval::EvaluatedRect>(&node.payload)) {
        auto* shape = tvg::Shape::gen();
        if (!shape) return nullptr;
        shape->appendRect(0.0f, 0.0f, static_cast<float>(r->width), static_cast<float>(r->height),
                          static_cast<float>(r->rx),
                          static_cast<float>(r->ry > 0.0 ? r->ry : r->rx));
        return shape;
    }
    if (const auto* c = std::get_if<eval::EvaluatedCircle>(&node.payload)) {
        auto* shape = tvg::Shape::gen();
        if (!shape) return nullptr;
        const float rad = static_cast<float>(c->r);
        shape->appendCircle(rad, rad, rad, rad);
        return shape;
    }
    if (const auto* e = std::get_if<eval::EvaluatedEllipse>(&node.payload)) {
        auto* shape = tvg::Shape::gen();
        if (!shape) return nullptr;
        const float rx = static_cast<float>(e->rx);
        const float ry = static_cast<float>(e->ry);
        shape->appendCircle(rx, ry, rx, ry);
        return shape;
    }
    if (const auto* l = std::get_if<eval::EvaluatedLine>(&node.payload)) {
        auto* shape = tvg::Shape::gen();
        if (!shape) return nullptr;
        shape->moveTo(static_cast<float>(l->x1), static_cast<float>(l->y1));
        shape->lineTo(static_cast<float>(l->x2), static_cast<float>(l->y2));
        return shape;
    }
    if (const auto* poly = std::get_if<eval::EvaluatedPolygon>(&node.payload)) {
        if (poly->points.empty()) return nullptr;
        auto* shape = tvg::Shape::gen();
        if (!shape) return nullptr;
        shape->moveTo(static_cast<float>(poly->points[0].x),
                      static_cast<float>(poly->points[0].y));
        for (size_t i = 1; i < poly->points.size(); ++i) {
            shape->lineTo(static_cast<float>(poly->points[i].x),
                          static_cast<float>(poly->points[i].y));
        }
        shape->close();
        return shape;
    }
    if (const auto* path = std::get_if<eval::EvaluatedPath>(&node.payload)) {
        tvg::Shape* s = build_path_shape(path->commands);
        if (s) s->fillRule(to_tvg_fill_rule(path->fill_rule));
        return s;
    }
    return nullptr;
}

tvg::Paint* build_vector_shape_paint(RenderContext& ctx, const eval::EvaluatedNode& node,
                                     const std::optional<eval::EvaluatedPaint>& fill,
                                     const std::optional<eval::EvaluatedStroke>& stroke) {
    const bool is_image_fill = fill.has_value() && fill->is_image_fill();
    const bool is_raster_fill = fill.has_value() && (fill->is_procedural_raster() || is_image_fill);
    const bool has_stroke = stroke.has_value() && stroke->width > 0.0 &&
                            (stroke->trim_end > stroke->trim_start + 1e-6);
    const bool is_trimmed =
        has_stroke && (stroke->trim_start > 1e-6 || stroke->trim_end < 1.0 - 1e-6);
    const bool is_closed = is_closed_shape_node(node);
    const bool needs_split =
        is_raster_fill ||
        (has_stroke && (stroke->has_expanded_path || (is_trimmed && fill.has_value()) ||
                        (is_closed && (stroke->align == ir::StrokeAlign::Inside ||
                                       stroke->align == ir::StrokeAlign::Outside))));

    if (!needs_split) {
        tvg::Shape* shape = build_shape_geometry(node);
        if (!shape) return nullptr;
        if (fill.has_value()) {
            apply_shape_paint(shape, fill, std::nullopt);
        }
        if (has_stroke) {
            apply_shape_stroke(shape, stroke, 1.0, true);
            shape->order(stroke->order == ir::StrokeOrder::Under);
        }
        return shape;
    }

    auto* outer = tvg::Scene::gen();
    if (!outer) return nullptr;

    tvg::Paint* fill_paint = nullptr;
    if (fill.has_value()) {
        if (is_raster_fill) {
            tvg::Picture* pic = nullptr;
            if (is_image_fill) {
                const auto& imgf = std::get<eval::EvaluatedImageFill>(fill->value);
                pic = build_fitted_image_paint(ctx, imgf.src_path, imgf.natural_w, imgf.natural_h,
                                               node.local_bounds, imgf.fit, imgf.align_x,
                                               imgf.align_y, imgf.offset_x, imgf.offset_y,
                                               imgf.scale, imgf.rotate_deg, imgf.filter);
            } else {
                pic = build_raster_gradient_picture(ctx, *fill, node.local_bounds,
                                                    matrix_max_scale(node.world_transform));
            }
            if (pic) {
                auto* fill_scene = tvg::Scene::gen();
                if (fill_scene) {
                    if (fill_scene->add(pic) != tvg::Result::Success) {
                        tvg::Paint::rel(pic);
                    }
                    if (tvg::Shape* clipper = build_shape_geometry(node)) {
                        if (fill_scene->clip(clipper) != tvg::Result::Success) {
                            tvg::Paint::rel(clipper);
                        }
                    }
                    fill_paint = fill_scene;
                } else {
                    tvg::Paint::rel(pic);
                }
            }
        } else {
            if (tvg::Shape* fshape = build_shape_geometry(node)) {
                apply_shape_paint(fshape, fill, std::nullopt);
                fill_paint = fshape;
            }
        }
    }

    bool stroke_first = has_stroke && (stroke->order == ir::StrokeOrder::Under);
    tvg::Paint* stroke_paint = nullptr;
    if (has_stroke) {
        if (stroke->has_expanded_path) {
            if (tvg::Shape* eshape = build_path_shape(stroke->expanded_commands)) {
                apply_shape_paint(eshape, stroke->color, std::nullopt);
                stroke_paint = eshape;
            }
        } else if (is_closed && stroke->align == ir::StrokeAlign::Inside) {
            if (auto* sscene = tvg::Scene::gen()) {
                if (tvg::Shape* s = build_shape_geometry(node)) {
                    apply_shape_stroke(s, stroke, 2.0, true);
                    if (sscene->add(s) != tvg::Result::Success) {
                        tvg::Paint::rel(s);
                    }
                }
                if (tvg::Shape* clipper = build_shape_geometry(node)) {
                    if (sscene->clip(clipper) != tvg::Result::Success) {
                        tvg::Paint::rel(clipper);
                    }
                }
                stroke_paint = sscene;
            }
        } else if (is_closed && stroke->align == ir::StrokeAlign::Outside) {
            const bool opaque_solid_fill =
                fill.has_value() && fill->is_solid() && fill->as_solid()->a == 255;
            if (opaque_solid_fill) {
                if (tvg::Shape* s = build_shape_geometry(node)) {
                    apply_shape_stroke(s, stroke, 2.0, true);
                    stroke_paint = s;
                    stroke_first = true;
                }
            } else {
                if (auto* sscene = tvg::Scene::gen()) {
                    if (tvg::Shape* s = build_shape_geometry(node)) {
                        apply_shape_stroke(s, stroke, 2.0, true);
                        if (sscene->add(s) != tvg::Result::Success) {
                            tvg::Paint::rel(s);
                        }
                    }
                    if (tvg::Shape* inv_mask = build_shape_geometry(node)) {
                        inv_mask->fill(255, 255, 255, 255);
                        if (sscene->mask(inv_mask, tvg::MaskMethod::InvAlpha) !=
                            tvg::Result::Success) {
                            tvg::Paint::rel(inv_mask);
                        }
                    }
                    stroke_paint = sscene;
                }
            }
        } else {
            if (tvg::Shape* s = build_shape_geometry(node)) {
                apply_shape_stroke(s, stroke, 1.0, true);
                stroke_paint = s;
            }
        }
    }

    auto add_child = [&](tvg::Paint* p) {
        if (!p) return;
        if (outer->add(p) != tvg::Result::Success) {
            tvg::Paint::rel(p);
        }
    };
    if (stroke_first) {
        add_child(stroke_paint);
        add_child(fill_paint);
    } else {
        add_child(fill_paint);
        add_child(stroke_paint);
    }
    return outer;
}

tvg::Paint* apply_inner_effect(tvg::Paint* current, const eval::WorldBounds& lb,
                               const eval::EvaluatedColor& color, double opacity, double offset_x,
                               double offset_y, double blur, int quality) {
    auto* wrapper = tvg::Scene::gen();
    if (!wrapper) return current;

    tvg::Paint* hole_mask = current->duplicate();
    tvg::Paint* clip_mask = current->duplicate();
    if (!hole_mask || !clip_mask) {
        if (hole_mask) tvg::Paint::rel(hole_mask);
        if (clip_mask) tvg::Paint::rel(clip_mask);
        tvg::Paint::rel(wrapper);
        return current;
    }

    tvg::Paint* shifted_hole = hole_mask;
    if (auto* shift_scene = tvg::Scene::gen()) {
        shift_scene->add(hole_mask);
        if (std::abs(offset_x) > 1e-6 || std::abs(offset_y) > 1e-6) {
            shift_scene->translate(static_cast<float>(offset_x), static_cast<float>(offset_y));
        }
        shifted_hole = shift_scene;
    }

    const double pad = std::ceil(3.0 * blur + std::hypot(offset_x, offset_y) + 8.0);
    auto* inv_fill = tvg::Shape::gen();
    auto* blur_scene = tvg::Scene::gen();
    auto* clipped_scene = tvg::Scene::gen();
    if (!inv_fill || !blur_scene || !clipped_scene) {
        if (inv_fill) tvg::Paint::rel(inv_fill);
        if (blur_scene) tvg::Paint::rel(blur_scene);
        if (clipped_scene) tvg::Paint::rel(clipped_scene);
        tvg::Paint::rel(shifted_hole);
        tvg::Paint::rel(clip_mask);
        tvg::Paint::rel(wrapper);
        return current;
    }

    inv_fill->appendRect(static_cast<float>(lb.x - pad), static_cast<float>(lb.y - pad),
                         static_cast<float>(lb.w + 2.0 * pad),
                         static_cast<float>(lb.h + 2.0 * pad), 0.0f, 0.0f);
    inv_fill->fill(color.r, color.g, color.b, 255);
    if (inv_fill->mask(shifted_hole, tvg::MaskMethod::InvAlpha) != tvg::Result::Success) {
        tvg::Paint::rel(shifted_hole);
    }

    if (blur_scene->add(inv_fill) != tvg::Result::Success) {
        tvg::Paint::rel(inv_fill);
    }
    if (blur > 0.0) {
        blur_scene->add(tvg::SceneEffect::GaussianBlur, blur, 0, 0, quality);
    }

    tvg::Paint* clip_target = clip_mask;
    if (auto* clip_mask_scene = tvg::Scene::gen()) {
        clip_mask_scene->add(clip_mask);
        clip_target = clip_mask_scene;
    }

    if (clipped_scene->add(blur_scene) != tvg::Result::Success) {
        tvg::Paint::rel(blur_scene);
    }
    if (clipped_scene->mask(clip_target, tvg::MaskMethod::Alpha) != tvg::Result::Success) {
        tvg::Paint::rel(clip_target);
    }
    const double eff_op =
        std::clamp(opacity, 0.0, 1.0) * (static_cast<double>(color.a) / 255.0);
    clipped_scene->opacity(opacity_to_u8(eff_op));

    wrapper->add(current);
    wrapper->add(clipped_scene);
    return wrapper;
}

double node_stroke_pad(const eval::EvaluatedNode& node) noexcept {
    double sw = 0.0;
    if (const auto* r = std::get_if<eval::EvaluatedRect>(&node.payload); r && r->stroke) {
        sw = r->stroke->width;
    } else if (const auto* c = std::get_if<eval::EvaluatedCircle>(&node.payload); c && c->stroke) {
        sw = c->stroke->width;
    } else if (const auto* e = std::get_if<eval::EvaluatedEllipse>(&node.payload); e && e->stroke) {
        sw = e->stroke->width;
    } else if (const auto* l = std::get_if<eval::EvaluatedLine>(&node.payload); l && l->stroke) {
        sw = l->stroke->width;
    } else if (const auto* p = std::get_if<eval::EvaluatedPolygon>(&node.payload); p && p->stroke) {
        sw = p->stroke->width;
    } else if (const auto* p = std::get_if<eval::EvaluatedPath>(&node.payload); p && p->stroke) {
        sw = p->stroke->width;
    } else if (const auto* t = std::get_if<eval::EvaluatedText>(&node.payload); t && t->stroke) {
        sw = t->stroke->width;
    }
    return std::max(0.0, sw) + 4.0;
}

tvg::Paint* apply_effects(RenderContext& ctx, tvg::Paint* paint, const eval::EvaluatedNode& node) {
    if (!paint || node.effects.empty()) return paint;
    tvg::Paint* current = paint;
    double effect_pad = node_stroke_pad(node);

    for (const auto& eff : node.effects) {
        if (const auto* ds = std::get_if<eval::EvaluatedDropShadow>(&eff.value)) {
            auto* s = tvg::Scene::gen();
            if (!s) continue;
            s->add(current);
            const double dist = std::hypot(ds->offset_x, ds->offset_y);
            const double tvg_angle =
                (dist > 1e-6)
                    ? std::fmod(std::atan2(ds->offset_x, -ds->offset_y) * 180.0 /
                                        std::numbers::pi +
                                    360.0,
                                360.0)
                    : 180.0;
            const int alpha = static_cast<int>(std::lround(
                std::clamp(ds->opacity, 0.0, 1.0) * static_cast<double>(ds->color.a)));
            s->add(tvg::SceneEffect::DropShadow, static_cast<int>(ds->color.r),
                   static_cast<int>(ds->color.g), static_cast<int>(ds->color.b), alpha, tvg_angle,
                   dist, ds->blur, ds->quality);
            effect_pad += std::ceil(3.0 * ds->blur + dist + 2.0);
            current = s;
        } else if (const auto* og = std::get_if<eval::EvaluatedOuterGlow>(&eff.value)) {
            if (og->self_color) {
                auto* wrapper = tvg::Scene::gen();
                auto* glow_scene = tvg::Scene::gen();
                tvg::Paint* dup = current->duplicate();
                if (wrapper && glow_scene && dup) {
                    glow_scene->add(dup);
                    if (og->blur > 0.0) {
                        glow_scene->add(tvg::SceneEffect::GaussianBlur, og->blur, 0, 0,
                                        og->quality);
                    }
                    glow_scene->opacity(opacity_to_u8(og->opacity));
                    wrapper->add(glow_scene);
                    wrapper->add(current);
                    effect_pad += std::ceil(3.0 * og->blur + 2.0);
                    current = wrapper;
                } else {
                    if (dup) tvg::Paint::rel(dup);
                    if (glow_scene) tvg::Paint::rel(glow_scene);
                    if (wrapper) tvg::Paint::rel(wrapper);
                }
            } else {
                auto* s = tvg::Scene::gen();
                if (!s) continue;
                s->add(current);
                const int alpha = static_cast<int>(std::lround(
                    std::clamp(og->opacity, 0.0, 1.0) * static_cast<double>(og->color.a)));
                s->add(tvg::SceneEffect::DropShadow, static_cast<int>(og->color.r),
                       static_cast<int>(og->color.g), static_cast<int>(og->color.b), alpha, 0.0,
                       0.0, og->blur, og->quality);
                effect_pad += std::ceil(3.0 * og->blur + 2.0);
                current = s;
            }
        } else if (const auto* bl = std::get_if<eval::EvaluatedBlur>(&eff.value)) {
            if (bl->sigma <= 0.0) continue;
            auto* s = tvg::Scene::gen();
            if (!s) continue;
            s->add(current);
            int dir = 0;
            if (bl->direction == ir::BlurDirection::Horizontal) dir = 1;
            else if (bl->direction == ir::BlurDirection::Vertical) dir = 2;
            s->add(tvg::SceneEffect::GaussianBlur, bl->sigma, dir, 0, bl->quality);
            effect_pad += std::ceil(3.0 * bl->sigma + 2.0);
            current = s;
        } else if (const auto* is = std::get_if<eval::EvaluatedInnerShadow>(&eff.value)) {
            current = apply_inner_effect(current, node.local_bounds, is->color, is->opacity,
                                         is->offset_x, is->offset_y, is->blur, is->quality);
        } else if (const auto* ig = std::get_if<eval::EvaluatedInnerGlow>(&eff.value)) {
            current = apply_inner_effect(current, node.local_bounds, ig->color, ig->opacity, 0.0,
                                         0.0, ig->blur, ig->quality);
        } else if (const auto* gr = std::get_if<eval::EvaluatedGrain>(&eff.value)) {
            if (gr->amount <= 0.0) continue;
            const eval::WorldBounds box{
                node.local_bounds.x - effect_pad,
                node.local_bounds.y - effect_pad,
                node.local_bounds.w + 2.0 * effect_pad,
                node.local_bounds.h + 2.0 * effect_pad,
            };
            if (box.w <= 0.0 || box.h <= 0.0 || !std::isfinite(box.w) || !std::isfinite(box.h)) {
                continue;
            }
            const double total_scale = ctx.render_scale * matrix_max_scale(node.world_transform);
            double raw_w = std::ceil(box.w * std::max(total_scale, 1e-3));
            double raw_h = std::ceil(box.h * std::max(total_scale, 1e-3));
            const double max_raw = std::max(raw_w, raw_h);
            constexpr double kMaxGrainDim = 4096.0;
            if (max_raw > kMaxGrainDim) {
                const double shrink = kMaxGrainDim / max_raw;
                raw_w *= shrink;
                raw_h *= shrink;
            }
            const uint32_t rw = static_cast<uint32_t>(std::max<long>(1L, std::lround(raw_w)));
            const uint32_t rh = static_cast<uint32_t>(std::max<long>(1L, std::lround(raw_h)));

            std::vector<uint32_t> buf(static_cast<size_t>(rw) * static_cast<size_t>(rh), 0u);
            auto sub_canvas = std::unique_ptr<tvg::SwCanvas>(tvg::SwCanvas::gen());
            if (!sub_canvas) continue;
            if (sub_canvas->target(buf.data(), rw, rw, rh, tvg::ColorSpace::ABGR8888) !=
                tvg::Result::Success) {
                continue;
            }
            auto* sub_root = tvg::Scene::gen();
            if (!sub_root) continue;
            sub_root->add(current);
            const double sx = static_cast<double>(rw) / box.w;
            const double sy = static_cast<double>(rh) / box.h;
            sub_root->transform(to_tvg_matrix(eval::Matrix3x3::multiply(
                eval::Matrix3x3::scale(sx, sy), eval::Matrix3x3::translate(-box.x, -box.y))));
            if (sub_canvas->add(sub_root) != tvg::Result::Success) {
                tvg::Paint::rel(sub_root);
                current = nullptr;
                break;
            }
            if (sub_canvas->draw(true) != tvg::Result::Success ||
                sub_canvas->sync() != tvg::Result::Success) {
                current = nullptr;
                break;
            }
            sub_canvas.reset();

            apply_grain_to_buffer(buf, rw, rh, box, *gr);

            ctx.owned_buffers.push_back(std::move(buf));
            const auto& owned = ctx.owned_buffers.back();
            auto* pic = tvg::Picture::gen();
            if (!pic) {
                current = nullptr;
                break;
            }
            if (pic->load(owned.data(), rw, rw, rh, tvg::ColorSpace::ABGR8888,
                          /*userOwned=*/true) != tvg::Result::Success) {
                tvg::Paint::rel(pic);
                current = nullptr;
                break;
            }
            pic->transform(to_tvg_matrix(eval::Matrix3x3::multiply(
                eval::Matrix3x3::translate(box.x, box.y),
                eval::Matrix3x3::scale(box.w / static_cast<double>(rw),
                                       box.h / static_cast<double>(rh)))));
            auto* out_scene = tvg::Scene::gen();
            if (!out_scene) {
                tvg::Paint::rel(pic);
                current = nullptr;
                break;
            }
            out_scene->add(pic);
            current = out_scene;
        }
    }
    return current;
}

tvg::Paint* build_node_paint(RenderContext& ctx, const eval::EvaluatedNode& node) {
    if (!node.visible || node.opacity <= 0.0) {
        return nullptr;
    }

    tvg::Paint* paint = nullptr;
    double effective_opacity = node.opacity;
    bool needs_transform_wrapper = false;

    if (const auto* r = std::get_if<eval::EvaluatedRect>(&node.payload)) {
        paint = build_vector_shape_paint(ctx, node, r->fill, r->stroke);
    } else if (const auto* c = std::get_if<eval::EvaluatedCircle>(&node.payload)) {
        paint = build_vector_shape_paint(ctx, node, c->fill, c->stroke);
    } else if (const auto* e = std::get_if<eval::EvaluatedEllipse>(&node.payload)) {
        paint = build_vector_shape_paint(ctx, node, e->fill, e->stroke);
    } else if (const auto* l = std::get_if<eval::EvaluatedLine>(&node.payload)) {
        paint = build_vector_shape_paint(ctx, node, std::nullopt, l->stroke);
    } else if (const auto* poly = std::get_if<eval::EvaluatedPolygon>(&node.payload)) {
        paint = build_vector_shape_paint(ctx, node, poly->fill, poly->stroke);
    } else if (const auto* path = std::get_if<eval::EvaluatedPath>(&node.payload)) {
        paint = build_vector_shape_paint(ctx, node, path->fill, path->stroke);
    } else if (const auto* txt = std::get_if<eval::EvaluatedText>(&node.payload)) {
        if (txt->content.empty()) return nullptr;
        std::string font_key;
        if (!txt->font_path.empty()) {
            if (!ctx.session.ensure_font_loaded(txt->font_path, font_key)) {
                ctx.diags.add_error(
                    "E502", "failed to load font '" + txt->font_path.string() + "' in ThorVG", {});
                return nullptr;
            }
        }

        auto make_text = [&](const char* utf8, bool apply_layout) -> tvg::Text* {
            auto* t = tvg::Text::gen();
            if (!t) return nullptr;
            if (!font_key.empty()) {
                t->font(font_key.c_str());
            }
            constexpr double kPxToTvgPt = 72.0 / 96.0;
            t->size(static_cast<float>(txt->size_px * kPxToTvgPt));
            if (txt->italic > 0.0) {
                t->italic(static_cast<float>(std::clamp(txt->italic, 0.0, 0.5)));
            }
            if (apply_layout) {
                t->spacing(static_cast<float>(std::max(0.0, txt->letter_spacing)),
                           static_cast<float>(std::max(0.0, txt->line_height)));
                if (txt->max_width > 0.0 || txt->max_height > 0.0) {
                    t->layout(static_cast<float>(std::max(0.0, txt->max_width)),
                              static_cast<float>(std::max(0.0, txt->max_height)));
                }
                t->wrap(to_tvg_text_wrap(txt->wrap));
                t->align(to_tvg_text_align_x(txt->text_align), 0.0f);
            }
            t->text(utf8);
            return t;
        };

        const bool has_text_shift = !txt->on_path && std::fabs(txt->text_offset_y) > 1e-6;

        auto style_text_paint = [&](tvg::Text* t, bool as_white_mask) {
            if (as_white_mask) {
                t->fill(255, 255, 255);
                return;
            }
            if (txt->fill.has_value()) {
                if (const auto* c = txt->fill->as_solid()) {
                    t->fill(c->r, c->g, c->b);
                } else {
                    eval::EvaluatedPaint adj = *txt->fill;
                    if (has_text_shift) {
                        // Compensate gradient Y so ThorVG's text transform aligns it with local_bounds.
                        if (auto* lg = std::get_if<eval::EvaluatedLinearGradient>(&adj.value)) {
                            lg->y1 -= txt->text_offset_y;
                            lg->y2 -= txt->text_offset_y;
                        } else if (auto* rg =
                                       std::get_if<eval::EvaluatedRadialGradient>(&adj.value)) {
                            rg->cy -= txt->text_offset_y;
                            rg->fy -= txt->text_offset_y;
                        } else if (auto* cg =
                                       std::get_if<eval::EvaluatedConicGradient>(&adj.value)) {
                            cg->cy -= txt->text_offset_y;
                        }
                    }
                    if (tvg::Fill* gf = build_tvg_fill(adj)) {
                        t->fill(gf);
                    }
                }
            } else {
                t->fill(0, 0, 0);
            }
            if (txt->stroke.has_value() && txt->stroke->width > 0.0) {
                if (const auto* sc = txt->stroke->color.as_solid()) {
                    t->outline(static_cast<float>(txt->stroke->width), sc->r, sc->g, sc->b);
                }
            }
        };

        auto build_text_body = [&](bool as_white_mask) -> tvg::Paint* {
            if (txt->on_path) {
                if (txt->placed_glyphs.empty()) return nullptr;
                auto* path_scene = tvg::Scene::gen();
                if (!path_scene) return nullptr;
                for (const auto& g : txt->placed_glyphs) {
                    auto* gt = make_text(g.utf8.c_str(), /*apply_layout=*/false);
                    if (!gt) continue;
                    style_text_paint(gt, as_white_mask);
                    eval::Matrix3x3 gm = eval::Matrix3x3::multiply(
                        eval::Matrix3x3::translate(g.x, g.y),
                        eval::Matrix3x3::multiply(
                            eval::Matrix3x3::rotate_deg(g.angle_deg),
                            eval::Matrix3x3::translate(-g.advance * 0.5, -g.baseline_y)));
                    gt->transform(to_tvg_matrix(gm));
                    if (path_scene->add(gt) != tvg::Result::Success) {
                        tvg::Paint::rel(gt);
                    }
                }
                return path_scene;
            }
            auto* t = make_text(txt->content.c_str(), /*apply_layout=*/true);
            if (!t) return nullptr;
            style_text_paint(t, as_white_mask);
            if (has_text_shift) {
                t->transform(to_tvg_matrix(eval::Matrix3x3::translate(0.0, txt->text_offset_y)));
            }
            return t;
        };

        if (txt->fill.has_value() &&
            (txt->fill->is_procedural_raster() || txt->fill->is_image_fill())) {
            tvg::Paint* mask_body = build_text_body(/*as_white_mask=*/true);
            if (!mask_body) return nullptr;
            tvg::Picture* pic = nullptr;
            if (txt->fill->is_image_fill()) {
                const auto& imgf = std::get<eval::EvaluatedImageFill>(txt->fill->value);
                pic = build_fitted_image_paint(
                    ctx, imgf.src_path, imgf.natural_w, imgf.natural_h, node.local_bounds,
                    imgf.fit, imgf.align_x, imgf.align_y, imgf.offset_x, imgf.offset_y,
                    imgf.scale, imgf.rotate_deg, imgf.filter);
            } else {
                pic = build_raster_gradient_picture(ctx, *txt->fill, node.local_bounds,
                                                    matrix_max_scale(node.world_transform));
            }
            if (!pic) {
                tvg::Paint::rel(mask_body);
                return nullptr;
            }
            auto* fill_scene = tvg::Scene::gen();
            if (!fill_scene) {
                tvg::Paint::rel(pic);
                tvg::Paint::rel(mask_body);
                return nullptr;
            }
            if (fill_scene->add(pic) != tvg::Result::Success) {
                tvg::Paint::rel(pic);
            }
            if (fill_scene->mask(mask_body, tvg::MaskMethod::Alpha) != tvg::Result::Success) {
                tvg::Paint::rel(mask_body);
            }
            paint = fill_scene;
            needs_transform_wrapper = true;
        } else {
            if (txt->fill.has_value()) {
                if (const auto* c = txt->fill->as_solid()) {
                    effective_opacity *= (static_cast<double>(c->a) / 255.0);
                }
            }
            paint = build_text_body(/*as_white_mask=*/false);
            if (has_text_shift) {
                needs_transform_wrapper = true;
            }
        }
    } else if (const auto* img = std::get_if<eval::EvaluatedImage>(&node.payload)) {
        const eval::WorldBounds box{0.0, 0.0, img->width, img->height};
        tvg::Picture* pic = build_fitted_image_paint(
            ctx, img->src_path, img->natural_w, img->natural_h, box, img->fit, img->align_x,
            img->align_y, 0.0, 0.0, 1.0, 0.0, img->filter);
        if (!pic) return nullptr;
        if (img->fit == ir::ImageFit::Cover && img->width > 0.0 && img->height > 0.0) {
            auto* clip_scene = tvg::Scene::gen();
            if (clip_scene) {
                if (clip_scene->add(pic) != tvg::Result::Success) {
                    tvg::Paint::rel(pic);
                }
                if (auto* clipper = tvg::Shape::gen()) {
                    clipper->appendRect(0.0f, 0.0f, static_cast<float>(img->width),
                                        static_cast<float>(img->height), 0.0f, 0.0f);
                    if (clip_scene->clip(clipper) != tvg::Result::Success) {
                        tvg::Paint::rel(clipper);
                    }
                }
                paint = clip_scene;
                needs_transform_wrapper = true;
            } else {
                paint = pic;
                needs_transform_wrapper = true;
            }
        } else {
            paint = pic;
            needs_transform_wrapper = true;
        }
    } else if (const auto* grp = std::get_if<eval::EvaluatedGroup>(&node.payload)) {
        auto* scene = tvg::Scene::gen();
        if (!scene) return nullptr;
        for (const auto& child : grp->children) {
            if (tvg::Paint* child_paint = build_node_paint(ctx, child)) {
                if (scene->add(child_paint) != tvg::Result::Success) {
                    tvg::Paint::rel(child_paint);
                }
            }
        }
        if (grp->clip_to_bounds && grp->clip_w > 0.0 && grp->clip_h > 0.0) {
            if (auto* clipper = tvg::Shape::gen()) {
                clipper->appendRect(0.0f, 0.0f, static_cast<float>(grp->clip_w),
                                    static_cast<float>(grp->clip_h), static_cast<float>(grp->rx),
                                    static_cast<float>(grp->ry > 0.0 ? grp->ry : grp->rx));
                if (scene->clip(clipper) != tvg::Result::Success) {
                    tvg::Paint::rel(clipper);
                } else {
                    needs_transform_wrapper = true;
                }
            }
        }
        paint = scene;
    }

    if (!paint) return nullptr;

    // Apply structured vector `clip:` shape node in node-local space.
    if (node.clip_node) {
        if (tvg::Shape* clipper = build_shape_geometry(*node.clip_node)) {
            clipper->transform(to_tvg_matrix(node.clip_node->local_transform));
            auto* clipped = tvg::Scene::gen();
            if (clipped) {
                clipped->add(paint);
                if (clipped->clip(clipper) != tvg::Result::Success) {
                    tvg::Paint::rel(clipper);
                }
                paint = clipped;
                needs_transform_wrapper = true;
            } else {
                tvg::Paint::rel(clipper);
            }
        }
    }

    // Apply structured `mask:` in node-local space.
    if (node.mask && node.mask->node) {
        if (tvg::Paint* mask_paint = build_node_paint(ctx, *node.mask->node)) {
            auto* masked = tvg::Scene::gen();
            if (masked) {
                masked->add(paint);
                if (masked->mask(mask_paint, to_tvg_mask_method(node.mask->method)) !=
                    tvg::Result::Success) {
                    tvg::Paint::rel(mask_paint);
                }
                paint = masked;
                needs_transform_wrapper = true;
            } else {
                tvg::Paint::rel(mask_paint);
            }
        }
    }

    // Apply ordered visual effects stack in node-local space.
    if (!node.effects.empty()) {
        tvg::Paint* effected = apply_effects(ctx, paint, node);
        if (!effected) return nullptr;
        if (effected != paint) {
            paint = effected;
            needs_transform_wrapper = false;
        }
    }

    // ThorVG evaluates Paint::clip() and Paint::mask() in the parent matrix space (not including
    // the paint's own transform), and Paint::transform() replaces any prior transform on a Picture.
    // Additionally, ThorVG's SW shape rasterizer (_rasterBlendingRect/_rasterBlendingRle) ignores
    // fill alpha & node opacity during non-Normal blend modes, whereas Scene composition properly
    // interpolates blended pixels by `opacity * A(src)`. Wrapping non-Scene blended paints — and
    // effect scenes — in an outer Scene routes them through the alpha-correct Scene compositor
    // and isolates PostProcessing from Blending without modifying thirdparty/.
    const bool needs_blend_scene =
        (node.blend != ir::BlendMode::Normal) &&
        (paint->type() != tvg::Type::Scene || !node.effects.empty());
    if (needs_transform_wrapper || needs_blend_scene) {
        if (auto* xform_scene = tvg::Scene::gen()) {
            xform_scene->add(paint);
            paint = xform_scene;
        }
    }

    paint->transform(to_tvg_matrix(node.local_transform));
    paint->opacity(opacity_to_u8(effective_opacity));
    if (node.blend != ir::BlendMode::Normal) {
        paint->blend(to_tvg_blend_method(node.blend));
    }
    return paint;
}

unsigned long current_pid() noexcept {
#if defined(_WIN32)
    return static_cast<unsigned long>(_getpid());
#else
    return static_cast<unsigned long>(getpid());
#endif
}

} // namespace

Result<ImageBuffer> render_scene(const RenderSession& session, const eval::EvaluatedScene& scene,
                                 const RenderOptions& options) {
    if (!session.is_ready()) {
        return Result<ImageBuffer>::err("E500", "RenderSession is not initialized", {});
    }
    if (scene.artboard_w <= 0.0 || scene.artboard_h <= 0.0 || options.scale <= 0.0) {
        return Result<ImageBuffer>::err("E500", "invalid artboard dimensions or render scale", {});
    }

    const uint32_t out_w =
        static_cast<uint32_t>(std::max<long>(1L, std::lround(scene.artboard_w * options.scale)));
    const uint32_t out_h =
        static_cast<uint32_t>(std::max<long>(1L, std::lround(scene.artboard_h * options.scale)));

    // Owned buffers for synthesized mesh/freeform gradients MUST outlive `canvas`.
    std::deque<std::vector<uint32_t>> owned_buffers;

    auto canvas = std::unique_ptr<tvg::SwCanvas>(tvg::SwCanvas::gen());
    if (!canvas) {
        return Result<ImageBuffer>::err("E501", "failed to allocate ThorVG SwCanvas", {});
    }

    ImageBuffer out;
    out.width = out_w;
    out.height = out_h;
    out.pixels.assign(static_cast<size_t>(out_w) * static_cast<size_t>(out_h), 0u);

    if (canvas->target(out.pixels.data(), out_w, out_w, out_h, tvg::ColorSpace::ABGR8888) !=
        tvg::Result::Success) {
        return Result<ImageBuffer>::err("E501", "failed to bind SwCanvas RGBA target buffer", {});
    }

    auto* root_scene = tvg::Scene::gen();
    if (!root_scene) {
        return Result<ImageBuffer>::err("E501", "failed to allocate ThorVG root scene", {});
    }

    Diagnostics diags;
    RenderContext ctx{session, options.scale, owned_buffers, diags};

    if (scene.background.has_value()) {
        if (scene.background->is_procedural_raster()) {
            const eval::WorldBounds ab_bounds{0.0, 0.0, scene.artboard_w, scene.artboard_h};
            if (tvg::Picture* bg_pic =
                    build_raster_gradient_picture(ctx, *scene.background, ab_bounds, 1.0)) {
                if (root_scene->add(bg_pic) != tvg::Result::Success) {
                    tvg::Paint::rel(bg_pic);
                }
            }
        } else {
            auto* bg = tvg::Shape::gen();
            if (bg) {
                bg->appendRect(0.0f, 0.0f, static_cast<float>(scene.artboard_w),
                               static_cast<float>(scene.artboard_h), 0.0f, 0.0f);
                if (const auto* bg_col = scene.background->as_solid()) {
                    bg->fill(bg_col->r, bg_col->g, bg_col->b, bg_col->a);
                } else if (tvg::Fill* gf = build_tvg_fill(*scene.background)) {
                    bg->fill(gf);
                }
                if (root_scene->add(bg) != tvg::Result::Success) {
                    tvg::Paint::rel(bg);
                }
            }
        }
    }

    for (const auto& node : scene.nodes) {
        if (tvg::Paint* p = build_node_paint(ctx, node)) {
            if (root_scene->add(p) != tvg::Result::Success) {
                tvg::Paint::rel(p);
            }
        }
    }

    if (options.scale != 1.0) {
        root_scene->transform(
            to_tvg_matrix(eval::Matrix3x3::scale(options.scale, options.scale)));
    }

    if (canvas->add(root_scene) != tvg::Result::Success) {
        tvg::Paint::rel(root_scene);
        diags.add_error("E501", "failed to add root scene to SwCanvas", {});
        return Result<ImageBuffer>::err(std::move(diags));
    }

    if (options.debug.any()) {
        if (tvg::Scene* overlay = build_debug_overlay_scene(scene, options.debug, options.scale)) {
            if (canvas->add(overlay) != tvg::Result::Success) {
                tvg::Paint::rel(overlay);
            }
        }
    }

    if (canvas->draw(true) != tvg::Result::Success || canvas->sync() != tvg::Result::Success) {
        diags.add_error("E501", "ThorVG SwCanvas draw/sync failed", {});
        return Result<ImageBuffer>::err(std::move(diags));
    }

    if (options.debug.any()) {
        draw_debug_overlay_labels(out, scene, options.debug, options.scale);
    }

    if (diags.has_errors()) {
        return Result<ImageBuffer>::err(std::move(diags));
    }
    return Result<ImageBuffer>::ok(std::move(out), std::move(diags));
}

Result<bool> save_image_png(const RenderSession& session, const ImageBuffer& image,
                            const fs::path& output_path, uint32_t quality) {
    if (!session.is_ready()) {
        return Result<bool>::err("E500", "RenderSession is not initialized", {});
    }
    if (image.width == 0 || image.height == 0 ||
        image.pixels.size() != static_cast<size_t>(image.width) * static_cast<size_t>(image.height)) {
        return Result<bool>::err("E504", "invalid ImageBuffer for PNG export", {});
    }

    std::error_code ec;
    const fs::path parent = output_path.has_parent_path() ? output_path.parent_path() : fs::path(".");
    if (!fs::exists(parent, ec)) {
        fs::create_directories(parent, ec);
        if (ec) {
            return Result<bool>::err(
                "E504", "failed to create output directory '" + parent.string() + "'", {});
        }
    }

    // ThorVG Saver detects PNG strictly via the '.png' file extension.
    const std::string tmp_name =
        "." + output_path.stem().string() + ".codlustrator.tmp." + std::to_string(current_pid()) +
        ".png";
    const fs::path tmp_path = parent / tmp_name;

    auto* pic = tvg::Picture::gen();
    if (!pic) {
        return Result<bool>::err("E504", "failed to allocate ThorVG Picture for PNG export", {});
    }

    if (pic->load(image.pixels.data(), image.width, image.width, image.height,
                  tvg::ColorSpace::ABGR8888, /*userOwned=*/true) != tvg::Result::Success) {
        tvg::Paint::rel(pic);
        return Result<bool>::err("E504", "failed to wrap ImageBuffer in ThorVG Picture", {});
    }

    auto saver = std::unique_ptr<tvg::Saver>(tvg::Saver::gen());
    if (!saver) {
        tvg::Paint::rel(pic);
        return Result<bool>::err("E504", "failed to allocate ThorVG Saver", {});
    }

    // Note: Saver::save() takes ownership of `pic` and releases it internally.
    const tvg::Result save_res = saver->save(pic, tmp_path.string().c_str(), quality);
    if (save_res != tvg::Result::Success || saver->sync() != tvg::Result::Success) {
        fs::remove(tmp_path, ec);
        return Result<bool>::err("E504",
                                 "ThorVG PNG saver failed writing '" + tmp_path.string() + "'", {});
    }

    fs::rename(tmp_path, output_path, ec);
    if (ec) {
        fs::remove(tmp_path, ec);
        return Result<bool>::err("E504",
                                 "failed atomic rename to '" + output_path.string() + "'", {});
    }

    return Result<bool>::ok(true);
}

Result<bool> render_scene_to_png(const RenderSession& session, const eval::EvaluatedScene& scene,
                                 const fs::path& output_path, const RenderOptions& options) {
    auto img = render_scene(session, scene, options);
    if (!img.ok()) {
        return Result<bool>::err(img.take_diagnostics());
    }
    auto saved = save_image_png(session, img.value(), output_path, options.png_quality);
    if (!saved.ok()) {
        Diagnostics diags = img.take_diagnostics();
        diags.append(saved.take_diagnostics());
        return Result<bool>::err(std::move(diags));
    }
    return Result<bool>::ok(true, img.take_diagnostics());
}

} // namespace codlustrator::render
