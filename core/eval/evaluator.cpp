#include "eval/evaluator.h"

#include "eval/animation.h"
#include "eval/brush_expander.h"
#include "eval/deformer.h"
#include "eval/path_utils.h"
#include "expr/evaluator.h"
#include "fonts/font_resolver.h"
#include "fonts/sfnt_reader.h"
#include "ir/brush_catalog.h"
#include "schema/registry.h"
#include "loader/project_loader.h"
#include "pkg/import_resolver.h"
#include "pkg/lockfile.h"
#include "pkg/package_manager.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <numbers>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace codlustrator::eval {

namespace fs = std::filesystem;

namespace {

constexpr int kMaxRecursionDepth = 32;

uint64_t splitmix64(uint64_t x) noexcept {
    x += 0x9E3779B97F4A7C15ULL;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
    return x ^ (x >> 31);
}

// Deterministic uniform sample in [-1.0, +1.0] keyed independently by (seed, index, channel).
double pattern_jitter_sample(int64_t seed, size_t index, uint64_t channel) noexcept {
    uint64_t h = splitmix64(static_cast<uint64_t>(seed) ^ 0xA5A5A5A55A5A5A5AULL);
    h = splitmix64(h ^ static_cast<uint64_t>(index));
    h = splitmix64(h ^ (channel * 0xD6E8FEB86659FD93ULL));
    constexpr double kInv53 = 1.0 / 9007199254740991.0;
    const double u01 = static_cast<double>(h >> 11) * kInv53;
    return u01 * 2.0 - 1.0;
}

struct PatternJitterConfig {
    double jx = 0.0;
    double jy = 0.0;
    double jrot = 0.0;
    double jscale = 0.0;
    int64_t seed = 0;
};

std::optional<Vec2> builtin_anchor(const WorldBounds& b, std::string_view name) noexcept {
    if (name == "origin") return Vec2{0.0, 0.0};
    if (name == "top-left") return Vec2{b.x, b.y};
    if (name == "top-center") return Vec2{b.x + b.w * 0.5, b.y};
    if (name == "top-right") return Vec2{b.x + b.w, b.y};
    if (name == "center-left") return Vec2{b.x, b.y + b.h * 0.5};
    if (name == "center") return Vec2{b.x + b.w * 0.5, b.y + b.h * 0.5};
    if (name == "center-right") return Vec2{b.x + b.w, b.y + b.h * 0.5};
    if (name == "bottom-left") return Vec2{b.x, b.y + b.h};
    if (name == "bottom-center") return Vec2{b.x + b.w * 0.5, b.y + b.h};
    if (name == "bottom-right") return Vec2{b.x + b.w, b.y + b.h};
    return std::nullopt;
}

std::optional<Vec2> find_node_local_anchor(const EvaluatedNode& node,
                                           std::string_view name) noexcept {
    for (const auto& a : node.anchors) {
        if (a.name == name) return a.local_pos;
    }
    return builtin_anchor(node.local_bounds, name);
}

bool is_param_ident_start(char c) noexcept {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

bool is_param_ident_char(char c) noexcept {
    return is_param_ident_start(c) || (c >= '0' && c <= '9') || c == '-';
}

// Extracts top-level variable base names referenced as `$ident`, `$ident.member`,
// `${ident}`, or `${ident.member}` (skipping escaped `\$`).
void collect_param_refs_in_text(std::string_view text, std::unordered_set<std::string>& out) {
    size_t i = 0;
    while (i < text.size()) {
        if (text[i] == '\\' && i + 1 < text.size() && text[i + 1] == '$') {
            i += 2;
            continue;
        }
        if (text[i] != '$') {
            ++i;
            continue;
        }
        if (i + 1 < text.size() && text[i + 1] == '{') {
            const size_t close = text.find('}', i + 2);
            if (close == std::string_view::npos) {
                ++i;
                continue;
            }
            std::string_view inner = text.substr(i + 2, close - (i + 2));
            size_t t0 = 0;
            while (t0 < inner.size() && (inner[t0] == ' ' || inner[t0] == '\t')) ++t0;
            size_t t1 = inner.size();
            while (t1 > t0 && (inner[t1 - 1] == ' ' || inner[t1 - 1] == '\t')) --t1;
            std::string_view trimmed = inner.substr(t0, t1 - t0);
            if (!trimmed.empty() && is_param_ident_start(trimmed[0])) {
                size_t k = 1;
                while (k < trimmed.size() && is_param_ident_char(trimmed[k])) ++k;
                std::string_view head = trimmed.substr(0, k);
                // Check if entire trimmed expression is a bare var shorthand (`${title}` or `${palette.accent}`).
                bool bare_var = true;
                for (size_t j = k; j < trimmed.size(); ++j) {
                    if (!is_param_ident_char(trimmed[j]) && trimmed[j] != '.') {
                        bare_var = false;
                        break;
                    }
                }
                if (bare_var && head != "true" && head != "false") {
                    out.emplace(head);
                }
            }
            // Also scan inside `${...}` for explicit `$var` references (e.g. `${$w * 2}`).
            collect_param_refs_in_text(inner, out);
            i = close + 1;
            continue;
        }
        if (i + 1 < text.size() && is_param_ident_start(text[i + 1])) {
            const size_t start = i + 1;
            size_t end = start + 1;
            while (end < text.size() && is_param_ident_char(text[end])) ++end;
            out.emplace(text.substr(start, end - start));
            i = end;
            continue;
        }
        ++i;
    }
}

void collect_raw_expr_refs(const ir::RawExpr& expr, std::unordered_set<std::string>& out) {
    collect_param_refs_in_text(expr.text, out);
}

void collect_raw_expr_opt_refs(const std::optional<ir::RawExpr>& expr,
                               std::unordered_set<std::string>& out) {
    if (expr.has_value()) collect_raw_expr_refs(*expr, out);
}

template <typename T>
void collect_prop_refs(const ir::EvaluableProp<T>& prop, std::unordered_set<std::string>& out) {
    if (const auto* e = prop.as_expr()) {
        collect_raw_expr_refs(*e, out);
    } else if constexpr (std::is_same_v<T, std::string>) {
        if (const auto* s = prop.as_literal()) {
            collect_param_refs_in_text(*s, out);
        }
    }
}

template <typename T>
void collect_prop_opt_refs(const std::optional<ir::EvaluableProp<T>>& prop,
                           std::unordered_set<std::string>& out) {
    if (prop.has_value()) collect_prop_refs(*prop, out);
}

void collect_paint_refs(const ir::PaintIR& paint, std::unordered_set<std::string>& out) {
    if (const auto* c = std::get_if<ir::ColorProp>(&paint.value)) {
        collect_prop_refs(*c, out);
    } else if (const auto* lg = std::get_if<ir::LinearGradientIR>(&paint.value)) {
        collect_prop_opt_refs(lg->angle, out);
        collect_prop_opt_refs(lg->from_x, out);
        collect_prop_opt_refs(lg->from_y, out);
        collect_prop_opt_refs(lg->to_x, out);
        collect_prop_opt_refs(lg->to_y, out);
        for (const auto& s : lg->stops) {
            collect_prop_refs(s.offset, out);
            collect_prop_refs(s.color, out);
        }
    } else if (const auto* rg = std::get_if<ir::RadialGradientIR>(&paint.value)) {
        collect_prop_opt_refs(rg->cx, out);
        collect_prop_opt_refs(rg->cy, out);
        collect_prop_opt_refs(rg->r, out);
        collect_prop_opt_refs(rg->rx, out);
        collect_prop_opt_refs(rg->ry, out);
        collect_prop_opt_refs(rg->angle, out);
        collect_prop_opt_refs(rg->fx, out);
        collect_prop_opt_refs(rg->fy, out);
        collect_prop_opt_refs(rg->fr, out);
        for (const auto& s : rg->stops) {
            collect_prop_refs(s.offset, out);
            collect_prop_refs(s.color, out);
        }
    } else if (const auto* cg = std::get_if<ir::ConicGradientIR>(&paint.value)) {
        collect_prop_opt_refs(cg->cx, out);
        collect_prop_opt_refs(cg->cy, out);
        collect_prop_opt_refs(cg->angle, out);
        for (const auto& s : cg->stops) {
            collect_prop_refs(s.offset, out);
            collect_prop_refs(s.color, out);
        }
    } else if (const auto* fg = std::get_if<ir::FreeformGradientIR>(&paint.value)) {
        collect_prop_opt_refs(fg->power, out);
        collect_prop_opt_refs(fg->background, out);
        for (const auto& p : fg->points) {
            collect_prop_refs(p.x, out);
            collect_prop_refs(p.y, out);
            collect_prop_refs(p.color, out);
            collect_prop_opt_refs(p.weight, out);
            collect_prop_opt_refs(p.radius, out);
        }
    } else if (const auto* mg = std::get_if<ir::MeshGradientIR>(&paint.value)) {
        for (const auto& p : mg->points) {
            collect_prop_refs(p.x, out);
            collect_prop_refs(p.y, out);
            collect_prop_refs(p.color, out);
        }
    } else if (const auto* img = std::get_if<ir::ImageFillIR>(&paint.value)) {
        collect_prop_refs(img->src, out);
        collect_prop_opt_refs(img->align_x, out);
        collect_prop_opt_refs(img->align_y, out);
        collect_prop_opt_refs(img->offset_x, out);
        collect_prop_opt_refs(img->offset_y, out);
        collect_prop_opt_refs(img->scale, out);
        collect_prop_opt_refs(img->rotate, out);
    } else if (const auto* hf = std::get_if<ir::HalftoneFillIR>(&paint.value)) {
        collect_prop_refs(hf->color, out);
        collect_prop_opt_refs(hf->background, out);
        collect_prop_opt_refs(hf->spacing, out);
        collect_prop_opt_refs(hf->angle, out);
        collect_prop_opt_refs(hf->radius, out);
        collect_prop_opt_refs(hf->radius_from, out);
        collect_prop_opt_refs(hf->radius_to, out);
        collect_prop_opt_refs(hf->fade_angle, out);
        collect_prop_opt_refs(hf->from_x, out);
        collect_prop_opt_refs(hf->from_y, out);
        collect_prop_opt_refs(hf->to_x, out);
        collect_prop_opt_refs(hf->to_y, out);
        collect_prop_opt_refs(hf->center_x, out);
        collect_prop_opt_refs(hf->center_y, out);
        collect_prop_opt_refs(hf->fade_r, out);
    } else if (const auto* ht = std::get_if<ir::HatchFillIR>(&paint.value)) {
        collect_prop_refs(ht->color, out);
        collect_prop_opt_refs(ht->background, out);
        collect_prop_opt_refs(ht->spacing, out);
        collect_prop_opt_refs(ht->line_width, out);
        collect_prop_opt_refs(ht->angle, out);
        collect_prop_opt_refs(ht->cross_angle, out);
        collect_prop_opt_refs(ht->jitter, out);
        collect_prop_opt_refs(ht->seed, out);
    }
}

void collect_paint_opt_refs(const std::optional<ir::PaintIR>& paint,
                            std::unordered_set<std::string>& out) {
    if (paint.has_value()) collect_paint_refs(*paint, out);
}

void collect_stroke_opt_refs(const std::optional<ir::StrokeIR>& stroke,
                             std::unordered_set<std::string>& out) {
    if (!stroke.has_value()) return;
    collect_paint_opt_refs(stroke->color, out);
    collect_prop_opt_refs(stroke->width, out);
    for (const auto& d : stroke->dash) collect_prop_refs(d, out);
    collect_prop_opt_refs(stroke->dash_offset, out);
    collect_prop_opt_refs(stroke->miter_limit, out);
    collect_prop_opt_refs(stroke->trim_start, out);
    collect_prop_opt_refs(stroke->trim_end, out);
    collect_prop_opt_refs(stroke->brush, out);
    collect_prop_opt_refs(stroke->brush_seed, out);
    collect_prop_opt_refs(stroke->brush_variant, out);
    collect_prop_opt_refs(stroke->brush_index, out);
}

void collect_effect_refs(const std::vector<ir::EffectIR>& effects,
                         std::unordered_set<std::string>& out) {
    for (const auto& eff : effects) {
        if (const auto* ds = std::get_if<ir::DropShadowEffectIR>(&eff.value)) {
            collect_prop_opt_refs(ds->color, out);
            collect_prop_opt_refs(ds->opacity, out);
            collect_prop_opt_refs(ds->offset_x, out);
            collect_prop_opt_refs(ds->offset_y, out);
            collect_prop_opt_refs(ds->angle, out);
            collect_prop_opt_refs(ds->distance, out);
            collect_prop_opt_refs(ds->blur, out);
            collect_prop_opt_refs(ds->quality, out);
        } else if (const auto* is = std::get_if<ir::InnerShadowEffectIR>(&eff.value)) {
            collect_prop_opt_refs(is->color, out);
            collect_prop_opt_refs(is->opacity, out);
            collect_prop_opt_refs(is->offset_x, out);
            collect_prop_opt_refs(is->offset_y, out);
            collect_prop_opt_refs(is->angle, out);
            collect_prop_opt_refs(is->distance, out);
            collect_prop_opt_refs(is->blur, out);
            collect_prop_opt_refs(is->quality, out);
        } else if (const auto* og = std::get_if<ir::OuterGlowEffectIR>(&eff.value)) {
            collect_prop_opt_refs(og->color, out);
            collect_prop_opt_refs(og->opacity, out);
            collect_prop_opt_refs(og->blur, out);
            collect_prop_opt_refs(og->quality, out);
        } else if (const auto* ig = std::get_if<ir::InnerGlowEffectIR>(&eff.value)) {
            collect_prop_opt_refs(ig->color, out);
            collect_prop_opt_refs(ig->opacity, out);
            collect_prop_opt_refs(ig->blur, out);
            collect_prop_opt_refs(ig->quality, out);
        } else if (const auto* bl = std::get_if<ir::BlurEffectIR>(&eff.value)) {
            collect_prop_refs(bl->sigma, out);
            collect_prop_opt_refs(bl->quality, out);
        } else if (const auto* gr = std::get_if<ir::GrainEffectIR>(&eff.value)) {
            collect_prop_opt_refs(gr->amount, out);
            collect_prop_opt_refs(gr->scale, out);
            collect_prop_opt_refs(gr->monochrome, out);
            collect_prop_opt_refs(gr->seed, out);
        }
    }
}

void collect_deform_refs(const std::vector<ir::DeformIR>& deforms,
                         std::unordered_set<std::string>& out) {
    for (const auto& def : deforms) {
        if (const auto* d = std::get_if<ir::SwayDeformIR>(&def.value)) {
            collect_prop_refs(d->amplitude, out);
            collect_prop_opt_refs(d->power, out);
        } else if (const auto* d = std::get_if<ir::WaveDeformIR>(&def.value)) {
            collect_prop_refs(d->amplitude, out);
            collect_prop_opt_refs(d->frequency, out);
            collect_prop_opt_refs(d->phase, out);
        } else if (const auto* d = std::get_if<ir::BendDeformIR>(&def.value)) {
            collect_prop_refs(d->angle, out);
        } else if (const auto* d = std::get_if<ir::BulgeDeformIR>(&def.value)) {
            collect_prop_refs(d->amount, out);
            collect_prop_opt_refs(d->center, out);
        } else if (const auto* d = std::get_if<ir::TaperDeformIR>(&def.value)) {
            collect_prop_refs(d->amount, out);
            collect_prop_opt_refs(d->center, out);
        } else if (const auto* d = std::get_if<ir::TwistDeformIR>(&def.value)) {
            collect_prop_refs(d->angle, out);
        } else if (const auto* d = std::get_if<ir::SkewDeformIR>(&def.value)) {
            collect_prop_refs(d->angle, out);
        } else if (const auto* d = std::get_if<ir::RoughenDeformIR>(&def.value)) {
            collect_prop_refs(d->amount, out);
            collect_prop_opt_refs(d->detail, out);
        } else if (const auto* d = std::get_if<ir::LatticeDeformIR>(&def.value)) {
            for (const auto& p : d->points) {
                collect_prop_refs(p.x, out);
                collect_prop_refs(p.y, out);
            }
        } else if (const auto* d = std::get_if<ir::PinsDeformIR>(&def.value)) {
            for (const auto& p : d->pins) {
                collect_prop_refs(p.rest_x, out);
                collect_prop_refs(p.rest_y, out);
                collect_prop_opt_refs(p.x, out);
                collect_prop_opt_refs(p.y, out);
                collect_prop_opt_refs(p.radius, out);
                collect_prop_opt_refs(p.weight, out);
                collect_prop_opt_refs(p.rotate, out);
            }
        } else if (const auto* d = std::get_if<ir::SpineDeformIR>(&def.value)) {
            collect_prop_refs(d->guide, out);
        }
    }
}

void collect_point_expr_refs(const ir::PointExprIR& pt, std::unordered_set<std::string>& out) {
    collect_prop_refs(pt.x, out);
    collect_prop_refs(pt.y, out);
    collect_raw_expr_opt_refs(pt.point_ref, out);
}

void collect_origin_opt_refs(const std::optional<ir::OriginIR>& orig,
                             std::unordered_set<std::string>& out) {
    if (!orig.has_value()) return;
    if (orig->point.has_value()) collect_point_expr_refs(*orig->point, out);
    collect_raw_expr_opt_refs(orig->point_ref, out);
}

void collect_anchor_decls_refs(const std::vector<ir::AnchorDeclIR>& anchors,
                               std::unordered_set<std::string>& out) {
    for (const auto& a : anchors) {
        collect_prop_refs(a.x, out);
        collect_prop_refs(a.y, out);
        collect_raw_expr_opt_refs(a.point_ref, out);
    }
}

void collect_node_param_refs(const ir::NodeIR& node, std::unordered_set<std::string>& out) {
    collect_prop_opt_refs(node.x, out);
    collect_prop_opt_refs(node.y, out);
    collect_origin_opt_refs(node.origin, out);
    collect_prop_opt_refs(node.rotate, out);
    collect_prop_opt_refs(node.scale, out);
    collect_prop_opt_refs(node.scale_x, out);
    collect_prop_opt_refs(node.scale_y, out);
    collect_prop_opt_refs(node.opacity, out);
    collect_prop_opt_refs(node.visible, out);
    if (node.style_ref.has_value()) collect_param_refs_in_text(*node.style_ref, out);
    if (node.clip_node) collect_node_param_refs(*node.clip_node, out);
    collect_prop_opt_refs(node.clip_ref, out);
    if (node.mask && node.mask->node) collect_node_param_refs(*node.mask->node, out);
    collect_effect_refs(node.effects, out);
    collect_deform_refs(node.deforms, out);
    collect_anchor_decls_refs(node.anchors, out);
    if (node.anchor_link.has_value()) {
        collect_prop_opt_refs(node.anchor_link->offset_x, out);
        collect_prop_opt_refs(node.anchor_link->offset_y, out);
        collect_raw_expr_opt_refs(node.anchor_link->offset_point_ref, out);
    }

    if (const auto* r = std::get_if<ir::RectIR>(&node.payload)) {
        collect_prop_refs(r->width, out);
        collect_prop_refs(r->height, out);
        collect_prop_opt_refs(r->rx, out);
        collect_prop_opt_refs(r->ry, out);
        collect_paint_opt_refs(r->fill, out);
        collect_stroke_opt_refs(r->stroke, out);
    } else if (const auto* c = std::get_if<ir::CircleIR>(&node.payload)) {
        collect_prop_refs(c->r, out);
        collect_paint_opt_refs(c->fill, out);
        collect_stroke_opt_refs(c->stroke, out);
    } else if (const auto* e = std::get_if<ir::EllipseIR>(&node.payload)) {
        collect_prop_refs(e->rx, out);
        collect_prop_refs(e->ry, out);
        collect_paint_opt_refs(e->fill, out);
        collect_stroke_opt_refs(e->stroke, out);
    } else if (const auto* l = std::get_if<ir::LineIR>(&node.payload)) {
        collect_prop_refs(l->x1, out);
        collect_prop_refs(l->y1, out);
        collect_prop_refs(l->x2, out);
        collect_prop_refs(l->y2, out);
        collect_stroke_opt_refs(l->stroke, out);
    } else if (const auto* poly = std::get_if<ir::PolygonIR>(&node.payload)) {
        for (const auto& pt : poly->points) collect_point_expr_refs(pt, out);
        collect_paint_opt_refs(poly->fill, out);
        collect_stroke_opt_refs(poly->stroke, out);
    } else if (const auto* p = std::get_if<ir::PathIR>(&node.payload)) {
        if (const auto* d = std::get_if<ir::StringProp>(&p->path.data)) {
            collect_prop_refs(*d, out);
        } else if (const auto* cmds = std::get_if<std::vector<ir::PathCommandIR>>(&p->path.data)) {
            for (const auto& cmd : *cmds) {
                collect_prop_refs(cmd.x1, out);
                collect_prop_refs(cmd.y1, out);
                collect_prop_refs(cmd.x2, out);
                collect_prop_refs(cmd.y2, out);
                collect_prop_refs(cmd.x, out);
                collect_prop_refs(cmd.y, out);
            }
        } else if (const auto* pts = std::get_if<ir::PathPointsIR>(&p->path.data)) {
            for (const auto& pt : pts->points) {
                collect_prop_refs(pt.x, out);
                collect_prop_refs(pt.y, out);
                collect_raw_expr_opt_refs(pt.point_ref, out);
                collect_prop_opt_refs(pt.in_x, out);
                collect_prop_opt_refs(pt.in_y, out);
                collect_prop_opt_refs(pt.out_x, out);
                collect_prop_opt_refs(pt.out_y, out);
            }
        } else if (const auto* segs = std::get_if<ir::PathSegmentsIR>(&p->path.data)) {
            for (const auto& seg : segs->segments) {
                collect_prop_refs(seg.ref, out);
                collect_prop_refs(seg.reverse, out);
                collect_prop_opt_refs(seg.range_start, out);
                collect_prop_opt_refs(seg.range_end, out);
            }
        }
        collect_paint_opt_refs(p->fill, out);
        collect_stroke_opt_refs(p->stroke, out);
    } else if (const auto* t = std::get_if<ir::TextIR>(&node.payload)) {
        collect_prop_refs(t->content, out);
        if (t->font.has_value()) collect_param_refs_in_text(*t->font, out);
        collect_prop_opt_refs(t->size, out);
        collect_paint_opt_refs(t->fill, out);
        collect_stroke_opt_refs(t->stroke, out);
        collect_prop_opt_refs(t->max_width, out);
        collect_prop_opt_refs(t->max_height, out);
        collect_prop_opt_refs(t->line_height, out);
        collect_prop_opt_refs(t->letter_spacing, out);
        collect_prop_opt_refs(t->italic, out);
        collect_prop_opt_refs(t->path, out);
        collect_prop_opt_refs(t->start_offset, out);
        collect_prop_opt_refs(t->baseline_offset, out);
    } else if (const auto* img = std::get_if<ir::ImageIR>(&node.payload)) {
        collect_prop_refs(img->src, out);
        collect_prop_opt_refs(img->width, out);
        collect_prop_opt_refs(img->height, out);
        collect_prop_opt_refs(img->align_x, out);
        collect_prop_opt_refs(img->align_y, out);
    } else if (const auto* g = std::get_if<ir::GroupIR>(&node.payload)) {
        collect_prop_opt_refs(g->width, out);
        collect_prop_opt_refs(g->height, out);
        collect_prop_opt_refs(g->rx, out);
        collect_prop_opt_refs(g->ry, out);
        for (const auto& ch : g->children) collect_node_param_refs(ch, out);
    } else if (const auto* u = std::get_if<ir::UseIR>(&node.payload)) {
        collect_param_refs_in_text(u->ref, out);
        for (const auto& wb : u->with) collect_raw_expr_refs(wb.value, out);
        for (const auto& sb : u->slots) {
            for (const auto& sn : sb.nodes) collect_node_param_refs(sn, out);
        }
    } else if (const auto* sl = std::get_if<ir::SlotIR>(&node.payload)) {
        for (const auto& fn : sl->fallback) collect_node_param_refs(fn, out);
    } else if (const auto* pat = std::get_if<ir::PatternIR>(&node.payload)) {
        collect_prop_opt_refs(pat->count, out);
        collect_prop_opt_refs(pat->step_x, out);
        collect_prop_opt_refs(pat->step_y, out);
        collect_prop_opt_refs(pat->radius, out);
        collect_prop_opt_refs(pat->start_angle, out);
        collect_prop_opt_refs(pat->sweep, out);
        collect_prop_opt_refs(pat->rows, out);
        collect_prop_opt_refs(pat->cols, out);
        collect_prop_opt_refs(pat->path, out);
        collect_prop_opt_refs(pat->path_step, out);
        for (const auto& off : pat->offsets) collect_prop_refs(off, out);
        collect_prop_opt_refs(pat->start_offset, out);
        collect_prop_opt_refs(pat->end_offset, out);
        for (const auto& row : pat->items) {
            for (const auto& col : row.columns) collect_raw_expr_refs(col.value, out);
        }
        for (const auto& ov : pat->overrides) {
            collect_prop_opt_refs(ov.x, out);
            collect_prop_opt_refs(ov.y, out);
            collect_origin_opt_refs(ov.origin, out);
            collect_prop_opt_refs(ov.rotate, out);
            collect_prop_opt_refs(ov.scale, out);
            collect_prop_opt_refs(ov.scale_x, out);
            collect_prop_opt_refs(ov.scale_y, out);
            collect_prop_opt_refs(ov.opacity, out);
            collect_prop_opt_refs(ov.visible, out);
            collect_paint_opt_refs(ov.fill, out);
            for (const auto& wb : ov.with) collect_raw_expr_refs(wb.value, out);
        }
        collect_prop_opt_refs(pat->jitter_x, out);
        collect_prop_opt_refs(pat->jitter_y, out);
        collect_prop_opt_refs(pat->jitter_rotate, out);
        collect_prop_opt_refs(pat->jitter_scale, out);
        collect_prop_opt_refs(pat->seed, out);
        if (pat->template_node) collect_node_param_refs(*pat->template_node, out);
    } else if (const auto* pm = std::get_if<ir::PolyMeshIR>(&node.payload)) {
        for (const auto& v : pm->vertices) {
            collect_prop_refs(v.x, out);
            collect_prop_refs(v.y, out);
        }
        for (const auto& f : pm->faces) {
            collect_paint_opt_refs(f.fill, out);
            collect_stroke_opt_refs(f.stroke, out);
            collect_prop_opt_refs(f.opacity, out);
            if (f.style_ref.has_value()) collect_param_refs_in_text(*f.style_ref, out);
        }
    }
}

std::unordered_set<std::string> collect_graphic_param_refs(const ir::GraphicIR& graphic) {
    std::unordered_set<std::string> out;
    for (const auto& v : graphic.vars) {
        if (const auto* raw = std::get_if<ir::RawExpr>(&v.value)) {
            collect_raw_expr_refs(*raw, out);
        } else if (const auto* pt = std::get_if<ir::PointExprIR>(&v.value)) {
            collect_point_expr_refs(*pt, out);
        }
    }
    if (graphic.artboard.has_value()) {
        collect_prop_refs(graphic.artboard->width, out);
        collect_prop_refs(graphic.artboard->height, out);
        collect_paint_opt_refs(graphic.artboard->background, out);
    }
    if (graphic.bounds.has_value() && !graphic.bounds->is_auto) {
        collect_prop_refs(graphic.bounds->width, out);
        collect_prop_refs(graphic.bounds->height, out);
    }
    collect_anchor_decls_refs(graphic.anchors, out);
    for (const auto& wb : graphic.with) collect_raw_expr_refs(wb.value, out);
    for (const auto& sb : graphic.slots) {
        for (const auto& sn : sb.nodes) collect_node_param_refs(sn, out);
    }
    for (const auto& n : graphic.nodes) collect_node_param_refs(n, out);
    if (graphic.timeline.has_value()) {
        for (const auto& tr : graphic.timeline->tracks) {
            for (const auto& kf : tr.keyframes) {
                collect_raw_expr_refs(kf.value, out);
            }
        }
    }
    return out;
}

std::optional<std::string_view> match_shadowed_builtin_anchor(std::string_view name) noexcept {
    static constexpr std::string_view kHyphenBuiltins[] = {
        "top-left",     "top-center",   "top-right",     "center-left",
        "center-right", "bottom-left",  "bottom-center", "bottom-right",
    };
    if (name.find('_') == std::string_view::npos) return std::nullopt;
    for (std::string_view b : kHyphenBuiltins) {
        if (name.size() != b.size()) continue;
        bool differs_only_sep = false;
        bool match = true;
        for (size_t i = 0; i < b.size(); ++i) {
            if (name[i] == b[i]) continue;
            if (name[i] == '_' && b[i] == '-') {
                differs_only_sep = true;
            } else {
                match = false;
                break;
            }
        }
        if (match && differs_only_sep) return b;
    }
    return std::nullopt;
}

WorldBounds compute_path_bounds(const std::vector<EvaluatedPathCommand>& cmds) noexcept {
    bool any = false;
    double min_x = 0.0, max_x = 0.0, min_y = 0.0, max_y = 0.0;
    auto add_pt = [&](double x, double y) {
        if (!any) {
            min_x = max_x = x;
            min_y = max_y = y;
            any = true;
        } else {
            min_x = std::min(min_x, x);
            max_x = std::max(max_x, x);
            min_y = std::min(min_y, y);
            max_y = std::max(max_y, y);
        }
    };
    for (const auto& c : cmds) {
        if (c.op == 'Z') continue;
        add_pt(c.x, c.y);
        if (c.op == 'C') {
            add_pt(c.x1, c.y1);
            add_pt(c.x2, c.y2);
        }
    }
    return any ? WorldBounds{min_x, min_y, max_x - min_x, max_y - min_y} : WorldBounds{};
}

void propagate_world_transforms(EvaluatedNode& node, const Matrix3x3& parent_world) {
    node.world_transform = Matrix3x3::multiply(parent_world, node.local_transform);
    node.world_bounds = node.world_transform.transform_bounds(node.local_bounds);
    for (auto& a : node.anchors) {
        a.world_pos = node.world_transform.transform_point(a.local_pos);
    }
    for (auto& mv : node.mesh_vertices) {
        mv.world_pos = node.world_transform.transform_point(mv.local_pos);
    }
    if (node.path_sample.has_value()) {
        node.path_sample->world_point =
            parent_world.transform_point(node.path_sample->local_point);
        const double rad = node.path_sample->local_tangent_deg * std::numbers::pi / 180.0;
        const double vx = std::cos(rad);
        const double vy = std::sin(rad);
        const double wx = parent_world.e11 * vx + parent_world.e12 * vy;
        const double wy = parent_world.e21 * vx + parent_world.e22 * vy;
        node.path_sample->world_tangent_deg =
            (std::hypot(wx, wy) > 1e-9) ? (std::atan2(wy, wx) * 180.0 / std::numbers::pi)
                                        : node.path_sample->local_tangent_deg;
    }
    if (auto* g = std::get_if<EvaluatedGroup>(&node.payload)) {
        for (auto& child : g->children) {
            propagate_world_transforms(child, node.world_transform);
        }
    }
    if (node.clip_node) {
        propagate_world_transforms(*node.clip_node, node.world_transform);
        node.world_bounds = intersect_bounds(node.world_bounds, node.clip_node->world_bounds);
    }
    if (node.mask && node.mask->node) {
        propagate_world_transforms(*node.mask->node, node.world_transform);
    }
}

struct ScopeFrame {
    const ir::ProjectIR* project = nullptr;
    std::string graphic_id;
    fs::path source_dir;
    double ref_w = 0.0;
    double ref_h = 0.0;
    const ir::PaletteIR* active_palette = nullptr;
    bool palette_failed = false;
    std::unordered_map<std::string, expr::ExprValue> params;
    std::unordered_set<std::string> failed_params;
    std::unordered_map<std::string, Vec2> point_vars;
    std::unordered_map<std::string, const ir::SlotBindingIR*> slots;
    std::unordered_map<std::string, const ir::TrackIR*> tracks;
    std::string track_prefix;
    double sampled_time_sec = 0.0;
    double duration_sec = 0.0;
};

static constexpr size_t kInvalidArenaIdx = static_cast<size_t>(-1);

struct NodeDeformMeta {
    std::string type;
    std::unordered_set<std::string> item_ids;
};

struct ArenaNode {
    size_t parent_idx = kInvalidArenaIdx;
    std::vector<size_t> child_indices;
    std::unordered_map<std::string, size_t> child_by_id;
    EvaluatedNode node;
    bool has_explicit_bounds = true;
    double local_x = 0.0;
    double local_y = 0.0;
    double local_rotate = 0.0;
    double local_sx = 1.0;
    double local_sy = 1.0;
    std::optional<ir::OriginIR> origin_ir;
    bool pattern_align_origin = false;
    std::optional<std::string> pattern_align_anchor;
    SourceSpan pattern_align_span;
    ScopeFrame scope_snapshot;
    const ir::StyleIR* base_style = nullptr;
    std::string qualified_id;
    std::optional<ir::StrokeIR> pending_stroke_ir;
    std::optional<ir::PathIR> deferred_path_ir;
    std::optional<ir::TextIR> deferred_text_ir;
    std::optional<ir::PatternIR> deferred_pattern_ir;
    std::vector<ir::DeformIR> deform_irs;
    int depth = 0;
    std::vector<ir::AnchorDeclIR> custom_anchor_irs;
    std::vector<ir::AnchorDeclIR> comp_anchor_irs;
    ScopeFrame comp_scope_snapshot;
    std::optional<ir::AnchorLinkIR> anchor_link;
    std::optional<ir::StringProp> clip_ref;
    Vec2 resolved_offset{0.0, 0.0};
    int geom_state = 0; // 0 = unvisited, 1 = visiting, 2 = resolved
    int local_state = 0;  // 0 = unvisited, 1 = visiting, 2 = resolved
    int world_state = 0;
    int bounds_state = 0;
    int clip_state = 0;
};

class SceneEvaluator {
public:
    SceneEvaluator(const ir::ProjectIR& root_project, const EvalOptions& options)
        : root_project_(root_project),
          options_(options),
          measurer_(options.text_measurer ? options.text_measurer : &fallback_measurer_),
          prober_(options.image_prober ? options.image_prober : &default_prober_) {}

    Result<EvaluatedScene> run() {
        // 1. Register root project, load codlustrator.lock, and load local/remote dependencies.
        projects_[""] = &root_project_;
        auto lock_res = pkg::load_lockfile(root_project_.root_dir / "codlustrator.lock");
        if (lock_res.ok()) {
            lockfile_ = lock_res.take_value();
        } else {
            diags_.append(lock_res.take_diagnostics());
        }
        load_deps(root_project_);

        const double dpi =
            options_.dpi_override.has_value() ? *options_.dpi_override : root_project_.manifest.defaults.dpi;
        dpi_ = dpi;

        // 2. Resolve entry graphic (supports short names from manifest.entries, @art/..., or canonical IDs).
        std::string entry_ref = options_.entry;
        const bool entry_from_cli = !options_.entry.empty();
        bool entry_matched_manifest = false;
        if (entry_ref.empty()) {
            for (const auto& e : root_project_.manifest.entries) {
                if (e.key == "default") {
                    entry_ref = e.value;
                    entry_matched_manifest = true;
                    break;
                }
            }
        } else if (!entry_ref.starts_with("@") && !entry_ref.starts_with(".")) {
            for (const auto& e : root_project_.manifest.entries) {
                if (e.key == entry_ref) {
                    entry_ref = e.value;
                    entry_matched_manifest = true;
                    break;
                }
            }
        }
        if (entry_ref.empty()) {
            diags_.add_error("E400", "no entry scene specified and no 'entries.default' in manifest",
                             root_project_.manifest.span);
            return Result<EvaluatedScene>::err(std::move(diags_));
        }

        const SourceSpan entry_span =
            (entry_from_cli && !entry_matched_manifest) ? SourceSpan{} : root_project_.manifest.span;
        auto entry_graphic = resolve_graphic_ref(root_project_, "", entry_ref, entry_span);
        if (!entry_graphic.has_value()) {
            return Result<EvaluatedScene>::err(std::move(diags_));
        }

        // 3. Resolve active default palette.
        std::string palette_ref_str = options_.palette_override.has_value()
                                          ? *options_.palette_override
                                          : root_project_.manifest.defaults.palette;
        bool default_palette_failed = false;
        if (!palette_ref_str.empty()) {
            default_palette_ =
                resolve_palette_ref(root_project_, palette_ref_str, root_project_.manifest.span);
            if (!default_palette_) {
                default_palette_failed = true;
            }
        }

        // 4. Evaluate entry graphic (including top-level `use:` template delegation).
        EvaluatedScene scene;
        scene.dpi = dpi_;
        scene.time_sec = options_.time_sec;
        if (default_palette_) {
            scene.active_palette_id = default_palette_->id;
        }

        const ir::ProjectIR* target_proj = entry_graphic->first;
        const ir::GraphicIR* target_g = entry_graphic->second;

        // Collect CLI param overrides.
        std::unordered_map<std::string, std::string> cli_params;
        for (const auto& [k, v] : options_.param_overrides) {
            cli_params[k] = v;
        }

        ScopeFrame root_scope;
        root_scope.project = target_proj;
        root_scope.graphic_id = target_g->canonical_id;
        root_scope.source_dir = fs::path(target_g->source_file).parent_path();
        root_scope.active_palette = default_palette_;
        root_scope.palette_failed = default_palette_failed;

        const ir::GraphicIR* render_graphic = target_g;
        const ir::ProjectIR* render_project = target_proj;

        auto validate_cli_params = [&](const ir::GraphicIR& g1, const ir::GraphicIR* g2) {
            if (cli_params.empty()) return;
            std::unordered_set<std::string_view> valid;
            for (const auto& d : g1.params) valid.insert(d.name);
            if (g2) {
                for (const auto& d : g2->params) valid.insert(d.name);
            }
            for (const auto& [k, _] : cli_params) {
                if (valid.count(k) > 0) continue;
                std::string_view best;
                size_t best_dist = 3;
                for (std::string_view cand : valid) {
                    const size_t dist = anchor_edit_distance(k, cand);
                    if (dist < best_dist) {
                        best_dist = dist;
                        best = cand;
                    }
                }
                std::string msg = "CLI --param '" + k + "': unknown parameter for entry '" +
                                  target_g->canonical_id + "'";
                if (!best.empty()) {
                    msg += " (did you mean '" + std::string(best) + "'?)";
                }
                diags_.add_error("E406", std::move(msg), SourceSpan{"<cli>", 0, 0, 0});
            }
        };

        if (target_g->use_ref.has_value()) {
            // Scene delegates to a template (`use: ./templates/event-flyer.toon`).
            auto tpl_res =
                resolve_graphic_ref(*target_proj, target_g->canonical_id, *target_g->use_ref,
                                    target_g->use_span);
            if (!tpl_res.has_value()) {
                return Result<EvaluatedScene>::err(std::move(diags_));
            }
            render_project = tpl_res->first;
            render_graphic = tpl_res->second;
            validate_cli_params(*target_g, render_graphic);

            ScopeFrame scene_scope = root_scope;
            if (!target_g->params.empty()) {
                bind_graphic_params(*target_g, {}, cli_params, scene_scope, scene_scope,
                                    *target_proj, target_g->span);
            }

            root_scope.project = render_project;
            root_scope.graphic_id = render_graphic->canonical_id;
            root_scope.source_dir = fs::path(render_graphic->source_file).parent_path();

            // Bind template params from `with:` (evaluated in caller scene_scope) + CLI overrides + defaults.
            bind_graphic_params(*render_graphic, target_g->with, cli_params, scene_scope,
                                root_scope, *target_proj, target_g->use_span);
            audit_graphic_ergonomics(*target_g, *target_proj);
            audit_graphic_ergonomics(*render_graphic, *render_project);
            for (const auto& sb : target_g->slots) {
                root_scope.slots[sb.name] = &sb;
            }
            slot_owner_project_ = target_proj;
            slot_owner_graphic_id_ = target_g->canonical_id;
        } else {
            validate_cli_params(*render_graphic, nullptr);
            bind_graphic_params(*render_graphic, {}, cli_params, root_scope, root_scope,
                                *target_proj, target_g->span);
            audit_graphic_ergonomics(*render_graphic, *render_project);
        }

        if (root_scope.active_palette) {
            scene.active_palette_id = root_scope.active_palette->id;
        }

        // Register timeline tracks (from template and/or concrete scene).
        root_scope.sampled_time_sec = std::max(0.0, options_.time_sec);
        root_scope.duration_sec = 0.0;
        std::vector<const ir::TrackIR*> active_tracks;
        auto apply_timeline = [&](const std::optional<ir::TimelineIR>& tl) {
            if (!tl.has_value()) return;
            scene.duration_sec = std::max(scene.duration_sec, tl->duration_sec);
            scene.loop = tl->loop;
            root_scope.duration_sec = scene.duration_sec;
            root_scope.sampled_time_sec =
                sample_timeline_time(options_.time_sec, tl->duration_sec, tl->loop);
            for (const auto& tr : tl->tracks) {
                root_scope.tracks[tr.target_node_id + "." + tr.property_name] = &tr;
                active_tracks.push_back(&tr);
            }
        };
        apply_timeline(render_graphic->timeline);
        if (target_g != render_graphic) {
            apply_timeline(target_g->timeline);
        }

        // 4b. Pre-bounds pass for `vars:` that do not depend on artboard/bounds/%
        // so `artboard:` / `bounds:` can reference parameter-derived vars.
        std::vector<const ir::VarDeclIR*> deferred_target_vars;
        if (target_g != render_graphic) {
            deferred_target_vars = eval_graphic_vars_pre_bounds(target_g->vars, root_scope, true);
        }
        std::vector<const ir::VarDeclIR*> deferred_render_vars =
            eval_graphic_vars_pre_bounds(render_graphic->vars, root_scope, true);

        // 5. Evaluate root artboard (percent disallowed!).
        if (render_graphic->artboard.has_value()) {
            const auto& ab = *render_graphic->artboard;
            auto ab_ctx = make_expr_ctx(root_scope, expr::Axis::Horizontal, false);
            auto w_res = eval_length_prop(ab.width, ab_ctx);
            auto h_ctx = make_expr_ctx(root_scope, expr::Axis::Vertical, false);
            auto h_res = eval_length_prop(ab.height, h_ctx);
            if (w_res.has_value()) scene.artboard_w = *w_res;
            if (h_res.has_value()) scene.artboard_h = *h_res;
            scene.artboard_clip = ab.clip;

            artboard_w_ = scene.artboard_w;
            artboard_h_ = scene.artboard_h;
            root_scope.ref_w = scene.artboard_w;
            root_scope.ref_h = scene.artboard_h;

            // Evaluate remaining deferred vars before artboard.background so background can use them.
            if (target_g != render_graphic) {
                eval_graphic_vars_deferred(deferred_target_vars, root_scope);
                deferred_target_vars.clear();
            }
            eval_graphic_vars_deferred(deferred_render_vars, root_scope);
            deferred_render_vars.clear();

            if (ab.background.has_value()) {
                const WorldBounds ab_bounds{0.0, 0.0, scene.artboard_w, scene.artboard_h};
                if (auto bg = eval_paint(*ab.background, ab_bounds, root_scope, "", "")) {
                    scene.background = std::move(*bg);
                }
            }
        } else if (render_graphic->bounds.has_value() && !render_graphic->bounds->is_auto) {
            const auto& b = *render_graphic->bounds;
            auto w_res = eval_length_prop(b.width, make_expr_ctx(root_scope, expr::Axis::Horizontal, false));
            auto h_res = eval_length_prop(b.height, make_expr_ctx(root_scope, expr::Axis::Vertical, false));
            if (w_res.has_value()) scene.artboard_w = *w_res;
            if (h_res.has_value()) scene.artboard_h = *h_res;
            artboard_w_ = scene.artboard_w;
            artboard_h_ = scene.artboard_h;
            root_scope.ref_w = scene.artboard_w;
            root_scope.ref_h = scene.artboard_h;
        }

        // 5b. Evaluate any remaining deferred `vars:` after artboard/bounds.
        if (target_g != render_graphic && !deferred_target_vars.empty()) {
            eval_graphic_vars_deferred(deferred_target_vars, root_scope);
        }
        if (!deferred_render_vars.empty()) {
            eval_graphic_vars_deferred(deferred_render_vars, root_scope);
        }

        // 6. Two-phase global tree evaluation & cross-subtree anchor solving.
        arena_.clear();
        root_by_id_.clear();
        polymesh_vertices_.clear();
        path_point_ids_.clear();
        node_deform_meta_.clear();
        warned_system_fonts_.clear();
        std::vector<size_t> root_indices =
            build_arena_list(render_graphic->nodes, root_scope, kInvalidArenaIdx, 0);
        for (size_t idx : root_indices) {
            if (!arena_[idx].node.id.empty()) {
                root_by_id_[arena_[idx].node.id] = idx;
            }
        }
        solve_global_anchors();
        scene.nodes.reserve(root_indices.size());
        for (size_t idx : root_indices) {
            EvaluatedNode n = materialize_arena_node(idx);
            propagate_world_transforms(n, Matrix3x3::identity());
            scene.nodes.push_back(std::move(n));
        }

        if (render_graphic->bounds.has_value() && render_graphic->bounds->is_auto &&
            scene.artboard_w <= 0.0 && scene.artboard_h <= 0.0) {
            WorldBounds auto_b{};
            for (const auto& n : scene.nodes) {
                auto_b = union_bounds(auto_b, n.world_bounds);
            }
            if (!auto_b.empty()) {
                scene.artboard_w = auto_b.w;
                scene.artboard_h = auto_b.h;
            }
        }

        // 7. Validate all timeline track targets against evaluated scene nodes.
        auto is_spatial_track_prop = [](std::string_view prop) noexcept -> bool {
            return prop == "x" || prop == "y" || prop == "rotate" || prop == "scale" ||
                   prop == "scale_x" || prop == "scale_y" || prop == "width" || prop == "height" ||
                   prop == "r" || prop == "rx" || prop == "ry" || prop == "start_offset" ||
                   prop == "end_offset" || prop == "radius" || prop == "start_angle" ||
                   prop == "sweep" || prop == "step_x" || prop == "step_y" ||
                   prop.starts_with("vertices.") || prop.starts_with("points.") ||
                   prop.starts_with("deform[");
        };
        std::unordered_set<std::string> spatial_nodes_seen;
        for (const ir::TrackIR* tr : active_tracks) {
            const EvaluatedNode* target_node = scene.find_by_id(tr->target_node_id);
            if (!target_node) {
                std::string msg =
                    "timeline track references unknown node '" + tr->target_node_id + "'";
                if (auto qid = scene.suggest_qualified_id(tr->target_node_id)) {
                    msg += " (did you mean '" + *qid + "'?)";
                }
                diags_.add_error("E218", std::move(msg), tr->span);
                continue;
            }
            if (!schema::is_animatable_on_node(target_node->type_name, tr->property_name)) {
                diags_.add_error("E218",
                                 "property '" + tr->property_name + "' is not animatable on '" +
                                     target_node->type_name + "' node '" + tr->target_node_id + "'",
                                 tr->span);
                continue;
            }
            if (is_spatial_track_prop(tr->property_name) &&
                spatial_nodes_seen.insert(tr->target_node_id).second) {
                scene.animated_spatial_nodes.push_back(tr->target_node_id);
            }
            if (auto gprop = schema::parse_gradient_track_prop(tr->property_name)) {
                validate_gradient_track(*target_node, *tr, *gprop);
            } else if (auto eprop = schema::parse_effect_track_prop(tr->property_name)) {
                validate_effect_track(*target_node, *tr, *eprop);
            } else if (auto pprop = schema::parse_polymesh_track_prop(tr->property_name)) {
                auto vit = polymesh_vertices_.find(tr->target_node_id);
                if (vit == polymesh_vertices_.end() || vit->second.count(pprop->vertex_id) == 0) {
                    diags_.add_error("E218",
                                     "unknown polymesh vertex '" + pprop->vertex_id +
                                         "' on node '" + tr->target_node_id + "'",
                                     tr->span);
                }
            } else if (auto ptprop = schema::parse_path_point_track_prop(tr->property_name)) {
                auto pit = path_point_ids_.find(tr->target_node_id);
                if (pit == path_point_ids_.end() || pit->second.count(ptprop->point_id) == 0) {
                    diags_.add_error("E218",
                                     "unknown path point '" + ptprop->point_id + "' on node '" +
                                         tr->target_node_id + "'",
                                     tr->span);
                }
            } else if (auto dprop = schema::parse_deform_track_prop(tr->property_name)) {
                validate_deform_track(tr->target_node_id, *tr, *dprop);
            }
        }

        if (diags_.has_errors()) {
            return Result<EvaluatedScene>::err(std::move(diags_));
        }
        return Result<EvaluatedScene>::ok(std::move(scene), std::move(diags_));
    }

private:
    std::vector<std::string> dep_aliases(const ir::ProjectIR& proj) const {
        std::vector<std::string> out;
        out.reserve(proj.manifest.deps.size());
        for (const auto& d : proj.manifest.deps) {
            out.push_back(d.key);
        }
        return out;
    }

    void load_deps(const ir::ProjectIR& proj) {
        std::error_code ec;
        const std::string owner_key = fs::weakly_canonical(proj.root_dir, ec).string();
        loading_dirs_.insert(owner_key);

        pkg::PackageOptions pkg_opts;
        pkg_opts.offline = options_.offline;
        pkg_opts.cache_dir = options_.cache_dir_override;

        for (const auto& dep : proj.manifest.deps) {
            auto dir_res = pkg::resolve_dependency_dir(proj.root_dir, dep.key, dep.value, lockfile_,
                                                       pkg_opts, dep.span);
            if (!dir_res.ok()) {
                diags_.append(dir_res.take_diagnostics());
                continue;
            }
            const std::string dep_key = dir_res.value().string();
            if (loading_dirs_.count(dep_key) > 0) {
                diags_.add_error("E322", "circular package dependency involving '" + dep.key + "'",
                                 dep.span);
                continue;
            }
            if (auto it = owned_deps_.find(dep.key); it != owned_deps_.end()) {
                const std::string existing_dir =
                    fs::weakly_canonical(it->second->root_dir, ec).string();
                const std::string new_dir = fs::weakly_canonical(dir_res.value(), ec).string();
                if (existing_dir != new_dir) {
                    diags_.add_error(
                        "E325",
                        "conflicting package resolution for alias '" + dep.key + "'", dep.span);
                }
            } else {
                auto loaded = loader::load_project(dir_res.value());
                diags_.append(loaded.take_diagnostics());
                if (loaded.has_value()) {
                    auto ptr = std::make_unique<ir::ProjectIR>(loaded.take_value());
                    const ir::ProjectIR* raw = ptr.get();
                    owned_deps_[dep.key] = std::move(ptr);
                    projects_[dep.key] = raw;
                    load_deps(*raw);
                }
            }
        }
        loading_dirs_.erase(owner_key);
    }

    const ir::ProjectIR* find_project(std::string_view alias) const noexcept {
        auto it = projects_.find(std::string(alias));
        return it == projects_.end() ? nullptr : it->second;
    }

    const ir::PaletteIR* resolve_palette_ref(const ir::ProjectIR& current_proj,
                                             std::string_view ref_text, const SourceSpan& span) {
        if (ref_text == "@project.palette") {
            return default_palette_;
        }
        if (ref_text.starts_with("@")) {
            auto parsed = pkg::parse_at_ref(ref_text, dep_aliases(current_proj), span);
            if (!parsed.ok()) {
                diags_.append(parsed.take_diagnostics());
                return nullptr;
            }
            if (parsed.value().kind == pkg::RefKind::ProjectDefaultPalette) {
                return default_palette_;
            }
            const ir::ProjectIR* p =
                parsed.value().package_alias.empty() ? &current_proj
                                                     : find_project(parsed.value().package_alias);
            if (!p) {
                diags_.add_error("E320", "unknown package '" + parsed.value().package_alias + "'",
                                 span);
                return nullptr;
            }
            if (const auto* pal = p->find_palette(parsed.value().resource_id)) {
                return pal;
            }
            diags_.add_error("E320", "unknown palette '" + std::string(ref_text) + "'", span);
            return nullptr;
        }
        if (const auto* pal = current_proj.find_palette(ref_text)) {
            return pal;
        }
        diags_.add_error("E320", "unknown palette '" + std::string(ref_text) + "'", span);
        return nullptr;
    }

    std::optional<std::pair<const ir::ProjectIR*, const ir::GraphicIR*>> resolve_graphic_ref(
        const ir::ProjectIR& current_proj, std::string_view current_graphic_id,
        std::string_view ref_text, const SourceSpan& span) {
        if (ref_text.starts_with("@")) {
            auto parsed = pkg::parse_at_ref(ref_text, dep_aliases(current_proj), span);
            if (!parsed.ok()) {
                diags_.append(parsed.take_diagnostics());
                return std::nullopt;
            }
            const ir::ProjectIR* target_proj =
                parsed.value().package_alias.empty() ? &current_proj
                                                     : find_project(parsed.value().package_alias);
            if (!target_proj) {
                diags_.add_error("E320", "unknown package '" + parsed.value().package_alias + "'",
                                 span);
                return std::nullopt;
            }
            if (const auto* g = target_proj->find_graphic(parsed.value().resource_id)) {
                return std::make_pair(target_proj, g);
            }
            diags_.add_error("E400", "unknown graphic '" + std::string(ref_text) + "'", span);
            return std::nullopt;
        }

        if (ref_text.starts_with(".")) {
            auto rel = pkg::resolve_relative_graphic(current_graphic_id, ref_text, span);
            if (!rel.ok()) {
                diags_.append(rel.take_diagnostics());
                return std::nullopt;
            }
            if (const auto* g = current_proj.find_graphic(rel.value())) {
                return std::make_pair(&current_proj, g);
            }
            diags_.add_error("E400",
                             "unknown graphic '" + rel.value() + "' (from '" +
                                 std::string(ref_text) + "')",
                             span);
            return std::nullopt;
        }

        if (const auto* g = current_proj.find_graphic(ref_text)) {
            return std::make_pair(&current_proj, g);
        }
        std::string msg = "unknown graphic '" + std::string(ref_text) + "'";
        if (!ref_text.starts_with("@") &&
            (ref_text.ends_with(".toon") || ref_text.find('/') != std::string_view::npos)) {
            std::string sug(ref_text);
            if (sug.starts_with("./")) sug.erase(0, 2);
            if (sug.ends_with(".toon")) sug.resize(sug.size() - 5);
            msg += " (hint: pass an entry name from project.toon or a resource ref like '@" + sug +
                   "', not a file path)";
        }
        diags_.add_error("E400", std::move(msg), span);
        return std::nullopt;
    }

    std::optional<expr::ColorValue> lookup_palette_color(const ir::PaletteIR* pal,
                                                         std::string_view color_id,
                                                         const ScopeFrame& scope) {
        if (!pal) return std::nullopt;
        for (const auto& c : pal->colors) {
            if (c.id == color_id) {
                if (c.value.is_literal()) {
                    return expr::parse_hex_color(*c.value.as_literal());
                }
                auto ctx = make_expr_ctx(scope, expr::Axis::Horizontal, true);
                auto res = expr::eval_color(c.value.as_expr()->text, c.span, ctx);
                if (res.ok()) return res.value();
                diags_.append(res.take_diagnostics());
                return std::nullopt;
            }
        }
        return std::nullopt;
    }

    expr::ExprContext make_expr_ctx(const ScopeFrame& scope, expr::Axis axis,
                                    bool allow_percent) {
        expr::ExprContext ctx;
        ctx.dpi = dpi_;
        ctx.ref_w = scope.ref_w;
        ctx.ref_h = scope.ref_h;
        ctx.artboard_w = artboard_w_;
        ctx.artboard_h = artboard_h_;
        ctx.time_sec = scope.sampled_time_sec;
        ctx.progress = (scope.duration_sec > 1e-12)
                           ? std::clamp(scope.sampled_time_sec / scope.duration_sec, 0.0, 1.0)
                           : 0.0;
        ctx.axis = axis;
        ctx.allow_percent = allow_percent;

        ctx.lookup_var = [this, &scope](std::string_view name) -> std::optional<expr::ExprValue> {
            // Check dotted palette access: $palette.primary
            if (const size_t dot = name.find('.'); dot != std::string_view::npos) {
                std::string_view base = name.substr(0, dot);
                std::string_view member = name.substr(dot + 1);
                if (base == "palette") {
                    if (auto col = lookup_palette_color(scope.active_palette, member, scope)) {
                        return expr::ExprValue::color(*col);
                    }
                }
                auto it = scope.params.find(std::string(base));
                if (it != scope.params.end() && it->second.is_palette_ref()) {
                    const ir::PaletteIR* pal =
                        resolve_palette_ref(*scope.project, it->second.as_palette_ref().ref, {});
                    if (auto col = lookup_palette_color(pal, member, scope)) {
                        return expr::ExprValue::color(*col);
                    }
                }
                if (member == "x" || member == "y") {
                    auto pit = scope.point_vars.find(std::string(base));
                    if (pit != scope.point_vars.end()) {
                        return expr::ExprValue::length(member == "x" ? pit->second.x : pit->second.y,
                                                       expr::LengthUnit::Px);
                    }
                }
            }
            auto it = scope.params.find(std::string(name));
            if (it != scope.params.end()) {
                return it->second;
            }
            return std::nullopt;
        };

        ctx.is_suppressed_var = [&scope](std::string_view name) -> bool {
            if (const size_t dot = name.find('.'); dot != std::string_view::npos) {
                std::string_view base = name.substr(0, dot);
                if (base == "palette" && scope.palette_failed) {
                    return true;
                }
                if (scope.failed_params.count(std::string(base)) > 0) {
                    return true;
                }
            }
            return scope.failed_params.count(std::string(name)) > 0;
        };

        ctx.lookup_ref = [this, &scope](std::string_view ref) -> std::optional<expr::ExprValue> {
            if (ref == "@project.palette") {
                return expr::ExprValue::palette_ref("@project.palette");
            }
            auto parsed = pkg::parse_at_ref(ref, dep_aliases(*scope.project), {});
            if (!parsed.ok()) return std::nullopt;
            if (parsed.value().kind == pkg::RefKind::Palette) {
                const ir::ProjectIR* p =
                    parsed.value().package_alias.empty()
                        ? scope.project
                        : find_project(parsed.value().package_alias);
                if (!p) return std::nullopt;
                const ir::PaletteIR* pal = p->find_palette(parsed.value().resource_id);
                if (!pal) return std::nullopt;
                if (!parsed.value().member.empty()) {
                    if (auto col = lookup_palette_color(pal, parsed.value().member, scope)) {
                        return expr::ExprValue::color(*col);
                    }
                    return std::nullopt;
                }
                return expr::ExprValue::palette_ref(std::string(ref));
            }
            return std::nullopt;
        };

        return ctx;
    }

    static bool expr_uses_bounds_context(std::string_view text, bool check_artboard) noexcept {
        if (text.find('%') != std::string_view::npos) return true;
        if (text.find("$parent") != std::string_view::npos) return true;
        if (check_artboard && text.find("$artboard") != std::string_view::npos) return true;
        return false;
    }

    static bool prop_uses_bounds_context(const ir::LengthProp& p, bool check_artboard) noexcept {
        if (p.is_literal()) return false;
        return expr_uses_bounds_context(p.as_expr()->text, check_artboard);
    }

    static bool has_semantic_expr_error(const Diagnostics& diags) noexcept {
        for (const auto& d : diags.items()) {
            if (d.code == "E301" || d.code == "E302" || d.code == "E303" || d.code == "E304" ||
                d.code == "E305") {
                return true;
            }
        }
        return false;
    }

    static bool starts_with_var_sigil(std::string_view sv) noexcept {
        size_t i = 0;
        while (i < sv.size() && (sv[i] == ' ' || sv[i] == '\t')) ++i;
        return i < sv.size() && sv[i] == '$';
    }

    bool eval_var_scalar(const ir::VarDeclIR& v, const ir::RawExpr& raw,
                         const expr::ExprContext& hctx, ScopeFrame& scope, bool check_artboard,
                         bool defer_mode) {
        if (v.quoted && raw.text.find("${") != std::string::npos) {
            if (defer_mode && expr_uses_bounds_context(raw.text, check_artboard)) {
                return false;
            }
            auto res = expr::eval_interpolated_string(raw.text, raw.span, hctx);
            if (res.ok()) {
                scope.params[v.name] = expr::ExprValue::string(res.take_value());
                return true;
            }
            if (!defer_mode) {
                scope.failed_params.insert(v.name);
                diags_.append(res.take_diagnostics());
            }
            return false;
        }
        if (v.quoted && raw.text.empty()) {
            scope.params[v.name] = expr::ExprValue::string("");
            return true;
        }
        if (defer_mode && expr_uses_bounds_context(raw.text, check_artboard)) {
            return false;
        }
        auto res = expr::eval_expression(raw.text, raw.span, hctx);
        if (res.ok()) {
            scope.params[v.name] = res.take_value();
            return true;
        }
        if (v.quoted && !has_semantic_expr_error(res.diagnostics()) &&
            !starts_with_var_sigil(raw.text)) {
            scope.params[v.name] = expr::ExprValue::string(raw.text);
            return true;
        }
        if (!defer_mode) {
            scope.failed_params.insert(v.name);
            diags_.append(res.take_diagnostics());
        }
        return false;
    }

    std::vector<const ir::VarDeclIR*> eval_graphic_vars_pre_bounds(
        const std::vector<ir::VarDeclIR>& vars, ScopeFrame& scope, bool check_artboard) {
        std::vector<const ir::VarDeclIR*> deferred;
        for (const auto& v : vars) {
            auto hctx = make_expr_ctx(scope, expr::Axis::Horizontal, false);
            auto vctx = make_expr_ctx(scope, expr::Axis::Vertical, false);
            if (const auto* pt = std::get_if<ir::PointExprIR>(&v.value)) {
                if (prop_uses_bounds_context(pt->x, check_artboard) ||
                    prop_uses_bounds_context(pt->y, check_artboard)) {
                    deferred.push_back(&v);
                    continue;
                }
                std::optional<double> px;
                std::optional<double> py;
                if (pt->x.is_literal()) {
                    px = *pt->x.as_literal();
                } else {
                    auto rx = expr::eval_length_px(pt->x.as_expr()->text, pt->x.span, hctx);
                    if (rx.ok()) px = rx.value();
                }
                if (pt->y.is_literal()) {
                    py = *pt->y.as_literal();
                } else {
                    auto ry = expr::eval_length_px(pt->y.as_expr()->text, pt->y.span, vctx);
                    if (ry.ok()) py = ry.value();
                }
                if (px.has_value() && py.has_value()) {
                    scope.point_vars[v.name] = Vec2{*px, *py};
                } else {
                    deferred.push_back(&v);
                }
            } else if (const auto* raw = std::get_if<ir::RawExpr>(&v.value)) {
                if (!eval_var_scalar(v, *raw, hctx, scope, check_artboard, /*defer_mode=*/true)) {
                    deferred.push_back(&v);
                }
            }
        }
        return deferred;
    }

    void eval_graphic_vars_deferred(const std::vector<const ir::VarDeclIR*>& vars,
                                    ScopeFrame& scope) {
        for (const ir::VarDeclIR* vp : vars) {
            const auto& v = *vp;
            auto hctx = make_expr_ctx(scope, expr::Axis::Horizontal, true);
            auto vctx = make_expr_ctx(scope, expr::Axis::Vertical, true);
            if (const auto* pt = std::get_if<ir::PointExprIR>(&v.value)) {
                const double px = eval_length_prop(pt->x, hctx).value_or(0.0);
                const double py = eval_length_prop(pt->y, vctx).value_or(0.0);
                scope.point_vars[v.name] = Vec2{px, py};
            } else if (const auto* raw = std::get_if<ir::RawExpr>(&v.value)) {
                (void)eval_var_scalar(v, *raw, hctx, scope, /*check_artboard=*/false,
                                      /*defer_mode=*/false);
            }
        }
    }

    std::optional<Vec2> resolve_point_var(const ScopeFrame& scope, const ir::RawExpr& ref) {
        std::string_view key = ref.text;
        if (!key.empty() && key.front() == '$') key.remove_prefix(1);
        auto it = scope.point_vars.find(std::string(key));
        if (it != scope.point_vars.end()) {
            return it->second;
        }
        diags_.add_error("E301", "unknown point variable '" + ref.text + "'", ref.span);
        return std::nullopt;
    }

    void bind_graphic_params(const ir::GraphicIR& graphic,
                             const std::vector<ir::ParamBindingIR>& with_bindings,
                             const std::unordered_map<std::string, std::string>& cli_overrides,
                             const ScopeFrame& caller_scope, ScopeFrame& dst_scope,
                             const ir::ProjectIR& caller_proj, const SourceSpan& call_span) {
        std::unordered_set<std::string_view> declared_names;
        declared_names.reserve(graphic.params.size());
        for (const auto& decl : graphic.params) {
            declared_names.insert(decl.name);
        }

        std::unordered_map<std::string, const ir::ParamBindingIR*> with_map;
        for (const auto& b : with_bindings) {
            if (declared_names.count(b.name) == 0) {
                diags_.add_error("E406",
                                 "unknown parameter '" + b.name + "' for '" +
                                     graphic.canonical_id + "'",
                                 b.span);
                continue;
            }
            with_map[b.name] = &b;
        }

        auto caller_ctx = make_expr_ctx(caller_scope, expr::Axis::Horizontal, true);
        auto dst_ctx = make_expr_ctx(dst_scope, expr::Axis::Horizontal, true);

        for (const auto& decl : graphic.params) {
            std::string raw_text;
            SourceSpan val_span = decl.span;
            bool supplied = false;
            bool from_default = false;
            bool from_cli = false;

            if (auto it = cli_overrides.find(decl.name); it != cli_overrides.end()) {
                raw_text = it->second;
                val_span = SourceSpan{"<cli>", 0, 0, 0};
                supplied = true;
                from_cli = true;
            } else if (auto it = with_map.find(decl.name); it != with_map.end()) {
                raw_text = it->second->value.text;
                val_span = it->second->value.span;
                supplied = true;
            } else if (decl.default_value.has_value()) {
                raw_text = decl.default_value->text;
                val_span = decl.default_value->span;
                supplied = true;
                from_default = true;
            }

            if (!supplied) {
                dst_scope.failed_params.insert(decl.name);
                diags_.add_error("E401", "missing required parameter '" + decl.name + "'",
                                 call_span);
                continue;
            }

            const std::string err_prefix =
                from_cli ? ("CLI --param '" + decl.name + "': ") : std::string{};
            auto append_param_diags = [&](Diagnostics sub) {
                for (const auto& d : sub.items()) {
                    if (from_cli) {
                        diags_.add_error(d.code, err_prefix + d.message, val_span);
                    } else {
                        diags_.add(d);
                    }
                }
            };

            const expr::ExprContext& eval_ctx = from_default ? dst_ctx : caller_ctx;

            switch (decl.type) {
                case ir::ParamType::String: {
                    if (!from_default && raw_text.size() > 1 && raw_text[0] == '$' &&
                        raw_text[1] != '{') {
                        auto res = expr::eval_expression(raw_text, val_span, eval_ctx);
                        if (res.ok() && res.value().is_string()) {
                            dst_scope.params[decl.name] = res.value();
                        } else if (!res.ok()) {
                            dst_scope.failed_params.insert(decl.name);
                            append_param_diags(res.take_diagnostics());
                        } else {
                            dst_scope.failed_params.insert(decl.name);
                            diags_.add_error("E402",
                                             err_prefix + "parameter '" + decl.name +
                                                 "' expects String value",
                                             val_span);
                        }
                    } else if (!from_default && raw_text.find("${") != std::string::npos) {
                        auto res = expr::eval_interpolated_string(raw_text, val_span, eval_ctx);
                        if (res.has_value()) {
                            dst_scope.params[decl.name] = expr::ExprValue::string(res.value());
                        } else {
                            dst_scope.failed_params.insert(decl.name);
                        }
                        append_param_diags(res.take_diagnostics());
                    } else {
                        dst_scope.params[decl.name] = expr::ExprValue::string(raw_text);
                    }
                    break;
                }
                case ir::ParamType::Palette: {
                    std::string pal_ref = raw_text;
                    if (!from_default && pal_ref.starts_with("$")) {
                        auto res = expr::eval_expression(pal_ref, val_span, eval_ctx);
                        if (res.ok() && res.value().is_palette_ref()) {
                            pal_ref = res.value().as_palette_ref().ref;
                        } else {
                            dst_scope.failed_params.insert(decl.name);
                            if (decl.name == "palette") dst_scope.palette_failed = true;
                            if (!res.ok()) append_param_diags(res.take_diagnostics());
                            else {
                                diags_.add_error("E402",
                                                 err_prefix + "parameter '" + decl.name +
                                                     "' expects Palette value",
                                                 val_span);
                            }
                            break;
                        }
                    }
                    const ir::PaletteIR* pal = resolve_palette_ref(caller_proj, pal_ref, val_span);
                    if (pal) {
                        dst_scope.params[decl.name] = expr::ExprValue::palette_ref(pal_ref);
                        if (decl.name == "palette") {
                            dst_scope.active_palette = pal;
                            dst_scope.palette_failed = false;
                        }
                    } else {
                        dst_scope.failed_params.insert(decl.name);
                        if (decl.name == "palette") dst_scope.palette_failed = true;
                    }
                    break;
                }
                case ir::ParamType::Length: {
                    auto res = expr::eval_expression(raw_text, val_span, eval_ctx);
                    if (res.ok() && (res.value().is_length() || res.value().is_number())) {
                        if (res.value().is_number()) {
                            dst_scope.params[decl.name] = expr::ExprValue::length(
                                res.value().as_number(), expr::LengthUnit::Px);
                        } else {
                            dst_scope.params[decl.name] = res.value();
                        }
                    } else {
                        dst_scope.failed_params.insert(decl.name);
                        if (!res.ok()) append_param_diags(res.take_diagnostics());
                        diags_.add_error("E402",
                                         err_prefix + "parameter '" + decl.name +
                                             "' expects Length value",
                                         val_span);
                    }
                    break;
                }
                case ir::ParamType::Number: {
                    auto res = expr::eval_expression(raw_text, val_span, eval_ctx);
                    if (res.ok() && res.value().is_number()) {
                        dst_scope.params[decl.name] = res.value();
                    } else {
                        dst_scope.failed_params.insert(decl.name);
                        if (!res.ok()) append_param_diags(res.take_diagnostics());
                        diags_.add_error("E402",
                                         err_prefix + "parameter '" + decl.name +
                                             "' expects Number value",
                                         val_span);
                    }
                    break;
                }
                case ir::ParamType::Color: {
                    auto res = expr::eval_color(raw_text, val_span, eval_ctx);
                    if (res.ok()) {
                        dst_scope.params[decl.name] = expr::ExprValue::color(res.value());
                    } else {
                        dst_scope.failed_params.insert(decl.name);
                        append_param_diags(res.take_diagnostics());
                    }
                    break;
                }
                case ir::ParamType::Bool: {
                    auto res = expr::eval_expression(raw_text, val_span, eval_ctx);
                    if (res.ok() && res.value().is_bool()) {
                        dst_scope.params[decl.name] = res.value();
                    } else {
                        dst_scope.failed_params.insert(decl.name);
                        if (!res.ok()) append_param_diags(res.take_diagnostics());
                        diags_.add_error("E402",
                                         err_prefix + "parameter '" + decl.name +
                                             "' expects Bool value",
                                         val_span);
                    }
                    break;
                }
                case ir::ParamType::Font:
                case ir::ParamType::Style:
                case ir::ParamType::Brush: {
                    if (!from_default && raw_text.starts_with("$")) {
                        auto res = expr::eval_expression(raw_text, val_span, eval_ctx);
                        if (res.ok() && res.value().is_string()) {
                            dst_scope.params[decl.name] = res.value();
                        } else {
                            dst_scope.failed_params.insert(decl.name);
                            if (!res.ok()) append_param_diags(res.take_diagnostics());
                            else {
                                diags_.add_error("E402",
                                                 err_prefix + "parameter '" + decl.name +
                                                     "' expects resource ref string",
                                                 val_span);
                            }
                        }
                    } else {
                        dst_scope.params[decl.name] = expr::ExprValue::string(raw_text);
                    }
                    break;
                }
            }
        }
    }

    std::optional<double> eval_length_prop(const ir::LengthProp& prop,
                                           const expr::ExprContext& ctx) {
        if (prop.is_literal()) return *prop.as_literal();
        auto res = expr::eval_length_px(prop.as_expr()->text, prop.span, ctx);
        if (!res.ok()) {
            diags_.append(res.take_diagnostics());
            return std::nullopt;
        }
        return res.value();
    }

    std::optional<double> eval_number_prop(const ir::NumberProp& prop,
                                           const expr::ExprContext& ctx) {
        if (prop.is_literal()) return *prop.as_literal();
        auto res = expr::eval_expression(prop.as_expr()->text, prop.span, ctx);
        if (!res.ok() || !res.value().is_number()) {
            if (!res.ok()) diags_.append(res.take_diagnostics());
            else diags_.add_error("E302", "expected numeric value", prop.span);
            return std::nullopt;
        }
        return res.value().as_number();
    }

    std::optional<double> eval_angle_prop(const ir::AngleProp& prop, const expr::ExprContext& ctx) {
        if (prop.is_literal()) return *prop.as_literal();
        auto res = expr::eval_angle_deg(prop.as_expr()->text, prop.span, ctx);
        if (!res.ok()) {
            diags_.append(res.take_diagnostics());
            return std::nullopt;
        }
        return res.value();
    }

    std::optional<EvaluatedColor> eval_color_prop(const ir::ColorProp& prop,
                                                  const expr::ExprContext& ctx) {
        if (prop.is_literal()) {
            if (auto c = expr::parse_hex_color(*prop.as_literal())) return *c;
            diags_.add_error("E302", "invalid color literal '" + *prop.as_literal() + "'",
                             prop.span);
            return std::nullopt;
        }
        auto res = expr::eval_color(prop.as_expr()->text, prop.span, ctx);
        if (!res.ok()) {
            diags_.append(res.take_diagnostics());
            return std::nullopt;
        }
        return res.value();
    }

    std::string eval_string_prop_impl(const ir::StringProp& prop, const expr::ExprContext& ctx,
                                      bool strip_length_unit, bool* out_had_error) {
        if (out_had_error) *out_had_error = false;
        if (prop.is_literal()) return *prop.as_literal();
        const std::string& raw = prop.as_expr()->text;
        if (raw.find("${") == std::string::npos && raw.size() >= 2 && raw[0] == '$') {
            auto res = expr::eval_expression(raw, prop.span, ctx);
            if (!res.ok()) {
                if (out_had_error) *out_had_error = true;
                diags_.append(res.take_diagnostics());
                return {};
            }
            if (res.value().is_string()) {
                return res.value().as_string();
            }
            // Format non-string scalar variables (e.g. $i, $count) via interpolation.
            auto fmt = expr::eval_interpolated_string("${" + raw + "}", prop.span, ctx,
                                                      strip_length_unit);
            diags_.append(fmt.take_diagnostics());
            if (!fmt.ok() && out_had_error) *out_had_error = true;
            return fmt.has_value() ? fmt.value() : std::string{};
        }
        auto res = expr::eval_interpolated_string(raw, prop.span, ctx, strip_length_unit);
        if (!res.ok() && out_had_error) *out_had_error = true;
        diags_.append(res.take_diagnostics());
        return res.has_value() ? res.value() : std::string{};
    }

    std::string eval_string_prop(const ir::StringProp& prop, const expr::ExprContext& ctx,
                                 bool* out_had_error = nullptr) {
        return eval_string_prop_impl(prop, ctx, /*strip_length_unit=*/false, out_had_error);
    }

    std::string eval_path_string_prop(const ir::StringProp& prop, const expr::ExprContext& ctx,
                                      bool* out_had_error = nullptr) {
        return eval_string_prop_impl(prop, ctx, /*strip_length_unit=*/true, out_had_error);
    }

    const ir::TrackIR* find_track(const ScopeFrame& scope, std::string_view node_id,
                                  std::string_view prop_name) const noexcept {
        if (node_id.empty() || scope.tracks.empty()) return nullptr;
        if (!scope.track_prefix.empty()) {
            std::string qkey;
            qkey.reserve(scope.track_prefix.size() + 1 + node_id.size() + 1 + prop_name.size());
            qkey.append(scope.track_prefix);
            qkey.push_back('.');
            qkey.append(node_id);
            qkey.push_back('.');
            qkey.append(prop_name);
            if (auto it = scope.tracks.find(qkey); it != scope.tracks.end()) {
                return it->second;
            }
        }
        std::string key;
        key.reserve(node_id.size() + 1 + prop_name.size());
        key.append(node_id);
        key.push_back('.');
        key.append(prop_name);
        auto it = scope.tracks.find(key);
        return it == scope.tracks.end() ? nullptr : it->second;
    }

    static bool track_uses_base(const ir::TrackIR& track) noexcept {
        for (const auto& kf : track.keyframes) {
            if (kf.value.text.find("$base") != std::string::npos) return true;
        }
        return false;
    }

    static expr::ExprContext with_base_var(const expr::ExprContext& base_ctx,
                                           std::optional<expr::ExprValue> base_val) {
        if (!base_val.has_value()) return base_ctx;
        expr::ExprContext ctx = base_ctx;
        auto prev_lookup = base_ctx.lookup_var;
        expr::ExprValue val = std::move(*base_val);
        ctx.lookup_var = [prev = std::move(prev_lookup),
                          val = std::move(val)](std::string_view name)
            -> std::optional<expr::ExprValue> {
            if (name == "base") return val;
            return prev ? prev(name) : std::nullopt;
        };
        return ctx;
    }

    std::optional<double> eval_track_length(const ir::TrackIR& track, double sampled_time,
                                            const expr::ExprContext& ctx,
                                            std::optional<double> base_px = std::nullopt) {
        const KeyframeSample s = find_keyframe_sample(track, sampled_time);
        if (!s.a || !s.b) return std::nullopt;
        const expr::ExprContext tctx =
            base_px ? with_base_var(ctx, expr::ExprValue::length(*base_px, expr::LengthUnit::Px))
                    : ctx;
        auto ra = expr::eval_length_px(s.a->value.text, s.a->span, tctx);
        if (!ra.ok()) {
            diags_.append(ra.take_diagnostics());
            return std::nullopt;
        }
        if (s.a == s.b || s.eased_t == 0.0) return ra.value();
        auto rb = expr::eval_length_px(s.b->value.text, s.b->span, tctx);
        if (!rb.ok()) {
            diags_.append(rb.take_diagnostics());
            return std::nullopt;
        }
        return ra.value() + (rb.value() - ra.value()) * s.eased_t;
    }

    // Returns {is_px, value}: bare Number is multiplier (is_px=false); Length/em is px (is_px=true).
    std::optional<std::pair<bool, double>> eval_line_height_val(const ir::NumberProp& prop,
                                                                const expr::ExprContext& lh_ctx) {
        if (prop.is_literal()) return std::pair<bool, double>{false, *prop.as_literal()};
        auto res = expr::eval_expression(prop.as_expr()->text, prop.span, lh_ctx);
        if (!res.ok()) {
            diags_.append(res.take_diagnostics());
            return std::nullopt;
        }
        const auto& v = res.value();
        if (v.is_number()) return std::pair<bool, double>{false, v.as_number()};
        if (v.is_length()) {
            if (v.as_length().unit == expr::LengthUnit::Percent) {
                diags_.add_error("E305", "percentage unit '%' is not allowed in 'line_height'",
                                 prop.span);
                return std::nullopt;
            }
            return std::pair<bool, double>{true, expr::resolve_length_to_px(v.as_length(), lh_ctx)};
        }
        diags_.add_error("E302", "'line_height' expects a Number multiplier or Length/em value",
                         prop.span);
        return std::nullopt;
    }

    std::optional<double>
    eval_track_line_height(const ir::TrackIR& track, double sampled_time,
                           const expr::ExprContext& lh_ctx, double native_advance_px,
                           std::optional<std::pair<bool, double>> base_val) {
        const KeyframeSample s = find_keyframe_sample(track, sampled_time);
        if (!s.a || !s.b) return std::nullopt;
        expr::ExprContext tctx = lh_ctx;
        if (base_val.has_value()) {
            tctx = base_val->first
                       ? with_base_var(lh_ctx,
                                       expr::ExprValue::length(base_val->second, expr::LengthUnit::Px))
                       : with_base_var(lh_ctx, expr::ExprValue::number(base_val->second));
        }
        auto eval_kf_px = [&](const ir::KeyframeIR& kf) -> std::optional<double> {
            auto r = expr::eval_expression(kf.value.text, kf.span, tctx);
            if (!r.ok()) {
                diags_.append(r.take_diagnostics());
                return std::nullopt;
            }
            const auto& v = r.value();
            if (v.is_number()) return v.as_number() * native_advance_px;
            if (v.is_length()) {
                if (v.as_length().unit == expr::LengthUnit::Percent) {
                    diags_.add_error("E305", "percentage unit '%' is not allowed in 'line_height'",
                                     kf.span);
                    return std::nullopt;
                }
                return expr::resolve_length_to_px(v.as_length(), tctx);
            }
            diags_.add_error("E302",
                             "'line_height' keyframe expects a Number multiplier or Length/em value",
                             kf.span);
            return std::nullopt;
        };
        auto ra = eval_kf_px(*s.a);
        if (!ra.has_value()) return std::nullopt;
        if (s.a == s.b || s.eased_t == 0.0) return *ra;
        auto rb = eval_kf_px(*s.b);
        if (!rb.has_value()) return std::nullopt;
        return *ra + (*rb - *ra) * s.eased_t;
    }

    double compute_text_box_offset_y(const fs::path& font_path, double size_px,
                                     const TextFontMetrics& fm, const TextBounds& tb,
                                     ir::TextBoxMode mode) {
        if (mode == ir::TextBoxMode::Ascent) return 0.0;
        if (mode == ir::TextBoxMode::Tight) return -tb.y;

        // TextBoxMode::Cap (default): shift text up by (ascent - capHeight).
        if (!font_path.empty()) {
            const std::string key = font_path.string();
            auto it = sfnt_metrics_cache_.find(key);
            if (it == sfnt_metrics_cache_.end()) {
                it = sfnt_metrics_cache_
                         .emplace(key, fonts::read_sfnt_vertical_metrics(font_path))
                         .first;
            }
            if (it->second.has_value() && it->second->units_per_em > 0) {
                const auto& m = *it->second;
                const double ascent_px =
                    (fm.ascent > 1e-6)
                        ? fm.ascent
                        : (static_cast<double>(m.hhea_ascent) /
                           static_cast<double>(m.units_per_em) * size_px);
                const double cap_px =
                    (m.cap_height / static_cast<double>(m.units_per_em)) * size_px;
                return -(ascent_px - cap_px);
            }
        }
        const double ascent_px = (fm.ascent > 1e-6) ? fm.ascent : (size_px * 0.8);
        return -(ascent_px - ascent_px * 0.72);
    }

    void audit_anchor_list_for_shadowing(const std::vector<ir::AnchorDeclIR>& anchors) {
        for (const auto& a : anchors) {
            if (auto builtin = match_shadowed_builtin_anchor(a.name)) {
                std::string msg =
                    "custom anchor '" + a.name + "' differs from built-in anchor '" +
                    std::string(*builtin) + "' only by '_' vs '-' (rename it or use '" +
                    std::string(*builtin) + "' to override intentionally)";
                if (options_.strict) {
                    diags_.add_error("E416", std::move(msg), a.span);
                } else {
                    diags_.add_warning("W416", std::move(msg), a.span);
                }
            }
        }
    }

    void audit_node_anchors_for_shadowing(const ir::NodeIR& node) {
        audit_anchor_list_for_shadowing(node.anchors);
        if (node.clip_node) audit_node_anchors_for_shadowing(*node.clip_node);
        if (node.mask && node.mask->node) audit_node_anchors_for_shadowing(*node.mask->node);
        if (const auto* g = std::get_if<ir::GroupIR>(&node.payload)) {
            for (const auto& ch : g->children) audit_node_anchors_for_shadowing(ch);
        } else if (const auto* sl = std::get_if<ir::SlotIR>(&node.payload)) {
            for (const auto& fn : sl->fallback) audit_node_anchors_for_shadowing(fn);
        } else if (const auto* pat = std::get_if<ir::PatternIR>(&node.payload)) {
            if (pat->template_node) audit_node_anchors_for_shadowing(*pat->template_node);
        } else if (const auto* u = std::get_if<ir::UseIR>(&node.payload)) {
            for (const auto& sb : u->slots) {
                for (const auto& sn : sb.nodes) audit_node_anchors_for_shadowing(sn);
            }
        }
    }

    void audit_graphic_ergonomics(const ir::GraphicIR& graphic, const ir::ProjectIR& owner_proj) {
        if (&owner_proj != &root_project_) return;
        if (!audited_graphics_.insert(&graphic).second) return;

        // W415/E415: unused declared parameters.
        if (!graphic.params.empty()) {
            const auto referenced = collect_graphic_param_refs(graphic);
            for (const auto& decl : graphic.params) {
                if (referenced.count(decl.name) == 0) {
                    std::string msg = "parameter '" + decl.name + "' is declared in '" +
                                      graphic.canonical_id + "' but never referenced";
                    if (options_.strict) {
                        diags_.add_error("E415", std::move(msg), decl.span);
                    } else {
                        diags_.add_warning("W415", std::move(msg), decl.span);
                    }
                }
            }
        }

        // W416/E416: custom anchor names differing from built-ins solely by '_' vs '-'.
        audit_anchor_list_for_shadowing(graphic.anchors);
        for (const auto& sb : graphic.slots) {
            for (const auto& sn : sb.nodes) audit_node_anchors_for_shadowing(sn);
        }
        for (const auto& n : graphic.nodes) audit_node_anchors_for_shadowing(n);
    }

    std::optional<double> eval_track_number(const ir::TrackIR& track, double sampled_time,
                                            const expr::ExprContext& ctx,
                                            std::optional<double> base_num = std::nullopt) {
        const KeyframeSample s = find_keyframe_sample(track, sampled_time);
        if (!s.a || !s.b) return std::nullopt;
        const expr::ExprContext tctx =
            base_num ? with_base_var(ctx, expr::ExprValue::number(*base_num)) : ctx;
        auto ra = expr::eval_expression(s.a->value.text, s.a->span, tctx);
        if (!ra.ok() || !ra.value().is_number()) {
            if (!ra.ok()) diags_.append(ra.take_diagnostics());
            return std::nullopt;
        }
        if (s.a == s.b || s.eased_t == 0.0) return ra.value().as_number();
        auto rb = expr::eval_expression(s.b->value.text, s.b->span, tctx);
        if (!rb.ok() || !rb.value().is_number()) {
            if (!rb.ok()) diags_.append(rb.take_diagnostics());
            return std::nullopt;
        }
        return ra.value().as_number() +
               (rb.value().as_number() - ra.value().as_number()) * s.eased_t;
    }

    std::optional<double> eval_track_angle(const ir::TrackIR& track, double sampled_time,
                                           const expr::ExprContext& ctx,
                                           std::optional<double> base_deg = std::nullopt) {
        const KeyframeSample s = find_keyframe_sample(track, sampled_time);
        if (!s.a || !s.b) return std::nullopt;
        const expr::ExprContext tctx =
            base_deg ? with_base_var(ctx, expr::ExprValue::angle(*base_deg)) : ctx;
        auto ra = expr::eval_angle_deg(s.a->value.text, s.a->span, tctx);
        if (!ra.ok()) {
            diags_.append(ra.take_diagnostics());
            return std::nullopt;
        }
        if (s.a == s.b || s.eased_t == 0.0) return ra.value();
        auto rb = expr::eval_angle_deg(s.b->value.text, s.b->span, tctx);
        if (!rb.ok()) {
            diags_.append(rb.take_diagnostics());
            return std::nullopt;
        }
        return ra.value() + (rb.value() - ra.value()) * s.eased_t;
    }

    std::optional<EvaluatedColor> eval_track_color(
        const ir::TrackIR& track, double sampled_time, const expr::ExprContext& ctx,
        std::optional<EvaluatedColor> base_col = std::nullopt) {
        const KeyframeSample s = find_keyframe_sample(track, sampled_time);
        if (!s.a || !s.b) return std::nullopt;
        const expr::ExprContext tctx =
            base_col ? with_base_var(ctx, expr::ExprValue::color(*base_col)) : ctx;
        auto ra = expr::eval_color(s.a->value.text, s.a->span, tctx);
        if (!ra.ok()) {
            diags_.append(ra.take_diagnostics());
            return std::nullopt;
        }
        if (s.a == s.b || s.eased_t == 0.0) return ra.value();
        auto rb = expr::eval_color(s.b->value.text, s.b->span, tctx);
        if (!rb.ok()) {
            diags_.append(rb.take_diagnostics());
            return std::nullopt;
        }
        auto lerp_u8 = [&](uint8_t c0, uint8_t c1) -> uint8_t {
            const double v =
                static_cast<double>(c0) + (static_cast<double>(c1) - static_cast<double>(c0)) * s.eased_t;
            return static_cast<uint8_t>(std::clamp(std::lround(v), 0L, 255L));
        };
        return EvaluatedColor{
            lerp_u8(ra.value().r, rb.value().r),
            lerp_u8(ra.value().g, rb.value().g),
            lerp_u8(ra.value().b, rb.value().b),
            lerp_u8(ra.value().a, rb.value().a),
        };
    }

    std::optional<double> eval_ratio_01_expr(std::string_view text, const SourceSpan& span,
                                             const expr::ExprContext& ctx) {
        auto res = expr::eval_expression(text, span, ctx);
        if (!res.ok()) {
            diags_.append(res.take_diagnostics());
            return std::nullopt;
        }
        double val = 0.0;
        if (res.value().is_number()) {
            val = res.value().as_number();
        } else if (res.value().is_length() &&
                   res.value().as_length().unit == expr::LengthUnit::Percent) {
            val = res.value().as_length().amount / 100.0;
        } else {
            diags_.add_error("E221",
                             "gradient stop offset expects a number in [0, 1] or percentage [0%, 100%]",
                             span);
            return std::nullopt;
        }
        if (val < -1e-6 || val > 1.0 + 1e-6) {
            diags_.add_error("E221", "gradient stop offset must be in [0, 1] (or 0%..100%)", span);
            return std::nullopt;
        }
        return std::clamp(val, 0.0, 1.0);
    }

    std::optional<double> eval_stop_offset_prop(const ir::NumberProp& prop,
                                                const expr::ExprContext& ctx) {
        if (prop.is_literal()) {
            const double val = *prop.as_literal();
            if (val < -1e-6 || val > 1.0 + 1e-6) {
                diags_.add_error("E221", "gradient stop offset must be in [0, 1] (or 0%..100%)",
                                 prop.span);
                return std::nullopt;
            }
            return std::clamp(val, 0.0, 1.0);
        }
        return eval_ratio_01_expr(prop.as_expr()->text, prop.span, ctx);
    }

    std::optional<double> eval_track_ratio_01(const ir::TrackIR& track, double sampled_time,
                                              const expr::ExprContext& ctx,
                                              std::optional<double> base_ratio = std::nullopt) {
        const KeyframeSample s = find_keyframe_sample(track, sampled_time);
        if (!s.a || !s.b) return std::nullopt;
        const expr::ExprContext tctx =
            base_ratio ? with_base_var(ctx, expr::ExprValue::number(*base_ratio)) : ctx;
        auto ra = eval_ratio_01_expr(s.a->value.text, s.a->span, tctx);
        if (!ra) return std::nullopt;
        if (s.a == s.b || s.eased_t == 0.0) return *ra;
        auto rb = eval_ratio_01_expr(s.b->value.text, s.b->span, tctx);
        if (!rb) return std::nullopt;
        return std::clamp(*ra + (*rb - *ra) * s.eased_t, 0.0, 1.0);
    }

    std::vector<EvaluatedColorStop> eval_gradient_stops(
        const std::vector<ir::GradientStopIR>& stops, const ScopeFrame& scope,
        std::string_view node_id, std::string_view track_prefix, const expr::ExprContext& hctx) {
        std::vector<EvaluatedColorStop> out;
        out.reserve(stops.size());
        double prev_off = -1.0;
        for (size_t i = 0; i < stops.size(); ++i) {
            const auto& st = stops[i];
            double off = 0.0;
            const std::string off_prop =
                track_prefix.empty() ? std::string{}
                                     : (std::string(track_prefix) + ".stops[" + std::to_string(i) +
                                        "].offset");
            if (const auto* tr = off_prop.empty() ? nullptr : find_track(scope, node_id, off_prop)) {
                std::optional<double> base_off;
                if (track_uses_base(*tr)) base_off = eval_stop_offset_prop(st.offset, hctx);
                off = eval_track_ratio_01(*tr, scope.sampled_time_sec, hctx, base_off).value_or(0.0);
            } else {
                off = eval_stop_offset_prop(st.offset, hctx).value_or(0.0);
            }
            if (off + 1e-9 < prev_off) {
                diags_.add_error("E221",
                                 "gradient stop offsets must be monotonically non-decreasing",
                                 st.span);
            }
            prev_off = off;

            EvaluatedColor col{};
            const std::string col_prop =
                track_prefix.empty() ? std::string{}
                                     : (std::string(track_prefix) + ".stops[" + std::to_string(i) +
                                        "].color");
            if (const auto* tr = col_prop.empty() ? nullptr : find_track(scope, node_id, col_prop)) {
                std::optional<EvaluatedColor> base_col;
                if (track_uses_base(*tr)) base_col = eval_color_prop(st.color, hctx);
                if (auto c = eval_track_color(*tr, scope.sampled_time_sec, hctx, base_col)) col = *c;
            } else {
                if (auto c = eval_color_prop(st.color, hctx)) col = *c;
            }
            out.push_back(EvaluatedColorStop{off, col});
        }
        return out;
    }

    bool resolve_and_probe_image(const ScopeFrame& scope, std::string_view src_text,
                                 const SourceSpan& span, fs::path& out_path, ImageSize& out_size) {
        if (src_text.empty()) {
            diags_.add_error("E315", "image 'src' cannot be empty", span);
            return false;
        }
        if (src_text.starts_with("@")) {
            auto parsed = pkg::parse_at_ref(src_text, dep_aliases(*scope.project), span);
            if (!parsed.ok()) {
                diags_.append(parsed.take_diagnostics());
                return false;
            }
            if (parsed.value().kind != pkg::RefKind::Asset) {
                diags_.add_error("E315",
                                 "image reference '" + std::string(src_text) +
                                     "' must use '@assets/...' or '@<dep>/assets/...'",
                                 span);
                return false;
            }
            const ir::ProjectIR* target_proj =
                parsed.value().package_alias.empty()
                    ? scope.project
                    : find_project(parsed.value().package_alias);
            if (!target_proj) {
                diags_.add_error("E320", "unknown package '" + parsed.value().package_alias + "'",
                                 span);
                return false;
            }
            auto resolved = pkg::resolve_contained_path(
                target_proj->root_dir / target_proj->manifest.paths.assets,
                parsed.value().resource_id, target_proj->root_dir, span);
            if (!resolved.ok()) {
                diags_.append(resolved.take_diagnostics());
                return false;
            }
            out_path = resolved.take_value();
        } else if (src_text.starts_with("./") || src_text.starts_with("../")) {
            const fs::path base =
                scope.source_dir.empty() ? scope.project->root_dir : scope.source_dir;
            auto resolved = pkg::resolve_contained_path(base, src_text, scope.project->root_dir,
                                                        span);
            if (!resolved.ok()) {
                diags_.append(resolved.take_diagnostics());
                return false;
            }
            out_path = resolved.take_value();
        } else {
            auto resolved = pkg::resolve_contained_path(scope.project->root_dir, src_text,
                                                        scope.project->root_dir, span);
            if (!resolved.ok()) {
                diags_.append(resolved.take_diagnostics());
                return false;
            }
            out_path = resolved.take_value();
        }

        std::error_code ec;
        if (!fs::exists(out_path, ec) || !fs::is_regular_file(out_path, ec)) {
            diags_.add_error("E315", "image file not found: '" + out_path.string() + "'", span);
            return false;
        }

        std::string ext = out_path.extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (ext != ".png" && ext != ".jpg" && ext != ".jpeg" && ext != ".svg") {
            diags_.add_error("E315",
                             "unsupported image format '" + ext +
                                 "' (expected .png, .jpg, .jpeg, or .svg)",
                             span);
            return false;
        }

        auto probed = prober_->probe(out_path);
        if (!probed.has_value() || probed->width <= 0.0 || probed->height <= 0.0) {
            diags_.add_error("E315",
                             "failed to read intrinsic dimensions of image '" + out_path.string() +
                                 "'",
                             span);
            return false;
        }
        out_size = *probed;
        return true;
    }

    double eval_align_ratio(const std::optional<ir::LengthProp>& prop, const ScopeFrame& scope,
                            expr::Axis axis, double default_val) {
        if (!prop.has_value()) return default_val;
        ScopeFrame unit_scope = scope;
        unit_scope.ref_w = 1.0;
        unit_scope.ref_h = 1.0;
        auto ctx = make_expr_ctx(unit_scope, axis, true);
        return std::clamp(eval_length_prop(*prop, ctx).value_or(default_val), 0.0, 1.0);
    }

    std::optional<EvaluatedPaint> eval_paint(const ir::PaintIR& paint,
                                             const WorldBounds& local_bounds,
                                             const ScopeFrame& scope, std::string_view node_id,
                                             std::string_view track_prefix) {
        ScopeFrame pscope = scope;
        pscope.ref_w = local_bounds.w;
        pscope.ref_h = local_bounds.h;
        auto hctx = make_expr_ctx(pscope, expr::Axis::Horizontal, true);
        auto vctx = make_expr_ctx(pscope, expr::Axis::Vertical, true);
        auto dctx = make_expr_ctx(pscope, expr::Axis::Diagonal, true);

        auto track_for = [&](std::string_view suffix) -> const ir::TrackIR* {
            if (node_id.empty() || track_prefix.empty()) return nullptr;
            std::string full(track_prefix);
            full.push_back('.');
            full.append(suffix);
            return find_track(scope, node_id, full);
        };

        auto eval_len_opt_tr = [&](const ir::TrackIR* tr,
                                   const std::optional<ir::LengthProp>& prop, double def_val,
                                   const expr::ExprContext& ctx) -> double {
            if (tr) {
                std::optional<double> base_v;
                if (track_uses_base(*tr)) {
                    base_v = prop ? eval_length_prop(*prop, ctx).value_or(def_val) : def_val;
                }
                return eval_track_length(*tr, scope.sampled_time_sec, ctx, base_v).value_or(def_val);
            }
            return prop ? eval_length_prop(*prop, ctx).value_or(def_val) : def_val;
        };
        auto eval_ang_opt_tr = [&](const ir::TrackIR* tr, const std::optional<ir::AngleProp>& prop,
                                   double def_val, const expr::ExprContext& ctx) -> double {
            if (tr) {
                std::optional<double> base_v;
                if (track_uses_base(*tr)) {
                    base_v = prop ? eval_angle_prop(*prop, ctx).value_or(def_val) : def_val;
                }
                return eval_track_angle(*tr, scope.sampled_time_sec, ctx, base_v).value_or(def_val);
            }
            return prop ? eval_angle_prop(*prop, ctx).value_or(def_val) : def_val;
        };
        auto eval_num_opt_tr = [&](const ir::TrackIR* tr,
                                   const std::optional<ir::NumberProp>& prop, double def_val,
                                   const expr::ExprContext& ctx) -> double {
            if (tr) {
                std::optional<double> base_v;
                if (track_uses_base(*tr)) {
                    base_v = prop ? eval_number_prop(*prop, ctx).value_or(def_val) : def_val;
                }
                return eval_track_number(*tr, scope.sampled_time_sec, ctx, base_v).value_or(def_val);
            }
            return prop ? eval_number_prop(*prop, ctx).value_or(def_val) : def_val;
        };

        if (const auto* solid = std::get_if<ir::ColorProp>(&paint.value)) {
            if (auto c = eval_color_prop(*solid, hctx)) {
                return EvaluatedPaint{*c};
            }
            return std::nullopt;
        }

        if (const auto* lg = std::get_if<ir::LinearGradientIR>(&paint.value)) {
            EvaluatedLinearGradient out;
            out.spread = lg->spread;
            out.stops = eval_gradient_stops(lg->stops, scope, node_id, track_prefix, hctx);

            const auto* tr_fx = track_for("from.x");
            const auto* tr_fy = track_for("from.y");
            const auto* tr_tx = track_for("to.x");
            const auto* tr_ty = track_for("to.y");
            const bool use_from_to =
                (lg->from_x && lg->from_y && lg->to_x && lg->to_y) || tr_fx || tr_fy || tr_tx ||
                tr_ty;

            if (use_from_to) {
                const double x1 = eval_len_opt_tr(tr_fx, lg->from_x, 0.0, hctx);
                const double y1 = eval_len_opt_tr(tr_fy, lg->from_y, 0.0, vctx);
                const double x2 = eval_len_opt_tr(tr_tx, lg->to_x, local_bounds.w, hctx);
                const double y2 = eval_len_opt_tr(tr_ty, lg->to_y, 0.0, vctx);
                out.x1 = local_bounds.x + x1;
                out.y1 = local_bounds.y + y1;
                out.x2 = local_bounds.x + x2;
                out.y2 = local_bounds.y + y2;
            } else {
                const double angle_deg = eval_ang_opt_tr(track_for("angle"), lg->angle, 0.0, hctx);
                const double rad = angle_deg * std::numbers::pi / 180.0;
                const double dx = std::cos(rad);
                const double dy = std::sin(rad);
                const double cx = local_bounds.x + local_bounds.w * 0.5;
                const double cy = local_bounds.y + local_bounds.h * 0.5;
                const double half_len =
                    0.5 * (std::fabs(dx) * local_bounds.w + std::fabs(dy) * local_bounds.h);
                out.x1 = cx - dx * half_len;
                out.y1 = cy - dy * half_len;
                out.x2 = cx + dx * half_len;
                out.y2 = cy + dy * half_len;
            }
            return EvaluatedPaint{std::move(out)};
        }

        if (const auto* rg = std::get_if<ir::RadialGradientIR>(&paint.value)) {
            EvaluatedRadialGradient out;
            out.spread = rg->spread;
            out.stops = eval_gradient_stops(rg->stops, scope, node_id, track_prefix, hctx);

            const double def_cx = local_bounds.w * 0.5;
            const double def_cy = local_bounds.h * 0.5;
            const double def_r = 0.5 * std::hypot(local_bounds.w, local_bounds.h) / std::sqrt(2.0);

            const double cx = eval_len_opt_tr(track_for("center.x"), rg->cx, def_cx, hctx);
            const double cy = eval_len_opt_tr(track_for("center.y"), rg->cy, def_cy, vctx);
            const double fx = eval_len_opt_tr(track_for("focal.x"), rg->fx, cx, hctx);
            const double fy = eval_len_opt_tr(track_for("focal.y"), rg->fy, cy, vctx);
            const double fr = eval_len_opt_tr(track_for("fr"), rg->fr, 0.0, dctx);
            const double angle = eval_ang_opt_tr(track_for("angle"), rg->angle, 0.0, hctx);

            out.cx = local_bounds.x + cx;
            out.cy = local_bounds.y + cy;
            out.angle_deg = angle;
            out.fx = local_bounds.x + fx;
            out.fy = local_bounds.y + fy;
            out.fr = std::max(0.0, fr);

            if (rg->rx.has_value() || rg->ry.has_value()) {
                out.elliptical = true;
                out.rx = std::max(0.0, eval_len_opt_tr(track_for("rx"), rg->rx, def_cx, hctx));
                out.ry = std::max(0.0, eval_len_opt_tr(track_for("ry"), rg->ry, def_cy, vctx));
                out.r = std::max(out.rx, out.ry);
            } else {
                const double r = eval_len_opt_tr(track_for("r"), rg->r, def_r, dctx);
                out.r = std::max(0.0, r);
            }
            return EvaluatedPaint{std::move(out)};
        }

        if (const auto* cg = std::get_if<ir::ConicGradientIR>(&paint.value)) {
            EvaluatedConicGradient out;
            out.stops = eval_gradient_stops(cg->stops, scope, node_id, track_prefix, hctx);
            const double def_cx = local_bounds.w * 0.5;
            const double def_cy = local_bounds.h * 0.5;

            const double cx = eval_len_opt_tr(track_for("center.x"), cg->cx, def_cx, hctx);
            const double cy = eval_len_opt_tr(track_for("center.y"), cg->cy, def_cy, vctx);
            const double angle = eval_ang_opt_tr(track_for("angle"), cg->angle, 0.0, hctx);

            out.cx = local_bounds.x + cx;
            out.cy = local_bounds.y + cy;
            out.angle_deg = angle;
            return EvaluatedPaint{std::move(out)};
        }

        if (const auto* fg = std::get_if<ir::FreeformGradientIR>(&paint.value)) {
            EvaluatedFreeformGradient out;
            if (fg->power) {
                out.power = eval_number_prop(*fg->power, hctx).value_or(2.0);
                if (out.power <= 0.0) {
                    diags_.add_error("E221", "freeform gradient 'power' must be positive",
                                     fg->power->span);
                    out.power = 2.0;
                }
            }
            if (fg->background) {
                out.background = eval_color_prop(*fg->background, hctx);
            }
            out.points.reserve(fg->points.size());
            for (size_t i = 0; i < fg->points.size(); ++i) {
                const auto& pt = fg->points[i];
                const std::string pbase = "points[" + std::to_string(i) + "].";
                double px = 0.0;
                if (const auto* tr = track_for(pbase + "x")) {
                    std::optional<double> bv;
                    if (track_uses_base(*tr)) bv = eval_length_prop(pt.x, hctx).value_or(0.0);
                    px = eval_track_length(*tr, scope.sampled_time_sec, hctx, bv).value_or(0.0);
                } else {
                    px = eval_length_prop(pt.x, hctx).value_or(0.0);
                }
                double py = 0.0;
                if (const auto* tr = track_for(pbase + "y")) {
                    std::optional<double> bv;
                    if (track_uses_base(*tr)) bv = eval_length_prop(pt.y, vctx).value_or(0.0);
                    py = eval_track_length(*tr, scope.sampled_time_sec, vctx, bv).value_or(0.0);
                } else {
                    py = eval_length_prop(pt.y, vctx).value_or(0.0);
                }
                EvaluatedColor col{};
                if (const auto* tr = track_for(pbase + "color")) {
                    std::optional<EvaluatedColor> bc;
                    if (track_uses_base(*tr)) bc = eval_color_prop(pt.color, hctx);
                    if (auto c = eval_track_color(*tr, scope.sampled_time_sec, hctx, bc)) col = *c;
                } else {
                    if (auto c = eval_color_prop(pt.color, hctx)) col = *c;
                }
                const double w = eval_num_opt_tr(track_for(pbase + "weight"), pt.weight, 1.0, hctx);
                double rad = 0.0;
                if (pt.radius) {
                    rad = std::max(0.0, eval_length_prop(*pt.radius, dctx).value_or(0.0));
                }
                out.points.push_back(
                    EvaluatedFreeformPoint{local_bounds.x + px, local_bounds.y + py, col, w, rad});
            }
            return EvaluatedPaint{std::move(out)};
        }

        if (const auto* mg = std::get_if<ir::MeshGradientIR>(&paint.value)) {
            EvaluatedMeshGradient out;
            out.rows = mg->rows;
            out.cols = mg->cols;
            out.interpolation = mg->interpolation;
            out.points.reserve(mg->points.size());
            for (size_t i = 0; i < mg->points.size(); ++i) {
                const auto& pt = mg->points[i];
                const std::string pbase = "points[" + std::to_string(i) + "].";
                double px = 0.0;
                if (const auto* tr = track_for(pbase + "x")) {
                    std::optional<double> bv;
                    if (track_uses_base(*tr)) bv = eval_length_prop(pt.x, hctx).value_or(0.0);
                    px = eval_track_length(*tr, scope.sampled_time_sec, hctx, bv).value_or(0.0);
                } else {
                    px = eval_length_prop(pt.x, hctx).value_or(0.0);
                }
                double py = 0.0;
                if (const auto* tr = track_for(pbase + "y")) {
                    std::optional<double> bv;
                    if (track_uses_base(*tr)) bv = eval_length_prop(pt.y, vctx).value_or(0.0);
                    py = eval_track_length(*tr, scope.sampled_time_sec, vctx, bv).value_or(0.0);
                } else {
                    py = eval_length_prop(pt.y, vctx).value_or(0.0);
                }
                EvaluatedColor col{};
                if (const auto* tr = track_for(pbase + "color")) {
                    std::optional<EvaluatedColor> bc;
                    if (track_uses_base(*tr)) bc = eval_color_prop(pt.color, hctx);
                    if (auto c = eval_track_color(*tr, scope.sampled_time_sec, hctx, bc)) col = *c;
                } else {
                    if (auto c = eval_color_prop(pt.color, hctx)) col = *c;
                }
                out.points.push_back(
                    EvaluatedMeshPoint{local_bounds.x + px, local_bounds.y + py, col});
            }
            return EvaluatedPaint{std::move(out)};
        }

        if (const auto* img = std::get_if<ir::ImageFillIR>(&paint.value)) {
            EvaluatedImageFill out;
            out.fit = img->fit;
            out.filter = img->filter;
            const std::string src_str = eval_string_prop(img->src, hctx);
            ImageSize nat{};
            if (resolve_and_probe_image(scope, src_str, img->span, out.src_path, nat)) {
                out.natural_w = nat.width;
                out.natural_h = nat.height;
            }
            out.align_x = eval_align_ratio(img->align_x, scope, expr::Axis::Horizontal, 0.5);
            out.align_y = eval_align_ratio(img->align_y, scope, expr::Axis::Vertical, 0.5);

            out.offset_x = eval_len_opt_tr(track_for("offset_x"), img->offset_x, 0.0, hctx);
            out.offset_y = eval_len_opt_tr(track_for("offset_y"), img->offset_y, 0.0, vctx);
            out.scale = eval_num_opt_tr(track_for("scale"), img->scale, 1.0, hctx);
            out.rotate_deg = eval_ang_opt_tr(track_for("rotate"), img->rotate, 0.0, hctx);
            return EvaluatedPaint{std::move(out)};
        }

        if (const auto* hf = std::get_if<ir::HalftoneFillIR>(&paint.value)) {
            EvaluatedHalftoneFill out;
            out.shape = hf->shape;
            out.fade = hf->fade;
            if (const auto* tr = track_for("color")) {
                std::optional<EvaluatedColor> bc;
                if (track_uses_base(*tr)) bc = eval_color_prop(hf->color, hctx);
                if (auto c = eval_track_color(*tr, scope.sampled_time_sec, hctx, bc)) out.color = *c;
            } else if (auto c = eval_color_prop(hf->color, hctx)) {
                out.color = *c;
            }
            if (const auto* tr = track_for("background")) {
                std::optional<EvaluatedColor> bc;
                if (track_uses_base(*tr) && hf->background) {
                    bc = eval_color_prop(*hf->background, hctx);
                }
                if (auto c = eval_track_color(*tr, scope.sampled_time_sec, hctx, bc)) {
                    out.background = *c;
                }
            } else if (hf->background) {
                out.background = eval_color_prop(*hf->background, hctx);
            }

            out.spacing = eval_len_opt_tr(track_for("spacing"), hf->spacing, 8.0, dctx);
            if (out.spacing <= 0.0) {
                diags_.add_error("E221", "halftone fill 'spacing' must be positive",
                                 hf->spacing ? hf->spacing->span : hf->span);
                out.spacing = 8.0;
            }
            out.angle_deg = eval_ang_opt_tr(track_for("angle"), hf->angle, 45.0, hctx);

            ScopeFrame rscope = pscope;
            rscope.ref_w = out.spacing;
            rscope.ref_h = out.spacing;
            auto rctx = make_expr_ctx(rscope, expr::Axis::Horizontal, true);

            if (hf->radius_from.has_value() && hf->radius_to.has_value()) {
                out.has_fade = true;
                out.radius_from = eval_len_opt_tr(track_for("radius_from"), hf->radius_from,
                                                  0.25 * out.spacing, rctx);
                out.radius_to =
                    eval_len_opt_tr(track_for("radius_to"), hf->radius_to, 0.0, rctx);
                if (out.radius_from < 0.0) {
                    diags_.add_error("E221", "halftone 'radius_from' must be >= 0",
                                     hf->radius_from->span);
                    out.radius_from = 0.0;
                }
                if (out.radius_to < 0.0) {
                    diags_.add_error("E221", "halftone 'radius_to' must be >= 0",
                                     hf->radius_to->span);
                    out.radius_to = 0.0;
                }
                if (out.fade == ir::HalftoneFadeMode::Radial) {
                    const double def_cx = local_bounds.w * 0.5;
                    const double def_cy = local_bounds.h * 0.5;
                    const double def_r =
                        0.5 * std::hypot(local_bounds.w, local_bounds.h) / std::sqrt(2.0);
                    const double cx =
                        hf->center_x ? eval_length_prop(*hf->center_x, hctx).value_or(def_cx)
                                     : def_cx;
                    const double cy =
                        hf->center_y ? eval_length_prop(*hf->center_y, vctx).value_or(def_cy)
                                     : def_cy;
                    const double fr =
                        hf->fade_r ? eval_length_prop(*hf->fade_r, dctx).value_or(def_r) : def_r;
                    out.cx = local_bounds.x + cx;
                    out.cy = local_bounds.y + cy;
                    out.fade_r = std::max(0.0, fr);
                } else {
                    if (hf->from_x && hf->from_y && hf->to_x && hf->to_y) {
                        out.x1 = local_bounds.x + eval_length_prop(*hf->from_x, hctx).value_or(0.0);
                        out.y1 = local_bounds.y + eval_length_prop(*hf->from_y, vctx).value_or(0.0);
                        out.x2 = local_bounds.x +
                                 eval_length_prop(*hf->to_x, hctx).value_or(local_bounds.w);
                        out.y2 = local_bounds.y +
                                 eval_length_prop(*hf->to_y, vctx).value_or(local_bounds.h);
                    } else {
                        const double f_ang =
                            eval_ang_opt_tr(track_for("fade_angle"), hf->fade_angle, 90.0, hctx);
                        const double rad = f_ang * std::numbers::pi / 180.0;
                        const double dx = std::cos(rad);
                        const double dy = std::sin(rad);
                        const double cx = local_bounds.x + local_bounds.w * 0.5;
                        const double cy = local_bounds.y + local_bounds.h * 0.5;
                        const double half_len =
                            0.5 * (std::fabs(dx) * local_bounds.w + std::fabs(dy) * local_bounds.h);
                        out.x1 = cx - dx * half_len;
                        out.y1 = cy - dy * half_len;
                        out.x2 = cx + dx * half_len;
                        out.y2 = cy + dy * half_len;
                    }
                }
            } else {
                out.has_fade = false;
                out.radius =
                    eval_len_opt_tr(track_for("radius"), hf->radius, 0.25 * out.spacing, rctx);
                if (out.radius < 0.0) {
                    diags_.add_error("E221", "halftone 'radius' must be >= 0",
                                     hf->radius ? hf->radius->span : hf->span);
                    out.radius = 0.0;
                }
            }
            return EvaluatedPaint{std::move(out)};
        }

        if (const auto* ht = std::get_if<ir::HatchFillIR>(&paint.value)) {
            EvaluatedHatchFill out;
            if (const auto* tr = track_for("color")) {
                std::optional<EvaluatedColor> bc;
                if (track_uses_base(*tr)) bc = eval_color_prop(ht->color, hctx);
                if (auto c = eval_track_color(*tr, scope.sampled_time_sec, hctx, bc)) out.color = *c;
            } else if (auto c = eval_color_prop(ht->color, hctx)) {
                out.color = *c;
            }
            if (const auto* tr = track_for("background")) {
                std::optional<EvaluatedColor> bc;
                if (track_uses_base(*tr) && ht->background) {
                    bc = eval_color_prop(*ht->background, hctx);
                }
                if (auto c = eval_track_color(*tr, scope.sampled_time_sec, hctx, bc)) {
                    out.background = *c;
                }
            } else if (ht->background) {
                out.background = eval_color_prop(*ht->background, hctx);
            }

            out.spacing = eval_len_opt_tr(track_for("spacing"), ht->spacing, 8.0, dctx);
            if (out.spacing <= 0.0) {
                diags_.add_error("E221", "hatch fill 'spacing' must be positive",
                                 ht->spacing ? ht->spacing->span : ht->span);
                out.spacing = 8.0;
            }
            out.line_width = eval_len_opt_tr(track_for("line_width"), ht->line_width, 1.5, dctx);
            if (out.line_width < 0.0) {
                diags_.add_error("E221", "hatch fill 'line_width' must be >= 0",
                                 ht->line_width ? ht->line_width->span : ht->span);
                out.line_width = 0.0;
            }
            out.angle_deg = eval_ang_opt_tr(track_for("angle"), ht->angle, 45.0, hctx);
            if (const auto* tr_ca = track_for("cross_angle")) {
                std::optional<double> bv;
                if (track_uses_base(*tr_ca) && ht->cross_angle) {
                    bv = eval_angle_prop(*ht->cross_angle, hctx).value_or(0.0);
                }
                out.cross_angle_deg = eval_track_angle(*tr_ca, scope.sampled_time_sec, hctx, bv);
            } else if (ht->cross_angle) {
                out.cross_angle_deg = eval_angle_prop(*ht->cross_angle, hctx).value_or(0.0);
            }
            if (ht->jitter) {
                out.jitter = eval_number_prop(*ht->jitter, hctx).value_or(0.0);
                if (out.jitter < 0.0) {
                    diags_.add_error("E221", "hatch fill 'jitter' must be >= 0", ht->jitter->span);
                    out.jitter = 0.0;
                }
            }
            if (ht->seed) {
                out.seed = static_cast<int64_t>(
                    std::llround(eval_number_prop(*ht->seed, hctx).value_or(0.0)));
            }
            return EvaluatedPaint{std::move(out)};
        }

        return std::nullopt;
    }

    std::vector<EvaluatedEffect> eval_effects(const std::vector<ir::EffectIR>& ir_effects,
                                              const ScopeFrame& scope, std::string_view node_id) {
        std::vector<EvaluatedEffect> out;
        out.reserve(ir_effects.size());
        auto hctx = make_expr_ctx(scope, expr::Axis::Horizontal, true);
        auto vctx = make_expr_ctx(scope, expr::Axis::Vertical, true);
        auto dctx = make_expr_ctx(scope, expr::Axis::Diagonal, true);

        for (size_t i = 0; i < ir_effects.size(); ++i) {
            const std::string prefix = "effects[" + std::to_string(i) + "].";
            auto tr_for = [&](std::string_view member) -> const ir::TrackIR* {
                return find_track(scope, node_id, prefix + std::string(member));
            };

            auto eval_eff_len = [&](const ir::TrackIR* tr,
                                    const std::optional<ir::LengthProp>& prop, double def_val,
                                    const expr::ExprContext& ctx) -> double {
                if (tr) {
                    std::optional<double> bv;
                    if (track_uses_base(*tr)) {
                        bv = prop ? eval_length_prop(*prop, ctx).value_or(def_val) : def_val;
                    }
                    return eval_track_length(*tr, scope.sampled_time_sec, ctx, bv).value_or(def_val);
                }
                return prop ? eval_length_prop(*prop, ctx).value_or(def_val) : def_val;
            };
            auto eval_eff_num = [&](const ir::TrackIR* tr,
                                    const std::optional<ir::NumberProp>& prop, double def_val) -> double {
                if (tr) {
                    std::optional<double> bv;
                    if (track_uses_base(*tr)) {
                        bv = prop ? eval_number_prop(*prop, hctx).value_or(def_val) : def_val;
                    }
                    return eval_track_number(*tr, scope.sampled_time_sec, hctx, bv).value_or(def_val);
                }
                return prop ? eval_number_prop(*prop, hctx).value_or(def_val) : def_val;
            };
            auto eval_eff_ang = [&](const ir::TrackIR* tr,
                                    const std::optional<ir::AngleProp>& prop, double def_val) -> double {
                if (tr) {
                    std::optional<double> bv;
                    if (track_uses_base(*tr)) {
                        bv = prop ? eval_angle_prop(*prop, hctx).value_or(def_val) : def_val;
                    }
                    return eval_track_angle(*tr, scope.sampled_time_sec, hctx, bv).value_or(def_val);
                }
                return prop ? eval_angle_prop(*prop, hctx).value_or(def_val) : def_val;
            };
            auto eval_eff_col = [&](const ir::TrackIR* tr,
                                    const std::optional<ir::ColorProp>& prop,
                                    EvaluatedColor& target_col) {
                if (tr) {
                    std::optional<EvaluatedColor> bc;
                    if (track_uses_base(*tr)) {
                        bc = prop ? eval_color_prop(*prop, hctx) : std::optional<EvaluatedColor>{target_col};
                    }
                    if (auto c = eval_track_color(*tr, scope.sampled_time_sec, hctx, bc)) {
                        target_col = *c;
                    }
                } else if (prop) {
                    if (auto c = eval_color_prop(*prop, hctx)) target_col = *c;
                }
            };

            auto eval_shadow_offset = [&](const auto& s_ir, double def_oy, double& out_ox,
                                          double& out_oy) {
                const auto* tr_ox = tr_for("offset_x");
                const auto* tr_oy = tr_for("offset_y");
                const auto* tr_ang = tr_for("angle");
                const auto* tr_dist = tr_for("distance");
                if (s_ir.angle || s_ir.distance || tr_ang || tr_dist) {
                    const double ang_deg = eval_eff_ang(tr_ang, s_ir.angle, 90.0);
                    const double dist = eval_eff_len(tr_dist, s_ir.distance, def_oy, dctx);
                    const double rad = ang_deg * std::numbers::pi / 180.0;
                    out_ox = dist * std::cos(rad);
                    out_oy = dist * std::sin(rad);
                } else {
                    out_ox = eval_eff_len(tr_ox, s_ir.offset_x, 0.0, hctx);
                    out_oy = eval_eff_len(tr_oy, s_ir.offset_y, def_oy, vctx);
                }
            };

            if (const auto* ds = std::get_if<ir::DropShadowEffectIR>(&ir_effects[i].value)) {
                EvaluatedDropShadow e;
                eval_eff_col(tr_for("color"), ds->color, e.color);
                e.opacity = eval_eff_num(tr_for("opacity"), ds->opacity, 0.5);
                eval_shadow_offset(*ds, 8.0, e.offset_x, e.offset_y);
                e.blur = std::max(0.0, eval_eff_len(tr_for("blur"), ds->blur, 12.0, dctx));
                if (ds->quality) {
                    e.quality = std::clamp(
                        static_cast<int>(std::lround(eval_number_prop(*ds->quality, hctx).value_or(50.0))),
                        0, 100);
                }
                out.push_back(EvaluatedEffect{e});
            } else if (const auto* is = std::get_if<ir::InnerShadowEffectIR>(&ir_effects[i].value)) {
                EvaluatedInnerShadow e;
                eval_eff_col(tr_for("color"), is->color, e.color);
                e.opacity = eval_eff_num(tr_for("opacity"), is->opacity, 0.5);
                eval_shadow_offset(*is, 4.0, e.offset_x, e.offset_y);
                e.blur = std::max(0.0, eval_eff_len(tr_for("blur"), is->blur, 10.0, dctx));
                if (is->quality) {
                    e.quality = std::clamp(
                        static_cast<int>(std::lround(eval_number_prop(*is->quality, hctx).value_or(50.0))),
                        0, 100);
                }
                out.push_back(EvaluatedEffect{e});
            } else if (const auto* og = std::get_if<ir::OuterGlowEffectIR>(&ir_effects[i].value)) {
                EvaluatedOuterGlow e;
                e.self_color = og->self_color;
                if (const auto* tr = tr_for("color")) {
                    e.self_color = false;
                    eval_eff_col(tr, og->color, e.color);
                } else if (!og->self_color && og->color) {
                    if (auto c = eval_color_prop(*og->color, hctx)) e.color = *c;
                }
                e.opacity = eval_eff_num(tr_for("opacity"), og->opacity, 0.8);
                e.blur = std::max(0.0, eval_eff_len(tr_for("blur"), og->blur, 16.0, dctx));
                if (og->quality) {
                    e.quality = std::clamp(
                        static_cast<int>(std::lround(eval_number_prop(*og->quality, hctx).value_or(50.0))),
                        0, 100);
                }
                out.push_back(EvaluatedEffect{e});
            } else if (const auto* ig = std::get_if<ir::InnerGlowEffectIR>(&ir_effects[i].value)) {
                EvaluatedInnerGlow e;
                eval_eff_col(tr_for("color"), ig->color, e.color);
                e.opacity = eval_eff_num(tr_for("opacity"), ig->opacity, 0.6);
                e.blur = std::max(0.0, eval_eff_len(tr_for("blur"), ig->blur, 14.0, dctx));
                if (ig->quality) {
                    e.quality = std::clamp(
                        static_cast<int>(std::lround(eval_number_prop(*ig->quality, hctx).value_or(50.0))),
                        0, 100);
                }
                out.push_back(EvaluatedEffect{e});
            } else if (const auto* bl = std::get_if<ir::BlurEffectIR>(&ir_effects[i].value)) {
                EvaluatedBlur e;
                e.direction = bl->direction;
                const auto* tr_sig = tr_for("sigma");
                const auto* tr_b = tr_sig ? tr_sig : tr_for("blur");
                if (tr_b) {
                    std::optional<double> bv;
                    if (track_uses_base(*tr_b)) bv = eval_length_prop(bl->sigma, dctx).value_or(0.0);
                    e.sigma = std::max(
                        0.0, eval_track_length(*tr_b, scope.sampled_time_sec, dctx, bv).value_or(0.0));
                } else {
                    e.sigma = std::max(0.0, eval_length_prop(bl->sigma, dctx).value_or(0.0));
                }
                if (bl->quality) {
                    e.quality = std::clamp(
                        static_cast<int>(std::lround(eval_number_prop(*bl->quality, hctx).value_or(50.0))),
                        0, 100);
                }
                out.push_back(EvaluatedEffect{e});
            } else if (const auto* gr = std::get_if<ir::GrainEffectIR>(&ir_effects[i].value)) {
                EvaluatedGrain e;
                e.blend = gr->blend;
                e.amount = eval_eff_num(tr_for("amount"), gr->amount, 0.15);
                if (e.amount < 0.0 || e.amount > 1.0) {
                    diags_.add_error("E221", "grain 'amount' must be in [0.0, 1.0]",
                                     gr->amount ? gr->amount->span : gr->span);
                    e.amount = std::clamp(e.amount, 0.0, 1.0);
                }
                e.scale = eval_eff_num(tr_for("scale"), gr->scale, 1.0);
                if (e.scale <= 0.0) {
                    diags_.add_error("E221", "grain 'scale' must be positive",
                                     gr->scale ? gr->scale->span : gr->span);
                    e.scale = 1.0;
                }
                if (gr->monochrome) {
                    if (gr->monochrome->is_literal()) {
                        e.monochrome = *gr->monochrome->as_literal();
                    } else {
                        auto res = expr::eval_expression(gr->monochrome->as_expr()->text,
                                                         gr->monochrome->span, hctx);
                        if (!res.ok()) {
                            diags_.append(res.take_diagnostics());
                        } else if (!res.value().is_bool()) {
                            diags_.add_error("E302", "grain 'monochrome' expects a boolean value",
                                             gr->monochrome->span);
                        } else {
                            e.monochrome = res.value().as_bool();
                        }
                    }
                }
                const double seed_val = eval_eff_num(tr_for("seed"), gr->seed, 0.0);
                e.seed = static_cast<int64_t>(std::llround(seed_val));
                out.push_back(EvaluatedEffect{e});
            }
        }
        return out;
    }

    void validate_effect_track(const EvaluatedNode& node, const ir::TrackIR& track,
                               const schema::ParsedEffectTrackProp& eprop) {
        if (eprop.index >= node.effects.size()) {
            diags_.add_error("E218",
                             "effect index " + std::to_string(eprop.index) +
                                 " out of range on node '" + node.id + "'",
                             track.span);
            return;
        }
        const auto& eff = node.effects[eprop.index].value;
        const auto f = eprop.field;
        bool valid = false;
        if (std::holds_alternative<EvaluatedDropShadow>(eff) ||
            std::holds_alternative<EvaluatedInnerShadow>(eff)) {
            valid = (f == schema::EffectTrackField::Blur || f == schema::EffectTrackField::Opacity ||
                     f == schema::EffectTrackField::Color || f == schema::EffectTrackField::OffsetX ||
                     f == schema::EffectTrackField::OffsetY || f == schema::EffectTrackField::Distance ||
                     f == schema::EffectTrackField::Angle);
        } else if (std::holds_alternative<EvaluatedOuterGlow>(eff) ||
                   std::holds_alternative<EvaluatedInnerGlow>(eff)) {
            valid = (f == schema::EffectTrackField::Blur || f == schema::EffectTrackField::Opacity ||
                     f == schema::EffectTrackField::Color);
        } else if (std::holds_alternative<EvaluatedBlur>(eff)) {
            valid = (f == schema::EffectTrackField::Sigma || f == schema::EffectTrackField::Blur);
        } else if (std::holds_alternative<EvaluatedGrain>(eff)) {
            valid = (f == schema::EffectTrackField::Amount || f == schema::EffectTrackField::Scale ||
                     f == schema::EffectTrackField::Seed);
        }
        if (!valid) {
            diags_.add_error("E218",
                             "effect property '" + track.property_name +
                                 "' is not valid for effect[" + std::to_string(eprop.index) +
                                 "] on node '" + node.id + "'",
                             track.span);
        }
    }

    void register_node_deforms_meta(const ScopeFrame& scope, const std::string& node_id,
                                    const std::vector<ir::DeformIR>& deforms) {
        if (node_id.empty() || deforms.empty()) return;
        std::vector<NodeDeformMeta> meta;
        meta.reserve(deforms.size());
        for (const auto& d : deforms) {
            NodeDeformMeta m;
            if (std::holds_alternative<ir::SwayDeformIR>(d.value)) m.type = "sway";
            else if (std::holds_alternative<ir::WaveDeformIR>(d.value)) m.type = "wave";
            else if (std::holds_alternative<ir::BendDeformIR>(d.value)) m.type = "bend";
            else if (std::holds_alternative<ir::BulgeDeformIR>(d.value)) m.type = "bulge";
            else if (std::holds_alternative<ir::TaperDeformIR>(d.value)) m.type = "taper";
            else if (std::holds_alternative<ir::TwistDeformIR>(d.value)) m.type = "twist";
            else if (std::holds_alternative<ir::SkewDeformIR>(d.value)) m.type = "skew";
            else if (std::holds_alternative<ir::RoughenDeformIR>(d.value)) m.type = "roughen";
            else if (const auto* lat = std::get_if<ir::LatticeDeformIR>(&d.value)) {
                m.type = "lattice";
                for (const auto& pt : lat->points) m.item_ids.insert(pt.id);
            } else if (const auto* pn = std::get_if<ir::PinsDeformIR>(&d.value)) {
                m.type = "pins";
                for (const auto& pin : pn->pins) m.item_ids.insert(pin.id);
            } else if (std::holds_alternative<ir::SpineDeformIR>(d.value)) {
                m.type = "spine";
            }
            meta.push_back(std::move(m));
        }
        const std::string qid =
            scope.track_prefix.empty() ? node_id : (scope.track_prefix + "." + node_id);
        node_deform_meta_[node_id] = meta;
        node_deform_meta_[qid] = std::move(meta);
    }

    void validate_deform_track(const std::string& target_node_id, const ir::TrackIR& track,
                               const schema::ParsedDeformTrackProp& dprop) {
        auto it = node_deform_meta_.find(target_node_id);
        if (it == node_deform_meta_.end() || dprop.index >= it->second.size()) {
            diags_.add_error("E218",
                             "deform index " + std::to_string(dprop.index) +
                                 " out of range on node '" + target_node_id + "'",
                             track.span);
            return;
        }
        const NodeDeformMeta& meta = it->second[dprop.index];
        const auto f = dprop.field;
        bool valid = false;
        if (meta.type == "sway") {
            valid = (f == schema::DeformTrackField::Amplitude || f == schema::DeformTrackField::Power);
        } else if (meta.type == "wave") {
            valid = (f == schema::DeformTrackField::Amplitude || f == schema::DeformTrackField::Frequency ||
                     f == schema::DeformTrackField::Phase);
        } else if (meta.type == "bend" || meta.type == "twist" || meta.type == "skew") {
            valid = (f == schema::DeformTrackField::Angle);
        } else if (meta.type == "bulge" || meta.type == "taper") {
            valid = (f == schema::DeformTrackField::Amount || f == schema::DeformTrackField::Center);
        } else if (meta.type == "roughen") {
            valid = (f == schema::DeformTrackField::Amount || f == schema::DeformTrackField::Detail);
        } else if (meta.type == "lattice") {
            if (f == schema::DeformTrackField::PointX || f == schema::DeformTrackField::PointY) {
                if (meta.item_ids.count(dprop.item_id) == 0) {
                    diags_.add_error("E218",
                                     "unknown lattice point '" + dprop.item_id + "' in deform[" +
                                         std::to_string(dprop.index) + "] on node '" +
                                         target_node_id + "'",
                                     track.span);
                    return;
                }
                valid = true;
            }
        } else if (meta.type == "pins") {
            if (f == schema::DeformTrackField::PinX || f == schema::DeformTrackField::PinY ||
                f == schema::DeformTrackField::PinRotate) {
                if (meta.item_ids.count(dprop.item_id) == 0) {
                    diags_.add_error("E218",
                                     "unknown pin '" + dprop.item_id + "' in deform[" +
                                         std::to_string(dprop.index) + "] on node '" +
                                         target_node_id + "'",
                                     track.span);
                    return;
                }
                valid = true;
            }
        }
        if (!valid) {
            diags_.add_error("E218",
                             "deform property '" + track.property_name +
                                 "' is not valid for " + meta.type + " deform[" +
                                 std::to_string(dprop.index) + "] on node '" + target_node_id + "'",
                             track.span);
        }
    }

    template <typename ResolvePathFn>
    std::vector<EvaluatedDeform> eval_deform_list(size_t node_idx,
                                                  const std::vector<ir::DeformIR>& deform_irs,
                                                  const WorldBounds& ref_bounds,
                                                  const ScopeFrame& scope,
                                                  std::string_view node_id,
                                                  const ResolvePathFn& resolve_path_fn) {
        std::vector<EvaluatedDeform> out;
        out.reserve(deform_irs.size());

        ScopeFrame bscope = scope;
        bscope.ref_w = ref_bounds.w;
        bscope.ref_h = ref_bounds.h;
        auto hctx = make_expr_ctx(bscope, expr::Axis::Horizontal, true);
        auto vctx = make_expr_ctx(bscope, expr::Axis::Vertical, true);
        auto dctx = make_expr_ctx(bscope, expr::Axis::Diagonal, true);

        ScopeFrame rscope = scope;
        rscope.ref_w = 1.0;
        rscope.ref_h = 1.0;
        auto rctx = make_expr_ctx(rscope, expr::Axis::Horizontal, true);

        for (size_t di = 0; di < deform_irs.size(); ++di) {
            const std::string pfx = "deform[" + std::to_string(di) + "].";
            auto eval_len = [&](const std::optional<ir::LengthProp>& prop, const char* member,
                                const expr::ExprContext& ctx, double def_val) -> double {
                if (const auto* tr = find_track(scope, node_id, pfx + member)) {
                    std::optional<double> bv;
                    if (track_uses_base(*tr)) {
                        bv = prop ? eval_length_prop(*prop, ctx).value_or(def_val) : def_val;
                    }
                    return eval_track_length(*tr, scope.sampled_time_sec, ctx, bv).value_or(def_val);
                }
                return prop ? eval_length_prop(*prop, ctx).value_or(def_val) : def_val;
            };
            auto eval_num = [&](const std::optional<ir::NumberProp>& prop, const char* member,
                                double def_val) -> double {
                if (const auto* tr = find_track(scope, node_id, pfx + member)) {
                    std::optional<double> bv;
                    if (track_uses_base(*tr)) {
                        bv = prop ? eval_number_prop(*prop, hctx).value_or(def_val) : def_val;
                    }
                    return eval_track_number(*tr, scope.sampled_time_sec, hctx, bv).value_or(def_val);
                }
                return prop ? eval_number_prop(*prop, hctx).value_or(def_val) : def_val;
            };
            auto eval_ratio = [&](const std::optional<ir::NumberProp>& prop, const char* member,
                                  double def_val) -> double {
                if (const auto* tr = find_track(scope, node_id, pfx + member)) {
                    std::optional<double> bv;
                    if (track_uses_base(*tr)) {
                        bv = prop ? eval_length_prop(*prop, rctx).value_or(def_val) : def_val;
                    }
                    return eval_track_length(*tr, scope.sampled_time_sec, rctx, bv).value_or(def_val);
                }
                return prop ? eval_length_prop(*prop, rctx).value_or(def_val) : def_val;
            };
            auto eval_ang = [&](const std::optional<ir::AngleProp>& prop, const char* member,
                                double def_val) -> double {
                if (const auto* tr = find_track(scope, node_id, pfx + member)) {
                    std::optional<double> bv;
                    if (track_uses_base(*tr)) {
                        bv = prop ? eval_angle_prop(*prop, hctx).value_or(def_val) : def_val;
                    }
                    return eval_track_angle(*tr, scope.sampled_time_sec, hctx, bv).value_or(def_val);
                }
                return prop ? eval_angle_prop(*prop, hctx).value_or(def_val) : def_val;
            };

            const auto& dv = deform_irs[di].value;
            if (const auto* sw = std::get_if<ir::SwayDeformIR>(&dv)) {
                EvaluatedSwayDeform ed;
                ed.amplitude = eval_len(sw->amplitude, "amplitude",
                                        sw->axis == ir::DeformAxis::Y ? vctx : hctx, 0.0);
                ed.anchor = sw->anchor;
                ed.axis = sw->axis;
                ed.power = eval_num(sw->power, "power", 2.0);
                out.push_back(EvaluatedDeform{ed});
            } else if (const auto* wv = std::get_if<ir::WaveDeformIR>(&dv)) {
                EvaluatedWaveDeform ed;
                ed.amplitude = eval_len(wv->amplitude, "amplitude",
                                        wv->axis == ir::DeformAxis::X ? hctx : vctx, 0.0);
                ed.frequency = eval_num(wv->frequency, "frequency", 1.0);
                ed.phase_deg = eval_ang(wv->phase, "phase", 0.0);
                ed.fade = wv->fade;
                ed.axis = wv->axis;
                out.push_back(EvaluatedDeform{ed});
            } else if (const auto* bd = std::get_if<ir::BendDeformIR>(&dv)) {
                EvaluatedBendDeform ed;
                ed.angle_deg = eval_ang(bd->angle, "angle", 0.0);
                ed.axis = bd->axis;
                ed.anchor = bd->anchor;
                out.push_back(EvaluatedDeform{ed});
            } else if (const auto* bg = std::get_if<ir::BulgeDeformIR>(&dv)) {
                EvaluatedBulgeDeform ed;
                ed.amount = eval_num(bg->amount, "amount", 0.0);
                ed.axis = bg->axis;
                ed.center = eval_ratio(bg->center, "center", 0.5);
                out.push_back(EvaluatedDeform{ed});
            } else if (const auto* tp = std::get_if<ir::TaperDeformIR>(&dv)) {
                EvaluatedTaperDeform ed;
                ed.amount = eval_num(tp->amount, "amount", 0.0);
                ed.axis = tp->axis;
                ed.anchor = tp->anchor;
                if (tp->center.has_value() || find_track(scope, node_id, pfx + "center")) {
                    ed.center = eval_ratio(tp->center, "center", 0.5);
                }
                out.push_back(EvaluatedDeform{ed});
            } else if (const auto* tw = std::get_if<ir::TwistDeformIR>(&dv)) {
                EvaluatedTwistDeform ed;
                ed.angle_deg = eval_ang(tw->angle, "angle", 0.0);
                ed.axis = tw->axis;
                ed.anchor = tw->anchor;
                out.push_back(EvaluatedDeform{ed});
            } else if (const auto* sk = std::get_if<ir::SkewDeformIR>(&dv)) {
                EvaluatedSkewDeform ed;
                ed.angle_deg = eval_ang(sk->angle, "angle", 0.0);
                ed.axis = sk->axis;
                ed.anchor = sk->anchor;
                out.push_back(EvaluatedDeform{ed});
            } else if (const auto* rg = std::get_if<ir::RoughenDeformIR>(&dv)) {
                EvaluatedRoughenDeform ed;
                ed.amount = eval_len(rg->amount, "amount", dctx, 0.0);
                ed.detail = eval_num(rg->detail, "detail", 4.0);
                ed.seed = rg->seed;
                out.push_back(EvaluatedDeform{ed});
            } else if (const auto* lat = std::get_if<ir::LatticeDeformIR>(&dv)) {
                EvaluatedLatticeDeform ed;
                ed.rows = lat->rows;
                ed.cols = lat->cols;
                ed.interpolation = lat->interpolation;
                ed.points.reserve(lat->points.size());
                for (const auto& pt : lat->points) {
                    const std::string px_key = pfx + "points." + pt.id + ".x";
                    const std::string py_key = pfx + "points." + pt.id + ".y";
                    double px = 0.0, py = 0.0;
                    if (const auto* tr = find_track(scope, node_id, px_key)) {
                        std::optional<double> bv;
                        if (track_uses_base(*tr)) bv = eval_length_prop(pt.x, hctx).value_or(0.0);
                        px = eval_track_length(*tr, scope.sampled_time_sec, hctx, bv).value_or(0.0);
                    } else {
                        px = eval_length_prop(pt.x, hctx).value_or(0.0);
                    }
                    if (const auto* tr = find_track(scope, node_id, py_key)) {
                        std::optional<double> bv;
                        if (track_uses_base(*tr)) bv = eval_length_prop(pt.y, vctx).value_or(0.0);
                        py = eval_track_length(*tr, scope.sampled_time_sec, vctx, bv).value_or(0.0);
                    } else {
                        py = eval_length_prop(pt.y, vctx).value_or(0.0);
                    }
                    ed.points.push_back(Vec2{ref_bounds.x + px, ref_bounds.y + py});
                }
                out.push_back(EvaluatedDeform{std::move(ed)});
            } else if (const auto* pn = std::get_if<ir::PinsDeformIR>(&dv)) {
                EvaluatedPinsDeform ed;
                ed.pins.reserve(pn->pins.size());
                for (const auto& pin : pn->pins) {
                    EvaluatedPinControl ep;
                    const double rx = eval_length_prop(pin.rest_x, hctx).value_or(0.0);
                    const double ry = eval_length_prop(pin.rest_y, vctx).value_or(0.0);
                    ep.rest = Vec2{ref_bounds.x + rx, ref_bounds.y + ry};

                    const std::string px_key = pfx + "pins." + pin.id + ".x";
                    const std::string py_key = pfx + "pins." + pin.id + ".y";
                    const std::string pr_key = pfx + "pins." + pin.id + ".rotate";
                    double tx = rx;
                    if (const auto* tr = find_track(scope, node_id, px_key)) {
                        std::optional<double> bv;
                        if (track_uses_base(*tr)) {
                            bv = pin.x ? eval_length_prop(*pin.x, hctx).value_or(rx) : rx;
                        }
                        tx = eval_track_length(*tr, scope.sampled_time_sec, hctx, bv).value_or(rx);
                    } else if (pin.x) {
                        tx = eval_length_prop(*pin.x, hctx).value_or(rx);
                    }
                    double ty = ry;
                    if (const auto* tr = find_track(scope, node_id, py_key)) {
                        std::optional<double> bv;
                        if (track_uses_base(*tr)) {
                            bv = pin.y ? eval_length_prop(*pin.y, vctx).value_or(ry) : ry;
                        }
                        ty = eval_track_length(*tr, scope.sampled_time_sec, vctx, bv).value_or(ry);
                    } else if (pin.y) {
                        ty = eval_length_prop(*pin.y, vctx).value_or(ry);
                    }
                    ep.target = Vec2{ref_bounds.x + tx, ref_bounds.y + ty};

                    if (pin.radius) {
                        ep.radius = std::max(0.0, eval_length_prop(*pin.radius, dctx).value_or(0.0));
                    }
                    if (pin.weight) {
                        ep.weight = std::max(1e-6, eval_number_prop(*pin.weight, hctx).value_or(1.0));
                    }
                    if (const auto* tr = find_track(scope, node_id, pr_key)) {
                        std::optional<double> bv;
                        if (track_uses_base(*tr)) {
                            bv = pin.rotate ? eval_angle_prop(*pin.rotate, hctx).value_or(0.0) : 0.0;
                        }
                        ep.rotate_deg =
                            eval_track_angle(*tr, scope.sampled_time_sec, hctx, bv).value_or(0.0);
                    } else if (pin.rotate) {
                        ep.rotate_deg = eval_angle_prop(*pin.rotate, hctx).value_or(0.0);
                    }
                    ed.pins.push_back(ep);
                }
                out.push_back(EvaluatedDeform{std::move(ed)});
            } else if (const auto* sp = std::get_if<ir::SpineDeformIR>(&dv)) {
                EvaluatedSpineDeform ed;
                ed.rest_axis = sp->rest_axis;
                ed.stretch = sp->stretch;
                bool str_err = false;
                const std::string gstr = eval_path_string_prop(sp->guide, hctx, &str_err);
                if (!str_err) {
                    std::vector<EvaluatedPathCommand> gcmds;
                    if (resolve_path_fn(node_idx, gstr, sp->guide.span, gcmds)) {
                        ed.guide = std::make_shared<ArcLengthPath>(gcmds);
                    }
                }
                out.push_back(EvaluatedDeform{std::move(ed)});
            }
        }
        return out;
    }

    void validate_gradient_track(const EvaluatedNode& node, const ir::TrackIR& track,
                                 const schema::ParsedGradientTrackProp& gprop) {
        const EvaluatedPaint* paint = nullptr;
        auto pick_paint = [&](const std::optional<EvaluatedPaint>& f,
                              const std::optional<EvaluatedStroke>& s) {
            if (gprop.target == schema::GradientTrackTarget::Fill) {
                paint = f ? &(*f) : nullptr;
            } else {
                paint = s ? &s->color : nullptr;
            }
        };
        if (const auto* p = std::get_if<EvaluatedRect>(&node.payload)) pick_paint(p->fill, p->stroke);
        else if (const auto* p = std::get_if<EvaluatedCircle>(&node.payload)) pick_paint(p->fill, p->stroke);
        else if (const auto* p = std::get_if<EvaluatedEllipse>(&node.payload)) pick_paint(p->fill, p->stroke);
        else if (const auto* p = std::get_if<EvaluatedLine>(&node.payload)) pick_paint(std::nullopt, p->stroke);
        else if (const auto* p = std::get_if<EvaluatedPolygon>(&node.payload)) pick_paint(p->fill, p->stroke);
        else if (const auto* p = std::get_if<EvaluatedPath>(&node.payload)) pick_paint(p->fill, p->stroke);
        else if (const auto* p = std::get_if<EvaluatedText>(&node.payload)) pick_paint(p->fill, p->stroke);

        if (!paint || paint->is_solid()) {
            diags_.add_error("E218",
                             "gradient track '" + track.property_name + "' on node '" + node.id +
                                 "' requires a gradient paint",
                             track.span);
            return;
        }

        const auto f = gprop.field;
        if (const auto* lg = std::get_if<EvaluatedLinearGradient>(&paint->value)) {
            if (f == schema::GradientTrackField::StopColor || f == schema::GradientTrackField::StopOffset) {
                if (gprop.index >= lg->stops.size()) {
                    diags_.add_error("E218",
                                     "gradient stop index " + std::to_string(gprop.index) +
                                         " out of range on node '" + node.id + "'",
                                     track.span);
                }
            } else if (f != schema::GradientTrackField::Angle && f != schema::GradientTrackField::FromX &&
                       f != schema::GradientTrackField::FromY && f != schema::GradientTrackField::ToX &&
                       f != schema::GradientTrackField::ToY) {
                diags_.add_error("E218",
                                 "property '" + track.property_name +
                                     "' is not valid for linear gradient on node '" + node.id + "'",
                                 track.span);
            }
        } else if (const auto* rg = std::get_if<EvaluatedRadialGradient>(&paint->value)) {
            if (f == schema::GradientTrackField::StopColor || f == schema::GradientTrackField::StopOffset) {
                if (gprop.index >= rg->stops.size()) {
                    diags_.add_error("E218",
                                     "gradient stop index " + std::to_string(gprop.index) +
                                         " out of range on node '" + node.id + "'",
                                     track.span);
                }
            } else if (rg->elliptical && f == schema::GradientTrackField::R) {
                diags_.add_error(
                    "E218",
                    "cannot animate 'r' on elliptical radial gradient on node '" + node.id +
                        "'; animate 'rx' and 'ry' instead",
                    track.span);
            } else if (!rg->elliptical && (f == schema::GradientTrackField::Rx ||
                                           f == schema::GradientTrackField::Ry)) {
                diags_.add_error(
                    "E218",
                    "cannot animate 'rx'/'ry' on circular radial gradient on node '" + node.id +
                        "'; declare 'rx' and 'ry' on the radial gradient",
                    track.span);
            } else if (f != schema::GradientTrackField::CenterX && f != schema::GradientTrackField::CenterY &&
                       f != schema::GradientTrackField::R && f != schema::GradientTrackField::Rx &&
                       f != schema::GradientTrackField::Ry && f != schema::GradientTrackField::Angle &&
                       f != schema::GradientTrackField::FocalX && f != schema::GradientTrackField::FocalY &&
                       f != schema::GradientTrackField::Fr) {
                diags_.add_error("E218",
                                 "property '" + track.property_name +
                                     "' is not valid for radial gradient on node '" + node.id + "'",
                                 track.span);
            }
        } else if (const auto* cg = std::get_if<EvaluatedConicGradient>(&paint->value)) {
            if (f == schema::GradientTrackField::StopColor || f == schema::GradientTrackField::StopOffset) {
                if (gprop.index >= cg->stops.size()) {
                    diags_.add_error("E218",
                                     "gradient stop index " + std::to_string(gprop.index) +
                                         " out of range on node '" + node.id + "'",
                                     track.span);
                }
            } else if (f != schema::GradientTrackField::CenterX && f != schema::GradientTrackField::CenterY &&
                       f != schema::GradientTrackField::Angle) {
                diags_.add_error("E218",
                                 "property '" + track.property_name +
                                     "' is not valid for conic gradient on node '" + node.id + "'",
                                 track.span);
            }
        } else if (const auto* fg = std::get_if<EvaluatedFreeformGradient>(&paint->value)) {
            if (f != schema::GradientTrackField::PointColor && f != schema::GradientTrackField::PointX &&
                f != schema::GradientTrackField::PointY && f != schema::GradientTrackField::PointWeight) {
                diags_.add_error("E218",
                                 "property '" + track.property_name +
                                     "' is not valid for freeform gradient on node '" + node.id +
                                     "'",
                                 track.span);
            } else if (gprop.index >= fg->points.size()) {
                diags_.add_error("E218",
                                 "freeform point index " + std::to_string(gprop.index) +
                                     " out of range on node '" + node.id + "'",
                                 track.span);
            }
        } else if (const auto* mg = std::get_if<EvaluatedMeshGradient>(&paint->value)) {
            if (f != schema::GradientTrackField::PointColor && f != schema::GradientTrackField::PointX &&
                f != schema::GradientTrackField::PointY) {
                diags_.add_error("E218",
                                 "property '" + track.property_name +
                                     "' is not valid for mesh gradient on node '" + node.id + "'",
                                 track.span);
            } else if (gprop.index >= mg->points.size()) {
                diags_.add_error("E218",
                                 "mesh point index " + std::to_string(gprop.index) +
                                     " out of range on node '" + node.id + "'",
                                 track.span);
            }
        } else if (std::holds_alternative<EvaluatedImageFill>(paint->value)) {
            if (f != schema::GradientTrackField::OffsetX && f != schema::GradientTrackField::OffsetY &&
                f != schema::GradientTrackField::Scale && f != schema::GradientTrackField::Rotate) {
                diags_.add_error("E218",
                                 "property '" + track.property_name +
                                     "' is not valid for image fill on node '" + node.id + "'",
                                 track.span);
            }
        } else if (std::holds_alternative<EvaluatedHalftoneFill>(paint->value)) {
            if (f != schema::GradientTrackField::Angle && f != schema::GradientTrackField::Spacing &&
                f != schema::GradientTrackField::Radius && f != schema::GradientTrackField::RadiusFrom &&
                f != schema::GradientTrackField::RadiusTo && f != schema::GradientTrackField::FadeAngle &&
                f != schema::GradientTrackField::Color && f != schema::GradientTrackField::Background) {
                diags_.add_error("E218",
                                 "property '" + track.property_name +
                                     "' is not valid for halftone fill on node '" + node.id + "'",
                                 track.span);
            }
        } else if (std::holds_alternative<EvaluatedHatchFill>(paint->value)) {
            if (f != schema::GradientTrackField::Angle && f != schema::GradientTrackField::Spacing &&
                f != schema::GradientTrackField::LineWidth &&
                f != schema::GradientTrackField::CrossAngle && f != schema::GradientTrackField::Color &&
                f != schema::GradientTrackField::Background) {
                diags_.add_error("E218",
                                 "property '" + track.property_name +
                                     "' is not valid for hatch fill on node '" + node.id + "'",
                                 track.span);
            }
        }
    }

    std::optional<EvaluatedPaint> resolve_fill(const std::optional<ir::PaintIR>& node_fill,
                                               const ir::StyleIR* base_style,
                                               const WorldBounds& local_bounds,
                                               const ScopeFrame& scope, std::string_view node_id,
                                               const expr::ExprContext& hctx) {
        if (const auto* tr = find_track(scope, node_id, "fill")) {
            std::optional<EvaluatedColor> base_col;
            if (track_uses_base(*tr)) {
                const ir::PaintIR* src_paint =
                    node_fill ? &(*node_fill)
                              : ((base_style && base_style->fill) ? &(*base_style->fill) : nullptr);
                if (src_paint) {
                    if (const auto* solid = std::get_if<ir::ColorProp>(&src_paint->value)) {
                        base_col = eval_color_prop(*solid, hctx);
                    }
                }
            }
            if (auto c = eval_track_color(*tr, scope.sampled_time_sec, hctx, base_col)) {
                return EvaluatedPaint{*c};
            }
            return std::nullopt;
        }
        if (node_fill) {
            return eval_paint(*node_fill, local_bounds, scope, node_id, "fill");
        }
        if (base_style && base_style->fill) {
            return eval_paint(*base_style->fill, local_bounds, scope, node_id, "fill");
        }
        return std::nullopt;
    }

    std::optional<EvaluatedStroke> resolve_stroke(
        const std::optional<ir::StrokeIR>& node_stroke, const ir::StyleIR* base_style,
        const WorldBounds& local_bounds, const ScopeFrame& scope, std::string_view node_id,
        const std::optional<EvaluatedPaint>& resolved_fill = std::nullopt,
        bool is_text_node = false) {
        const ir::StrokeIR* style_stroke =
            (base_style && base_style->stroke) ? &(*base_style->stroke) : nullptr;
        const auto* tr_color = find_track(scope, node_id, "stroke.color");
        const auto* tr_width = find_track(scope, node_id, "stroke.width");
        const auto* tr_doff = find_track(scope, node_id, "stroke.dash_offset");
        const auto* tr_ts = find_track(scope, node_id, "stroke.trim_start");
        const auto* tr_te = find_track(scope, node_id, "stroke.trim_end");
        if (!node_stroke && !style_stroke && !tr_color && !tr_width && !tr_doff && !tr_ts &&
            !tr_te) {
            return std::nullopt;
        }

        EvaluatedStroke out;
        auto hctx = make_expr_ctx(scope, expr::Axis::Horizontal, true);
        auto dctx = make_expr_ctx(scope, expr::Axis::Diagonal, true);

        const bool use_fill_color =
            !tr_color && ((node_stroke && node_stroke->color_from_fill) ||
                          (!(node_stroke && node_stroke->color) && style_stroke &&
                           style_stroke->color_from_fill));

        if (tr_color) {
            std::optional<EvaluatedColor> base_col;
            if (track_uses_base(*tr_color)) {
                if ((node_stroke && node_stroke->color_from_fill) ||
                    (!(node_stroke && node_stroke->color) && style_stroke &&
                     style_stroke->color_from_fill)) {
                    if (resolved_fill.has_value() && resolved_fill->is_solid()) {
                        base_col = *resolved_fill->as_solid();
                    }
                } else {
                    const ir::PaintIR* sp =
                        (node_stroke && node_stroke->color)
                            ? &(*node_stroke->color)
                            : ((style_stroke && style_stroke->color) ? &(*style_stroke->color)
                                                                     : nullptr);
                    if (sp) {
                        if (const auto* solid = std::get_if<ir::ColorProp>(&sp->value)) {
                            base_col = eval_color_prop(*solid, hctx);
                        }
                    }
                }
            }
            if (auto c = eval_track_color(*tr_color, scope.sampled_time_sec, hctx, base_col)) {
                out.color = EvaluatedPaint{*c};
            }
        } else if (use_fill_color) {
            if (resolved_fill.has_value() && resolved_fill->is_solid()) {
                out.color = *resolved_fill;
            } else {
                const SourceSpan err_span =
                    node_stroke ? node_stroke->span
                                : (style_stroke ? style_stroke->span : SourceSpan{});
                diags_.add_error("E316",
                                 "stroke.color: fill requires a solid fill on node '" +
                                     std::string(node_id) + "'",
                                 err_span);
            }
        } else if (node_stroke && node_stroke->color) {
            if (auto p = eval_paint(*node_stroke->color, local_bounds, scope, node_id,
                                    "stroke.color")) {
                out.color = std::move(*p);
            }
        } else if (style_stroke && style_stroke->color) {
            if (auto p = eval_paint(*style_stroke->color, local_bounds, scope, node_id,
                                    "stroke.color")) {
                out.color = std::move(*p);
            }
        }

        if (tr_width) {
            std::optional<double> base_w;
            if (track_uses_base(*tr_width)) {
                if (node_stroke && node_stroke->width) {
                    base_w = eval_length_prop(*node_stroke->width, dctx).value_or(1.0);
                } else if (style_stroke && style_stroke->width) {
                    base_w = eval_length_prop(*style_stroke->width, dctx).value_or(1.0);
                } else {
                    base_w = 1.0;
                }
            }
            if (auto w = eval_track_length(*tr_width, scope.sampled_time_sec, dctx, base_w)) {
                out.width = *w;
            }
        } else if (node_stroke && node_stroke->width) {
            if (auto w = eval_length_prop(*node_stroke->width, dctx)) out.width = *w;
        } else if (style_stroke && style_stroke->width) {
            if (auto w = eval_length_prop(*style_stroke->width, dctx)) out.width = *w;
        }

        if (node_stroke && !node_stroke->cap.empty()) out.cap = node_stroke->cap;
        else if (style_stroke && !style_stroke->cap.empty()) out.cap = style_stroke->cap;

        if (node_stroke && !node_stroke->join.empty()) out.join = node_stroke->join;
        else if (style_stroke && !style_stroke->join.empty()) out.join = style_stroke->join;

        const auto* dash_src =
            (node_stroke && !node_stroke->dash.empty())
                ? &node_stroke->dash
                : ((style_stroke && !style_stroke->dash.empty()) ? &style_stroke->dash : nullptr);
        if (dash_src) {
            out.dash.reserve(dash_src->size());
            for (const auto& d : *dash_src) {
                out.dash.push_back(std::max(0.0, eval_length_prop(d, dctx).value_or(0.0)));
            }
        }
        if (tr_doff) {
            std::optional<double> base_doff;
            if (track_uses_base(*tr_doff)) {
                if (node_stroke && node_stroke->dash_offset) {
                    base_doff = eval_length_prop(*node_stroke->dash_offset, dctx).value_or(0.0);
                } else if (style_stroke && style_stroke->dash_offset) {
                    base_doff = eval_length_prop(*style_stroke->dash_offset, dctx).value_or(0.0);
                } else {
                    base_doff = 0.0;
                }
            }
            out.dash_offset =
                eval_track_length(*tr_doff, scope.sampled_time_sec, dctx, base_doff).value_or(0.0);
        } else if (node_stroke && node_stroke->dash_offset) {
            out.dash_offset = eval_length_prop(*node_stroke->dash_offset, dctx).value_or(0.0);
        } else if (style_stroke && style_stroke->dash_offset) {
            out.dash_offset = eval_length_prop(*style_stroke->dash_offset, dctx).value_or(0.0);
        }

        const ir::NumberProp* ml_prop =
            (node_stroke && node_stroke->miter_limit)
                ? &(*node_stroke->miter_limit)
                : ((style_stroke && style_stroke->miter_limit) ? &(*style_stroke->miter_limit)
                                                               : nullptr);
        if (ml_prop) {
            const double ml = eval_number_prop(*ml_prop, hctx).value_or(4.0);
            if (ml < 0.0) {
                diags_.add_error("E221", "stroke 'miter_limit' must be >= 0", ml_prop->span);
            } else {
                out.miter_limit = ml;
            }
        }

        if (node_stroke && node_stroke->order) out.order = *node_stroke->order;
        else if (style_stroke && style_stroke->order) out.order = *style_stroke->order;

        if (node_stroke && node_stroke->align) out.align = *node_stroke->align;
        else if (style_stroke && style_stroke->align) out.align = *style_stroke->align;

        const ir::StringProp* br_prop =
            (node_stroke && node_stroke->brush)
                ? &(*node_stroke->brush)
                : ((style_stroke && style_stroke->brush) ? &(*style_stroke->brush) : nullptr);
        if (br_prop) {
            bool str_err = false;
            out.brush_ref = eval_string_prop(*br_prop, hctx, &str_err);
        }

        if (is_text_node) {
            const bool has_trim =
                tr_ts || tr_te || (node_stroke && (node_stroke->trim_start || node_stroke->trim_end)) ||
                (style_stroke && (style_stroke->trim_start || style_stroke->trim_end));
            if (!out.brush_ref.empty() || out.align != ir::StrokeAlign::Center || has_trim) {
                const SourceSpan sp =
                    node_stroke ? node_stroke->span
                                : (style_stroke ? style_stroke->span : SourceSpan{});
                std::string msg =
                    "text outlines only support uniform centered strokes (brush/align/trim "
                    "ignored on text node '" +
                    std::string(node_id) + "')";
                if (options_.strict) {
                    diags_.add_error("E414", std::move(msg), sp);
                } else {
                    diags_.add_warning("W414", std::move(msg), sp);
                }
            }
        }

        return out;
    }

    bool resolve_brush_ref(const ir::ProjectIR& owner_proj, std::string_view ref_text,
                           const SourceSpan& span, const std::string& qualified_id,
                           int64_t seed, bool has_expr_idx, int64_t expr_idx,
                           std::unordered_set<std::string>& visited_groups,
                           const ir::BrushIR*& out_brush, bool& out_consumed_idx) {
        auto parsed = pkg::parse_at_ref(ref_text, dep_aliases(owner_proj), span);
        if (!parsed.ok()) {
            diags_.append(parsed.take_diagnostics());
            return false;
        }
        const auto& pr = parsed.value();
        if (pr.kind != pkg::RefKind::Brush) {
            diags_.add_error("E317",
                             "reference '" + std::string(ref_text) +
                                 "' is not a brush reference (@std/brushes/..., @brushes/..., or "
                                 "@<dep>/brushes/...)",
                             span);
            return false;
        }
        if (pr.package_alias == "std") {
            const ir::BrushIR* sb = ir::find_std_brush(pr.resource_id);
            if (!sb) {
                diags_.add_error("E317",
                                 "unknown standard brush '" + std::string(ref_text) +
                                     "' (run 'codlustrator brushes' to list available brushes)",
                                 span);
                return false;
            }
            out_brush = sb;
            return true;
        }

        const ir::ProjectIR* target_proj =
            pr.package_alias.empty() ? &owner_proj : find_project(pr.package_alias);
        if (!target_proj) {
            diags_.add_error("E317",
                             "unknown package '" + pr.package_alias + "' in brush '" +
                                 std::string(ref_text) + "'",
                             span);
            return false;
        }
        if (const ir::BrushIR* b = target_proj->find_brush(pr.resource_id)) {
            out_brush = b;
            return true;
        }
        if (const ir::BrushGroupIR* grp = target_proj->find_brush_group(pr.resource_id)) {
            const std::string gkey = pr.package_alias + ":" + grp->id;
            if (!visited_groups.insert(gkey).second) {
                diags_.add_error("E317",
                                 "circular brush_group reference involving '" +
                                     std::string(ref_text) + "'",
                                 span);
                return false;
            }
            if (grp->brushes.empty()) {
                diags_.add_error("E317",
                                 "brush_group '" + std::string(ref_text) + "' has no members",
                                 span);
                visited_groups.erase(gkey);
                return false;
            }
            size_t member_idx = 0;
            if (has_expr_idx && !out_consumed_idx) {
                member_idx = select_modulo_index(expr_idx, grp->brushes.size());
                out_consumed_idx = true;
            } else {
                const uint64_t h = deterministic_brush_hash(qualified_id, seed);
                member_idx = static_cast<size_t>(h % grp->brushes.size());
            }
            const bool ok = resolve_brush_ref(*target_proj, grp->brushes[member_idx], span,
                                              qualified_id, seed + 17, false, 0, visited_groups,
                                              out_brush, out_consumed_idx);
            visited_groups.erase(gkey);
            return ok;
        }
        diags_.add_error("E317",
                         "unknown brush '" + std::string(ref_text) +
                             "' (run 'codlustrator brushes' to list available brushes)",
                         span);
        return false;
    }

    void finalize_arena_node_stroke(size_t idx) {
        ArenaNode& an = arena_[idx];
        std::vector<EvaluatedPathCommand> base_cmds;
        EvaluatedStroke* stroke_ptr = nullptr;
        bool is_closed = false;

        if (auto* r = std::get_if<EvaluatedRect>(&an.node.payload)) {
            if (!r->stroke) return;
            stroke_ptr = &(*r->stroke);
            base_cmds = rect_to_path_commands(*r);
            is_closed = true;
        } else if (auto* c = std::get_if<EvaluatedCircle>(&an.node.payload)) {
            if (!c->stroke) return;
            stroke_ptr = &(*c->stroke);
            base_cmds = circle_to_path_commands(*c);
            is_closed = true;
        } else if (auto* e = std::get_if<EvaluatedEllipse>(&an.node.payload)) {
            if (!e->stroke) return;
            stroke_ptr = &(*e->stroke);
            base_cmds = ellipse_to_path_commands(*e);
            is_closed = true;
        } else if (auto* l = std::get_if<EvaluatedLine>(&an.node.payload)) {
            if (!l->stroke) return;
            stroke_ptr = &(*l->stroke);
            base_cmds = line_to_path_commands(*l);
            is_closed = false;
        } else if (auto* poly = std::get_if<EvaluatedPolygon>(&an.node.payload)) {
            if (!poly->stroke) return;
            stroke_ptr = &(*poly->stroke);
            base_cmds = polygon_to_path_commands(*poly);
            is_closed = true;
        } else if (auto* path = std::get_if<EvaluatedPath>(&an.node.payload)) {
            if (!path->stroke) return;
            stroke_ptr = &(*path->stroke);
            base_cmds = path->commands;
            for (const auto& cmd : base_cmds) {
                if (cmd.op == 'Z') {
                    is_closed = true;
                    break;
                }
            }
        } else {
            return;
        }

        const ScopeFrame& scope = an.scope_snapshot;
        const ir::StrokeIR* node_stroke =
            an.pending_stroke_ir ? &(*an.pending_stroke_ir) : nullptr;
        const ir::StrokeIR* style_stroke =
            (an.base_style && an.base_style->stroke) ? &(*an.base_style->stroke) : nullptr;

        const ArcLengthPath arc(base_cmds);
        const double total_len = arc.total_length();
        ScopeFrame rscope = scope;
        rscope.ref_w = total_len;
        rscope.ref_h = total_len;
        auto rctx = make_expr_ctx(rscope, expr::Axis::Horizontal, true);
        auto hctx = make_expr_ctx(scope, expr::Axis::Horizontal, true);

        auto eval_trim = [&](const char* prop_name, const ir::LengthProp* ns_prop,
                             const ir::LengthProp* ss_prop, double def_frac) -> double {
            const auto* tr = find_track(scope, an.node.id, prop_name);
            const ir::LengthProp* src = ns_prop ? ns_prop : ss_prop;
            if (tr) {
                std::optional<double> base_px;
                if (track_uses_base(*tr)) {
                    base_px = src ? eval_length_prop(*src, rctx).value_or(def_frac * total_len)
                                  : (def_frac * total_len);
                }
                const double val_px =
                    eval_track_length(*tr, scope.sampled_time_sec, rctx, base_px)
                        .value_or(def_frac * total_len);
                return (total_len > 1e-6) ? std::clamp(val_px / total_len, 0.0, 1.0) : def_frac;
            }
            if (src) {
                const double val_px =
                    eval_length_prop(*src, rctx).value_or(def_frac * total_len);
                return (total_len > 1e-6) ? std::clamp(val_px / total_len, 0.0, 1.0) : def_frac;
            }
            return def_frac;
        };

        stroke_ptr->trim_start =
            eval_trim("stroke.trim_start",
                      node_stroke && node_stroke->trim_start ? &(*node_stroke->trim_start) : nullptr,
                      style_stroke && style_stroke->trim_start ? &(*style_stroke->trim_start)
                                                               : nullptr,
                      0.0);
        stroke_ptr->trim_end =
            eval_trim("stroke.trim_end",
                      node_stroke && node_stroke->trim_end ? &(*node_stroke->trim_end) : nullptr,
                      style_stroke && style_stroke->trim_end ? &(*style_stroke->trim_end) : nullptr,
                      1.0);

        const bool has_brush = !stroke_ptr->brush_ref.empty();
        const bool needs_align_expand =
            !is_closed && (stroke_ptr->align == ir::StrokeAlign::Left ||
                           stroke_ptr->align == ir::StrokeAlign::Right);
        const bool needs_closed_lr_expand =
            is_closed && (stroke_ptr->align == ir::StrokeAlign::Left ||
                          stroke_ptr->align == ir::StrokeAlign::Right);

        if (!has_brush && !needs_align_expand && !needs_closed_lr_expand) {
            return;
        }
        if (stroke_ptr->width <= 0.0) {
            return;
        }

        StrokeExpandParams ep;
        ep.width = stroke_ptr->width;
        ep.cap = stroke_ptr->cap;
        ep.join = stroke_ptr->join;
        ep.miter_limit = stroke_ptr->miter_limit;
        ep.align = stroke_ptr->align;
        ep.trim_start_frac = stroke_ptr->trim_start;
        ep.trim_end_frac = stroke_ptr->trim_end;

        if (!has_brush) {
            stroke_ptr->expanded_commands = expand_stroke_ribbon(base_cmds, ep, nullptr, 0);
            stroke_ptr->has_expanded_path = true;
            return;
        }

        if (!stroke_ptr->dash.empty()) {
            const SourceSpan sp =
                node_stroke ? node_stroke->span
                            : (style_stroke ? style_stroke->span : SourceSpan{});
            std::string msg =
                "stroke 'dash' is not supported with 'brush' (dash ignored on node '" +
                an.qualified_id + "')";
            if (options_.strict) {
                diags_.add_error("E414", std::move(msg), sp);
            } else {
                diags_.add_warning("W414", std::move(msg), sp);
            }
        }

        // Resolve brush / brush_group and deterministic or expression-driven variant.
        const ir::NumberProp* seed_prop =
            (node_stroke && node_stroke->brush_seed)
                ? &(*node_stroke->brush_seed)
                : ((style_stroke && style_stroke->brush_seed) ? &(*style_stroke->brush_seed)
                                                              : nullptr);
        const int64_t seed =
            seed_prop ? static_cast<int64_t>(std::llround(eval_number_prop(*seed_prop, hctx).value_or(0.0)))
                      : 0;

        const ir::NumberProp* idx_prop =
            (node_stroke && node_stroke->brush_index)
                ? &(*node_stroke->brush_index)
                : ((style_stroke && style_stroke->brush_index) ? &(*style_stroke->brush_index)
                                                               : nullptr);
        bool has_expr_idx = false;
        int64_t expr_idx = 0;
        if (idx_prop) {
            if (auto v = eval_number_prop(*idx_prop, hctx)) {
                has_expr_idx = true;
                expr_idx = static_cast<int64_t>(std::floor(*v));
            }
        }

        const ir::NumberProp* var_prop =
            (node_stroke && node_stroke->brush_variant)
                ? &(*node_stroke->brush_variant)
                : ((style_stroke && style_stroke->brush_variant) ? &(*style_stroke->brush_variant)
                                                                 : nullptr);
        bool has_expr_var = false;
        int64_t expr_var = 0;
        if (var_prop) {
            if (auto v = eval_number_prop(*var_prop, hctx)) {
                has_expr_var = true;
                expr_var = static_cast<int64_t>(std::floor(*v));
            }
        }

        const SourceSpan ref_span =
            (node_stroke && node_stroke->brush)
                ? node_stroke->brush->span
                : ((style_stroke && style_stroke->brush) ? style_stroke->brush->span : SourceSpan{});

        std::unordered_set<std::string> visited_groups;
        const ir::BrushIR* resolved_brush = nullptr;
        bool consumed_idx = false;
        const ir::ProjectIR* owner_proj = scope.project ? scope.project : &root_project_;
        if (!resolve_brush_ref(*owner_proj, stroke_ptr->brush_ref, ref_span, an.qualified_id, seed,
                               has_expr_idx, expr_idx, visited_groups, resolved_brush,
                               consumed_idx) ||
            !resolved_brush) {
            return;
        }

        size_t var_idx = 0;
        const size_t var_count = resolved_brush->variants.size();
        if (var_count > 1) {
            if (has_expr_var) {
                var_idx = select_modulo_index(expr_var, var_count);
            } else if (has_expr_idx && !consumed_idx) {
                var_idx = select_modulo_index(expr_idx, var_count);
            } else {
                const uint64_t vh =
                    deterministic_brush_hash(an.qualified_id, seed ^ 0x517cc1b727220a95LL);
                var_idx = static_cast<size_t>(vh % var_count);
            }
        }

        stroke_ptr->resolved_variant = var_idx;
        stroke_ptr->expanded_commands =
            expand_stroke_ribbon(base_cmds, ep, resolved_brush, var_idx);
        stroke_ptr->has_expanded_path = true;
    }

    fs::path resolve_font_path(const ScopeFrame& scope, std::string_view font_ref,
                               const SourceSpan& span) {
        if (font_ref.empty()) return {};
        if (font_ref.starts_with("@")) {
            auto parsed = pkg::parse_at_ref(font_ref, dep_aliases(*scope.project), span);
            if (!parsed.ok()) {
                diags_.append(parsed.take_diagnostics());
                return {};
            }
            const ir::ProjectIR* p =
                parsed.value().package_alias.empty()
                    ? scope.project
                    : find_project(parsed.value().package_alias);
            if (!p) return {};
            const auto* fdecl = p->find_font(parsed.value().resource_id);
            if (!fdecl) {
                std::string msg = "unknown font '" + std::string(font_ref) + "'";
                const std::string prefix = parsed.value().resource_id + ".";
                for (const auto& fc : p->fonts) {
                    if (fc.id.starts_with(prefix)) {
                        msg += " (did you mean '@fonts/" + fc.id + "'?)";
                        break;
                    }
                }
                diags_.add_error("E310", std::move(msg), span);
                return {};
            }
            if (fdecl->source == ir::FontSource::File) {
                auto r = font_resolver_.resolve_file_font(p->root_dir, fdecl->path, span);
                diags_.append(r.take_diagnostics());
                return r.has_value() ? r.value().file_path : fs::path{};
            }
            auto r = font_resolver_.resolve_system_font(fdecl->family, fdecl->weight, fdecl->italic,
                                                        span, options_.strict);
            if (r.diagnostics().has_errors()) {
                diags_.append(r.take_diagnostics());
            } else {
                const std::string fam_key = fdecl->family;
                Diagnostics filtered;
                for (const auto& d : r.diagnostics().items()) {
                    if (d.code == "W310") {
                        if (warned_system_fonts_.insert(fam_key).second) {
                            filtered.add(d);
                        }
                    } else {
                        filtered.add(d);
                    }
                }
                diags_.append(std::move(filtered));
            }
            return r.has_value() ? r.value().file_path : fs::path{};
        }
        auto r = font_resolver_.resolve_file_font(scope.project->root_dir, font_ref, span);
        diags_.append(r.take_diagnostics());
        return r.has_value() ? r.value().file_path : fs::path{};
    }

    void eval_custom_anchors(const std::vector<ir::AnchorDeclIR>& decls,
                             const WorldBounds& local_bounds, const ScopeFrame& scope,
                             std::vector<EvaluatedAnchor>& out) {
        ScopeFrame anchor_scope = scope;
        anchor_scope.ref_w = local_bounds.w;
        anchor_scope.ref_h = local_bounds.h;
        auto hctx = make_expr_ctx(anchor_scope, expr::Axis::Horizontal, true);
        auto vctx = make_expr_ctx(anchor_scope, expr::Axis::Vertical, true);
        for (const auto& a : decls) {
            Vec2 local_pt{0.0, 0.0};
            if (a.point_ref.has_value()) {
                local_pt = resolve_point_var(scope, *a.point_ref).value_or(Vec2{0.0, 0.0});
            } else {
                double ax = eval_length_prop(a.x, hctx).value_or(0.0);
                double ay = eval_length_prop(a.y, vctx).value_or(0.0);
                local_pt = Vec2{local_bounds.x + ax, local_bounds.y + ay};
            }
            out.push_back(EvaluatedAnchor{a.name, local_pt, local_pt});
        }
    }

    static size_t anchor_edit_distance(std::string_view a, std::string_view b) {
        const size_t n = a.size();
        const size_t m = b.size();
        std::vector<size_t> prev(m + 1), cur(m + 1);
        for (size_t j = 0; j <= m; ++j) prev[j] = j;
        for (size_t i = 1; i <= n; ++i) {
            cur[0] = i;
            for (size_t j = 1; j <= m; ++j) {
                const size_t cost = (a[i - 1] == b[j - 1]) ? 0 : 1;
                cur[j] = std::min({prev[j] + 1, cur[j - 1] + 1, prev[j - 1] + cost});
            }
            std::swap(prev, cur);
        }
        return prev[m];
    }

    static std::string suggest_origin_anchor(const EvaluatedNode& node, std::string_view query) {
        static constexpr std::string_view kBuiltins[] = {
            "origin",      "top-left",    "top-center",   "top-right",    "center-left",
            "center",      "center-right","bottom-left",  "bottom-center","bottom-right",
        };
        std::string_view best;
        size_t best_dist = 4;
        auto consider = [&](std::string_view cand) {
            const size_t d = anchor_edit_distance(query, cand);
            if (d < best_dist) {
                best_dist = d;
                best = cand;
            }
        };
        for (const auto& a : node.anchors) consider(a.name);
        for (std::string_view b : kBuiltins) consider(b);
        return std::string(best);
    }

    Vec2 eval_origin_pivot(const ir::OriginIR& orig, const EvaluatedNode& node,
                           const ScopeFrame& scope) {
        if (orig.keyword.has_value()) {
            if (auto pt = find_node_local_anchor(node, *orig.keyword)) {
                return *pt;
            }
            std::string msg = "unknown origin anchor '" + *orig.keyword + "'";
            if (!node.id.empty()) {
                msg += " on node '" + node.id + "'";
            }
            if (const std::string sug = suggest_origin_anchor(node, *orig.keyword); !sug.empty()) {
                msg += " (did you mean '" + sug + "'?)";
            }
            diags_.add_error("E214", std::move(msg), orig.span);
            return Vec2{0.0, 0.0};
        }
        if (orig.point_ref.has_value()) {
            return resolve_point_var(scope, *orig.point_ref).value_or(Vec2{0.0, 0.0});
        }
        if (orig.point.has_value()) {
            ScopeFrame orig_scope = scope;
            orig_scope.ref_w = node.local_bounds.w;
            orig_scope.ref_h = node.local_bounds.h;
            auto hctx = make_expr_ctx(orig_scope, expr::Axis::Horizontal, true);
            auto vctx = make_expr_ctx(orig_scope, expr::Axis::Vertical, true);
            const double ox = eval_length_prop(orig.point->x, hctx).value_or(0.0);
            const double oy = eval_length_prop(orig.point->y, vctx).value_or(0.0);
            return Vec2{node.local_bounds.x + ox, node.local_bounds.y + oy};
        }
        return Vec2{0.0, 0.0};
    }

    // Evaluates a single auxiliary node (clip_node / mask.node) standalone without polluting
    // the main scene anchor arena.
    std::optional<EvaluatedNode> evaluate_isolated_node(const ir::NodeIR& ir_node,
                                                        const ScopeFrame& scope, int depth) {
        std::vector<ArenaNode> saved_arena = std::move(arena_);
        std::unordered_map<std::string, size_t> saved_roots = std::move(root_by_id_);
        arena_.clear();
        root_by_id_.clear();

        std::vector<ir::NodeIR> single{ir_node};
        std::vector<size_t> roots = build_arena_list(single, scope, kInvalidArenaIdx, depth);
        solve_global_anchors();
        std::optional<EvaluatedNode> out;
        if (!roots.empty()) {
            out = materialize_arena_node(roots.front());
        }

        arena_ = std::move(saved_arena);
        root_by_id_ = std::move(saved_roots);
        return out;
    }

    void apply_pattern_override(ir::NodeIR& inst_ir, const ir::PatternOverrideIR& ov) const {
        if (ov.x) inst_ir.x = ov.x;
        if (ov.y) inst_ir.y = ov.y;
        if (ov.origin) inst_ir.origin = ov.origin;
        if (ov.rotate) inst_ir.rotate = ov.rotate;
        if (ov.scale) inst_ir.scale = ov.scale;
        if (ov.scale_x) inst_ir.scale_x = ov.scale_x;
        if (ov.scale_y) inst_ir.scale_y = ov.scale_y;
        if (ov.opacity) inst_ir.opacity = ov.opacity;
        if (ov.visible) inst_ir.visible = ov.visible;
        if (ov.fill) {
            if (auto* p = std::get_if<ir::RectIR>(&inst_ir.payload)) p->fill = ov.fill;
            else if (auto* p = std::get_if<ir::CircleIR>(&inst_ir.payload)) p->fill = ov.fill;
            else if (auto* p = std::get_if<ir::EllipseIR>(&inst_ir.payload)) p->fill = ov.fill;
            else if (auto* p = std::get_if<ir::PolygonIR>(&inst_ir.payload)) p->fill = ov.fill;
            else if (auto* p = std::get_if<ir::PathIR>(&inst_ir.payload)) p->fill = ov.fill;
            else if (auto* p = std::get_if<ir::TextIR>(&inst_ir.payload)) p->fill = ov.fill;
        }
        if (ov.ref.has_value()) {
            if (auto* u = std::get_if<ir::UseIR>(&inst_ir.payload)) {
                u->ref = *ov.ref;
                u->ref_span = ov.ref_span;
            }
        }
        if (!ov.with.empty()) {
            if (auto* u = std::get_if<ir::UseIR>(&inst_ir.payload)) {
                for (const auto& wb : ov.with) {
                    bool replaced = false;
                    for (auto& existing : u->with) {
                        if (existing.name == wb.name) {
                            existing = wb;
                            replaced = true;
                            break;
                        }
                    }
                    if (!replaced) u->with.push_back(wb);
                }
            }
        }
    }

    void bind_pattern_item_columns(const ir::PatternItemRowIR& row, ScopeFrame& inst_scope,
                                   const expr::ExprContext& ihctx) {
        for (const auto& col : row.columns) {
            auto ev = expr::eval_expression(col.value.text, col.value.span, ihctx);
            if (ev.ok()) {
                inst_scope.params["item." + col.name] = ev.take_value();
            } else {
                inst_scope.params["item." + col.name] = expr::ExprValue::string(col.value.text);
            }
        }
    }

    void layout_text_on_path(const std::string& node_id, const ir::TextIR& txt,
                             const std::vector<EvaluatedPathCommand>& cmds,
                             const ScopeFrame& scope, const ir::StyleIR* base_style,
                             EvaluatedText& et, WorldBounds& out_lb) {
        ArcLengthPath arc(cmds);
        ScopeFrame path_scope = scope;
        path_scope.ref_w = arc.total_length();
        auto pctx = make_expr_ctx(path_scope, expr::Axis::Horizontal, true);

        if (const auto* tr = find_track(scope, node_id, "start_offset")) {
            std::optional<double> bv;
            if (track_uses_base(*tr)) {
                bv = txt.start_offset ? eval_length_prop(*txt.start_offset, pctx).value_or(0.0)
                                      : 0.0;
            }
            et.start_offset_px =
                eval_track_length(*tr, scope.sampled_time_sec, pctx, bv).value_or(0.0);
        } else if (txt.start_offset) {
            et.start_offset_px = eval_length_prop(*txt.start_offset, pctx).value_or(0.0);
        }

        const ir::TextBaseline baseline =
            txt.text_baseline.has_value()
                ? *txt.text_baseline
                : ((base_style && base_style->text_baseline) ? *base_style->text_baseline
                                                             : ir::TextBaseline::Alphabetic);

        ScopeFrame bscope = scope;
        bscope.ref_h = et.size_px;
        auto bctx = make_expr_ctx(bscope, expr::Axis::Vertical, true);
        double baseline_offset_px = 0.0;
        if (const auto* tr = find_track(scope, node_id, "baseline_offset")) {
            std::optional<double> bv;
            if (track_uses_base(*tr)) {
                if (txt.baseline_offset) {
                    bv = eval_length_prop(*txt.baseline_offset, bctx).value_or(0.0);
                } else if (base_style && base_style->baseline_offset) {
                    bv = eval_length_prop(*base_style->baseline_offset, bctx).value_or(0.0);
                } else {
                    bv = 0.0;
                }
            }
            baseline_offset_px =
                eval_track_length(*tr, scope.sampled_time_sec, bctx, bv).value_or(0.0);
        } else if (txt.baseline_offset) {
            baseline_offset_px = eval_length_prop(*txt.baseline_offset, bctx).value_or(0.0);
        } else if (base_style && base_style->baseline_offset) {
            baseline_offset_px = eval_length_prop(*base_style->baseline_offset, bctx).value_or(0.0);
        }

        TextFontMetrics fm{};
        std::vector<GlyphMetricInfo> glyphs;
        measurer_->measure_glyphs(et.font_path, et.size_px, et.content, et.letter_spacing, fm,
                                  glyphs);
        double total_w = 0.0;
        for (const auto& g : glyphs) total_w += g.advance;

        double s0 = et.start_offset_px;
        if (et.text_align == ir::TextAlign::Center) s0 -= total_w * 0.5;
        else if (et.text_align == ir::TextAlign::Right) s0 -= total_w;

        const double descent_mag = std::max(0.0, -fm.descent);
        double base_y = fm.ascent;
        switch (baseline) {
            case ir::TextBaseline::Top: base_y = 0.0; break;
            case ir::TextBaseline::Middle: base_y = 0.5 * (fm.ascent + descent_mag); break;
            case ir::TextBaseline::Alphabetic: base_y = fm.ascent; break;
            case ir::TextBaseline::Bottom: base_y = fm.ascent + descent_mag; break;
        }
        const double eff_baseline_y = base_y + baseline_offset_px;

        et.text_offset_y = 0.0;
        et.path_length = arc.total_length();
        et.path_overflow_mode = (txt.path_overflow == ir::TextPathOverflow::Auto)
                                    ? (arc.is_closed() ? ir::TextPathOverflow::Wrap
                                                       : ir::TextPathOverflow::Clip)
                                    : txt.path_overflow;
        et.path_clipped = false;
        et.placed_glyphs.clear();
        double cursor = 0.0;
        bool any_glyph = false;
        WorldBounds lb{};
        const double gh = std::max(et.size_px, fm.ascent + descent_mag);
        for (const auto& g : glyphs) {
            const double s_mid = s0 + cursor + g.advance * 0.5;
            cursor += g.advance;
            if (g.utf8.empty() || g.utf8 == " " || g.utf8 == "\t" || g.utf8 == "\n") {
                continue;
            }
            const double s_eff =
                (txt.side == ir::TextPathSide::Right) ? (arc.total_length() - s_mid) : s_mid;
            bool vis = false;
            PathSample ps = arc.sample(s_eff, txt.path_overflow, vis);
            if (!vis) {
                et.path_clipped = true;
                continue;
            }
            const double ang = ps.angle_deg + (txt.side == ir::TextPathSide::Right ? 180.0 : 0.0);
            et.placed_glyphs.push_back(
                EvaluatedPlacedGlyph{g.utf8, ps.pos.x, ps.pos.y, ang, g.advance, eff_baseline_y});

            Matrix3x3 gm = Matrix3x3::multiply(
                Matrix3x3::translate(ps.pos.x, ps.pos.y),
                Matrix3x3::multiply(Matrix3x3::rotate_deg(ang),
                                    Matrix3x3::translate(-g.advance * 0.5, -eff_baseline_y)));
            const WorldBounds gb = gm.transform_bounds(WorldBounds{0.0, 0.0, g.advance, gh});
            lb = any_glyph ? union_bounds(lb, gb) : gb;
            any_glyph = true;
        }
        out_lb = any_glyph ? lb : WorldBounds{0.0, 0.0, 0.0, et.size_px};
    }

    PatternJitterConfig eval_pattern_jitter_config(const ir::PatternIR& pat,
                                                   const ScopeFrame& scope) {
        PatternJitterConfig cfg;
        auto hctx = make_expr_ctx(scope, expr::Axis::Horizontal, true);
        auto vctx = make_expr_ctx(scope, expr::Axis::Vertical, true);
        if (pat.jitter_x) {
            cfg.jx = eval_length_prop(*pat.jitter_x, hctx).value_or(0.0);
            if (cfg.jx < 0.0) {
                diags_.add_error("E407", "pattern 'jitter_x' must be >= 0", pat.jitter_x->span);
                cfg.jx = 0.0;
            }
        }
        if (pat.jitter_y) {
            cfg.jy = eval_length_prop(*pat.jitter_y, vctx).value_or(0.0);
            if (cfg.jy < 0.0) {
                diags_.add_error("E407", "pattern 'jitter_y' must be >= 0", pat.jitter_y->span);
                cfg.jy = 0.0;
            }
        }
        if (pat.jitter_rotate) {
            cfg.jrot = eval_angle_prop(*pat.jitter_rotate, hctx).value_or(0.0);
            if (cfg.jrot < 0.0) {
                diags_.add_error("E407", "pattern 'jitter_rotate' must be >= 0",
                                 pat.jitter_rotate->span);
                cfg.jrot = 0.0;
            }
        }
        if (pat.jitter_scale) {
            cfg.jscale = eval_number_prop(*pat.jitter_scale, hctx).value_or(0.0);
            if (cfg.jscale < 0.0) {
                diags_.add_error("E407", "pattern 'jitter_scale' must be >= 0",
                                 pat.jitter_scale->span);
                cfg.jscale = 0.0;
            }
        }
        if (pat.seed) {
            cfg.seed = static_cast<int64_t>(
                std::llround(eval_number_prop(*pat.seed, hctx).value_or(0.0)));
        }
        return cfg;
    }

    void evaluate_path_pattern_instances(size_t pat_idx, const ir::PatternIR& pat,
                                         const std::vector<EvaluatedPathCommand>& pcmds,
                                         const ScopeFrame& scope, int pat_depth) {
        constexpr size_t kMaxPatternInstances = 4096;
        const std::string node_id = arena_[pat_idx].node.id;
        const std::string pat_label = node_id.empty() ? std::string("<unnamed>") : node_id;

        ArcLengthPath arc_path(pcmds);
        const double total_len = arc_path.total_length();

        ScopeFrame pscope = scope;
        pscope.ref_w = total_len;
        auto pctx = make_expr_ctx(pscope, expr::Axis::Horizontal, true);

        double path_start_off = 0.0;
        double path_end_off = total_len;
        if (const auto* tr = find_track(scope, node_id, "start_offset")) {
            std::optional<double> bv;
            if (track_uses_base(*tr)) {
                bv = pat.start_offset ? eval_length_prop(*pat.start_offset, pctx).value_or(0.0)
                                      : 0.0;
            }
            path_start_off = eval_track_length(*tr, scope.sampled_time_sec, pctx, bv).value_or(0.0);
        } else if (pat.start_offset) {
            path_start_off = eval_length_prop(*pat.start_offset, pctx).value_or(0.0);
        }
        if (const auto* tr = find_track(scope, node_id, "end_offset")) {
            std::optional<double> bv;
            if (track_uses_base(*tr)) {
                bv = pat.end_offset ? eval_length_prop(*pat.end_offset, pctx).value_or(total_len)
                                    : total_len;
            }
            path_end_off =
                eval_track_length(*tr, scope.sampled_time_sec, pctx, bv).value_or(total_len);
        } else if (pat.end_offset) {
            path_end_off = eval_length_prop(*pat.end_offset, pctx).value_or(total_len);
        }
        const double path_span = path_end_off - path_start_off;

        auto emit_collapsed_warning = [&](size_t count) {
            diags_.add_warning(
                "W411",
                "pattern '" + pat_label + "' end_offset (" +
                    std::to_string(std::lround(path_end_off)) + "px) <= start_offset (" +
                    std::to_string(std::lround(path_start_off)) + "px); all " +
                    std::to_string(count) +
                    " instances collapse to start_offset (note: end_offset is absolute "
                    "from path start and supports '%', e.g. '90%' or '\"100% - 24px\"')",
                pat.end_offset ? pat.end_offset->span : pat.span);
        };

        size_t total_count = 0;
        const bool use_offsets = (pat.mode == ir::PatternMode::Path && !pat.offsets.empty());
        const bool use_step =
            (pat.mode == ir::PatternMode::Path && !use_offsets && pat.path_step.has_value());
        const bool is_items_path = (pat.mode == ir::PatternMode::Items);

        if (use_offsets) {
            if (pat.offsets.size() > kMaxPatternInstances) {
                diags_.add_error("E407", "pattern instance count exceeds maximum limit (4096)",
                                 pat.span);
                return;
            }
            total_count = pat.offsets.size();
        } else if (use_step) {
            const double step_px = eval_length_prop(*pat.path_step, pctx).value_or(0.0);
            if (step_px <= 1e-9) {
                diags_.add_error("E407", "path pattern 'step' must be > 0", pat.path_step->span);
                return;
            }
            if (arc_path.empty()) {
                total_count = 0;
            } else if (path_end_off <= path_start_off + 1e-9) {
                emit_collapsed_warning(1);
                total_count = 1;
            } else {
                const double raw_cnt = std::floor((path_span + 1e-6) / step_px) + 1.0;
                if (raw_cnt > static_cast<double>(kMaxPatternInstances)) {
                    diags_.add_error("E407",
                                     "pattern instance count exceeds maximum limit (4096)",
                                     pat.path_step->span);
                    return;
                }
                total_count = static_cast<size_t>(raw_cnt);
            }
        } else if (is_items_path) {
            if (pat.items.size() > kMaxPatternInstances) {
                diags_.add_error("E407", "pattern instance count exceeds maximum limit (4096)",
                                 pat.span);
                return;
            }
            total_count = pat.items.size();
            bool has_t_col = false;
            for (const auto& row : pat.items) {
                for (const auto& col : row.columns) {
                    if (col.name == "t") {
                        has_t_col = true;
                        break;
                    }
                }
                if (has_t_col) break;
            }
            if (has_t_col && total_count > 1 && !arc_path.empty() &&
                path_end_off <= path_start_off + 1e-9) {
                emit_collapsed_warning(total_count);
            }
        } else {
            const double c_val = pat.count ? eval_number_prop(*pat.count, pctx).value_or(0.0) : 0.0;
            if (c_val < 0.0 || c_val > static_cast<double>(kMaxPatternInstances)) {
                diags_.add_error("E407", "pattern count must be between 0 and 4096", pat.span);
                return;
            }
            total_count = static_cast<size_t>(std::llround(c_val));
            if (total_count > 1 && !arc_path.empty() && path_end_off <= path_start_off + 1e-9) {
                emit_collapsed_warning(total_count);
            }
        }

        std::unordered_set<size_t> skip_set(pat.skip.begin(), pat.skip.end());
        std::unordered_map<size_t, const ir::PatternOverrideIR*> ov_map;
        for (const auto& ov : pat.overrides) ov_map[ov.index] = &ov;

        const std::string pat_prefix =
            node_id.empty()
                ? scope.track_prefix
                : (scope.track_prefix.empty() ? node_id : (scope.track_prefix + "." + node_id));

        std::vector<size_t> ch;
        ch.reserve(total_count);
        size_t kept_index = 0;
        const PatternJitterConfig jit = eval_pattern_jitter_config(pat, scope);

        if (pat.template_node) {
            for (size_t i = 0; i < total_count; ++i) {
                if (skip_set.count(i) > 0) continue;

                const double u =
                    (total_count > 1)
                        ? (static_cast<double>(i) / static_cast<double>(total_count - 1))
                        : 0.0;

                ScopeFrame inst_scope = scope;
                inst_scope.track_prefix = pat_prefix;
                inst_scope.params["i"] = expr::ExprValue::number(static_cast<double>(i));
                inst_scope.params["kept_i"] =
                    expr::ExprValue::number(static_cast<double>(kept_index));
                inst_scope.params["count"] =
                    expr::ExprValue::number(static_cast<double>(total_count));

                auto ihctx = make_expr_ctx(inst_scope, expr::Axis::Horizontal, true);

                double s = 0.0;
                double t_val = u;
                if (use_offsets) {
                    ScopeFrame opscope = inst_scope;
                    opscope.ref_w = total_len;
                    auto opctx = make_expr_ctx(opscope, expr::Axis::Horizontal, true);
                    s = eval_length_prop(pat.offsets[i], opctx).value_or(0.0);
                    t_val = (total_len > 1e-9) ? (s / total_len) : 0.0;
                } else if (is_items_path && i < pat.items.size()) {
                    bind_pattern_item_columns(pat.items[i], inst_scope, ihctx);
                    for (const auto& col : pat.items[i].columns) {
                        if (col.name == "offset") {
                            ScopeFrame opscope = inst_scope;
                            opscope.ref_w = total_len;
                            auto opctx = make_expr_ctx(opscope, expr::Axis::Horizontal, true);
                            s = eval_length_prop(ir::LengthProp::expr(col.value.text,
                                                                      col.value.span),
                                                 opctx)
                                    .value_or(0.0);
                            break;
                        }
                        if (col.name == "t") {
                            ScopeFrame tscope = inst_scope;
                            tscope.ref_w = 1.0;
                            auto tctx = make_expr_ctx(tscope, expr::Axis::Horizontal, true);
                            double t_ratio = 0.0;
                            auto ev =
                                expr::eval_expression(col.value.text, col.value.span, tctx);
                            if (ev.ok()) {
                                if (ev.value().is_number()) {
                                    t_ratio = ev.value().as_number();
                                } else if (ev.value().is_length()) {
                                    t_ratio =
                                        expr::resolve_length_to_px(ev.value().as_length(), tctx);
                                }
                            } else {
                                diags_.append(ev.take_diagnostics());
                            }
                            s = path_start_off + path_span * t_ratio;
                            break;
                        }
                    }
                    t_val = (total_len > 1e-9) ? (s / total_len) : u;
                } else {
                    const double eased_u =
                        pat.spacing_ease.has_value() ? evaluate_easing(*pat.spacing_ease, u) : u;
                    s = path_start_off + path_span * eased_u;
                    t_val = u;
                }

                ++kept_index;

                bool vis = false;
                const PathSample ps = arc_path.sample(s, ir::TextPathOverflow::Extend, vis);
                const double extra_rot = pat.align_rotation ? ps.angle_deg : 0.0;

                inst_scope.params["t"] = expr::ExprValue::number(t_val);
                inst_scope.params["step_x"] =
                    expr::ExprValue::length(ps.pos.x, expr::LengthUnit::Px);
                inst_scope.params["step_y"] =
                    expr::ExprValue::length(ps.pos.y, expr::LengthUnit::Px);
                inst_scope.params["angle"] = expr::ExprValue::angle(ps.angle_deg);

                ir::NodeIR inst_ir = *pat.template_node;
                inst_ir.id = std::to_string(i);
                if (auto oit = ov_map.find(i); oit != ov_map.end()) {
                    apply_pattern_override(inst_ir, *oit->second);
                }

                std::vector<ir::NodeIR> single{std::move(inst_ir)};
                std::vector<size_t> built =
                    build_arena_list(single, inst_scope, pat_idx, pat_depth + 1);
                for (size_t cidx : built) {
                    arena_[cidx].node.path_sample =
                        EvaluatedPathSample{s, ps.pos, ps.pos, ps.angle_deg, ps.angle_deg};
                    if (!arena_[cidx].anchor_link.has_value()) {
                        const double dx =
                            (jit.jx > 0.0) ? (pattern_jitter_sample(jit.seed, i, 0) * jit.jx) : 0.0;
                        const double dy =
                            (jit.jy > 0.0) ? (pattern_jitter_sample(jit.seed, i, 1) * jit.jy) : 0.0;
                        const double drot =
                            (jit.jrot > 0.0) ? (pattern_jitter_sample(jit.seed, i, 2) * jit.jrot)
                                             : 0.0;
                        const double smul =
                            (jit.jscale > 0.0)
                                ? std::max(0.0, 1.0 + pattern_jitter_sample(jit.seed, i, 3) *
                                                          jit.jscale)
                                : 1.0;
                        arena_[cidx].local_x += ps.pos.x + dx;
                        arena_[cidx].local_y += ps.pos.y + dy;
                        arena_[cidx].local_rotate += extra_rot + drot;
                        arena_[cidx].local_sx *= smul;
                        arena_[cidx].local_sy *= smul;
                        arena_[cidx].pattern_align_origin = pat.align_origin;
                        arena_[cidx].pattern_align_anchor = pat.anchor;
                        arena_[cidx].pattern_align_span = pat.anchor_span;
                    }
                    arena_[pat_idx].child_by_id[arena_[cidx].node.id] = cidx;
                    ch.push_back(cidx);
                }
            }
        }
        arena_[pat_idx].child_indices = std::move(ch);
    }

    std::vector<size_t> build_arena_list(const std::vector<ir::NodeIR>& ir_nodes,
                                         const ScopeFrame& scope, size_t parent_idx, int depth) {
        if (depth > kMaxRecursionDepth) {
            diags_.add_error("E403", "maximum component/group recursion depth exceeded", {});
            return {};
        }

        std::vector<size_t> indices;
        indices.reserve(ir_nodes.size());

        auto hctx = make_expr_ctx(scope, expr::Axis::Horizontal, true);
        auto vctx = make_expr_ctx(scope, expr::Axis::Vertical, true);
        auto dctx = make_expr_ctx(scope, expr::Axis::Diagonal, true);

        for (size_t ni = 0; ni < ir_nodes.size(); ++ni) {
            const auto& ir_node = ir_nodes[ni];
            const size_t my_idx = arena_.size();
            arena_.emplace_back();
            arena_[my_idx].parent_idx = parent_idx;
            arena_[my_idx].node.id = ir_node.id;
            const std::string local_key =
                ir_node.id.empty() ? ("_anon_" + std::to_string(ni)) : ir_node.id;
            if (parent_idx != kInvalidArenaIdx && !arena_[parent_idx].qualified_id.empty()) {
                arena_[my_idx].qualified_id = arena_[parent_idx].qualified_id + "." + local_key;
            } else {
                arena_[my_idx].qualified_id =
                    scope.track_prefix.empty() ? local_key : (scope.track_prefix + "." + local_key);
            }
            arena_[my_idx].anchor_link = ir_node.anchor_link;
            arena_[my_idx].origin_ir = ir_node.origin;
            arena_[my_idx].scope_snapshot = scope;
            arena_[my_idx].custom_anchor_irs = ir_node.anchors;

            // Pre-resolve anchor offset in this node's own ScopeFrame.
            if (ir_node.anchor_link.has_value()) {
                const auto& lk = *ir_node.anchor_link;
                if (lk.offset_point_ref.has_value()) {
                    arena_[my_idx].resolved_offset =
                        resolve_point_var(scope, *lk.offset_point_ref).value_or(Vec2{0.0, 0.0});
                } else {
                    const double ox =
                        lk.offset_x ? eval_length_prop(*lk.offset_x, hctx).value_or(0.0) : 0.0;
                    const double oy =
                        lk.offset_y ? eval_length_prop(*lk.offset_y, vctx).value_or(0.0) : 0.0;
                    arena_[my_idx].resolved_offset = Vec2{ox, oy};
                }
            }

            // Optional style defaults (strict E311 on unknown style reference).
            const ir::StyleIR* base_style = nullptr;
            if (ir_node.style_ref.has_value()) {
                auto parsed = pkg::parse_at_ref(*ir_node.style_ref, dep_aliases(*scope.project),
                                                ir_node.span);
                if (!parsed.ok()) {
                    diags_.append(parsed.take_diagnostics());
                } else {
                    const ir::ProjectIR* p =
                        parsed.value().package_alias.empty()
                            ? scope.project
                            : find_project(parsed.value().package_alias);
                    if (!p) {
                        diags_.add_error("E311",
                                         "unknown package '" + parsed.value().package_alias +
                                             "' in style '" + *ir_node.style_ref + "'",
                                         ir_node.span);
                    } else {
                        base_style = p->find_style(parsed.value().resource_id);
                        if (!base_style) {
                            diags_.add_error("E311",
                                             "unknown style '" + *ir_node.style_ref + "'",
                                             ir_node.span);
                        }
                    }
                }
            }

            if (const auto* tr = find_track(scope, ir_node.id, "x")) {
                std::optional<double> bv;
                if (track_uses_base(*tr)) {
                    bv = ir_node.x ? eval_length_prop(*ir_node.x, hctx).value_or(0.0) : 0.0;
                }
                arena_[my_idx].local_x =
                    eval_track_length(*tr, scope.sampled_time_sec, hctx, bv).value_or(0.0);
            } else if (ir_node.x) {
                arena_[my_idx].local_x = eval_length_prop(*ir_node.x, hctx).value_or(0.0);
            }
            if (const auto* tr = find_track(scope, ir_node.id, "y")) {
                std::optional<double> bv;
                if (track_uses_base(*tr)) {
                    bv = ir_node.y ? eval_length_prop(*ir_node.y, vctx).value_or(0.0) : 0.0;
                }
                arena_[my_idx].local_y =
                    eval_track_length(*tr, scope.sampled_time_sec, vctx, bv).value_or(0.0);
            } else if (ir_node.y) {
                arena_[my_idx].local_y = eval_length_prop(*ir_node.y, vctx).value_or(0.0);
            }
            if (const auto* tr = find_track(scope, ir_node.id, "rotate")) {
                std::optional<double> bv;
                if (track_uses_base(*tr)) {
                    bv = ir_node.rotate ? eval_angle_prop(*ir_node.rotate, hctx).value_or(0.0) : 0.0;
                }
                arena_[my_idx].local_rotate =
                    eval_track_angle(*tr, scope.sampled_time_sec, hctx, bv).value_or(0.0);
            } else if (ir_node.rotate) {
                arena_[my_idx].local_rotate = eval_angle_prop(*ir_node.rotate, hctx).value_or(0.0);
            }

            double uniform_scale = 1.0;
            if (const auto* tr = find_track(scope, ir_node.id, "scale")) {
                std::optional<double> bv;
                if (track_uses_base(*tr)) {
                    bv = ir_node.scale ? eval_number_prop(*ir_node.scale, hctx).value_or(1.0) : 1.0;
                }
                uniform_scale =
                    eval_track_number(*tr, scope.sampled_time_sec, hctx, bv).value_or(1.0);
            } else if (ir_node.scale) {
                uniform_scale = eval_number_prop(*ir_node.scale, hctx).value_or(1.0);
            }

            if (const auto* tr = find_track(scope, ir_node.id, "scale_x")) {
                std::optional<double> bv;
                if (track_uses_base(*tr)) {
                    bv = ir_node.scale_x
                             ? eval_number_prop(*ir_node.scale_x, hctx).value_or(uniform_scale)
                             : uniform_scale;
                }
                arena_[my_idx].local_sx =
                    eval_track_number(*tr, scope.sampled_time_sec, hctx, bv).value_or(uniform_scale);
            } else if (ir_node.scale_x) {
                arena_[my_idx].local_sx =
                    eval_number_prop(*ir_node.scale_x, hctx).value_or(uniform_scale);
            } else {
                arena_[my_idx].local_sx = uniform_scale;
            }
            if (const auto* tr = find_track(scope, ir_node.id, "scale_y")) {
                std::optional<double> bv;
                if (track_uses_base(*tr)) {
                    bv = ir_node.scale_y
                             ? eval_number_prop(*ir_node.scale_y, hctx).value_or(uniform_scale)
                             : uniform_scale;
                }
                arena_[my_idx].local_sy =
                    eval_track_number(*tr, scope.sampled_time_sec, hctx, bv).value_or(uniform_scale);
            } else if (ir_node.scale_y) {
                arena_[my_idx].local_sy =
                    eval_number_prop(*ir_node.scale_y, hctx).value_or(uniform_scale);
            } else {
                arena_[my_idx].local_sy = uniform_scale;
            }

            if (const auto* tr = find_track(scope, ir_node.id, "opacity")) {
                std::optional<double> bv;
                if (track_uses_base(*tr)) {
                    if (ir_node.opacity) {
                        bv = eval_number_prop(*ir_node.opacity, hctx).value_or(1.0);
                    } else if (base_style && base_style->opacity) {
                        bv = eval_number_prop(*base_style->opacity, hctx).value_or(1.0);
                    } else {
                        bv = 1.0;
                    }
                }
                arena_[my_idx].node.opacity =
                    eval_track_number(*tr, scope.sampled_time_sec, hctx, bv).value_or(1.0);
            } else if (ir_node.opacity) {
                arena_[my_idx].node.opacity = eval_number_prop(*ir_node.opacity, hctx).value_or(1.0);
            } else if (base_style && base_style->opacity) {
                arena_[my_idx].node.opacity =
                    eval_number_prop(*base_style->opacity, hctx).value_or(1.0);
            }
            if (ir_node.visible) {
                if (ir_node.visible->is_literal()) {
                    arena_[my_idx].node.visible = *ir_node.visible->as_literal();
                } else {
                    auto res = expr::eval_expression(ir_node.visible->as_expr()->text,
                                                     ir_node.visible->span, hctx);
                    if (!res.ok()) {
                        diags_.append(res.take_diagnostics());
                    } else if (!res.value().is_bool()) {
                        diags_.add_error("E302", "'visible' expects a boolean value",
                                         ir_node.visible->span);
                    } else {
                        arena_[my_idx].node.visible = res.value().as_bool();
                    }
                }
            }

            if (ir_node.blend.has_value()) {
                arena_[my_idx].node.blend = *ir_node.blend;
            } else if (base_style && base_style->blend.has_value()) {
                arena_[my_idx].node.blend = *base_style->blend;
            }
            if (!ir_node.effects.empty()) {
                arena_[my_idx].node.effects = eval_effects(ir_node.effects, scope, ir_node.id);
            } else if (base_style && !base_style->effects.empty()) {
                arena_[my_idx].node.effects = eval_effects(base_style->effects, scope, ir_node.id);
            }
            arena_[my_idx].base_style = base_style;
            arena_[my_idx].depth = depth;
            if (!ir_node.deforms.empty()) {
                arena_[my_idx].deform_irs = ir_node.deforms;
                register_node_deforms_meta(scope, ir_node.id, ir_node.deforms);
            }
            if (ir_node.clip_node) {
                if (auto ev = evaluate_isolated_node(*ir_node.clip_node, scope, depth + 1)) {
                    arena_[my_idx].node.clip_node = std::make_shared<EvaluatedNode>(std::move(*ev));
                }
            }
            if (ir_node.clip_ref.has_value()) {
                arena_[my_idx].clip_ref = ir_node.clip_ref;
            }
            if (ir_node.mask.has_value() && ir_node.mask->node) {
                if (auto ev = evaluate_isolated_node(*ir_node.mask->node, scope, depth + 1)) {
                    EvaluatedMask em;
                    em.method = ir_node.mask->method;
                    em.node = std::make_shared<EvaluatedNode>(std::move(*ev));
                    arena_[my_idx].node.mask = std::move(em);
                }
            }

            if (const auto* r = std::get_if<ir::RectIR>(&ir_node.payload)) {
                arena_[my_idx].node.type_name = "rect";
                EvaluatedRect er;
                if (const auto* tr = find_track(scope, ir_node.id, "width")) {
                    std::optional<double> bv;
                    if (track_uses_base(*tr)) bv = eval_length_prop(r->width, hctx).value_or(0.0);
                    er.width = eval_track_length(*tr, scope.sampled_time_sec, hctx, bv).value_or(0.0);
                } else {
                    er.width = eval_length_prop(r->width, hctx).value_or(0.0);
                }
                if (const auto* tr = find_track(scope, ir_node.id, "height")) {
                    std::optional<double> bv;
                    if (track_uses_base(*tr)) bv = eval_length_prop(r->height, vctx).value_or(0.0);
                    er.height = eval_track_length(*tr, scope.sampled_time_sec, vctx, bv).value_or(0.0);
                } else {
                    er.height = eval_length_prop(r->height, vctx).value_or(0.0);
                }
                if (const auto* tr = find_track(scope, ir_node.id, "rx")) {
                    std::optional<double> bv;
                    if (track_uses_base(*tr)) {
                        bv = r->rx ? eval_length_prop(*r->rx, hctx).value_or(0.0) : 0.0;
                    }
                    er.rx = eval_track_length(*tr, scope.sampled_time_sec, hctx, bv).value_or(0.0);
                } else if (r->rx) {
                    er.rx = eval_length_prop(*r->rx, hctx).value_or(0.0);
                }
                if (const auto* tr = find_track(scope, ir_node.id, "ry")) {
                    std::optional<double> bv;
                    if (track_uses_base(*tr)) {
                        bv = r->ry ? eval_length_prop(*r->ry, vctx).value_or(0.0) : 0.0;
                    }
                    er.ry = eval_track_length(*tr, scope.sampled_time_sec, vctx, bv).value_or(0.0);
                } else if (r->ry) {
                    er.ry = eval_length_prop(*r->ry, vctx).value_or(0.0);
                }
                const WorldBounds lb{0.0, 0.0, er.width, er.height};
                arena_[my_idx].node.local_bounds = lb;
                er.fill = resolve_fill(r->fill, base_style, lb, scope, ir_node.id, hctx);
                er.stroke = resolve_stroke(r->stroke, base_style, lb, scope, ir_node.id, er.fill);
                arena_[my_idx].pending_stroke_ir = r->stroke;
                arena_[my_idx].node.payload = std::move(er);
            } else if (const auto* c = std::get_if<ir::CircleIR>(&ir_node.payload)) {
                arena_[my_idx].node.type_name = "circle";
                EvaluatedCircle ec;
                if (const auto* tr = find_track(scope, ir_node.id, "r")) {
                    std::optional<double> bv;
                    if (track_uses_base(*tr)) bv = eval_length_prop(c->r, dctx).value_or(0.0);
                    ec.r = eval_track_length(*tr, scope.sampled_time_sec, dctx, bv).value_or(0.0);
                } else {
                    ec.r = eval_length_prop(c->r, dctx).value_or(0.0);
                }
                const WorldBounds lb{0.0, 0.0, ec.r * 2.0, ec.r * 2.0};
                arena_[my_idx].node.local_bounds = lb;
                ec.fill = resolve_fill(c->fill, base_style, lb, scope, ir_node.id, hctx);
                ec.stroke = resolve_stroke(c->stroke, base_style, lb, scope, ir_node.id, ec.fill);
                arena_[my_idx].pending_stroke_ir = c->stroke;
                arena_[my_idx].node.payload = std::move(ec);
            } else if (const auto* e = std::get_if<ir::EllipseIR>(&ir_node.payload)) {
                arena_[my_idx].node.type_name = "ellipse";
                EvaluatedEllipse ee;
                if (const auto* tr = find_track(scope, ir_node.id, "rx")) {
                    std::optional<double> bv;
                    if (track_uses_base(*tr)) bv = eval_length_prop(e->rx, hctx).value_or(0.0);
                    ee.rx = eval_track_length(*tr, scope.sampled_time_sec, hctx, bv).value_or(0.0);
                } else {
                    ee.rx = eval_length_prop(e->rx, hctx).value_or(0.0);
                }
                if (const auto* tr = find_track(scope, ir_node.id, "ry")) {
                    std::optional<double> bv;
                    if (track_uses_base(*tr)) bv = eval_length_prop(e->ry, vctx).value_or(0.0);
                    ee.ry = eval_track_length(*tr, scope.sampled_time_sec, vctx, bv).value_or(0.0);
                } else {
                    ee.ry = eval_length_prop(e->ry, vctx).value_or(0.0);
                }
                const WorldBounds lb{0.0, 0.0, ee.rx * 2.0, ee.ry * 2.0};
                arena_[my_idx].node.local_bounds = lb;
                ee.fill = resolve_fill(e->fill, base_style, lb, scope, ir_node.id, hctx);
                ee.stroke = resolve_stroke(e->stroke, base_style, lb, scope, ir_node.id, ee.fill);
                arena_[my_idx].pending_stroke_ir = e->stroke;
                arena_[my_idx].node.payload = std::move(ee);
            } else if (const auto* l = std::get_if<ir::LineIR>(&ir_node.payload)) {
                arena_[my_idx].node.type_name = "line";
                EvaluatedLine el;
                el.x1 = eval_length_prop(l->x1, hctx).value_or(0.0);
                el.y1 = eval_length_prop(l->y1, vctx).value_or(0.0);
                el.x2 = eval_length_prop(l->x2, hctx).value_or(0.0);
                el.y2 = eval_length_prop(l->y2, vctx).value_or(0.0);
                const double min_x = std::min(el.x1, el.x2);
                const double min_y = std::min(el.y1, el.y2);
                const WorldBounds lb{min_x, min_y, std::fabs(el.x2 - el.x1),
                                     std::fabs(el.y2 - el.y1)};
                arena_[my_idx].node.local_bounds = lb;
                el.stroke =
                    resolve_stroke(l->stroke, base_style, lb, scope, ir_node.id, std::nullopt);
                arena_[my_idx].pending_stroke_ir = l->stroke;
                arena_[my_idx].node.payload = std::move(el);
            } else if (const auto* poly = std::get_if<ir::PolygonIR>(&ir_node.payload)) {
                arena_[my_idx].node.type_name = "polygon";
                EvaluatedPolygon ep;
                bool any = false;
                double min_x = 0, max_x = 0, min_y = 0, max_y = 0;
                for (const auto& pt : poly->points) {
                    double px = 0.0;
                    double py = 0.0;
                    if (pt.point_ref.has_value()) {
                        const Vec2 v = resolve_point_var(scope, *pt.point_ref).value_or(Vec2{0, 0});
                        px = v.x;
                        py = v.y;
                    } else {
                        px = eval_length_prop(pt.x, hctx).value_or(0.0);
                        py = eval_length_prop(pt.y, vctx).value_or(0.0);
                    }
                    ep.points.push_back(Vec2{px, py});
                    if (!any) {
                        min_x = max_x = px;
                        min_y = max_y = py;
                        any = true;
                    } else {
                        min_x = std::min(min_x, px);
                        max_x = std::max(max_x, px);
                        min_y = std::min(min_y, py);
                        max_y = std::max(max_y, py);
                    }
                }
                const WorldBounds lb =
                    any ? WorldBounds{min_x, min_y, max_x - min_x, max_y - min_y} : WorldBounds{};
                arena_[my_idx].node.local_bounds = lb;
                ep.fill = resolve_fill(poly->fill, base_style, lb, scope, ir_node.id, hctx);
                ep.stroke =
                    resolve_stroke(poly->stroke, base_style, lb, scope, ir_node.id, ep.fill);
                arena_[my_idx].pending_stroke_ir = poly->stroke;
                arena_[my_idx].node.payload = std::move(ep);
            } else if (const auto* path = std::get_if<ir::PathIR>(&ir_node.payload)) {
                arena_[my_idx].node.type_name = "path";
                if (path->path.is_segments()) {
                    arena_[my_idx].deferred_path_ir = *path;
                    arena_[my_idx].node.payload = EvaluatedPath{};
                } else {
                    EvaluatedPath ep;
                    if (path->path.is_svg_d()) {
                        const auto& d_prop = std::get<ir::StringProp>(path->path.data);
                        bool str_err = false;
                        const std::string d_str = eval_path_string_prop(d_prop, hctx, &str_err);
                        if (!str_err) {
                            std::string path_err;
                            ep.commands = parse_svg_path_d_checked(d_str, path_err);
                            if (!path_err.empty()) {
                                diags_.add_error("E222", "invalid path 'd': " + path_err,
                                                 d_prop.span);
                            }
                        }
                    } else if (path->path.is_command_table()) {
                        for (const auto& cmd :
                             std::get<std::vector<ir::PathCommandIR>>(path->path.data)) {
                            ep.commands.push_back(EvaluatedPathCommand{
                                cmd.op,
                                eval_number_prop(cmd.x1, hctx).value_or(0.0),
                                eval_number_prop(cmd.y1, vctx).value_or(0.0),
                                eval_number_prop(cmd.x2, hctx).value_or(0.0),
                                eval_number_prop(cmd.y2, vctx).value_or(0.0),
                                eval_number_prop(cmd.x, hctx).value_or(0.0),
                                eval_number_prop(cmd.y, vctx).value_or(0.0),
                            });
                        }
                    } else if (path->path.is_points()) {
                        const auto& ppts = std::get<ir::PathPointsIR>(path->path.data);
                        std::vector<EvaluatedSplinePoint> epts;
                        epts.reserve(ppts.points.size());
                        std::unordered_set<std::string> pid_set;
                        for (const auto& pt : ppts.points) {
                            double px = 0.0;
                            double py = 0.0;
                            if (pt.point_ref.has_value()) {
                                const Vec2 v =
                                    resolve_point_var(scope, *pt.point_ref).value_or(Vec2{0, 0});
                                px = v.x;
                                py = v.y;
                            } else {
                                px = eval_length_prop(pt.x, hctx).value_or(0.0);
                                py = eval_length_prop(pt.y, vctx).value_or(0.0);
                            }
                            if (const auto* tr =
                                    find_track(scope, ir_node.id, "points." + pt.id + ".x")) {
                                std::optional<double> bv =
                                    track_uses_base(*tr) ? std::optional<double>(px) : std::nullopt;
                                px = eval_track_length(*tr, scope.sampled_time_sec, hctx, bv)
                                         .value_or(px);
                            }
                            if (const auto* tr =
                                    find_track(scope, ir_node.id, "points." + pt.id + ".y")) {
                                std::optional<double> bv =
                                    track_uses_base(*tr) ? std::optional<double>(py) : std::nullopt;
                                py = eval_track_length(*tr, scope.sampled_time_sec, vctx, bv)
                                         .value_or(py);
                            }

                            auto eval_opt_handle = [&](const std::optional<ir::LengthProp>& hx,
                                                       const std::optional<ir::LengthProp>& hy,
                                                       const std::string& sx,
                                                       const std::string& sy)
                                -> std::optional<Vec2> {
                                const auto* trx = find_track(scope, ir_node.id, sx);
                                const auto* try_ = find_track(scope, ir_node.id, sy);
                                if (!hx && !hy && !trx && !try_) return std::nullopt;
                                double vx = hx ? eval_length_prop(*hx, hctx).value_or(0.0) : 0.0;
                                double vy = hy ? eval_length_prop(*hy, vctx).value_or(0.0) : 0.0;
                                if (trx) {
                                    std::optional<double> bv = track_uses_base(*trx)
                                                                   ? std::optional<double>(vx)
                                                                   : std::nullopt;
                                    vx = eval_track_length(*trx, scope.sampled_time_sec, hctx, bv)
                                             .value_or(vx);
                                }
                                if (try_) {
                                    std::optional<double> bv = track_uses_base(*try_)
                                                                   ? std::optional<double>(vy)
                                                                   : std::nullopt;
                                    vy = eval_track_length(*try_, scope.sampled_time_sec, vctx, bv)
                                             .value_or(vy);
                                }
                                return Vec2{vx, vy};
                            };

                            EvaluatedSplinePoint esp;
                            esp.pos = Vec2{px, py};
                            esp.in_rel = eval_opt_handle(pt.in_x, pt.in_y,
                                                         "points." + pt.id + ".in_x",
                                                         "points." + pt.id + ".in_y");
                            esp.out_rel = eval_opt_handle(pt.out_x, pt.out_y,
                                                          "points." + pt.id + ".out_x",
                                                          "points." + pt.id + ".out_y");
                            epts.push_back(esp);
                            pid_set.insert(pt.id);
                        }
                        if (!ir_node.id.empty()) {
                            const std::string qpath =
                                scope.track_prefix.empty()
                                    ? ir_node.id
                                    : (scope.track_prefix + "." + ir_node.id);
                            path_point_ids_[ir_node.id] = pid_set;
                            path_point_ids_[qpath] = std::move(pid_set);
                        }
                        ep.commands = build_spline_path_commands(epts, ppts.curve, ppts.closed);
                    }
                    const WorldBounds lb = compute_path_bounds(ep.commands);
                    arena_[my_idx].node.local_bounds = lb;
                    ep.fill_rule = path->fill_rule.value_or(
                        (base_style && base_style->fill_rule) ? *base_style->fill_rule
                                                              : ir::FillRule::NonZero);
                    ep.fill = resolve_fill(path->fill, base_style, lb, scope, ir_node.id, hctx);
                    ep.stroke =
                        resolve_stroke(path->stroke, base_style, lb, scope, ir_node.id, ep.fill);
                    arena_[my_idx].pending_stroke_ir = path->stroke;
                    arena_[my_idx].node.payload = std::move(ep);
                }
            } else if (const auto* txt = std::get_if<ir::TextIR>(&ir_node.payload)) {
                arena_[my_idx].node.type_name = "text";
                EvaluatedText et;
                et.source_span = ir_node.span;
                et.content = eval_string_prop(txt->content, hctx);
                if (txt->size) et.size_px = eval_length_prop(*txt->size, vctx).value_or(16.0);
                else if (base_style && base_style->font_size) {
                    et.size_px = eval_length_prop(*base_style->font_size, vctx).value_or(16.0);
                }
                if (txt->font) {
                    et.font_ref = *txt->font;
                    et.font_path = resolve_font_path(scope, *txt->font, ir_node.span);
                } else if (base_style && base_style->font) {
                    et.font_ref = *base_style->font;
                    et.font_path = resolve_font_path(scope, *base_style->font, ir_node.span);
                }

                if (txt->text_align) et.text_align = *txt->text_align;
                else if (base_style && base_style->text_align) {
                    et.text_align = *base_style->text_align;
                }
                if (txt->max_width) {
                    et.max_width = std::max(0.0, eval_length_prop(*txt->max_width, hctx).value_or(0.0));
                }
                if (txt->max_height) {
                    et.max_height =
                        std::max(0.0, eval_length_prop(*txt->max_height, vctx).value_or(0.0));
                }
                if (txt->wrap) et.wrap = *txt->wrap;
                else if (base_style && base_style->wrap) et.wrap = *base_style->wrap;
                else if (et.max_width > 0.0) et.wrap = ir::TextWrapMode::Word;
                else et.wrap = ir::TextWrapMode::None;

                if (txt->text_box) et.text_box = *txt->text_box;
                else if (base_style && base_style->text_box) et.text_box = *base_style->text_box;
                else et.text_box = ir::TextBoxMode::Cap;

                TextFontMetrics fm{};
                measurer_->measure_font_metrics(et.font_path, et.size_px, fm);
                const double native_advance_px = (fm.advance > 1e-6) ? fm.advance : et.size_px;
                expr::ExprContext lh_ctx = make_expr_ctx(scope, expr::Axis::Vertical, false);
                lh_ctx.em_px = et.size_px;

                double resolved_advance_px = native_advance_px;
                if (const auto* tr = find_track(scope, ir_node.id, "line_height")) {
                    std::optional<std::pair<bool, double>> bv;
                    if (track_uses_base(*tr)) {
                        if (txt->line_height) bv = eval_line_height_val(*txt->line_height, lh_ctx);
                        else if (base_style && base_style->line_height) {
                            bv = eval_line_height_val(*base_style->line_height, lh_ctx);
                        } else {
                            bv = std::pair<bool, double>{false, 1.0};
                        }
                    }
                    resolved_advance_px =
                        eval_track_line_height(*tr, scope.sampled_time_sec, lh_ctx,
                                               native_advance_px, bv)
                            .value_or(native_advance_px);
                } else if (txt->line_height) {
                    if (auto lv = eval_line_height_val(*txt->line_height, lh_ctx)) {
                        resolved_advance_px = lv->first ? lv->second : (lv->second * native_advance_px);
                    }
                } else if (base_style && base_style->line_height) {
                    if (auto lv = eval_line_height_val(*base_style->line_height, lh_ctx)) {
                        resolved_advance_px = lv->first ? lv->second : (lv->second * native_advance_px);
                    }
                }
                et.line_advance_px = std::max(0.0, resolved_advance_px);
                et.line_height =
                    (native_advance_px > 1e-6) ? (et.line_advance_px / native_advance_px) : 1.0;

                if (const auto* tr = find_track(scope, ir_node.id, "letter_spacing")) {
                    std::optional<double> bv;
                    if (track_uses_base(*tr)) {
                        if (txt->letter_spacing) bv = eval_number_prop(*txt->letter_spacing, hctx).value_or(1.0);
                        else if (base_style && base_style->letter_spacing) {
                            bv = eval_number_prop(*base_style->letter_spacing, hctx).value_or(1.0);
                        } else bv = 1.0;
                    }
                    et.letter_spacing =
                        std::max(0.0, eval_track_number(*tr, scope.sampled_time_sec, hctx, bv).value_or(1.0));
                } else if (txt->letter_spacing) {
                    et.letter_spacing =
                        std::max(0.0, eval_number_prop(*txt->letter_spacing, hctx).value_or(1.0));
                } else if (base_style && base_style->letter_spacing) {
                    et.letter_spacing =
                        std::max(0.0, eval_number_prop(*base_style->letter_spacing, hctx).value_or(1.0));
                }

                if (txt->italic) {
                    et.italic = std::clamp(eval_number_prop(*txt->italic, hctx).value_or(0.0), 0.0, 0.5);
                } else if (base_style && base_style->italic) {
                    et.italic =
                        std::clamp(eval_number_prop(*base_style->italic, hctx).value_or(0.0), 0.0, 0.5);
                }

                WorldBounds lb{};
                if (txt->path.has_value()) {
                    bool str_err = false;
                    const std::string path_str = eval_path_string_prop(*txt->path, hctx, &str_err);
                    std::string_view trimmed_p = path_str;
                    while (!trimmed_p.empty() && (trimmed_p.front() == ' ' || trimmed_p.front() == '\t')) {
                        trimmed_p.remove_prefix(1);
                    }
                    if (!str_err && trimmed_p.starts_with('#')) {
                        et.on_path = true;
                        arena_[my_idx].deferred_text_ir = *txt;
                        arena_[my_idx].node.payload = std::move(et);
                        if (arena_[my_idx].has_explicit_bounds) {
                            eval_custom_anchors(ir_node.anchors, WorldBounds{}, scope,
                                                arena_[my_idx].node.anchors);
                        }
                        indices.push_back(my_idx);
                        continue;
                    }
                    et.on_path = true;
                    std::string path_err;
                    const auto cmds = str_err ? std::vector<EvaluatedPathCommand>{}
                                              : parse_svg_path_d_checked(path_str, path_err);
                    if (!str_err && !path_err.empty()) {
                        diags_.add_error("E222", "invalid text 'path': " + path_err,
                                         txt->path->span);
                    }
                    layout_text_on_path(ir_node.id, *txt, cmds, scope, base_style, et, lb);
                } else {
                    if (const auto* tr = find_track(scope, ir_node.id, "start_offset")) {
                        et.start_offset_px =
                            eval_track_length(*tr, scope.sampled_time_sec, hctx).value_or(0.0);
                    }
                    TextLayoutOptions opts;
                    opts.max_width = et.max_width;
                    opts.max_height = et.max_height;
                    opts.wrap = et.wrap;
                    opts.align = et.text_align;
                    opts.letter_spacing = et.letter_spacing;
                    opts.line_height = et.line_height;
                    opts.italic = et.italic;
                    const TextBounds tb =
                        measurer_->measure(et.font_path, et.size_px, et.content, opts);
                    et.text_offset_y = compute_text_box_offset_y(et.font_path, et.size_px, fm, tb,
                                                                 et.text_box);
                    lb = WorldBounds{tb.x, tb.y + et.text_offset_y, tb.w, tb.h};
                    if (!et.content.empty()) {
                        if (et.max_height > 0.0) {
                            TextLayoutOptions unc_opts = opts;
                            unc_opts.max_height = 0.0;
                            const TextBounds unc_tb = measurer_->measure(
                                et.font_path, et.size_px, et.content, unc_opts);
                            et.measured_height =
                                std::max(unc_tb.h, unc_tb.y + et.text_offset_y + unc_tb.h);
                        } else {
                            et.measured_height =
                                std::max(tb.h, tb.y + et.text_offset_y + tb.h);
                        }
                    }
                }

                arena_[my_idx].node.local_bounds = lb;
                et.fill = resolve_fill(txt->fill, base_style, lb, scope, ir_node.id, hctx);
                et.stroke = resolve_stroke(txt->stroke, base_style, lb, scope, ir_node.id, et.fill,
                                           /*is_text_node=*/true);
                arena_[my_idx].node.payload = std::move(et);
            } else if (const auto* img = std::get_if<ir::ImageIR>(&ir_node.payload)) {
                arena_[my_idx].node.type_name = "image";
                EvaluatedImage ei;
                ei.fit = img->fit;
                ei.filter = img->filter;
                const std::string src = eval_string_prop(img->src, hctx);
                ImageSize nat{};
                if (resolve_and_probe_image(scope, src, ir_node.span, ei.src_path, nat)) {
                    ei.natural_w = nat.width;
                    ei.natural_h = nat.height;
                }
                const auto* tr_w = find_track(scope, ir_node.id, "width");
                const auto* tr_h = find_track(scope, ir_node.id, "height");
                const bool has_w = tr_w || img->width.has_value();
                const bool has_h = tr_h || img->height.has_value();
                if (has_w) {
                    if (tr_w) {
                        std::optional<double> bv;
                        if (track_uses_base(*tr_w)) {
                            bv = img->width ? eval_length_prop(*img->width, hctx).value_or(ei.natural_w)
                                            : ei.natural_w;
                        }
                        ei.width = eval_track_length(*tr_w, scope.sampled_time_sec, hctx, bv).value_or(0.0);
                    } else {
                        ei.width = eval_length_prop(*img->width, hctx).value_or(0.0);
                    }
                }
                if (has_h) {
                    if (tr_h) {
                        std::optional<double> bv;
                        if (track_uses_base(*tr_h)) {
                            bv = img->height ? eval_length_prop(*img->height, vctx).value_or(ei.natural_h)
                                             : ei.natural_h;
                        }
                        ei.height = eval_track_length(*tr_h, scope.sampled_time_sec, vctx, bv).value_or(0.0);
                    } else {
                        ei.height = eval_length_prop(*img->height, vctx).value_or(0.0);
                    }
                }
                if (!has_w && !has_h) {
                    ei.width = ei.natural_w;
                    ei.height = ei.natural_h;
                } else if (has_w && !has_h && ei.natural_w > 0.0) {
                    ei.height = ei.width * (ei.natural_h / ei.natural_w);
                } else if (!has_w && has_h && ei.natural_h > 0.0) {
                    ei.width = ei.height * (ei.natural_w / ei.natural_h);
                }
                ei.align_x = eval_align_ratio(img->align_x, scope, expr::Axis::Horizontal, 0.5);
                ei.align_y = eval_align_ratio(img->align_y, scope, expr::Axis::Vertical, 0.5);
                arena_[my_idx].node.local_bounds = WorldBounds{0.0, 0.0, ei.width, ei.height};
                arena_[my_idx].node.payload = std::move(ei);
            } else if (const auto* grp = std::get_if<ir::GroupIR>(&ir_node.payload)) {
                arena_[my_idx].node.type_name = "group";
                ScopeFrame child_scope = scope;
                double explicit_w = 0.0, explicit_h = 0.0;
                bool has_explicit = false;
                const auto* tr_w = find_track(scope, ir_node.id, "width");
                const auto* tr_h = find_track(scope, ir_node.id, "height");
                if ((grp->width || tr_w) && (grp->height || tr_h)) {
                    if (tr_w) {
                        std::optional<double> bv;
                        if (track_uses_base(*tr_w)) {
                            bv = grp->width ? eval_length_prop(*grp->width, hctx).value_or(0.0) : 0.0;
                        }
                        explicit_w = eval_track_length(*tr_w, scope.sampled_time_sec, hctx, bv).value_or(0.0);
                    } else {
                        explicit_w = eval_length_prop(*grp->width, hctx).value_or(0.0);
                    }
                    if (tr_h) {
                        std::optional<double> bv;
                        if (track_uses_base(*tr_h)) {
                            bv = grp->height ? eval_length_prop(*grp->height, vctx).value_or(0.0) : 0.0;
                        }
                        explicit_h = eval_track_length(*tr_h, scope.sampled_time_sec, vctx, bv).value_or(0.0);
                    } else {
                        explicit_h = eval_length_prop(*grp->height, vctx).value_or(0.0);
                    }
                    child_scope.ref_w = explicit_w;
                    child_scope.ref_h = explicit_h;
                    has_explicit = true;
                }
                EvaluatedGroup eg;
                if (const auto* tr = find_track(scope, ir_node.id, "rx")) {
                    std::optional<double> bv;
                    if (track_uses_base(*tr)) {
                        bv = grp->rx ? eval_length_prop(*grp->rx, hctx).value_or(0.0) : 0.0;
                    }
                    eg.rx = eval_track_length(*tr, scope.sampled_time_sec, hctx, bv).value_or(0.0);
                } else if (grp->rx) {
                    eg.rx = eval_length_prop(*grp->rx, hctx).value_or(0.0);
                }
                if (const auto* tr = find_track(scope, ir_node.id, "ry")) {
                    std::optional<double> bv;
                    if (track_uses_base(*tr)) {
                        bv = grp->ry ? eval_length_prop(*grp->ry, vctx).value_or(0.0) : 0.0;
                    }
                    eg.ry = eval_track_length(*tr, scope.sampled_time_sec, vctx, bv).value_or(0.0);
                } else if (grp->ry) {
                    eg.ry = eval_length_prop(*grp->ry, vctx).value_or(0.0);
                }
                if (grp->clip) {
                    if (!has_explicit) {
                        diags_.add_error(
                            "E221",
                            "group with 'clip: true' requires explicit 'width' and 'height'",
                            ir_node.span);
                    } else {
                        eg.clip_to_bounds = true;
                        eg.clip_w = explicit_w;
                        eg.clip_h = explicit_h;
                    }
                }
                arena_[my_idx].has_explicit_bounds = has_explicit;
                if (has_explicit) {
                    arena_[my_idx].node.local_bounds = WorldBounds{0.0, 0.0, explicit_w, explicit_h};
                }
                arena_[my_idx].node.payload = std::move(eg);
                if (!ir_node.id.empty()) {
                    child_scope.track_prefix = scope.track_prefix.empty()
                                                   ? ir_node.id
                                                   : (scope.track_prefix + "." + ir_node.id);
                }
                std::vector<size_t> ch =
                    build_arena_list(grp->children, child_scope, my_idx, depth + 1);
                for (size_t cidx : ch) {
                    if (!arena_[cidx].node.id.empty()) {
                        arena_[my_idx].child_by_id[arena_[cidx].node.id] = cidx;
                    }
                }
                arena_[my_idx].child_indices = std::move(ch);
            } else if (const auto* use = std::get_if<ir::UseIR>(&ir_node.payload)) {
                arena_[my_idx].node.type_name = "use";
                auto comp = resolve_graphic_ref(*scope.project, scope.graphic_id, use->ref,
                                                use->ref_span);
                EvaluatedGroup eg;
                bool has_explicit = false;
                WorldBounds comp_bounds{};
                if (comp.has_value()) {
                    const std::string cycle_key =
                        comp->first->root_dir.string() + "::" + comp->second->canonical_id;
                    if (active_components_.count(cycle_key) > 0) {
                        diags_.add_error("E403",
                                         "circular component instantiation involving '" + use->ref +
                                             "'",
                                         use->ref_span);
                    } else {
                        active_components_.insert(cycle_key);
                        ScopeFrame comp_scope;
                        comp_scope.project = comp->first;
                        comp_scope.graphic_id = comp->second->canonical_id;
                        comp_scope.source_dir = fs::path(comp->second->source_file).parent_path();
                        comp_scope.active_palette = scope.active_palette;
                        comp_scope.palette_failed = scope.palette_failed;
                        comp_scope.ref_w = scope.ref_w;
                        comp_scope.ref_h = scope.ref_h;
                        comp_scope.tracks = scope.tracks;
                        comp_scope.sampled_time_sec = scope.sampled_time_sec;
                        comp_scope.duration_sec = scope.duration_sec;

                        bind_graphic_params(*comp->second, use->with, {}, scope, comp_scope,
                                            *scope.project, use->ref_span);
                        audit_graphic_ergonomics(*comp->second, *comp->first);
                        for (const auto& sb : use->slots) {
                            comp_scope.slots[sb.name] = &sb;
                        }

                        auto deferred_comp_vars = eval_graphic_vars_pre_bounds(
                            comp->second->vars, comp_scope, /*check_artboard=*/false);

                        if (comp->second->bounds.has_value() && !comp->second->bounds->is_auto) {
                            auto cw = eval_length_prop(
                                          comp->second->bounds->width,
                                          make_expr_ctx(comp_scope, expr::Axis::Horizontal, true))
                                          .value_or(0.0);
                            auto ch_h = eval_length_prop(
                                            comp->second->bounds->height,
                                            make_expr_ctx(comp_scope, expr::Axis::Vertical, true))
                                            .value_or(0.0);
                            comp_scope.ref_w = cw;
                            comp_scope.ref_h = ch_h;
                            comp_bounds = WorldBounds{0.0, 0.0, cw, ch_h};
                            has_explicit = true;
                        }

                        eval_graphic_vars_deferred(deferred_comp_vars, comp_scope);

                        arena_[my_idx].has_explicit_bounds = has_explicit;
                        arena_[my_idx].node.local_bounds = comp_bounds;
                        arena_[my_idx].comp_anchor_irs = comp->second->anchors;
                        arena_[my_idx].comp_scope_snapshot = comp_scope;
                        arena_[my_idx].node.payload = std::move(eg);

                        {
                            auto& prov = arena_[my_idx].node.provenance;
                            prov.has_explicit_bounds = has_explicit;
                            prov.has_use_overrides = !use->with.empty() || !use->slots.empty();
                            prov.source_stem = fs::path(comp->second->canonical_id).stem().string();
                            if (comp->first == &root_project_) {
                                prov.canonical_use_ref = "@art/" + comp->second->canonical_id;
                            } else {
                                for (const auto& [alias, proj_ptr] : projects_) {
                                    if (proj_ptr == comp->first) {
                                        prov.canonical_use_ref =
                                            "@" + alias + "/" + comp->second->canonical_id;
                                        break;
                                    }
                                }
                            }
                            if (!comp->second->params.empty() ||
                                comp->second->timeline.has_value() ||
                                options_.palette_override.has_value() || !scope.tracks.empty()) {
                                prov.has_dynamic_subtree = true;
                            }
                        }

                        std::vector<size_t> ch =
                            build_arena_list(comp->second->nodes, comp_scope, my_idx, depth + 1);
                        for (size_t cidx : ch) {
                            if (!arena_[cidx].node.id.empty()) {
                                arena_[my_idx].child_by_id[arena_[cidx].node.id] = cidx;
                            }
                        }
                        arena_[my_idx].child_indices = std::move(ch);
                        active_components_.erase(cycle_key);
                    }
                } else {
                    arena_[my_idx].node.payload = std::move(eg);
                }
            } else if (const auto* slot = std::get_if<ir::SlotIR>(&ir_node.payload)) {
                arena_[my_idx].node.type_name = "group";
                arena_[my_idx].has_explicit_bounds = false;
                arena_[my_idx].node.payload = EvaluatedGroup{};
                std::vector<size_t> ch;
                if (auto it = scope.slots.find(slot->name); it != scope.slots.end()) {
                    ScopeFrame slot_scope = scope;
                    if (slot_owner_project_) {
                        slot_scope.project = slot_owner_project_;
                        slot_scope.graphic_id = slot_owner_graphic_id_;
                    }
                    ch = build_arena_list(it->second->nodes, slot_scope, my_idx, depth + 1);
                } else {
                    ch = build_arena_list(slot->fallback, scope, my_idx, depth + 1);
                }
                for (size_t cidx : ch) {
                    if (!arena_[cidx].node.id.empty()) {
                        arena_[my_idx].child_by_id[arena_[cidx].node.id] = cidx;
                    }
                }
                arena_[my_idx].child_indices = std::move(ch);
            } else if (const auto* pat = std::get_if<ir::PatternIR>(&ir_node.payload)) {
                arena_[my_idx].node.type_name = "pattern";
                arena_[my_idx].has_explicit_bounds = false;
                arena_[my_idx].node.payload = EvaluatedGroup{};

                // Path-based patterns (`mode: path` and `mode: items` + `path:`) share one helper
                // and defer live `#path_id` references until `resolve_geometry`.
                if ((pat->mode == ir::PatternMode::Path || pat->mode == ir::PatternMode::Items) &&
                    pat->path.has_value()) {
                    bool str_err = false;
                    const std::string pstr = eval_path_string_prop(*pat->path, hctx, &str_err);
                    std::string_view trimmed_p = pstr;
                    while (!trimmed_p.empty() &&
                           (trimmed_p.front() == ' ' || trimmed_p.front() == '\t')) {
                        trimmed_p.remove_prefix(1);
                    }
                    if (!str_err && trimmed_p.starts_with('#')) {
                        arena_[my_idx].deferred_pattern_ir = *pat;
                        indices.push_back(my_idx);
                        continue;
                    }
                    std::string path_err;
                    const auto pcmds = str_err ? std::vector<EvaluatedPathCommand>{}
                                               : parse_svg_path_d_checked(pstr, path_err);
                    if (!str_err && !path_err.empty()) {
                        diags_.add_error("E222", "invalid pattern 'path': " + path_err,
                                         pat->path->span);
                    }
                    evaluate_path_pattern_instances(my_idx, *pat, pcmds, scope, depth);
                    indices.push_back(my_idx);
                    continue;
                }

                constexpr size_t kMaxPatternInstances = 4096;
                size_t total_count = 0;
                size_t grid_rows = 0;
                size_t grid_cols = 0;

                if (pat->mode == ir::PatternMode::Items) {
                    if (pat->items.size() > kMaxPatternInstances) {
                        diags_.add_error("E407",
                                         "pattern instance count exceeds maximum limit (4096)",
                                         pat->span);
                    } else {
                        total_count = pat->items.size();
                    }
                } else if (pat->mode == ir::PatternMode::Grid) {
                    const double r_val =
                        pat->rows ? eval_number_prop(*pat->rows, hctx).value_or(0.0) : 0.0;
                    const double c_val =
                        pat->cols ? eval_number_prop(*pat->cols, hctx).value_or(0.0) : 0.0;
                    if (r_val < 0.0 || c_val < 0.0) {
                        diags_.add_error("E407", "grid pattern rows/cols must be >= 0", pat->span);
                    } else {
                        grid_rows = static_cast<size_t>(std::llround(r_val));
                        grid_cols = static_cast<size_t>(std::llround(c_val));
                        if (grid_rows > 0 && grid_cols > kMaxPatternInstances / grid_rows) {
                            diags_.add_error("E407",
                                             "pattern instance count exceeds maximum limit (4096)",
                                             pat->span);
                            grid_rows = 0;
                            grid_cols = 0;
                        }
                        total_count = grid_rows * grid_cols;
                    }
                } else if (pat->mode == ir::PatternMode::Polar && !pat->items.empty()) {
                    if (pat->items.size() > kMaxPatternInstances) {
                        diags_.add_error("E407",
                                         "pattern instance count exceeds maximum limit (4096)",
                                         pat->span);
                    } else {
                        total_count = pat->items.size();
                    }
                } else {
                    const double c_val =
                        pat->count ? eval_number_prop(*pat->count, hctx).value_or(0.0) : 0.0;
                    if (c_val < 0.0 || c_val > static_cast<double>(kMaxPatternInstances)) {
                        diags_.add_error("E407",
                                         "pattern count must be between 0 and 4096", pat->span);
                    } else {
                        total_count = static_cast<size_t>(std::llround(c_val));
                    }
                }

                // Pre-resolve polar start_angle & sweep (animatable).
                double polar_start_deg = 0.0;
                double polar_sweep_deg = 360.0;
                if (pat->mode == ir::PatternMode::Polar) {
                    if (const auto* tr = find_track(scope, ir_node.id, "start_angle")) {
                        std::optional<double> bv;
                        if (track_uses_base(*tr)) {
                            bv = pat->start_angle
                                     ? eval_angle_prop(*pat->start_angle, hctx).value_or(0.0)
                                     : 0.0;
                        }
                        polar_start_deg =
                            eval_track_angle(*tr, scope.sampled_time_sec, hctx, bv).value_or(0.0);
                    } else if (pat->start_angle) {
                        polar_start_deg = eval_angle_prop(*pat->start_angle, hctx).value_or(0.0);
                    }
                    if (const auto* tr = find_track(scope, ir_node.id, "sweep")) {
                        std::optional<double> bv;
                        if (track_uses_base(*tr)) {
                            bv = pat->sweep ? eval_angle_prop(*pat->sweep, hctx).value_or(360.0)
                                            : 360.0;
                        }
                        polar_sweep_deg =
                            eval_track_angle(*tr, scope.sampled_time_sec, hctx, bv).value_or(360.0);
                    } else if (pat->sweep) {
                        polar_sweep_deg = eval_angle_prop(*pat->sweep, hctx).value_or(360.0);
                    }
                }

                std::unordered_set<size_t> skip_set(pat->skip.begin(), pat->skip.end());
                std::unordered_map<size_t, const ir::PatternOverrideIR*> ov_map;
                for (const auto& ov : pat->overrides) {
                    ov_map[ov.index] = &ov;
                }

                const std::string pat_prefix =
                    ir_node.id.empty()
                        ? scope.track_prefix
                        : (scope.track_prefix.empty() ? ir_node.id
                                                      : (scope.track_prefix + "." + ir_node.id));

                std::vector<size_t> ch;
                ch.reserve(total_count);
                double linear_cum_x = 0.0;
                double linear_cum_y = 0.0;
                size_t kept_index = 0;
                const PatternJitterConfig jit = eval_pattern_jitter_config(*pat, scope);

                if (pat->template_node) {
                    for (size_t i = 0; i < total_count; ++i) {
                        const double t_norm =
                            (total_count > 1)
                                ? (static_cast<double>(i) / static_cast<double>(total_count - 1))
                                : 0.0;

                        ScopeFrame inst_scope = scope;
                        inst_scope.track_prefix = pat_prefix;
                        inst_scope.params["i"] = expr::ExprValue::number(static_cast<double>(i));
                        inst_scope.params["kept_i"] =
                            expr::ExprValue::number(static_cast<double>(kept_index));
                        inst_scope.params["count"] =
                            expr::ExprValue::number(static_cast<double>(total_count));
                        inst_scope.params["t"] = expr::ExprValue::number(t_norm);

                        auto ihctx = make_expr_ctx(inst_scope, expr::Axis::Horizontal, true);
                        auto ivctx = make_expr_ctx(inst_scope, expr::Axis::Vertical, true);

                        if (i < pat->items.size() &&
                            (pat->mode == ir::PatternMode::Items ||
                             pat->mode == ir::PatternMode::Polar)) {
                            bind_pattern_item_columns(pat->items[i], inst_scope, ihctx);
                        }

                        // Rebuild expression contexts so `$item.*` columns are visible to layout props.
                        auto ihctx_bound = make_expr_ctx(inst_scope, expr::Axis::Horizontal, true);
                        auto ivctx_bound = make_expr_ctx(inst_scope, expr::Axis::Vertical, true);
                        auto idctx_bound = make_expr_ctx(inst_scope, expr::Axis::Diagonal, true);

                        double layout_x = 0.0;
                        double layout_y = 0.0;
                        double layout_angle = 0.0;
                        double extra_rot = 0.0;

                        if (pat->mode == ir::PatternMode::Linear) {
                            double sx = 0.0, sy = 0.0;
                            if (const auto* tr = find_track(scope, ir_node.id, "step_x")) {
                                std::optional<double> bv;
                                if (track_uses_base(*tr)) {
                                    bv = pat->step_x
                                             ? eval_length_prop(*pat->step_x, ihctx_bound)
                                                   .value_or(0.0)
                                             : 0.0;
                                }
                                sx = eval_track_length(*tr, scope.sampled_time_sec, ihctx_bound, bv)
                                         .value_or(0.0);
                            } else if (pat->step_x) {
                                sx = eval_length_prop(*pat->step_x, ihctx_bound).value_or(0.0);
                            }
                            if (const auto* tr = find_track(scope, ir_node.id, "step_y")) {
                                std::optional<double> bv;
                                if (track_uses_base(*tr)) {
                                    bv = pat->step_y
                                             ? eval_length_prop(*pat->step_y, ivctx_bound)
                                                   .value_or(0.0)
                                             : 0.0;
                                }
                                sy = eval_track_length(*tr, scope.sampled_time_sec, ivctx_bound, bv)
                                         .value_or(0.0);
                            } else if (pat->step_y) {
                                sy = eval_length_prop(*pat->step_y, ivctx_bound).value_or(0.0);
                            }
                            if (i > 0) {
                                linear_cum_x += sx;
                                linear_cum_y += sy;
                            }
                            layout_x = linear_cum_x;
                            layout_y = linear_cum_y;
                        } else if (pat->mode == ir::PatternMode::Polar) {
                            const double denom =
                                (std::abs(std::abs(polar_sweep_deg) - 360.0) < 1e-6)
                                    ? static_cast<double>(std::max<size_t>(1, total_count))
                                    : static_cast<double>(std::max<size_t>(
                                          1, total_count > 1 ? total_count - 1 : 1));
                            const double ang_deg =
                                polar_start_deg + polar_sweep_deg * (static_cast<double>(i) / denom);
                            double rad_px = 0.0;
                            if (const auto* tr = find_track(scope, ir_node.id, "radius")) {
                                std::optional<double> bv;
                                if (track_uses_base(*tr)) {
                                    bv = pat->radius
                                             ? eval_length_prop(*pat->radius, idctx_bound)
                                                   .value_or(0.0)
                                             : 0.0;
                                }
                                rad_px =
                                    eval_track_length(*tr, scope.sampled_time_sec, idctx_bound, bv)
                                        .value_or(0.0);
                            } else if (pat->radius) {
                                rad_px = eval_length_prop(*pat->radius, idctx_bound).value_or(0.0);
                            }
                            const double rad_angle = ang_deg * std::numbers::pi / 180.0;
                            layout_x = rad_px * std::cos(rad_angle);
                            layout_y = rad_px * std::sin(rad_angle);
                            layout_angle = ang_deg;
                            if (pat->align_rotation) {
                                extra_rot = ang_deg + 90.0;
                            }
                        } else if (pat->mode == ir::PatternMode::Grid) {
                            const size_t r = (grid_cols > 0) ? (i / grid_cols) : 0;
                            const size_t c = (grid_cols > 0) ? (i % grid_cols) : 0;
                            inst_scope.params["row"] =
                                expr::ExprValue::number(static_cast<double>(r));
                            inst_scope.params["col"] =
                                expr::ExprValue::number(static_cast<double>(c));
                            double sx = 0.0, sy = 0.0;
                            if (const auto* tr = find_track(scope, ir_node.id, "step_x")) {
                                std::optional<double> bv;
                                if (track_uses_base(*tr)) {
                                    bv = pat->step_x ? eval_length_prop(*pat->step_x, ihctx)
                                                           .value_or(0.0)
                                                     : 0.0;
                                }
                                sx = eval_track_length(*tr, scope.sampled_time_sec, ihctx, bv)
                                         .value_or(0.0);
                            } else if (pat->step_x) {
                                sx = eval_length_prop(*pat->step_x, ihctx).value_or(0.0);
                            }
                            if (const auto* tr = find_track(scope, ir_node.id, "step_y")) {
                                std::optional<double> bv;
                                if (track_uses_base(*tr)) {
                                    bv = pat->step_y ? eval_length_prop(*pat->step_y, ivctx)
                                                           .value_or(0.0)
                                                     : 0.0;
                                }
                                sy = eval_track_length(*tr, scope.sampled_time_sec, ivctx, bv)
                                         .value_or(0.0);
                            } else if (pat->step_y) {
                                sy = eval_length_prop(*pat->step_y, ivctx).value_or(0.0);
                            }
                            layout_x = static_cast<double>(c) * sx;
                            layout_y = static_cast<double>(r) * sy;
                        }

                        if (skip_set.count(i) > 0) {
                            continue;
                        }
                        ++kept_index;

                        inst_scope.params["step_x"] =
                            expr::ExprValue::length(layout_x, expr::LengthUnit::Px);
                        inst_scope.params["step_y"] =
                            expr::ExprValue::length(layout_y, expr::LengthUnit::Px);
                        inst_scope.params["angle"] = expr::ExprValue::angle(layout_angle);

                        ir::NodeIR inst_ir = *pat->template_node;
                        inst_ir.id = std::to_string(i);
                        if (auto oit = ov_map.find(i); oit != ov_map.end()) {
                            apply_pattern_override(inst_ir, *oit->second);
                        }

                        std::vector<ir::NodeIR> single{std::move(inst_ir)};
                        std::vector<size_t> built =
                            build_arena_list(single, inst_scope, my_idx, depth + 1);
                        for (size_t cidx : built) {
                            if (!arena_[cidx].anchor_link.has_value()) {
                                const double dx =
                                    (jit.jx > 0.0)
                                        ? (pattern_jitter_sample(jit.seed, i, 0) * jit.jx)
                                        : 0.0;
                                const double dy =
                                    (jit.jy > 0.0)
                                        ? (pattern_jitter_sample(jit.seed, i, 1) * jit.jy)
                                        : 0.0;
                                const double drot =
                                    (jit.jrot > 0.0)
                                        ? (pattern_jitter_sample(jit.seed, i, 2) * jit.jrot)
                                        : 0.0;
                                const double smul =
                                    (jit.jscale > 0.0)
                                        ? std::max(0.0,
                                                   1.0 + pattern_jitter_sample(jit.seed, i, 3) *
                                                             jit.jscale)
                                        : 1.0;
                                arena_[cidx].local_x += layout_x + dx;
                                arena_[cidx].local_y += layout_y + dy;
                                arena_[cidx].local_rotate += extra_rot + drot;
                                arena_[cidx].local_sx *= smul;
                                arena_[cidx].local_sy *= smul;
                                arena_[cidx].pattern_align_origin = pat->align_origin;
                                arena_[cidx].pattern_align_anchor = pat->anchor;
                                arena_[cidx].pattern_align_span = pat->anchor_span;
                            }
                            arena_[my_idx].child_by_id[arena_[cidx].node.id] = cidx;
                            ch.push_back(cidx);
                        }
                    }
                }
                arena_[my_idx].child_indices = std::move(ch);
            } else if (const auto* pm = std::get_if<ir::PolyMeshIR>(&ir_node.payload)) {
                arena_[my_idx].node.type_name = "polymesh";
                arena_[my_idx].has_explicit_bounds = false;
                arena_[my_idx].node.payload = EvaluatedGroup{};

                std::unordered_map<std::string, Vec2> vmap;
                std::unordered_set<std::string> vid_set;
                vmap.reserve(pm->vertices.size());
                for (const auto& v : pm->vertices) {
                    double vx = 0.0;
                    double vy = 0.0;
                    if (const auto* trx = find_track(scope, ir_node.id, "vertices." + v.id + ".x")) {
                        std::optional<double> bv;
                        if (track_uses_base(*trx)) bv = eval_length_prop(v.x, hctx).value_or(0.0);
                        vx = eval_track_length(*trx, scope.sampled_time_sec, hctx, bv).value_or(0.0);
                    } else {
                        vx = eval_length_prop(v.x, hctx).value_or(0.0);
                    }
                    if (const auto* try_ =
                            find_track(scope, ir_node.id, "vertices." + v.id + ".y")) {
                        std::optional<double> bv;
                        if (track_uses_base(*try_)) bv = eval_length_prop(v.y, vctx).value_or(0.0);
                        vy = eval_track_length(*try_, scope.sampled_time_sec, vctx, bv).value_or(0.0);
                    } else {
                        vy = eval_length_prop(v.y, vctx).value_or(0.0);
                    }
                    vmap[v.id] = Vec2{vx, vy};
                    vid_set.insert(v.id);
                    arena_[my_idx].node.mesh_vertices.push_back(
                        EvaluatedMeshVertex{v.id, Vec2{vx, vy}, Vec2{vx, vy}});
                }
                if (!ir_node.id.empty()) {
                    const std::string qmesh =
                        scope.track_prefix.empty() ? ir_node.id
                                                   : (scope.track_prefix + "." + ir_node.id);
                    polymesh_vertices_[ir_node.id] = vid_set;
                    polymesh_vertices_[qmesh] = std::move(vid_set);
                }

                const std::string mesh_label =
                    ir_node.id.empty() ? std::string("<unnamed>") : ir_node.id;
                std::vector<size_t> ch;
                ch.reserve(pm->faces.size());
                for (size_t fi = 0; fi < pm->faces.size(); ++fi) {
                    const auto& face = pm->faces[fi];
                    const size_t fidx = arena_.size();
                    arena_.emplace_back();
                    arena_[fidx].parent_idx = my_idx;
                    arena_[fidx].node.id =
                        face.id.empty() ? ("face_" + std::to_string(fi)) : face.id;
                    arena_[fidx].node.type_name = "polygon";
                    arena_[fidx].has_explicit_bounds = true;
                    arena_[fidx].scope_snapshot = scope;

                    const ir::StyleIR* face_style = base_style;
                    if (face.style_ref.has_value()) {
                        auto parsed = pkg::parse_at_ref(*face.style_ref, dep_aliases(*scope.project),
                                                        face.span);
                        if (!parsed.ok()) {
                            diags_.append(parsed.take_diagnostics());
                        } else {
                            const ir::ProjectIR* p =
                                parsed.value().package_alias.empty()
                                    ? scope.project
                                    : find_project(parsed.value().package_alias);
                            if (p) {
                                if (const auto* st = p->find_style(parsed.value().resource_id)) {
                                    face_style = st;
                                } else {
                                    diags_.add_error("E311",
                                                     "unknown style '" + *face.style_ref + "'",
                                                     face.span);
                                }
                            }
                        }
                    }

                    if (face.opacity) {
                        arena_[fidx].node.opacity = eval_number_prop(*face.opacity, hctx).value_or(1.0);
                    } else if (face_style && face_style->opacity) {
                        arena_[fidx].node.opacity =
                            eval_number_prop(*face_style->opacity, hctx).value_or(1.0);
                    }

                    EvaluatedPolygon ep;
                    ep.points.reserve(face.vertex_ids.size());
                    bool any = false;
                    double min_x = 0, max_x = 0, min_y = 0, max_y = 0;
                    std::unordered_set<std::string_view> seen_face_vids;
                    std::string dup_vid;
                    for (const auto& vid : face.vertex_ids) {
                        if (!seen_face_vids.insert(vid).second && dup_vid.empty()) {
                            dup_vid = vid;
                        }
                        auto it = vmap.find(vid);
                        if (it == vmap.end()) continue;
                        const Vec2 pt = it->second;
                        ep.points.push_back(pt);
                        if (!any) {
                            min_x = max_x = pt.x;
                            min_y = max_y = pt.y;
                            any = true;
                        } else {
                            min_x = std::min(min_x, pt.x);
                            max_x = std::max(max_x, pt.x);
                            min_y = std::min(min_y, pt.y);
                            max_y = std::max(max_y, pt.y);
                        }
                    }
                    if (!dup_vid.empty()) {
                        diags_.add_warning(
                            "W413",
                            "polymesh '" + mesh_label + "' face '" + arena_[fidx].node.id +
                                "' contains duplicate vertex '" + dup_vid + "'",
                            face.span);
                    } else if (ep.points.size() >= 3) {
                        double twice_area = 0.0;
                        for (size_t k = 0; k < ep.points.size(); ++k) {
                            const Vec2& p0 = ep.points[k];
                            const Vec2& p1 = ep.points[(k + 1) % ep.points.size()];
                            twice_area += (p0.x * p1.y - p1.x * p0.y);
                        }
                        if (0.5 * std::fabs(twice_area) < 1e-3) {
                            diags_.add_warning(
                                "W413",
                                "polymesh '" + mesh_label + "' face '" + arena_[fidx].node.id +
                                    "' is degenerate/collinear (area < 1e-3 px^2)",
                                face.span);
                        }
                    }
                    const WorldBounds lb =
                        any ? WorldBounds{min_x, min_y, max_x - min_x, max_y - min_y}
                            : WorldBounds{};
                    arena_[fidx].node.local_bounds = lb;
                    ep.fill = resolve_fill(face.fill, face_style, lb, scope, arena_[fidx].node.id,
                                           hctx);
                    ep.stroke = resolve_stroke(face.stroke, face_style, lb, scope,
                                               arena_[fidx].node.id, ep.fill);
                    arena_[fidx].pending_stroke_ir = face.stroke;
                    arena_[fidx].base_style = face_style;
                    arena_[fidx].node.payload = std::move(ep);

                    arena_[my_idx].child_by_id[arena_[fidx].node.id] = fidx;
                    ch.push_back(fidx);
                }
                arena_[my_idx].child_indices = std::move(ch);
            }

            if (arena_[my_idx].has_explicit_bounds) {
                if (!arena_[my_idx].comp_anchor_irs.empty()) {
                    eval_custom_anchors(arena_[my_idx].comp_anchor_irs,
                                        arena_[my_idx].node.local_bounds,
                                        arena_[my_idx].comp_scope_snapshot,
                                        arena_[my_idx].node.anchors);
                }
                eval_custom_anchors(ir_node.anchors, arena_[my_idx].node.local_bounds, scope,
                                    arena_[my_idx].node.anchors);
            }
            indices.push_back(my_idx);
        }

        return indices;
    }

    std::optional<std::string> suggest_arena_qualified_id(std::string_view bare_id) const {
        if (bare_id.empty() || bare_id.find('.') != std::string_view::npos) {
            return std::nullopt;
        }
        std::optional<std::string> found;
        for (size_t i = 0; i < arena_.size(); ++i) {
            if (arena_[i].node.id != bare_id) continue;
            if (found.has_value()) {
                return std::nullopt; // Ambiguous across multiple groups.
            }
            std::vector<std::string> parts;
            size_t cur = i;
            while (cur != kInvalidArenaIdx) {
                if (!arena_[cur].node.id.empty()) {
                    parts.push_back(arena_[cur].node.id);
                }
                cur = arena_[cur].parent_idx;
            }
            std::string qid;
            for (auto it = parts.rbegin(); it != parts.rend(); ++it) {
                if (!qid.empty()) qid += '.';
                qid += *it;
            }
            if (qid != bare_id) {
                found = std::move(qid);
            }
        }
        return found;
    }

    std::optional<size_t> find_anchor_target(size_t from_idx,
                                             std::string_view target_path) const {
        // Split dot-separated path segments (e.g. "backdrop" or "cat.body").
        std::vector<std::string> segs;
        size_t pos = 0;
        while (pos <= target_path.size()) {
            const size_t dot = target_path.find('.', pos);
            if (dot == std::string_view::npos) {
                segs.emplace_back(target_path.substr(pos));
                break;
            }
            segs.emplace_back(target_path.substr(pos, dot - pos));
            pos = dot + 1;
        }
        if (segs.empty()) return std::nullopt;

        // Lexical upward search for segs[0] from from_idx's parent up to root.
        std::optional<size_t> cur;
        size_t scope_parent = arena_[from_idx].parent_idx;
        while (true) {
            if (scope_parent == kInvalidArenaIdx) {
                auto it = root_by_id_.find(segs[0]);
                if (it != root_by_id_.end()) {
                    cur = it->second;
                }
                break;
            }
            auto it = arena_[scope_parent].child_by_id.find(segs[0]);
            if (it != arena_[scope_parent].child_by_id.end()) {
                cur = it->second;
                break;
            }
            scope_parent = arena_[scope_parent].parent_idx;
        }
        if (!cur.has_value()) return std::nullopt;

        // Descend remaining qualified segments.
        for (size_t i = 1; i < segs.size(); ++i) {
            auto it = arena_[*cur].child_by_id.find(segs[i]);
            if (it == arena_[*cur].child_by_id.end()) {
                return std::nullopt;
            }
            cur = it->second;
        }
        return cur;
    }

    void solve_global_anchors() {
        std::vector<size_t> dfs_stack;

        auto format_cycle = [&](size_t repeated_idx) -> std::string {
            std::string cycle;
            bool in_cycle = false;
            for (size_t sidx : dfs_stack) {
                if (sidx == repeated_idx) in_cycle = true;
                if (in_cycle) {
                    const std::string& label =
                        arena_[sidx].node.id.empty() ? arena_[sidx].node.type_name
                                                     : arena_[sidx].node.id;
                    if (!cycle.empty()) cycle += " -> ";
                    cycle += label;
                }
            }
            const std::string& rep_label =
                arena_[repeated_idx].node.id.empty() ? arena_[repeated_idx].node.type_name
                                                     : arena_[repeated_idx].node.id;
            if (!cycle.empty()) cycle += " -> ";
            cycle += rep_label;
            return cycle;
        };

        auto emit_cycle = [&](size_t repeated_idx, const SourceSpan& span) {
            diags_.add_error("E404", "circular anchor dependency: " + format_cycle(repeated_idx),
                             span);
        };

        auto emit_clip_cycle = [&](size_t repeated_idx, const SourceSpan& span) {
            diags_.add_error("E404", "circular clip dependency: " + format_cycle(repeated_idx),
                             span);
        };

        std::function<void(size_t)> resolve_geometry;
        std::function<void(size_t)> resolve_bounds;
        std::function<void(size_t)> resolve_local;
        std::function<void(size_t)> resolve_world;

        auto extract_primitive_path =
            [](const EvaluatedNode::Payload& payload, std::vector<EvaluatedPathCommand>& out_cmds,
               ir::FillRule& out_fill_rule, std::optional<EvaluatedPaint>& out_fill,
               std::optional<EvaluatedStroke>& out_stroke) -> bool {
            out_fill_rule = ir::FillRule::NonZero;
            if (const auto* p = std::get_if<EvaluatedPath>(&payload)) {
                out_cmds = p->commands;
                out_fill_rule = p->fill_rule;
                out_fill = p->fill;
                out_stroke = p->stroke;
                return true;
            }
            if (const auto* r = std::get_if<EvaluatedRect>(&payload)) {
                out_cmds = rect_to_path_commands(*r);
                out_fill = r->fill;
                out_stroke = r->stroke;
                return true;
            }
            if (const auto* c = std::get_if<EvaluatedCircle>(&payload)) {
                out_cmds = circle_to_path_commands(*c);
                out_fill = c->fill;
                out_stroke = c->stroke;
                return true;
            }
            if (const auto* e = std::get_if<EvaluatedEllipse>(&payload)) {
                out_cmds = ellipse_to_path_commands(*e);
                out_fill = e->fill;
                out_stroke = e->stroke;
                return true;
            }
            if (const auto* l = std::get_if<EvaluatedLine>(&payload)) {
                out_cmds = line_to_path_commands(*l);
                out_fill = std::nullopt;
                out_stroke = l->stroke;
                return true;
            }
            if (const auto* poly = std::get_if<EvaluatedPolygon>(&payload)) {
                out_cmds = polygon_to_path_commands(*poly);
                out_fill = poly->fill;
                out_stroke = poly->stroke;
                return true;
            }
            return false;
        };

        auto resolve_path_ref = [&](size_t from_idx, std::string_view raw_ref,
                                    const SourceSpan& span,
                                    std::vector<EvaluatedPathCommand>& out_cmds) -> bool {
            while (!raw_ref.empty() && (raw_ref.front() == ' ' || raw_ref.front() == '\t')) {
                raw_ref.remove_prefix(1);
            }
            while (!raw_ref.empty() && (raw_ref.back() == ' ' || raw_ref.back() == '\t')) {
                raw_ref.remove_suffix(1);
            }
            if (!raw_ref.starts_with('#')) {
                std::string path_err;
                out_cmds = parse_svg_path_d_checked(raw_ref, path_err);
                if (!path_err.empty()) {
                    diags_.add_error("E222", "invalid SVG path: " + path_err, span);
                    return false;
                }
                return true;
            }

            const std::string_view target_path = raw_ref.substr(1);
            const auto dep_opt = find_anchor_target(from_idx, target_path);
            if (!dep_opt.has_value()) {
                std::string msg = "unknown path reference '#" + std::string(target_path) + "'";
                if (auto qid = suggest_arena_qualified_id(target_path)) {
                    msg += " (did you mean '#" + *qid + "'?)";
                }
                diags_.add_error("E405", std::move(msg), span);
                return false;
            }
            const size_t dep = *dep_opt;
            if (arena_[dep].geom_state == 1) {
                emit_cycle(dep, span);
                return false;
            }
            resolve_geometry(dep);
            if (arena_[dep].node.type_name != "path") {
                diags_.add_error("E222",
                                 "path reference '#" + std::string(target_path) +
                                     "' must target a 'path' node (got '" +
                                     arena_[dep].node.type_name + "')",
                                 span);
                return false;
            }
            const auto* dep_path = std::get_if<EvaluatedPath>(&arena_[dep].node.payload);
            if (!dep_path) return false;

            const size_t my_parent = arena_[from_idx].parent_idx;
            Matrix3x3 rel = Matrix3x3::identity();
            if (arena_[dep].parent_idx == my_parent) {
                if (arena_[dep].local_state == 1) {
                    emit_cycle(dep, span);
                    return false;
                }
                resolve_local(dep);
                rel = arena_[dep].node.local_transform;
            } else {
                if (arena_[dep].world_state == 1 ||
                    (my_parent != kInvalidArenaIdx && arena_[my_parent].world_state == 1)) {
                    emit_cycle(arena_[dep].world_state == 1 ? dep : my_parent, span);
                    return false;
                }
                Matrix3x3 parent_inv = Matrix3x3::identity();
                if (my_parent != kInvalidArenaIdx) {
                    resolve_world(my_parent);
                    parent_inv = arena_[my_parent].node.world_transform.inverse();
                }
                resolve_world(dep);
                rel = Matrix3x3::multiply(parent_inv, arena_[dep].node.world_transform);
            }
            out_cmds = transform_path_commands(dep_path->commands, rel);
            return true;
        };

        resolve_geometry = [&](size_t idx) {
            if (arena_[idx].geom_state == 2) return;
            if (arena_[idx].geom_state == 1) {
                emit_cycle(idx, SourceSpan{});
                return;
            }
            arena_[idx].geom_state = 1;
            dfs_stack.push_back(idx);

            // 1. Deferred composed `path.segments:`
            if (arena_[idx].deferred_path_ir.has_value()) {
                const ir::PathIR path_ir = *arena_[idx].deferred_path_ir;
                arena_[idx].deferred_path_ir.reset();
                const ScopeFrame scope = arena_[idx].scope_snapshot;
                const std::string node_id = arena_[idx].node.id;
                const ir::StyleIR* base_style = arena_[idx].base_style;
                auto hctx = make_expr_ctx(scope, expr::Axis::Horizontal, true);

                const auto& psegs = std::get<ir::PathSegmentsIR>(path_ir.path.data);
                std::vector<std::vector<EvaluatedPathCommand>> resolved_segs;
                resolved_segs.reserve(psegs.segments.size());
                for (const auto& seg : psegs.segments) {
                    bool str_err = false;
                    const std::string rstr = eval_path_string_prop(seg.ref, hctx, &str_err);
                    if (str_err) continue;
                    std::vector<EvaluatedPathCommand> scmds;
                    if (!resolve_path_ref(idx, rstr, seg.ref.span, scmds)) continue;
                    if (seg.range_start.has_value() && seg.range_end.has_value()) {
                        ArcLengthPath arc(scmds);
                        ScopeFrame rscope = scope;
                        rscope.ref_w = arc.total_length();
                        auto rctx = make_expr_ctx(rscope, expr::Axis::Horizontal, true);
                        const double s0 = eval_length_prop(*seg.range_start, rctx).value_or(0.0);
                        const double s1 =
                            eval_length_prop(*seg.range_end, rctx).value_or(arc.total_length());
                        scmds = slice_path_commands(scmds, s0, s1);
                    }
                    bool do_rev = false;
                    if (seg.reverse.is_literal()) {
                        do_rev = *seg.reverse.as_literal();
                    } else {
                        auto ev = expr::eval_expression(seg.reverse.as_expr()->text,
                                                        seg.reverse.span, hctx);
                        if (ev.ok() && ev.value().is_bool()) do_rev = ev.value().as_bool();
                    }
                    if (do_rev) {
                        scmds = reverse_path_commands(scmds);
                    }
                    resolved_segs.push_back(std::move(scmds));
                }

                EvaluatedPath ep;
                bool effective_closed = false;
                if (psegs.closed.has_value()) {
                    effective_closed = *psegs.closed;
                } else if (psegs.segments.size() == 1 &&
                           !psegs.segments[0].range_start.has_value() &&
                           !psegs.segments[0].range_end.has_value() &&
                           !resolved_segs.empty() && !resolved_segs[0].empty() &&
                           resolved_segs[0].back().op == 'Z') {
                    effective_closed = true;
                }
                ep.commands = stitch_path_segments(resolved_segs, effective_closed);
                ep.fill_rule = path_ir.fill_rule.value_or(
                    (base_style && base_style->fill_rule) ? *base_style->fill_rule
                                                          : ir::FillRule::NonZero);
                const WorldBounds lb = compute_path_commands_bounds(ep.commands);
                arena_[idx].node.local_bounds = lb;
                ep.fill = resolve_fill(path_ir.fill, base_style, lb, scope, node_id, hctx);
                ep.stroke = resolve_stroke(path_ir.stroke, base_style, lb, scope, node_id, ep.fill);
                arena_[idx].pending_stroke_ir = path_ir.stroke;
                arena_[idx].node.payload = std::move(ep);
                if (!arena_[idx].custom_anchor_irs.empty()) {
                    arena_[idx].node.anchors.clear();
                    eval_custom_anchors(arena_[idx].custom_anchor_irs, lb, scope,
                                        arena_[idx].node.anchors);
                }
            }

            // 2. Deferred curved `text.path: #path_id`
            if (arena_[idx].deferred_text_ir.has_value()) {
                const ir::TextIR txt = *arena_[idx].deferred_text_ir;
                arena_[idx].deferred_text_ir.reset();
                const ScopeFrame scope = arena_[idx].scope_snapshot;
                const std::string node_id = arena_[idx].node.id;
                const ir::StyleIR* base_style = arena_[idx].base_style;
                auto hctx = make_expr_ctx(scope, expr::Axis::Horizontal, true);

                EvaluatedText et = std::get<EvaluatedText>(arena_[idx].node.payload);
                bool str_err = false;
                const std::string path_str = eval_path_string_prop(*txt.path, hctx, &str_err);
                std::vector<EvaluatedPathCommand> cmds;
                if (!str_err) {
                    resolve_path_ref(idx, path_str, txt.path->span, cmds);
                }
                WorldBounds lb{};
                layout_text_on_path(node_id, txt, cmds, scope, base_style, et, lb);

                arena_[idx].node.local_bounds = lb;
                et.fill = resolve_fill(txt.fill, base_style, lb, scope, node_id, hctx);
                et.stroke = resolve_stroke(txt.stroke, base_style, lb, scope, node_id, et.fill,
                                           /*is_text_node=*/true);
                arena_[idx].node.payload = std::move(et);
                if (!arena_[idx].custom_anchor_irs.empty()) {
                    arena_[idx].node.anchors.clear();
                    eval_custom_anchors(arena_[idx].custom_anchor_irs, lb, scope,
                                        arena_[idx].node.anchors);
                }
            }

            // 3. Deferred `pattern` (`mode: path` or `mode: items` with `#path_id`)
            if (arena_[idx].deferred_pattern_ir.has_value()) {
                const ir::PatternIR pat = *arena_[idx].deferred_pattern_ir;
                arena_[idx].deferred_pattern_ir.reset();
                const ScopeFrame scope = arena_[idx].scope_snapshot;
                const int pat_depth = arena_[idx].depth;
                auto hctx = make_expr_ctx(scope, expr::Axis::Horizontal, true);

                bool str_err = false;
                const std::string pstr = eval_path_string_prop(*pat.path, hctx, &str_err);
                std::vector<EvaluatedPathCommand> pcmds;
                if (!str_err) {
                    resolve_path_ref(idx, pstr, pat.path->span, pcmds);
                }
                evaluate_path_pattern_instances(idx, pat, pcmds, scope, pat_depth);
            }

            // 4. Apply ordered `deform:` stack on vector primitives or groups (`group`, `use`, `polymesh`)
            if (!arena_[idx].deform_irs.empty()) {
                const std::vector<ir::DeformIR> def_irs = std::move(arena_[idx].deform_irs);
                arena_[idx].deform_irs.clear();
                const ScopeFrame scope = arena_[idx].scope_snapshot;
                const std::string node_id = arena_[idx].node.id;

                std::vector<EvaluatedPathCommand> base_cmds;
                ir::FillRule base_fill_rule = ir::FillRule::NonZero;
                std::optional<EvaluatedPaint> base_fill;
                std::optional<EvaluatedStroke> base_stroke;
                if (extract_primitive_path(arena_[idx].node.payload, base_cmds, base_fill_rule,
                                           base_fill, base_stroke)) {
                    const WorldBounds ref_b = compute_path_commands_bounds(base_cmds);
                    const auto eval_defs = eval_deform_list(idx, def_irs, ref_b, scope, node_id,
                                                            resolve_path_ref);
                    const bool prefer_arc = (arena_[idx].node.type_name == "path" ||
                                             arena_[idx].node.type_name == "line");
                    if (!arena_[idx].custom_anchor_irs.empty() && arena_[idx].node.anchors.empty()) {
                        eval_custom_anchors(arena_[idx].custom_anchor_irs, ref_b, scope,
                                            arena_[idx].node.anchors);
                    }
                    std::vector<EvaluatedPathCommand> cur_cmds = std::move(base_cmds);
                    WorldBounds cur_b = ref_b;
                    for (const auto& def : eval_defs) {
                        for (auto& a : arena_[idx].node.anchors) {
                            a.local_pos = eval_deform_point(a.local_pos, cur_b, def);
                        }
                        cur_cmds = apply_deform_to_path(cur_cmds, cur_b, def, prefer_arc);
                        cur_b = compute_path_commands_bounds(cur_cmds);
                    }
                    EvaluatedPath ep;
                    ep.commands = std::move(cur_cmds);
                    ep.fill_rule = base_fill_rule;
                    ep.fill = std::move(base_fill);
                    ep.stroke = std::move(base_stroke);
                    arena_[idx].node.local_bounds = cur_b;
                    arena_[idx].node.provenance.has_own_deform = true;
                    arena_[idx].node.payload = std::move(ep);
                } else if (std::holds_alternative<EvaluatedGroup>(arena_[idx].node.payload)) {
                    arena_[idx].node.provenance.has_own_deform = true;
                    // Ensure all descendant geometry is resolved first.
                    std::function<void(size_t)> resolve_sub = [&](size_t cidx) {
                        resolve_geometry(cidx);
                        const auto children_copy = arena_[cidx].child_indices;
                        for (size_t gc : children_copy) resolve_sub(gc);
                    };
                    const auto root_ch = arena_[idx].child_indices;
                    for (size_t cidx : root_ch) resolve_sub(cidx);

                    std::function<void(size_t)> mark_deformed = [&](size_t cidx) {
                        arena_[cidx].node.provenance.deformed_by_ancestor = true;
                        for (size_t gc : arena_[cidx].child_indices) mark_deformed(gc);
                    };
                    for (size_t cidx : arena_[idx].child_indices) mark_deformed(cidx);

                    // Compute group undeformed bounds in group-local space.
                    WorldBounds group_b{};
                    std::function<WorldBounds(size_t)> ensure_node_bounds =
                        [&](size_t cidx) -> WorldBounds {
                            if (arena_[cidx].has_explicit_bounds) {
                                return arena_[cidx].node.local_bounds;
                            }
                            WorldBounds b{};
                            for (size_t gc : arena_[cidx].child_indices) {
                                resolve_local(gc);
                                const WorldBounds gb = ensure_node_bounds(gc);
                                b = union_bounds(
                                    b, arena_[gc].node.local_transform.transform_bounds(gb));
                            }
                            arena_[cidx].node.local_bounds = b;
                            if (arena_[cidx].node.anchors.empty()) {
                                if (!arena_[cidx].comp_anchor_irs.empty()) {
                                    eval_custom_anchors(arena_[cidx].comp_anchor_irs, b,
                                                        arena_[cidx].comp_scope_snapshot,
                                                        arena_[cidx].node.anchors);
                                }
                                if (!arena_[cidx].custom_anchor_irs.empty()) {
                                    eval_custom_anchors(arena_[cidx].custom_anchor_irs, b,
                                                        arena_[cidx].scope_snapshot,
                                                        arena_[cidx].node.anchors);
                                }
                            }
                            return b;
                        };
                    std::function<void(size_t, const Matrix3x3&)> accum_bounds =
                        [&](size_t cidx, const Matrix3x3& to_grp) {
                            resolve_local(cidx);
                            const Matrix3x3 m =
                                Matrix3x3::multiply(to_grp, arena_[cidx].node.local_transform);
                            if (std::holds_alternative<EvaluatedGroup>(arena_[cidx].node.payload)) {
                                ensure_node_bounds(cidx);
                                for (size_t gc : arena_[cidx].child_indices) accum_bounds(gc, m);
                            } else {
                                group_b = union_bounds(
                                    group_b, m.transform_bounds(arena_[cidx].node.local_bounds));
                            }
                        };
                    for (size_t cidx : arena_[idx].child_indices) {
                        accum_bounds(cidx, Matrix3x3::identity());
                    }
                    if (!arena_[idx].has_explicit_bounds && arena_[idx].node.anchors.empty()) {
                        if (!arena_[idx].comp_anchor_irs.empty()) {
                            eval_custom_anchors(arena_[idx].comp_anchor_irs, group_b,
                                                arena_[idx].comp_scope_snapshot,
                                                arena_[idx].node.anchors);
                        }
                        if (!arena_[idx].custom_anchor_irs.empty()) {
                            eval_custom_anchors(arena_[idx].custom_anchor_irs, group_b,
                                                arena_[idx].scope_snapshot,
                                                arena_[idx].node.anchors);
                        }
                    }

                    const auto eval_defs = eval_deform_list(idx, def_irs, group_b, scope, node_id,
                                                            resolve_path_ref);
                    WorldBounds cur_b = group_b;
                    for (const auto& def : eval_defs) {
                        for (auto& a : arena_[idx].node.anchors) {
                            a.local_pos = eval_deform_point(a.local_pos, cur_b, def);
                        }
                        WorldBounds next_b{};
                        std::function<void(size_t, const Matrix3x3&)> deform_sub =
                            [&](size_t cidx, const Matrix3x3& to_grp) {
                                const Matrix3x3 m =
                                    Matrix3x3::multiply(to_grp, arena_[cidx].node.local_transform);
                                for (auto& a : arena_[cidx].node.anchors) {
                                    a.local_pos =
                                        apply_deform_to_point_in_space(a.local_pos, m, cur_b, def);
                                }
                                if (std::holds_alternative<EvaluatedGroup>(
                                        arena_[cidx].node.payload)) {
                                    for (size_t gc : arena_[cidx].child_indices) deform_sub(gc, m);
                                    return;
                                }
                                std::vector<EvaluatedPathCommand> ccmds;
                                ir::FillRule cfill_rule = ir::FillRule::NonZero;
                                std::optional<EvaluatedPaint> cfill;
                                std::optional<EvaluatedStroke> cstroke;
                                if (!extract_primitive_path(arena_[cidx].node.payload, ccmds,
                                                            cfill_rule, cfill, cstroke)) {
                                    return;
                                }
                                EvaluatedPath ep;
                                ep.commands =
                                    apply_deform_to_path_in_space(ccmds, m, cur_b, def);
                                ep.fill_rule = cfill_rule;
                                ep.fill = std::move(cfill);
                                ep.stroke = std::move(cstroke);
                                const WorldBounds clb = compute_path_commands_bounds(ep.commands);
                                arena_[cidx].node.local_bounds = clb;
                                arena_[cidx].node.payload = std::move(ep);
                                next_b = union_bounds(next_b, m.transform_bounds(clb));
                            };
                        for (size_t cidx : arena_[idx].child_indices) {
                            deform_sub(cidx, Matrix3x3::identity());
                        }
                        if (!next_b.empty()) cur_b = next_b;
                    }
                    arena_[idx].node.local_bounds = cur_b;
                }
            }

            dfs_stack.pop_back();
            arena_[idx].geom_state = 2;
        };

        resolve_bounds = [&](size_t idx) {
            resolve_geometry(idx);
            if (arena_[idx].bounds_state == 2) return;
            if (arena_[idx].bounds_state == 1) {
                const SourceSpan sp = arena_[idx].anchor_link ? arena_[idx].anchor_link->span
                                                              : SourceSpan{};
                emit_cycle(idx, sp);
                return;
            }
            arena_[idx].bounds_state = 1;
            dfs_stack.push_back(idx);

            const bool is_deformed_container =
                std::holds_alternative<EvaluatedGroup>(arena_[idx].node.payload) &&
                (arena_[idx].node.provenance.has_own_deform ||
                 arena_[idx].node.provenance.deformed_by_ancestor);
            if (!arena_[idx].has_explicit_bounds || is_deformed_container) {
                WorldBounds b{};
                for (size_t cidx : arena_[idx].child_indices) {
                    resolve_local(cidx);
                    resolve_bounds(cidx);
                    b = union_bounds(
                        b, arena_[cidx].node.local_transform.transform_bounds(
                               arena_[cidx].node.local_bounds));
                }
                arena_[idx].node.local_bounds = b;
                if (!arena_[idx].has_explicit_bounds && !is_deformed_container) {
                    if (!arena_[idx].comp_anchor_irs.empty()) {
                        eval_custom_anchors(arena_[idx].comp_anchor_irs, b,
                                            arena_[idx].comp_scope_snapshot,
                                            arena_[idx].node.anchors);
                    }
                    eval_custom_anchors(arena_[idx].custom_anchor_irs, b,
                                        arena_[idx].scope_snapshot, arena_[idx].node.anchors);
                }
            }

            dfs_stack.pop_back();
            arena_[idx].bounds_state = 2;
        };

        resolve_world = [&](size_t idx) {
            if (arena_[idx].world_state == 2) return;
            if (arena_[idx].world_state == 1) {
                const SourceSpan sp = arena_[idx].anchor_link ? arena_[idx].anchor_link->span
                                                              : SourceSpan{};
                emit_cycle(idx, sp);
                return;
            }
            arena_[idx].world_state = 1;
            dfs_stack.push_back(idx);

            resolve_local(idx);
            const size_t pidx = arena_[idx].parent_idx;
            if (pidx != kInvalidArenaIdx) {
                resolve_world(pidx);
                arena_[idx].node.world_transform = Matrix3x3::multiply(
                    arena_[pidx].node.world_transform, arena_[idx].node.local_transform);
            } else {
                arena_[idx].node.world_transform = arena_[idx].node.local_transform;
            }

            dfs_stack.pop_back();
            arena_[idx].world_state = 2;
        };

        resolve_local = [&](size_t idx) {
            if (arena_[idx].local_state == 2) return;
            if (arena_[idx].local_state == 1) {
                const SourceSpan sp = arena_[idx].anchor_link ? arena_[idx].anchor_link->span
                                                              : SourceSpan{};
                emit_cycle(idx, sp);
                return;
            }
            arena_[idx].local_state = 1;
            dfs_stack.push_back(idx);

            if (!arena_[idx].anchor_link.has_value()) {
                const bool align_orig = arena_[idx].pattern_align_origin;
                const bool has_pat_anchor = arena_[idx].pattern_align_anchor.has_value();
                const Matrix3x3 rs = Matrix3x3::multiply(
                    Matrix3x3::rotate_deg(arena_[idx].local_rotate),
                    Matrix3x3::scale(arena_[idx].local_sx, arena_[idx].local_sy));
                if (align_orig || has_pat_anchor) {
                    resolve_bounds(idx);
                    Vec2 align_pt{0.0, 0.0};
                    Vec2 pivot{0.0, 0.0};
                    if (has_pat_anchor) {
                        const std::string& aname = *arena_[idx].pattern_align_anchor;
                        if (auto pt = find_node_local_anchor(arena_[idx].node, aname)) {
                            align_pt = *pt;
                        } else {
                            std::string msg = "unknown pattern anchor '" + aname + "'";
                            if (!arena_[idx].node.id.empty()) {
                                msg += " on node '" + arena_[idx].node.id + "'";
                            }
                            if (const std::string sug =
                                    suggest_origin_anchor(arena_[idx].node, aname);
                                !sug.empty()) {
                                msg += " (did you mean '" + sug + "'?)";
                            }
                            diags_.add_error("E405", std::move(msg),
                                             arena_[idx].pattern_align_span);
                        }
                        if (arena_[idx].origin_ir.has_value()) {
                            pivot = eval_origin_pivot(*arena_[idx].origin_ir, arena_[idx].node,
                                                      arena_[idx].scope_snapshot);
                        } else {
                            pivot = align_pt;
                        }
                    } else {
                        if (arena_[idx].origin_ir.has_value()) {
                            pivot = eval_origin_pivot(*arena_[idx].origin_ir, arena_[idx].node,
                                                      arena_[idx].scope_snapshot);
                        }
                        align_pt = pivot;
                    }
                    Matrix3x3 m_pivoted = rs;
                    if (std::abs(pivot.x) > 1e-9 || std::abs(pivot.y) > 1e-9) {
                        m_pivoted = Matrix3x3::multiply(
                            Matrix3x3::translate(pivot.x, pivot.y),
                            Matrix3x3::multiply(rs, Matrix3x3::translate(-pivot.x, -pivot.y)));
                    }
                    const Vec2 q = m_pivoted.transform_point(align_pt);
                    arena_[idx].node.local_transform = Matrix3x3::multiply(
                        Matrix3x3::translate(arena_[idx].local_x - q.x, arena_[idx].local_y - q.y),
                        m_pivoted);
                } else {
                    Vec2 pivot{0.0, 0.0};
                    if (arena_[idx].origin_ir.has_value()) {
                        resolve_bounds(idx);
                        pivot = eval_origin_pivot(*arena_[idx].origin_ir, arena_[idx].node,
                                                  arena_[idx].scope_snapshot);
                    }
                    if (std::abs(pivot.x) > 1e-9 || std::abs(pivot.y) > 1e-9) {
                        const Matrix3x3 pivoted = Matrix3x3::multiply(
                            Matrix3x3::translate(pivot.x, pivot.y),
                            Matrix3x3::multiply(rs, Matrix3x3::translate(-pivot.x, -pivot.y)));
                        arena_[idx].node.local_transform = Matrix3x3::multiply(
                            Matrix3x3::translate(arena_[idx].local_x, arena_[idx].local_y),
                            pivoted);
                    } else {
                        arena_[idx].node.local_transform = Matrix3x3::multiply(
                            Matrix3x3::translate(arena_[idx].local_x, arena_[idx].local_y), rs);
                    }
                }
                dfs_stack.pop_back();
                arena_[idx].local_state = 2;
                return;
            }

            const ir::AnchorLinkIR link = *arena_[idx].anchor_link;
            const Vec2 off = arena_[idx].resolved_offset;
            const size_t my_parent = arena_[idx].parent_idx;

            resolve_bounds(idx);
            const Vec2 self_anchor =
                find_node_local_anchor(arena_[idx].node, link.self_anchor).value_or(Vec2{0.0, 0.0});
            const Matrix3x3 local_rs = Matrix3x3::multiply(
                Matrix3x3::rotate_deg(arena_[idx].local_rotate),
                Matrix3x3::scale(arena_[idx].local_sx, arena_[idx].local_sy));
            const Matrix3x3 pivot_shift = Matrix3x3::translate(-self_anchor.x, -self_anchor.y);

            if (link.target_node_id == "artboard") {
                const auto ab_anchor = builtin_anchor(
                    WorldBounds{0.0, 0.0, artboard_w_, artboard_h_}, link.target_anchor);
                if (!ab_anchor.has_value()) {
                    diags_.add_error("E405",
                                     "unknown artboard anchor '" + link.target_anchor + "'",
                                     link.span);
                    arena_[idx].node.local_transform =
                        Matrix3x3::translate(arena_[idx].local_x, arena_[idx].local_y);
                } else {
                    Matrix3x3 parent_inv = Matrix3x3::identity();
                    if (my_parent != kInvalidArenaIdx) {
                        resolve_world(my_parent);
                        parent_inv = arena_[my_parent].node.world_transform.inverse();
                    }
                    const Vec2 world_pt{ab_anchor->x + off.x, ab_anchor->y + off.y};
                    if (link.mode == ir::AnchorMode::Pin) {
                        const Vec2 local_pt = parent_inv.transform_point(world_pt);
                        arena_[idx].node.local_transform = Matrix3x3::multiply(
                            Matrix3x3::translate(local_pt.x, local_pt.y),
                            Matrix3x3::multiply(local_rs, pivot_shift));
                    } else {
                        const Matrix3x3 desired_world = Matrix3x3::multiply(
                            Matrix3x3::translate(world_pt.x, world_pt.y),
                            Matrix3x3::multiply(local_rs, pivot_shift));
                        arena_[idx].node.local_transform =
                            Matrix3x3::multiply(parent_inv, desired_world);
                    }
                }
            } else {
                const auto dep_opt = find_anchor_target(idx, link.target_node_id);
                if (!dep_opt.has_value()) {
                    std::string msg = "unknown anchor target node '" + link.target_node_id + "'";
                    if (auto qid = suggest_arena_qualified_id(link.target_node_id)) {
                        msg += " (did you mean '" + *qid + "'?)";
                    }
                    diags_.add_error("E405", std::move(msg), link.span);
                    arena_[idx].node.local_transform =
                        Matrix3x3::translate(arena_[idx].local_x, arena_[idx].local_y);
                } else {
                    const size_t dep = *dep_opt;
                    const bool is_sibling = (arena_[dep].parent_idx == my_parent);
                    if (is_sibling) {
                        if (arena_[dep].local_state == 1) {
                            emit_cycle(dep, link.span);
                            arena_[idx].node.local_transform =
                                Matrix3x3::translate(arena_[idx].local_x, arena_[idx].local_y);
                        } else {
                            resolve_local(dep);
                            resolve_bounds(dep);
                            const auto target_local_anchor =
                                find_node_local_anchor(arena_[dep].node, link.target_anchor);
                            if (!target_local_anchor.has_value()) {
                                diags_.add_error("E405",
                                                 "unknown anchor '" + link.target_node_id + "." +
                                                     link.target_anchor + "'",
                                                 link.span);
                                arena_[idx].node.local_transform = Matrix3x3::translate(
                                    arena_[idx].local_x, arena_[idx].local_y);
                            } else if (link.mode == ir::AnchorMode::Pin) {
                                const Vec2 target_pos =
                                    arena_[dep].node.local_transform.transform_point(
                                        *target_local_anchor);
                                arena_[idx].node.local_transform = Matrix3x3::multiply(
                                    Matrix3x3::translate(target_pos.x + off.x,
                                                         target_pos.y + off.y),
                                    Matrix3x3::multiply(local_rs, pivot_shift));
                            } else {
                                const Matrix3x3 at_socket = Matrix3x3::multiply(
                                    arena_[dep].node.local_transform,
                                    Matrix3x3::translate(target_local_anchor->x + off.x,
                                                         target_local_anchor->y + off.y));
                                arena_[idx].node.local_transform = Matrix3x3::multiply(
                                    at_socket, Matrix3x3::multiply(local_rs, pivot_shift));
                            }
                        }
                    } else {
                        // Cross-subtree anchor resolution: resolve target in world space and
                        // project cleanly into my_parent's local space.
                        if (arena_[dep].world_state == 1 ||
                            (my_parent != kInvalidArenaIdx && arena_[my_parent].world_state == 1)) {
                            emit_cycle(arena_[dep].world_state == 1 ? dep : my_parent, link.span);
                            arena_[idx].node.local_transform =
                                Matrix3x3::translate(arena_[idx].local_x, arena_[idx].local_y);
                        } else {
                            Matrix3x3 parent_inv = Matrix3x3::identity();
                            if (my_parent != kInvalidArenaIdx) {
                                resolve_world(my_parent);
                                parent_inv = arena_[my_parent].node.world_transform.inverse();
                            }
                            resolve_world(dep);
                            resolve_bounds(dep);
                            const auto target_local_anchor =
                                find_node_local_anchor(arena_[dep].node, link.target_anchor);
                            if (!target_local_anchor.has_value()) {
                                diags_.add_error("E405",
                                                 "unknown anchor '" + link.target_node_id + "." +
                                                     link.target_anchor + "'",
                                                 link.span);
                                arena_[idx].node.local_transform = Matrix3x3::translate(
                                    arena_[idx].local_x, arena_[idx].local_y);
                            } else if (link.mode == ir::AnchorMode::Pin) {
                                const Vec2 target_world_pos =
                                    arena_[dep].node.world_transform.transform_point(
                                        *target_local_anchor);
                                const Vec2 desired_world{target_world_pos.x + off.x,
                                                         target_world_pos.y + off.y};
                                const Vec2 local_pt = parent_inv.transform_point(desired_world);
                                arena_[idx].node.local_transform = Matrix3x3::multiply(
                                    Matrix3x3::translate(local_pt.x, local_pt.y),
                                    Matrix3x3::multiply(local_rs, pivot_shift));
                            } else {
                                const Matrix3x3 target_world_at_socket = Matrix3x3::multiply(
                                    arena_[dep].node.world_transform,
                                    Matrix3x3::translate(target_local_anchor->x + off.x,
                                                         target_local_anchor->y + off.y));
                                const Matrix3x3 desired_world = Matrix3x3::multiply(
                                    target_world_at_socket,
                                    Matrix3x3::multiply(local_rs, pivot_shift));
                                arena_[idx].node.local_transform =
                                    Matrix3x3::multiply(parent_inv, desired_world);
                            }
                        }
                    }
                }
            }

            dfs_stack.pop_back();
            arena_[idx].local_state = 2;
        };

        for (size_t i = 0; i < arena_.size(); ++i) {
            resolve_geometry(i);
        }
        for (size_t i = 0; i < arena_.size(); ++i) {
            finalize_arena_node_stroke(i);
        }
        for (size_t i = 0; i < arena_.size(); ++i) {
            resolve_bounds(i);
            resolve_world(i);
        }

        std::function<void(size_t)> resolve_clip;
        resolve_clip = [&](size_t idx) {
            if (!arena_[idx].clip_ref.has_value()) {
                arena_[idx].clip_state = 2;
                return;
            }
            if (arena_[idx].clip_state == 2) return;
            if (arena_[idx].clip_state == 1) {
                emit_clip_cycle(idx, arena_[idx].clip_ref->span);
                return;
            }
            arena_[idx].clip_state = 1;
            dfs_stack.push_back(idx);

            const ir::StringProp clip_prop = *arena_[idx].clip_ref;
            auto hctx = make_expr_ctx(arena_[idx].scope_snapshot, expr::Axis::Horizontal, true);
            bool str_err = false;
            std::string raw = eval_string_prop(clip_prop, hctx, &str_err);
            if (!str_err) {
                std::string_view sv = raw;
                while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t')) {
                    sv.remove_prefix(1);
                }
                while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t')) {
                    sv.remove_suffix(1);
                }
                if (!sv.starts_with('#')) {
                    diags_.add_error("E221",
                                     "'clip' string must be a live '#node_id' reference (got '" +
                                         std::string(sv) + "')",
                                     clip_prop.span);
                } else {
                    const std::string_view target_path = sv.substr(1);
                    const auto dep_opt = find_anchor_target(idx, target_path);
                    if (!dep_opt.has_value()) {
                        std::string msg =
                            "unknown clip target '#" + std::string(target_path) + "'";
                        if (auto qid = suggest_arena_qualified_id(target_path)) {
                            msg += " (did you mean '#" + *qid + "'?)";
                        }
                        diags_.add_error("E405", std::move(msg), clip_prop.span);
                    } else {
                        const size_t dep = *dep_opt;
                        if (dep == idx || arena_[dep].clip_state == 1) {
                            emit_clip_cycle(dep, clip_prop.span);
                        } else {
                            if (arena_[dep].clip_ref.has_value()) {
                                resolve_clip(dep);
                            }
                            EvaluatedNode clip_n;
                            bool is_shape = true;
                            const auto& p = arena_[dep].node.payload;
                            if (const auto* r = std::get_if<EvaluatedRect>(&p)) {
                                EvaluatedRect cr;
                                cr.width = r->width;
                                cr.height = r->height;
                                cr.rx = r->rx;
                                cr.ry = r->ry;
                                clip_n.payload = cr;
                            } else if (const auto* c = std::get_if<EvaluatedCircle>(&p)) {
                                EvaluatedCircle cc;
                                cc.r = c->r;
                                clip_n.payload = cc;
                            } else if (const auto* e = std::get_if<EvaluatedEllipse>(&p)) {
                                EvaluatedEllipse ce;
                                ce.rx = e->rx;
                                ce.ry = e->ry;
                                clip_n.payload = ce;
                            } else if (const auto* poly = std::get_if<EvaluatedPolygon>(&p)) {
                                EvaluatedPolygon cp;
                                cp.points = poly->points;
                                clip_n.payload = std::move(cp);
                            } else if (const auto* path = std::get_if<EvaluatedPath>(&p)) {
                                EvaluatedPath cp;
                                cp.commands = path->commands;
                                cp.fill_rule = path->fill_rule;
                                clip_n.payload = std::move(cp);
                            } else {
                                is_shape = false;
                                diags_.add_error(
                                    "E222",
                                    "clip target '#" + std::string(target_path) +
                                        "' must be a vector shape (rect, circle, ellipse, polygon, "
                                        "or path), got '" +
                                        arena_[dep].node.type_name + "'",
                                    clip_prop.span);
                            }
                            if (is_shape) {
                                clip_n.type_name = arena_[dep].node.type_name;
                                clip_n.local_bounds = arena_[dep].node.local_bounds;
                                const Matrix3x3& w_a = arena_[idx].node.world_transform;
                                const double det = w_a.e11 * w_a.e22 - w_a.e12 * w_a.e21;
                                if (std::abs(det) >= 1e-12) {
                                    clip_n.local_transform = Matrix3x3::multiply(
                                        w_a.inverse(), arena_[dep].node.world_transform);
                                    arena_[idx].node.clip_node =
                                        std::make_shared<EvaluatedNode>(std::move(clip_n));
                                }
                            }
                        }
                    }
                }
            }

            dfs_stack.pop_back();
            arena_[idx].clip_state = 2;
        };

        for (size_t i = 0; i < arena_.size(); ++i) {
            resolve_clip(i);
        }
    }

    EvaluatedNode materialize_arena_node(size_t idx) {
        EvaluatedNode out = std::move(arena_[idx].node);
        auto node_has_expanded_brush = [](const EvaluatedNode::Payload& payload) -> bool {
            auto chk = [](const std::optional<EvaluatedStroke>& s) {
                return s.has_value() && s->has_expanded_path && !s->expanded_commands.empty();
            };
            if (const auto* r = std::get_if<EvaluatedRect>(&payload)) return chk(r->stroke);
            if (const auto* c = std::get_if<EvaluatedCircle>(&payload)) return chk(c->stroke);
            if (const auto* e = std::get_if<EvaluatedEllipse>(&payload)) return chk(e->stroke);
            if (const auto* l = std::get_if<EvaluatedLine>(&payload)) return chk(l->stroke);
            if (const auto* p = std::get_if<EvaluatedPolygon>(&payload)) return chk(p->stroke);
            if (const auto* pa = std::get_if<EvaluatedPath>(&payload)) return chk(pa->stroke);
            if (const auto* t = std::get_if<EvaluatedText>(&payload)) return chk(t->stroke);
            return false;
        };

        if (out.provenance.has_own_deform || out.provenance.deformed_by_ancestor ||
            out.provenance.has_use_overrides || out.type_name == "pattern") {
            out.provenance.has_dynamic_subtree = true;
        }
        if (node_has_expanded_brush(out.payload)) {
            out.provenance.has_expanded_brush = true;
        }
        if (out.clip_node) {
            if (out.clip_node->provenance.has_dynamic_subtree) {
                out.provenance.has_dynamic_subtree = true;
            }
            if (out.clip_node->provenance.has_expanded_brush) {
                out.provenance.has_expanded_brush = true;
            }
        }
        if (out.mask && out.mask->node) {
            if (out.mask->node->provenance.has_dynamic_subtree) {
                out.provenance.has_dynamic_subtree = true;
            }
            if (out.mask->node->provenance.has_expanded_brush) {
                out.provenance.has_expanded_brush = true;
            }
        }
        if (auto* g = std::get_if<EvaluatedGroup>(&out.payload)) {
            g->children.reserve(arena_[idx].child_indices.size());
            for (size_t cidx : arena_[idx].child_indices) {
                EvaluatedNode child = materialize_arena_node(cidx);
                if (child.provenance.has_dynamic_subtree) {
                    out.provenance.has_dynamic_subtree = true;
                }
                if (child.provenance.has_expanded_brush) {
                    out.provenance.has_expanded_brush = true;
                }
                g->children.push_back(std::move(child));
            }
        }
        return out;
    }

    const ir::ProjectIR& root_project_;
    const EvalOptions& options_;
    FallbackTextMeasurer fallback_measurer_;
    const ITextMeasurer* measurer_ = nullptr;
    DefaultImageProber default_prober_;
    const IImageProber* prober_ = nullptr;
    fonts::FontResolver font_resolver_;
    std::unordered_set<std::string> warned_system_fonts_;
    pkg::Lockfile lockfile_;

    std::unordered_map<std::string, std::unique_ptr<ir::ProjectIR>> owned_deps_;
    std::unordered_map<std::string, const ir::ProjectIR*> projects_;
    std::unordered_set<std::string> loading_dirs_;
    std::unordered_set<std::string> active_components_;
    std::vector<ArenaNode> arena_;
    std::unordered_map<std::string, size_t> root_by_id_;
    std::unordered_map<std::string, std::unordered_set<std::string>> polymesh_vertices_;
    std::unordered_map<std::string, std::unordered_set<std::string>> path_point_ids_;
    std::unordered_map<std::string, std::vector<NodeDeformMeta>> node_deform_meta_;
    std::unordered_map<std::string, std::optional<fonts::SfntVerticalMetrics>> sfnt_metrics_cache_;
    std::unordered_set<const ir::GraphicIR*> audited_graphics_;

    const ir::PaletteIR* default_palette_ = nullptr;
    const ir::ProjectIR* slot_owner_project_ = nullptr;
    std::string slot_owner_graphic_id_;
    double dpi_ = 96.0;
    double artboard_w_ = 0.0;
    double artboard_h_ = 0.0;
    Diagnostics diags_;
};

} // namespace

Result<EvaluatedScene> evaluate_project(const ir::ProjectIR& root_project,
                                        const EvalOptions& options) {
    SceneEvaluator evaluator(root_project, options);
    return evaluator.run();
}

} // namespace codlustrator::eval
