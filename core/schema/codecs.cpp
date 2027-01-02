#include "schema/codecs.h"

#include "eval/path_utils.h"
#include "ir/brush_catalog.h"
#include "schema/enums.h"
#include "schema/registry.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace codlustrator::schema {

namespace {

std::vector<toon::FieldBinding<ir::NodeIR, DecodeContext>> make_common_node_fields(
    std::string_view x_note = "", std::string_view y_note = "", std::string_view style_note = "") {
    toon::ObjectCodec<ir::NodeIR, DecodeContext> c("common");
    c.schema_field("id", "String", false, false)
        .tag("type", "", "", "String")
        .field("x", &ir::NodeIR::x,
               [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                   return std::optional<ir::LengthProp>(parse_length_prop(n));
               },
               "Length", false, true, x_note)
        .field("y", &ir::NodeIR::y,
               [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                   return std::optional<ir::LengthProp>(parse_length_prop(n));
               },
               "Length", false, true, y_note)
        .field("origin", &ir::NodeIR::origin,
               [](const toon::DocNode& n, DecodeContext&, Diagnostics& d) {
                   return parse_origin(n, d);
               },
               "Anchor|Vec2", false, false,
               "Built-in or custom anchor name, [x, y], or $point_var")
        .field("rotate", &ir::NodeIR::rotate,
               [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                   return std::optional<ir::AngleProp>(parse_angle_prop(n));
               },
               "Angle", false, true)
        .field("scale", &ir::NodeIR::scale,
               [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                   return std::optional<ir::NumberProp>(parse_number_prop(n));
               },
               "Number", false, true)
        .field("scale_x", &ir::NodeIR::scale_x,
               [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                   return std::optional<ir::NumberProp>(parse_number_prop(n));
               },
               "Number", false, true)
        .field("scale_y", &ir::NodeIR::scale_y,
               [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                   return std::optional<ir::NumberProp>(parse_number_prop(n));
               },
               "Number", false, true)
        .field("opacity", &ir::NodeIR::opacity,
               [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                   return std::optional<ir::NumberProp>(parse_number_prop(n));
               },
               "Number", false, true)
        .field("visible", &ir::NodeIR::visible,
               [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                   return std::optional<ir::BoolProp>(parse_bool_prop(n));
               },
               "Bool")
        .custom_field("style", "StyleRef", false, false, style_note,
                      [](const toon::DocNode& n, ir::NodeIR& out, DecodeContext&, Diagnostics&) {
                          if (n.is_string()) out.style_ref = n.as_string();
                      })
        .schema_field("clip", "Bool|Node|NodeRef", false, false,
                      "Bool on group, inline shape node, or live '#node_id' reference")
        .custom_field("mask", "Mask", false, false, "",
                      [](const toon::DocNode& n, ir::NodeIR& out, DecodeContext& ctx,
                         Diagnostics& d) {
                          if (!n.is_object()) {
                              d.add_error(
                                  "E221",
                                  "'mask' must be an object with 'node' and optional 'method'",
                                  n.span);
                              return;
                          }
                          toon::validate_object_keys(n, mask_codec().schema(), d,
                                                     suggest_schema_key_hint);
                          const auto* mnode = n.get("node");
                          if (!mnode || !mnode->is_object()) {
                              d.add_error("E221", "'mask' requires object field 'node'", n.span);
                              return;
                          }
                          if (auto parsed = parse_node(*mnode, ctx, d)) {
                              ir::MaskIR mir;
                              mir.method = ir::MaskMethod::Alpha;
                              if (const auto* meth = n.get("method")) {
                                  if (auto pm =
                                          kMaskMethodSpec.decode(*meth, d, "E221", "mask method")) {
                                      mir.method = *pm;
                                  }
                              }
                              mir.node = std::make_shared<ir::NodeIR>(std::move(*parsed));
                              mir.span = n.span;
                              out.mask = std::move(mir);
                          }
                      })
        .field("effects", &ir::NodeIR::effects,
               [](const toon::DocNode& n, DecodeContext&, Diagnostics& d) {
                   return parse_effects_list(n, d);
               },
               "EffectList")
        .enum_field("blend", &ir::NodeIR::blend, kBlendModeSpec, "E221")
        .field("anchors", &ir::NodeIR::anchors,
               [](const toon::DocNode& n, DecodeContext&, Diagnostics& d) {
                   return parse_anchors(n, d);
               },
               "Object")
        .schema_field("pin", "AnchorLink")
        .schema_field("attach", "AnchorLink");
    return c.bindings();
}

template <typename T>
std::vector<toon::FieldBinding<T, DecodeContext>> make_flat_stroke_bindings(
    ir::StrokeIR& (*target_stroke)(T&), std::string_view color_note = "") {
    toon::ObjectCodec<T, DecodeContext> c("flat_stroke");
    auto mark = [](DecodeContext& ctx) { ctx.has_flat_stroke = true; };
    c.custom_field("stroke.color", "Paint", false, false, color_note,
                   [target_stroke, mark](const toon::DocNode& n, T& out, DecodeContext& ctx,
                                         Diagnostics& d) {
                       mark(ctx);
                       auto& st = target_stroke(out);
                       if (n.is_string() && n.as_string() == "fill") {
                           st.color_from_fill = true;
                       } else {
                           st.color = parse_paint_prop(n, false, d);
                       }
                   })
        .custom_field("stroke.width", "Length", false, false, "",
                      [target_stroke, mark](const toon::DocNode& n, T& out, DecodeContext& ctx,
                                            Diagnostics&) {
                          mark(ctx);
                          target_stroke(out).width = parse_length_prop(n);
                      })
        .custom_field("stroke.cap", "String", false, false, "",
                      [target_stroke, mark](const toon::DocNode& n, T& out, DecodeContext& ctx,
                                            Diagnostics&) {
                          mark(ctx);
                          if (n.is_string()) target_stroke(out).cap = n.as_string();
                      })
        .custom_field("stroke.join", "String", false, false, "",
                      [target_stroke, mark](const toon::DocNode& n, T& out, DecodeContext& ctx,
                                            Diagnostics&) {
                          mark(ctx);
                          if (n.is_string()) target_stroke(out).join = n.as_string();
                      })
        .custom_field("stroke.dash_offset", "Length", false, false, "",
                      [target_stroke, mark](const toon::DocNode& n, T& out, DecodeContext& ctx,
                                            Diagnostics&) {
                          mark(ctx);
                          target_stroke(out).dash_offset = parse_length_prop(n);
                      })
        .custom_field("stroke.miter_limit", "Number", false, false, "",
                      [target_stroke, mark](const toon::DocNode& n, T& out, DecodeContext& ctx,
                                            Diagnostics& d) {
                          mark(ctx);
                          target_stroke(out).miter_limit = parse_number_prop(n);
                          if (n.is_number() && n.as_number() < 0.0) {
                              d.add_error("E221", "stroke 'miter_limit' must be >= 0", n.span);
                          }
                      })
        .custom_field("stroke.order", kStrokeOrderSpec.type_name, false, false, "",
                      [target_stroke, mark](const toon::DocNode& n, T& out, DecodeContext& ctx,
                                            Diagnostics& d) {
                          mark(ctx);
                          if (auto v = kStrokeOrderSpec.decode(n, d, "E221", "stroke order")) {
                              target_stroke(out).order = *v;
                          }
                      })
        .custom_field("stroke.align", kStrokeAlignSpec.type_name, false, false, "",
                      [target_stroke, mark](const toon::DocNode& n, T& out, DecodeContext& ctx,
                                            Diagnostics& d) {
                          mark(ctx);
                          if (auto v = kStrokeAlignSpec.decode(n, d, "E221", "stroke align")) {
                              target_stroke(out).align = *v;
                          }
                      })
        .custom_field("stroke.trim_start", "Length|Percent", false, false, "",
                      [target_stroke, mark](const toon::DocNode& n, T& out, DecodeContext& ctx,
                                            Diagnostics&) {
                          mark(ctx);
                          target_stroke(out).trim_start = parse_length_prop(n);
                      })
        .custom_field("stroke.trim_end", "Length|Percent", false, false, "",
                      [target_stroke, mark](const toon::DocNode& n, T& out, DecodeContext& ctx,
                                            Diagnostics&) {
                          mark(ctx);
                          target_stroke(out).trim_end = parse_length_prop(n);
                      })
        .custom_field("stroke.brush", "BrushRef", false, false, "",
                      [target_stroke, mark](const toon::DocNode& n, T& out, DecodeContext& ctx,
                                            Diagnostics&) {
                          mark(ctx);
                          target_stroke(out).brush = parse_string_prop(n);
                      })
        .custom_field("stroke.brush_seed", "Int", false, false, "",
                      [target_stroke, mark](const toon::DocNode& n, T& out, DecodeContext& ctx,
                                            Diagnostics&) {
                          mark(ctx);
                          target_stroke(out).brush_seed = parse_number_prop(n);
                      })
        .custom_field("stroke.brush_variant", "Expr", false, false, "",
                      [target_stroke, mark](const toon::DocNode& n, T& out, DecodeContext& ctx,
                                            Diagnostics&) {
                          mark(ctx);
                          target_stroke(out).brush_variant = parse_number_prop(n);
                      })
        .custom_field("stroke.brush_index", "Expr", false, false, "",
                      [target_stroke, mark](const toon::DocNode& n, T& out, DecodeContext& ctx,
                                            Diagnostics&) {
                          mark(ctx);
                          target_stroke(out).brush_index = parse_number_prop(n);
                      });
    return c.bindings();
}

ir::StrokeIR& style_stroke_slot(ir::StyleIR& s) {
    if (!s.stroke) s.stroke.emplace();
    return *s.stroke;
}

ir::StrokeIR& face_stroke_slot(ir::PolyMeshFaceIR& f) {
    if (!f.stroke) f.stroke.emplace();
    return *f.stroke;
}

std::vector<toon::FieldBinding<ir::StyleIR, DecodeContext>> make_style_entry_bindings() {
    toon::ObjectCodec<ir::StyleIR, DecodeContext> c("style_entry");
    c.field("fill", &ir::StyleIR::fill,
            [](const toon::DocNode& n, DecodeContext&, Diagnostics& d) {
                return parse_paint_prop(n, true, d);
            },
            "Paint")
        .enum_field("fill_rule", &ir::StyleIR::fill_rule, kFillRuleSpec, "E222", false,
                    "nonzero | evenodd (default nonzero)")
        .schema_field("stroke", "Stroke")
        .include_fields(make_flat_stroke_bindings<ir::StyleIR>(style_stroke_slot))
        .field("opacity", &ir::StyleIR::opacity,
               [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                   return std::optional<ir::NumberProp>(parse_number_prop(n));
               },
               "Number")
        .custom_field("font", "FontRef", false, false, "",
                      [](const toon::DocNode& n, ir::StyleIR& out, DecodeContext&, Diagnostics&) {
                          if (n.is_string()) out.font = n.as_string();
                      })
        .field("size", &ir::StyleIR::font_size,
               [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                   return std::optional<ir::LengthProp>(parse_length_prop(n));
               },
               "Length")
        .enum_field("text_align", &ir::StyleIR::text_align, kTextAlignSpec, "E222")
        .enum_field("wrap", &ir::StyleIR::wrap, kTextWrapModeSpec, "E222")
        .field("line_height", &ir::StyleIR::line_height,
               [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                   return std::optional<ir::NumberProp>(parse_number_prop(n));
               },
               "Number|Length", false, false,
               "Bare Number multiplies native hhea advance (default 1.0); Length (px/mm/pt/em) "
               "sets explicit advance")
        .field("letter_spacing", &ir::StyleIR::letter_spacing,
               [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                   return std::optional<ir::NumberProp>(parse_number_prop(n));
               },
               "Number")
        .field("italic", &ir::StyleIR::italic,
               [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                   return std::optional<ir::NumberProp>(parse_italic_prop(n));
               },
               "Bool|Number")
        .enum_field("text_baseline", &ir::StyleIR::text_baseline, kTextBaselineSpec, "E222")
        .field("baseline_offset", &ir::StyleIR::baseline_offset,
               [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                   return std::optional<ir::LengthProp>(parse_length_prop(n));
               },
               "Length")
        .enum_field("text_box", &ir::StyleIR::text_box, kTextBoxModeSpec, "E222", false,
                    "cap | ascent | tight (default cap; trims hhea.ascent dead space above "
                    "capitals)")
        .custom_field("effects", "EffectList", false, false, "",
                      [](const toon::DocNode& n, ir::StyleIR& out, DecodeContext&, Diagnostics& d) {
                          if (n.is_string()) {
                              d.add_error(
                                  "E221",
                                  "'effects' must be a list of effect objects (hint: list fields "
                                  "cannot be quoted strings in tabular style_collection rows; use "
                                  "'kind: style' or object-map 'styles:')",
                                  n.span);
                          } else {
                              out.effects = parse_effects_list(n, d);
                          }
                      })
        .enum_field("blend", &ir::StyleIR::blend, kBlendModeSpec, "E221");
    return c.bindings();
}

void validate_style_stroke(const toon::DocNode& obj, ir::StyleIR& out, DecodeContext& ctx,
                           Diagnostics& diags) {
    const auto* nested_stroke = obj.get("stroke");
    if (nested_stroke && nested_stroke->is_null()) nested_stroke = nullptr;
    if (nested_stroke && ctx.has_flat_stroke) {
        diags.add_error("E203", "cannot mix nested 'stroke' object with flat 'stroke.*' fields",
                        obj.span);
    } else if (nested_stroke) {
        if (nested_stroke->is_string()) {
            diags.add_error(
                "E203",
                "'stroke' must be an object (hint: object fields cannot be quoted strings in "
                "tabular style_collection rows; use 'kind: style' or object-map 'styles:')",
                nested_stroke->span);
        } else {
            out.stroke = parse_stroke(*nested_stroke, diags);
        }
    }
}

template <typename ShadowIR>
std::vector<toon::FieldBinding<ShadowIR, DecodeContext>> make_shadow_bindings() {
    toon::ObjectCodec<ShadowIR, DecodeContext> c("shadow");
    c.field("color", &ShadowIR::color,
            [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                return std::optional<ir::ColorProp>(parse_color_prop(n));
            },
            "Color", false, true, "Default #000000")
        .field("opacity", &ShadowIR::opacity,
               [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                   return std::optional<ir::NumberProp>(parse_number_prop(n));
               },
               "Number", false, true, "Default 0.5")
        .vec2_field("offset", &ShadowIR::offset_x, &ShadowIR::offset_y,
                    [](const toon::DocNode& n, std::string_view label,
                       std::optional<ir::LengthProp>& ox, std::optional<ir::LengthProp>& oy,
                       DecodeContext&, Diagnostics& d) { parse_vec2_length(n, label, ox, oy, d); },
                    "Vec2", false, false,
                    "Static [dx, dy] (animate via effects[i].offset_x / offset_y)")
        .field("angle", &ShadowIR::angle,
               [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                   return std::optional<ir::AngleProp>(parse_angle_prop(n));
               },
               "Angle", false, true, "Polar alternative to offset")
        .field("distance", &ShadowIR::distance,
               [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                   return std::optional<ir::LengthProp>(parse_length_prop(n));
               },
               "Length", false, true, "Polar alternative to offset")
        .field("blur", &ShadowIR::blur,
               [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                   return std::optional<ir::LengthProp>(parse_length_prop(n));
               },
               "Length", false, true, "Default 10px")
        .field("quality", &ShadowIR::quality,
               [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                   return std::optional<ir::NumberProp>(parse_number_prop(n));
               },
               "Int", false, false, "0..100 (default 50)");
    return c.bindings();
}

std::vector<toon::FieldBinding<ir::BrushIR, DecodeContext>> make_brush_entry_bindings() {
    toon::ObjectCodec<ir::BrushIR, DecodeContext> c("brush_entry");
    c.enum_field("type", &ir::BrushIR::type, kBrushTypeSpec, "E221", true,
                 "width_profile | calligraphic | art_brush")
        .enum_field("medium", &ir::BrushIR::medium, kBrushMediumSpec, "E221", true,
                    "Canonical medium enum")
        .schema_field("tags", "StringList", false, false,
                      "Canonical tags (or declared in custom_tags)")
        .schema_field("custom_tags", "StringList", false, false,
                      "Optional local custom tag declarations")
        .schema_field("recommended_width", "Range2", false, false,
                      "[min, max] width hint in px (e.g. [4, 16] or [4px, 16px])")
        .schema_field("description", "String")
        .schema_field("variants", "VariantList", false, false,
                      "Optional organic variant pool (mutually exclusive with top-level "
                      "profile/silhouette)")
        .schema_field("profile", "Table", false, false,
                      "profile[N]{t,width} or {t,left,right} (total=(left+right)*width; left = "
                      "screen-space left normal)")
        .schema_field("interpolation", "String", false, false, "smooth | linear (default smooth)")
        .schema_field("nib_angle", "Angle", false, false, "Calligraphic nib angle (default 45deg)")
        .schema_field("roundness", "Number", false, false, "Calligraphic nib roundness 0.05..1.0")
        .schema_field("silhouette", "String", false, false,
                      "Normalized SVG path d (u in [0,1], v in [-1,1])")
        .schema_field("body_mode", "String", false, false, "stretch | repeat (default stretch)")
        .schema_field("cap_start", "Number", false, false,
                      "Art brush start cap ratio (default 0.15)")
        .schema_field("cap_end", "Number", false, false, "Art brush end cap ratio (default 0.15)")
        .schema_field("grain_scale", "Number", false, false,
                      "Repeat body grain scale > 0 (default 1.0)");
    return c.bindings();
}

std::optional<double> parse_angle_deg_literal(const toon::DocNode& n) {
    if (n.is_number()) return n.as_number();
    if (!n.is_string()) return std::nullopt;
    std::string_view sv = n.as_string();
    while (!sv.empty() && sv.front() == ' ') sv.remove_prefix(1);
    while (!sv.empty() && sv.back() == ' ') sv.remove_suffix(1);
    double mult = 1.0;
    if (sv.size() > 3 && sv.ends_with("deg")) {
        sv.remove_suffix(3);
    } else if (sv.size() > 3 && sv.ends_with("rad")) {
        mult = 180.0 / 3.14159265358979323846;
        sv.remove_suffix(3);
    }
    std::string tmp(sv);
    char* end = nullptr;
    const double val = std::strtod(tmp.c_str(), &end);
    if (end != tmp.c_str() + tmp.size() || !std::isfinite(val)) return std::nullopt;
    return val * mult;
}

bool parse_brush_variant_fields(const toon::DocNode& obj, ir::BrushType btype,
                                ir::BrushVariantIR& var, Diagnostics& diags) {
    var.span = obj.span;
    bool ok = true;

    if (const auto* interp = obj.get("interpolation")) {
        if (auto pi = kBrushInterpolationSpec.decode(*interp, diags, "E221",
                                                     "brush interpolation")) {
            var.interpolation = *pi;
        } else {
            ok = false;
        }
    }
    if (const auto* bm = obj.get("body_mode")) {
        if (auto pb =
                kArtBrushBodyModeSpec.decode(*bm, diags, "E221", "art brush body_mode")) {
            var.body_mode = *pb;
        } else {
            ok = false;
        }
    }
    if (const auto* cs = obj.get("cap_start")) {
        if (!cs->is_number() || cs->as_number() < 0.0) {
            diags.add_error("E221", "art brush 'cap_start' must be a number >= 0", cs->span);
            ok = false;
        } else {
            var.cap_start = cs->as_number();
        }
    }
    if (const auto* ce = obj.get("cap_end")) {
        if (!ce->is_number() || ce->as_number() < 0.0) {
            diags.add_error("E221", "art brush 'cap_end' must be a number >= 0", ce->span);
            ok = false;
        } else {
            var.cap_end = ce->as_number();
        }
    }
    if (var.cap_start + var.cap_end >= 0.95) {
        diags.add_error("E221", "art brush 'cap_start + cap_end' must be < 0.95", obj.span);
        ok = false;
    }
    if (const auto* gs = obj.get("grain_scale")) {
        if (!gs->is_number() || gs->as_number() <= 0.0) {
            diags.add_error("E221", "art brush 'grain_scale' must be > 0", gs->span);
            ok = false;
        } else {
            var.grain_scale = gs->as_number();
        }
    }

    if (btype == ir::BrushType::WidthProfile) {
        const auto* prof = obj.get("profile");
        if (!prof || !prof->is_array() || prof->as_array().size() < 2) {
            diags.add_error("E221",
                            "width_profile brush requires 'profile' table with at least 2 rows",
                            prof ? prof->span : obj.span);
            return false;
        }
        double prev_t = -1.0;
        var.profile.clear();
        var.profile.reserve(prof->as_array().size());
        for (const auto& row : prof->as_array()) {
            if (!row.is_object()) {
                diags.add_error("E221", "brush profile row must be an object", row.span);
                ok = false;
                continue;
            }
            toon::validate_object_keys(row, brush_profile_row_codec().schema(), diags,
                                       suggest_schema_key_hint);
            const auto* tn = row.get("t");
            if (!tn || !tn->is_number() || tn->as_number() < 0.0 || tn->as_number() > 1.0) {
                diags.add_error("E221", "brush profile 't' must be a number in [0, 1]",
                                tn ? tn->span : row.span);
                ok = false;
                continue;
            }
            const double tval = tn->as_number();
            if (tval < prev_t - 1e-9) {
                diags.add_error("E221", "brush profile 't' values must be non-decreasing",
                                tn->span);
                ok = false;
            }
            prev_t = tval;

            ir::WidthProfileSampleIR sample;
            sample.t = tval;
            sample.span = row.span;
            const auto* wn = row.get("width");
            const auto* ln = row.get("left");
            const auto* rn = row.get("right");
            if (wn && (ln || rn)) {
                diags.add_error(
                    "E221",
                    "brush profile row cannot mix 'width' with asymmetric 'left'/'right'",
                    row.span);
                ok = false;
            } else if (wn) {
                if (!wn->is_number() || wn->as_number() < 0.0) {
                    diags.add_error("E221", "brush profile 'width' must be >= 0", wn->span);
                    ok = false;
                } else {
                    sample.width = wn->as_number();
                }
            } else if (ln || rn) {
                if (ln) {
                    if (!ln->is_number() || ln->as_number() < 0.0) {
                        diags.add_error("E221", "brush profile 'left' must be >= 0", ln->span);
                        ok = false;
                    } else {
                        sample.left = ln->as_number();
                    }
                }
                if (rn) {
                    if (!rn->is_number() || rn->as_number() < 0.0) {
                        diags.add_error("E221", "brush profile 'right' must be >= 0", rn->span);
                        ok = false;
                    } else {
                        sample.right = rn->as_number();
                    }
                }
            } else {
                diags.add_error("E221", "brush profile row requires 'width' or 'left'/'right'",
                                row.span);
                ok = false;
            }
            var.profile.push_back(std::move(sample));
        }
    } else if (btype == ir::BrushType::Calligraphic) {
        if (const auto* ang = obj.get("nib_angle")) {
            if (auto deg = parse_angle_deg_literal(*ang)) {
                var.nib_angle_deg = *deg;
            } else {
                diags.add_error("E221", "calligraphic 'nib_angle' must be an angle or number",
                                ang->span);
                ok = false;
            }
        }
        if (const auto* rnd = obj.get("roundness")) {
            if (!rnd->is_number() || rnd->as_number() < 0.05 || rnd->as_number() > 1.0) {
                diags.add_error("E221", "calligraphic 'roundness' must be a number in [0.05, 1.0]",
                                rnd->span);
                ok = false;
            } else {
                var.roundness = rnd->as_number();
            }
        }
    } else if (btype == ir::BrushType::ArtBrush) {
        const auto* sil = obj.get("silhouette");
        if (!sil || !sil->is_string() || sil->as_string().empty()) {
            diags.add_error("E221", "art_brush requires non-empty 'silhouette' SVG path d",
                            sil ? sil->span : obj.span);
            return false;
        }
        std::string perr;
        auto cmds = eval::parse_svg_path_d_checked(sil->as_string(), perr);
        if (!perr.empty() || cmds.empty()) {
            diags.add_error("E221",
                            "invalid art_brush 'silhouette' path: " +
                                (perr.empty() ? "empty path" : perr),
                            sil->span);
            return false;
        }
        var.silhouette_d = sil->as_string();
    }
    return ok;
}

std::vector<ir::GradientStopIR> parse_gradient_stops(const toon::DocNode& grad_node,
                                                     Diagnostics& diags) {
    std::vector<ir::GradientStopIR> stops;
    const auto* stops_node = grad_node.get("stops");
    if (!stops_node || !stops_node->is_array() || stops_node->as_array().size() < 2) {
        diags.add_error("E221", "gradient requires 'stops' table/array with at least 2 stops",
                        stops_node ? stops_node->span : grad_node.span);
        return stops;
    }
    stops.reserve(stops_node->as_array().size());
    for (const auto& row : stops_node->as_array()) {
        toon::validate_object_keys(row, gradient_stop_row_codec().schema(), diags,
                                   suggest_schema_key_hint);
        const auto* off = row.get("offset");
        const auto* col = row.get("color");
        if (!off || !col) {
            diags.add_error("E221", "gradient stop row requires 'offset' and 'color'", row.span);
            continue;
        }
        stops.push_back(
            ir::GradientStopIR{parse_number_prop(*off), parse_color_prop(*col), row.span});
    }
    return stops;
}

} // namespace

// ---------------------------------------------------------------------------
// Contextual E220 hints
// ---------------------------------------------------------------------------

std::string suggest_schema_key_hint(std::string_view key, const toon::ObjectSchema& schema) {
    if (key == "clip_path") {
        return "use 'clip: { type: path, d: ... }' or 'clip: #node_id' instead";
    }
    if (schema.context_name == "group node" && key == "children") {
        return "did you mean 'nodes'?";
    }
    if (schema.context_name == "ellipse node" && key == "r") {
        return "use 'rx'/'ry' on ellipse, or 'type: circle' for 'r'";
    }
    if ((schema.context_name == "circle node" || schema.context_name == "ellipse node") &&
        (key == "cx" || key == "cy")) {
        return key == "cx" ? "use 'x' or 'pin'" : "use 'y' or 'pin'";
    }
    if (schema.context_name == "text node") {
        if (key == "text" || key == "value") return "did you mean 'content'?";
        if (key == "font_size" || key == "font-size") return "did you mean 'size'?";
    }
    if (schema.context_name == "component" && (key == "width" || key == "height")) {
        return "use 'bounds: { width: ..., height: ... }'";
    }
    if (schema.context_name == "style" && key == "styles") {
        return "did you mean 'kind: style_collection'?";
    }
    return {};
}

// ---------------------------------------------------------------------------
// Primitive decoders
// ---------------------------------------------------------------------------

std::string node_to_raw_text(const toon::DocNode& node) {
    if (node.is_string()) return node.as_string();
    if (node.is_int()) return std::to_string(node.as_int());
    if (node.is_double()) return std::to_string(node.as_number());
    if (node.is_bool()) return node.as_bool() ? "true" : "false";
    return {};
}

ir::LengthProp parse_length_prop(const toon::DocNode& node) {
    if (node.is_number()) return ir::LengthProp::literal(node.as_number(), node.span);
    return ir::LengthProp::expr(node_to_raw_text(node), node.span);
}

ir::NumberProp parse_number_prop(const toon::DocNode& node) {
    if (node.is_number()) return ir::NumberProp::literal(node.as_number(), node.span);
    return ir::NumberProp::expr(node_to_raw_text(node), node.span);
}

ir::AngleProp parse_angle_prop(const toon::DocNode& node) {
    if (node.is_number()) return ir::AngleProp::literal(node.as_number(), node.span);
    return ir::AngleProp::expr(node_to_raw_text(node), node.span);
}

ir::ColorProp parse_color_prop(const toon::DocNode& node) {
    std::string text = node_to_raw_text(node);
    if (!text.empty() && text[0] == '#') {
        return ir::ColorProp::literal(std::move(text), node.span);
    }
    return ir::ColorProp::expr(std::move(text), node.span);
}

static bool is_direct_var_ref(std::string_view sv) noexcept {
    if (sv.size() < 2 || sv[0] != '$') return false;
    const unsigned char c1 = static_cast<unsigned char>(sv[1]);
    if (!((c1 >= 'A' && c1 <= 'Z') || (c1 >= 'a' && c1 <= 'z') || c1 == '_')) return false;
    bool prev_dot = false;
    for (size_t i = 2; i < sv.size(); ++i) {
        const unsigned char ch = static_cast<unsigned char>(sv[i]);
        if (ch == '.') {
            if (prev_dot || i + 1 == sv.size()) return false;
            prev_dot = true;
            continue;
        }
        prev_dot = false;
        const bool ok = (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
                        (ch >= '0' && ch <= '9') || ch == '_';
        if (!ok) return false;
    }
    return true;
}

ir::StringProp parse_string_prop(const toon::DocNode& node) {
    std::string text = node_to_raw_text(node);
    if (text.find("${") != std::string::npos || is_direct_var_ref(text)) {
        return ir::StringProp::expr(std::move(text), node.span);
    }
    return ir::StringProp::literal(std::move(text), node.span);
}

ir::BoolProp parse_bool_prop(const toon::DocNode& node) {
    if (node.is_bool()) return ir::BoolProp::literal(node.as_bool(), node.span);
    return ir::BoolProp::expr(node_to_raw_text(node), node.span);
}

ir::NumberProp parse_italic_prop(const toon::DocNode& n) {
    if (n.is_bool()) return ir::NumberProp::literal(n.as_bool() ? 0.18 : 0.0, n.span);
    return parse_number_prop(n);
}

bool is_point_var_ref(const toon::DocNode& n) noexcept {
    return n.is_string() && n.as_string().size() >= 2 && n.as_string()[0] == '$';
}

std::optional<double> parse_time_seconds(std::string_view sv) noexcept {
    if (sv.empty()) return std::nullopt;
    double scale = 1.0;
    if (sv.size() > 2 && sv.substr(sv.size() - 2) == "ms") {
        scale = 0.001;
        sv.remove_suffix(2);
    } else if (sv.size() > 1 && sv.back() == 's') {
        sv.remove_suffix(1);
    }
    if (sv.empty()) return std::nullopt;
    std::string tmp(sv);
    char* end = nullptr;
    const double val = std::strtod(tmp.c_str(), &end);
    if (end != tmp.c_str() + tmp.size() || !std::isfinite(val)) return std::nullopt;
    return val * scale;
}

std::optional<ir::EasingIR> parse_easing_spec(std::string_view sv) {
    while (!sv.empty() && sv.front() == ' ') sv.remove_prefix(1);
    while (!sv.empty() && sv.back() == ' ') sv.remove_suffix(1);
    if (sv.empty() || sv == "linear") return ir::EasingIR{ir::EaseKind::Linear, 0.0, 0.0, 1.0, 1.0};
    if (sv == "ease-in") return ir::EasingIR{ir::EaseKind::EaseIn, 0.42, 0.0, 1.0, 1.0};
    if (sv == "ease-out") return ir::EasingIR{ir::EaseKind::EaseOut, 0.0, 0.0, 0.58, 1.0};
    if (sv == "ease-in-out") return ir::EasingIR{ir::EaseKind::EaseInOut, 0.42, 0.0, 0.58, 1.0};
    if (sv == "step") return ir::EasingIR{ir::EaseKind::Step, 0.0, 0.0, 1.0, 1.0};
    if (sv.starts_with("cubic(") && sv.ends_with(")")) {
        std::string_view inner = sv.substr(6, sv.size() - 7);
        double vals[4] = {};
        size_t pos = 0;
        for (int k = 0; k < 4; ++k) {
            size_t comma = inner.find(',', pos);
            if (k < 3 && comma == std::string_view::npos) return std::nullopt;
            if (k == 3 && comma != std::string_view::npos) return std::nullopt;
            std::string_view part = (comma == std::string_view::npos)
                                        ? inner.substr(pos)
                                        : inner.substr(pos, comma - pos);
            while (!part.empty() && part.front() == ' ') part.remove_prefix(1);
            while (!part.empty() && part.back() == ' ') part.remove_suffix(1);
            if (part.empty()) return std::nullopt;
            std::string tmp(part);
            char* end = nullptr;
            vals[k] = std::strtod(tmp.c_str(), &end);
            if (end != tmp.c_str() + tmp.size() || !std::isfinite(vals[k])) return std::nullopt;
            if (comma != std::string_view::npos) pos = comma + 1;
        }
        if (vals[0] < 0.0 || vals[0] > 1.0 || vals[2] < 0.0 || vals[2] > 1.0) return std::nullopt;
        return ir::EasingIR{ir::EaseKind::CubicBezier, vals[0], vals[1], vals[2], vals[3]};
    }
    return std::nullopt;
}

bool parse_vec2_length(const toon::DocNode& node, std::string_view label,
                       std::optional<ir::LengthProp>& out_x, std::optional<ir::LengthProp>& out_y,
                       Diagnostics& diags) {
    if (!node.is_array() || node.as_array().size() != 2) {
        diags.add_error("E221",
                        "gradient '" + std::string(label) +
                            "' must be a 2-element coordinate array [x, y]",
                        node.span);
        return false;
    }
    out_x = parse_length_prop(node.as_array()[0]);
    out_y = parse_length_prop(node.as_array()[1]);
    return true;
}

std::vector<std::string> parse_string_list(const toon::DocNode& node, std::string_view field_name,
                                           Diagnostics& diags) {
    std::vector<std::string> out;
    if (!node.is_array()) {
        diags.add_error("E221", "'" + std::string(field_name) + "' must be an array of strings",
                        node.span);
        return out;
    }
    for (const auto& item : node.as_array()) {
        if (!item.is_string() || item.as_string().empty()) {
            diags.add_error("E221",
                            "'" + std::string(field_name) + "' entries must be non-empty strings",
                            item.span);
            continue;
        }
        out.push_back(item.as_string());
    }
    return out;
}

std::optional<std::pair<double, double>> parse_recommended_width(const toon::DocNode& node,
                                                                 Diagnostics& diags) {
    auto parse_px_num = [](const toon::DocNode& item) -> std::optional<double> {
        if (item.is_number()) return item.as_number();
        if (item.is_string()) {
            std::string_view sv = item.as_string();
            while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t')) sv.remove_prefix(1);
            while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t')) sv.remove_suffix(1);
            if (!sv.ends_with("px")) return std::nullopt;
            sv.remove_suffix(2);
            if (sv.empty()) return std::nullopt;
            std::string buf(sv);
            char* endp = nullptr;
            const double val = std::strtod(buf.c_str(), &endp);
            if (endp != buf.c_str() + buf.size() || !std::isfinite(val)) return std::nullopt;
            return val;
        }
        return std::nullopt;
    };

    if (!node.is_array() || node.as_array().size() != 2) {
        diags.add_error("E221",
                        "'recommended_width' must be a 2-value array [min, max] (numbers or px)",
                        node.span);
        return std::nullopt;
    }
    const auto mn_opt = parse_px_num(node.as_array()[0]);
    const auto mx_opt = parse_px_num(node.as_array()[1]);
    if (!mn_opt.has_value() || !mx_opt.has_value()) {
        diags.add_error("E221",
                        "'recommended_width' must be a 2-value array [min, max] (numbers or px)",
                        node.span);
        return std::nullopt;
    }
    const double mn = *mn_opt;
    const double mx = *mx_opt;
    if (mn <= 0.0 || mx < mn) {
        diags.add_error("E221", "'recommended_width' requires 0 < min <= max", node.span);
        return std::nullopt;
    }
    return std::make_pair(mn, mx);
}

void validate_brush_tags(const std::vector<std::string>& tags,
                         const std::unordered_set<std::string>& allowed_custom,
                         const SourceSpan& span, Diagnostics& diags) {
    for (const auto& t : tags) {
        if (!ir::is_canonical_brush_tag(t) && allowed_custom.count(t) == 0) {
            std::string msg = "unknown brush tag '" + t +
                              "' (use a canonical tag or declare it in 'custom_tags: [";
            msg += t + "]')";
            diags.add_error("E221", std::move(msg), span);
        }
    }
}

// ---------------------------------------------------------------------------
// ObjectCodecs — Single Source of Truth for decoding + schema introspection
// ---------------------------------------------------------------------------

const toon::ObjectCodec<ir::ManifestIR, DecodeContext>& manifest_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::ManifestIR, DecodeContext> c("project.toon");
        c.missing_error_code("E201")
            .hint_fn(suggest_schema_key_hint)
            .custom_field("name", "String", true, false, "",
                          [](const toon::DocNode& n, ir::ManifestIR& out, DecodeContext&,
                             Diagnostics& d) {
                              if (n.is_string()) {
                                  out.name = n.as_string();
                              } else {
                                  d.add_error("E201",
                                              "project manifest requires string field 'name'",
                                              n.span);
                              }
                          })
            .custom_field("version", "String", false, false, "",
                          [](const toon::DocNode& n, ir::ManifestIR& out, DecodeContext&,
                             Diagnostics&) { out.version = node_to_raw_text(n); })
            .custom_field("paths", "Object", false, false, "",
                          [](const toon::DocNode& n, ir::ManifestIR& out, DecodeContext& ctx,
                             Diagnostics& d) {
                              if (!n.is_object()) {
                                  d.add_error("E201", "'paths' in project.toon must be an object",
                                              n.span);
                                  return;
                              }
                              manifest_paths_codec().decode(n, out.paths, ctx, d);
                          })
            .custom_field("defaults", "Object", false, false, "",
                          [](const toon::DocNode& n, ir::ManifestIR& out, DecodeContext& ctx,
                             Diagnostics& d) {
                              if (!n.is_object()) {
                                  d.add_error("E201",
                                              "'defaults' in project.toon must be an object",
                                              n.span);
                                  return;
                              }
                              manifest_defaults_codec().decode(n, out.defaults, ctx, d);
                          })
            .custom_field("deps", "Object", false, false, "",
                          [](const toon::DocNode& n, ir::ManifestIR& out, DecodeContext&,
                             Diagnostics& d) {
                              if (!n.is_object()) {
                                  d.add_error("E201", "'deps' in project.toon must be an object",
                                              n.span);
                                  return;
                              }
                              for (const auto& f : n.as_object()) {
                                  out.deps.push_back(ir::NamedEntry{
                                      f.key, node_to_raw_text(f.value), f.key_span});
                              }
                          })
            .custom_field("entries", "Object", false, false, "",
                          [](const toon::DocNode& n, ir::ManifestIR& out, DecodeContext&,
                             Diagnostics& d) {
                              if (!n.is_object()) {
                                  d.add_error("E201", "'entries' in project.toon must be an object",
                                              n.span);
                                  return;
                              }
                              for (const auto& f : n.as_object()) {
                                  out.entries.push_back(ir::NamedEntry{
                                      f.key, node_to_raw_text(f.value), f.key_span});
                              }
                          });
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::PathsIR, DecodeContext>& manifest_paths_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::PathsIR, DecodeContext> c("project.toon 'paths'");
        c.missing_error_code("E201").hint_fn(suggest_schema_key_hint);
        auto str_dec = [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
            return n.is_string() ? n.as_string() : std::string();
        };
        auto bind_path = [&](std::string_view key, std::string ir::PathsIR::* ptr) {
            c.custom_field(key, "String", false, false, "",
                           [ptr, str_dec](const toon::DocNode& n, ir::PathsIR& out,
                                          DecodeContext& ctx, Diagnostics& d) {
                               if (n.is_string()) out.*ptr = str_dec(n, ctx, d);
                           });
        };
        bind_path("art", &ir::PathsIR::art);
        bind_path("palettes", &ir::PathsIR::palettes);
        bind_path("styles", &ir::PathsIR::styles);
        bind_path("brushes", &ir::PathsIR::brushes);
        bind_path("fonts", &ir::PathsIR::fonts);
        bind_path("assets", &ir::PathsIR::assets);
        bind_path("renders", &ir::PathsIR::renders);
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::DefaultsIR, DecodeContext>& manifest_defaults_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::DefaultsIR, DecodeContext> c("project.toon 'defaults'");
        c.missing_error_code("E201")
            .hint_fn(suggest_schema_key_hint)
            .custom_field("dpi", "Number", false, false, "",
                          [](const toon::DocNode& n, ir::DefaultsIR& out, DecodeContext&,
                             Diagnostics& d) {
                              if (!n.is_number() || n.as_number() <= 0.0) {
                                  d.add_error("E201", "'defaults.dpi' must be a positive number",
                                              n.span);
                              } else {
                                  out.dpi = n.as_number();
                              }
                          })
            .custom_field("palette", "PaletteRef", false, false, "",
                          [](const toon::DocNode& n, ir::DefaultsIR& out, DecodeContext&,
                             Diagnostics&) {
                              if (n.is_string()) out.palette = n.as_string();
                          });
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::PaletteIR, DecodeContext>& palette_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::PaletteIR, DecodeContext> c("palette");
        c.missing_error_code("E203")
            .hint_fn(suggest_schema_key_hint)
            .tag("kind", "palette", "'palette'")
            .schema_field("colors", "Table|Object", true, false);
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::PaletteColorIR, DecodeContext>& palette_row_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::PaletteColorIR, DecodeContext> c("palette color row");
        c.missing_error_code("E203")
            .hint_fn(suggest_schema_key_hint)
            .custom_field("id", "String", true, false, "",
                          [](const toon::DocNode& n, ir::PaletteColorIR& out, DecodeContext&,
                             Diagnostics&) { out.id = node_to_raw_text(n); })
            .field("value", &ir::PaletteColorIR::value,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return parse_color_prop(n);
                   },
                   "Color", true, false);
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::StyleIR, DecodeContext>& style_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::StyleIR, DecodeContext> c("style");
        c.missing_error_code("E203")
            .hint_fn(suggest_schema_key_hint)
            .tag("kind", "style", "'style'")
            .include_fields(make_style_entry_bindings())
            .validate(validate_style_stroke);
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::StyleIR, DecodeContext>& style_collection_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::StyleIR, DecodeContext> c("style_collection");
        c.missing_error_code("E203")
            .hint_fn(suggest_schema_key_hint)
            .tag("kind", "style_collection", "'style_collection'")
            .schema_field("styles", "Table|Object", true, false);
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::StyleIR, DecodeContext>& style_entry_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::StyleIR, DecodeContext> c("style entry");
        c.missing_error_code("E203")
            .hint_fn(suggest_schema_key_hint)
            .include_fields(make_style_entry_bindings())
            .validate(validate_style_stroke);
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::StyleIR, DecodeContext>& style_row_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::StyleIR, DecodeContext> c("style_collection row");
        c.missing_error_code("E203")
            .hint_fn(suggest_schema_key_hint)
            .schema_field("id", "String", true, false)
            .include_fields(make_style_entry_bindings())
            .validate(validate_style_stroke);
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::StrokeIR, DecodeContext>& stroke_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::StrokeIR, DecodeContext> c("stroke");
        c.missing_error_code("E221")
            .hint_fn(suggest_schema_key_hint)
            .custom_field("color", "Paint", false, true, "",
                          [](const toon::DocNode& n, ir::StrokeIR& out, DecodeContext&,
                             Diagnostics& d) {
                              if (n.is_string() && n.as_string() == "fill") {
                                  out.color_from_fill = true;
                              } else {
                                  out.color = parse_paint_prop(n, false, d);
                              }
                          })
            .field("width", &ir::StrokeIR::width,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::LengthProp>(parse_length_prop(n));
                   },
                   "Length", false, true)
            .custom_field("cap", "String", false, false, "",
                          [](const toon::DocNode& n, ir::StrokeIR& out, DecodeContext&,
                             Diagnostics&) {
                              if (n.is_string()) out.cap = n.as_string();
                          })
            .custom_field("join", "String", false, false, "",
                          [](const toon::DocNode& n, ir::StrokeIR& out, DecodeContext&,
                             Diagnostics&) {
                              if (n.is_string()) out.join = n.as_string();
                          })
            .custom_field("dash", "LengthList", false, false, "",
                          [](const toon::DocNode& n, ir::StrokeIR& out, DecodeContext&,
                             Diagnostics& d) {
                              if (!n.is_array() || n.as_array().empty()) {
                                  d.add_error("E221",
                                              "stroke 'dash' must be a non-empty array of lengths",
                                              n.span);
                                  return;
                              }
                              for (const auto& el : n.as_array()) {
                                  out.dash.push_back(parse_length_prop(el));
                              }
                          })
            .field("dash_offset", &ir::StrokeIR::dash_offset,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::LengthProp>(parse_length_prop(n));
                   },
                   "Length", false, true)
            .custom_field("miter_limit", "Number", false, false, "Default 4.0 (>= 0)",
                          [](const toon::DocNode& n, ir::StrokeIR& out, DecodeContext&,
                             Diagnostics& d) {
                              out.miter_limit = parse_number_prop(n);
                              if (n.is_number() && n.as_number() < 0.0) {
                                  d.add_error("E221", "stroke 'miter_limit' must be >= 0", n.span);
                              }
                          })
            .enum_field("order", &ir::StrokeIR::order, kStrokeOrderSpec, "E221", false,
                        "over | under (default over)")
            .enum_field("align", &ir::StrokeIR::align, kStrokeAlignSpec, "E221", false,
                        "center | inside | outside | left | right (default center)")
            .field("trim_start", &ir::StrokeIR::trim_start,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::LengthProp>(parse_length_prop(n));
                   },
                   "Length|Percent", false, true, "Default 0%")
            .field("trim_end", &ir::StrokeIR::trim_end,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::LengthProp>(parse_length_prop(n));
                   },
                   "Length|Percent", false, true, "Default 100%")
            .field("brush", &ir::StrokeIR::brush,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::StringProp>(parse_string_prop(n));
                   },
                   "BrushRef", false, false,
                   "@std/brushes/<id>, @brushes/<id>, @<dep>/brushes/<id>, or brush_group")
            .field("brush_seed", &ir::StrokeIR::brush_seed,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::NumberProp>(parse_number_prop(n));
                   },
                   "Int", false, false, "Deterministic variant hash seed (default 0)")
            .field("brush_variant", &ir::StrokeIR::brush_variant,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::NumberProp>(parse_number_prop(n));
                   },
                   "Expr", false, false,
                   "Explicit variant index expression (supports $i, $t, $time, params)")
            .field("brush_index", &ir::StrokeIR::brush_index,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::NumberProp>(parse_number_prop(n));
                   },
                   "Expr", false, false,
                   "Explicit brush_group member (or variant) index expression");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::BrushIR, DecodeContext>& brush_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::BrushIR, DecodeContext> c("brush");
        c.missing_error_code("E203")
            .hint_fn(suggest_schema_key_hint)
            .tag("kind", "brush", "'brush'")
            .include_fields(make_brush_entry_bindings());
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::BrushIR, DecodeContext>& brush_collection_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::BrushIR, DecodeContext> c("brush_collection");
        c.missing_error_code("E203")
            .hint_fn(suggest_schema_key_hint)
            .tag("kind", "brush_collection", "'brush_collection'")
            .schema_field("custom_tags", "StringList", false, false,
                          "Local custom tags shared by entries")
            .schema_field("brushes", "Object", true, false, "Map of brush_id -> brush entry");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::BrushIR, DecodeContext>& brush_entry_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::BrushIR, DecodeContext> c("brush entry");
        c.missing_error_code("E203")
            .hint_fn(suggest_schema_key_hint)
            .include_fields(make_brush_entry_bindings());
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::BrushVariantIR, DecodeContext>& brush_variant_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::BrushVariantIR, DecodeContext> c("brush variant");
        c.missing_error_code("E221")
            .hint_fn(suggest_schema_key_hint)
            .schema_field("profile", "Table", false, false, "profile[N]{t,width} or {t,left,right}")
            .schema_field("interpolation", "String", false, false, "smooth | linear")
            .schema_field("nib_angle", "Angle")
            .schema_field("roundness", "Number")
            .schema_field("silhouette", "String")
            .schema_field("body_mode", "String", false, false, "stretch | repeat")
            .schema_field("cap_start", "Number")
            .schema_field("cap_end", "Number")
            .schema_field("grain_scale", "Number");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::WidthProfileSampleIR, DecodeContext>& brush_profile_row_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::WidthProfileSampleIR, DecodeContext> c("brush profile row");
        c.missing_error_code("E221")
            .hint_fn(suggest_schema_key_hint)
            .schema_field("t", "Number", true, false, "Normalized arc length 0..1")
            .schema_field("width", "Number", false, false, "Symmetric width multiplier (>= 0)")
            .schema_field("left", "Number", false, false, "Asymmetric left half-width multiplier")
            .schema_field("right", "Number", false, false,
                          "Asymmetric right half-width multiplier");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::BrushGroupIR, DecodeContext>& brush_group_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::BrushGroupIR, DecodeContext> c("brush_group");
        c.missing_error_code("E203")
            .hint_fn(suggest_schema_key_hint)
            .tag("kind", "brush_group", "'brush_group'")
            .schema_field("brushes", "StringList", true, false, "Member brush refs (non-empty)")
            .enum_field("medium", &ir::BrushGroupIR::medium, kBrushMediumSpec, "E221")
            .schema_field("tags", "StringList")
            .schema_field("custom_tags", "StringList")
            .schema_field("recommended_width", "Range2")
            .schema_field("description", "String");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::FontDeclIR, DecodeContext>& font_file_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::FontDeclIR, DecodeContext> c("font");
        c.missing_error_code("E203")
            .hint_fn(suggest_schema_key_hint)
            .tag("kind", "font", "'font'")
            .enum_field("source", &ir::FontDeclIR::source, kFontSourceSpec, "E203", true)
            .schema_field("path", "String", false, false,
                          "Static .ttf/.otf font path (variable fonts are not instanced)")
            .schema_field("family", "String")
            .schema_field("weight", "Int")
            .schema_field("italic", "Bool");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::FontDeclIR, DecodeContext>& font_collection_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::FontDeclIR, DecodeContext> c("font_collection");
        c.missing_error_code("E203")
            .hint_fn(suggest_schema_key_hint)
            .tag("kind", "font_collection", "'font_collection'")
            .schema_field("fonts", "Table", true, false);
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::FontDeclIR, DecodeContext>& font_row_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::FontDeclIR, DecodeContext> c("font_collection row");
        c.missing_error_code("E203")
            .hint_fn(suggest_schema_key_hint)
            .schema_field("id", "String", true, false)
            .enum_field("source", &ir::FontDeclIR::source, kFontSourceSpec, "E203", true)
            .schema_field("path", "String", false, false,
                          "Static .ttf/.otf font path (variable fonts are not instanced)")
            .schema_field("family", "String")
            .schema_field("weight", "Int")
            .schema_field("italic", "Bool");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::GraphicIR, DecodeContext>& graphic_codec(ir::GraphicKind kind) {
    static const auto scene_c = [] {
        toon::ObjectCodec<ir::GraphicIR, DecodeContext> c("scene");
        c.missing_error_code("E203")
            .hint_fn(suggest_schema_key_hint)
            .tag("kind", "scene", "'scene'")
            .schema_field("params", "Object")
            .schema_field("vars", "Object")
            .schema_field("artboard", "Object")
            .schema_field("bounds", "Object")
            .schema_field("anchors", "Object")
            .schema_field("use", "GraphicRef")
            .schema_field("with", "Object")
            .schema_field("slots", "Object")
            .schema_field("nodes", "NodeList")
            .schema_field("timeline", "Object");
        return c;
    }();
    static const auto template_c = [] {
        toon::ObjectCodec<ir::GraphicIR, DecodeContext> c("template");
        c.missing_error_code("E203")
            .hint_fn(suggest_schema_key_hint)
            .tag("kind", "template", "'template'")
            .schema_field("params", "Object")
            .schema_field("vars", "Object")
            .schema_field("artboard", "Object")
            .schema_field("bounds", "Object")
            .schema_field("anchors", "Object")
            .schema_field("nodes", "NodeList")
            .schema_field("timeline", "Object");
        return c;
    }();
    static const auto component_c = [] {
        toon::ObjectCodec<ir::GraphicIR, DecodeContext> c("component");
        c.missing_error_code("E203")
            .hint_fn(suggest_schema_key_hint)
            .tag("kind", "component", "'component'")
            .schema_field("params", "Object")
            .schema_field("vars", "Object")
            .schema_field("bounds", "Object|auto", false, false,
                          "Explicit { width, height } or 'auto' to derive tightly from evaluated "
                          "child geometry")
            .schema_field("anchors", "Object", false, false,
                          "Custom [x, y] coordinates relative to local_bounds top-left ([50%, 50%] "
                          "for center); supports expressions [$px, $py] and $point_var")
            .schema_field("nodes", "NodeList");
        return c;
    }();
    switch (kind) {
        case ir::GraphicKind::Scene: return scene_c;
        case ir::GraphicKind::Template: return template_c;
        case ir::GraphicKind::Component: return component_c;
    }
    return scene_c;
}

const toon::ObjectCodec<ir::ArtboardIR, DecodeContext>& artboard_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::ArtboardIR, DecodeContext> c("artboard");
        c.missing_error_code("E203")
            .hint_fn(suggest_schema_key_hint)
            .field("width", &ir::ArtboardIR::width,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return parse_length_prop(n);
                   },
                   "Length", true, false)
            .field("height", &ir::ArtboardIR::height,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return parse_length_prop(n);
                   },
                   "Length", true, false)
            .field("background", &ir::ArtboardIR::background,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics& d) {
                       return parse_paint_prop(n, true, d);
                   },
                   "Paint")
            .custom_field("clip", "Bool", false, false,
                          "When true, suppress W410 bleed warnings in --check-bounds for elements "
                          "extending past the artboard",
                          [](const toon::DocNode& n, ir::ArtboardIR& out, DecodeContext&,
                             Diagnostics& d) {
                              if (n.is_bool()) {
                                  out.clip = n.as_bool();
                              } else {
                                  d.add_error("E203", "artboard 'clip' must be a boolean", n.span);
                              }
                          });
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::BoundsIR, DecodeContext>& bounds_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::BoundsIR, DecodeContext> c("bounds");
        c.missing_error_code("E203")
            .hint_fn(suggest_schema_key_hint)
            .field("width", &ir::BoundsIR::width,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return parse_length_prop(n);
                   },
                   "Length", true, false)
            .field("height", &ir::BoundsIR::height,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return parse_length_prop(n);
                   },
                   "Length", true, false);
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::ParamDeclIR, DecodeContext>& param_decl_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::ParamDeclIR, DecodeContext> c("param declaration");
        c.missing_error_code("E215")
            .hint_fn(suggest_schema_key_hint)
            .enum_field("type", &ir::ParamDeclIR::type, kParamTypeSpec, "E215", true,
                        "Length | Number | String | Color | Bool | Palette | Font | Style | Brush")
            .custom_field("default", "Expr", false, false, "",
                          [](const toon::DocNode& n, ir::ParamDeclIR& out, DecodeContext&,
                             Diagnostics&) {
                              out.default_value = ir::RawExpr{node_to_raw_text(n), n.span};
                          });
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::AnchorLinkIR, DecodeContext>& anchor_link_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::AnchorLinkIR, DecodeContext> c("anchor constraint");
        c.missing_error_code("E214")
            .hint_fn(suggest_schema_key_hint)
            .schema_field("self", "String")
            .schema_field("target", "AnchorRef", true, false)
            .schema_field("offset", "Vec2");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::PathCommandIR, DecodeContext>& path_command_row_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::PathCommandIR, DecodeContext> c("path command row");
        c.missing_error_code("E212")
            .hint_fn(suggest_schema_key_hint)
            .schema_field("op", "Char", true, false)
            .field("x1", &ir::PathCommandIR::x1,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return parse_number_prop(n);
                   },
                   "Number")
            .field("y1", &ir::PathCommandIR::y1,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return parse_number_prop(n);
                   },
                   "Number")
            .field("x2", &ir::PathCommandIR::x2,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return parse_number_prop(n);
                   },
                   "Number")
            .field("y2", &ir::PathCommandIR::y2,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return parse_number_prop(n);
                   },
                   "Number")
            .field("x", &ir::PathCommandIR::x,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return parse_number_prop(n);
                   },
                   "Number")
            .field("y", &ir::PathCommandIR::y,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return parse_number_prop(n);
                   },
                   "Number");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::PathPointIR, DecodeContext>& path_point_row_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::PathPointIR, DecodeContext> c("path point row");
        c.missing_error_code("E212")
            .hint_fn(suggest_schema_key_hint)
            .schema_field("id", "String", false, false,
                          "Optional point ID (defaults to p0, p1, ...); animatable via "
                          "points.<id>.*")
            .schema_field("x", "Length", false, true,
                          "Point X coordinate (required unless 'point: $var' is given)")
            .schema_field("y", "Length", false, true,
                          "Point Y coordinate (required unless 'point: $var' is given)")
            .schema_field("point", "PointVar", false, false,
                          "Optional $point_var shorthand setting both x and y")
            .schema_field("in_x", "Length", false, true,
                          "Optional incoming handle X offset relative to (x, y); 0px for sharp "
                          "cusp")
            .schema_field("in_y", "Length", false, true,
                          "Optional incoming handle Y offset relative to (x, y)")
            .schema_field("out_x", "Length", false, true,
                          "Optional outgoing handle X offset relative to (x, y); 0px for sharp "
                          "cusp")
            .schema_field("out_y", "Length", false, true,
                          "Optional outgoing handle Y offset relative to (x, y)");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::PathSegmentIR, DecodeContext>& path_segment_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::PathSegmentIR, DecodeContext> c("path segment");
        c.missing_error_code("E212")
            .hint_fn(suggest_schema_key_hint)
            .schema_field("ref", "String", true, false,
                          "Live '#path_id' reference, '$string_var', or SVG path string")
            .field("reverse", &ir::PathSegmentIR::reverse,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return parse_bool_prop(n);
                   },
                   "Bool", false, false, "Reverse segment direction (default false)")
            .schema_field("range", "Range2", false, false,
                          "Optional [start, end] arc-length slice (Length or %, default [0%, "
                          "100%])");
        return c;
    }();
    return codec;
}

// ---------------------------------------------------------------------------
// Deformer codecs
// ---------------------------------------------------------------------------

const toon::ObjectCodec<ir::SwayDeformIR, DecodeContext>& sway_deform_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::SwayDeformIR, DecodeContext> c("sway deformer");
        c.missing_error_code("E221")
            .hint_fn(suggest_schema_key_hint)
            .tag("type", "sway", "'sway'")
            .field("amplitude", &ir::SwayDeformIR::amplitude,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return parse_length_prop(n);
                   },
                   "Length", true, true, "Maximum displacement at the free end")
            .enum_field("anchor", &ir::SwayDeformIR::anchor, kDeformAnchorSpec, "E221", false,
                        "start | center | end (default start)")
            .enum_field("axis", &ir::SwayDeformIR::axis, kDeformAxisSpec, "E221", false,
                        "x | y | normal (default x)")
            .field("power", &ir::SwayDeformIR::power,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::NumberProp>(parse_number_prop(n));
                   },
                   "Number", false, true, "Progressive bend exponent (default 2.0)");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::WaveDeformIR, DecodeContext>& wave_deform_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::WaveDeformIR, DecodeContext> c("wave deformer");
        c.missing_error_code("E221")
            .hint_fn(suggest_schema_key_hint)
            .tag("type", "wave", "'wave'")
            .field("amplitude", &ir::WaveDeformIR::amplitude,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return parse_length_prop(n);
                   },
                   "Length", true, true, "Wave peak displacement")
            .field("frequency", &ir::WaveDeformIR::frequency,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::NumberProp>(parse_number_prop(n));
                   },
                   "Number", false, true, "Full sine cycles across length (default 1.0)")
            .field("phase", &ir::WaveDeformIR::phase,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::AngleProp>(parse_angle_prop(n));
                   },
                   "Angle", false, true, "Phase offset (default 0deg)")
            .enum_field("fade", &ir::WaveDeformIR::fade, kDeformFadeSpec, "E221", false,
                        "none | start | end | both (default none)")
            .enum_field("axis", &ir::WaveDeformIR::axis, kDeformAxisSpec, "E221", false,
                        "x | y | normal (default y)");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::BendDeformIR, DecodeContext>& bend_deform_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::BendDeformIR, DecodeContext> c("bend deformer");
        c.missing_error_code("E221")
            .hint_fn(suggest_schema_key_hint)
            .tag("type", "bend", "'bend'")
            .field("angle", &ir::BendDeformIR::angle,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return parse_angle_prop(n);
                   },
                   "Angle", true, true, "Total circular arc bend angle")
            .enum_field("axis", &ir::BendDeformIR::axis, kDeformAxisXYSpec, "E221", false,
                        "x | y (default x)")
            .enum_field("anchor", &ir::BendDeformIR::anchor, kDeformAnchorSpec, "E221", false,
                        "start | center | end (default center)");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::BulgeDeformIR, DecodeContext>& bulge_deform_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::BulgeDeformIR, DecodeContext> c("bulge deformer");
        c.missing_error_code("E221")
            .hint_fn(suggest_schema_key_hint)
            .tag("type", "bulge", "'bulge'")
            .field("amount", &ir::BulgeDeformIR::amount,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return parse_number_prop(n);
                   },
                   "Number", true, true,
                   "Perpendicular scale delta at center (e.g. 0.4 = +40%, -0.3 = pinch)")
            .enum_field("axis", &ir::BulgeDeformIR::axis, kDeformAxisXYSpec, "E221", false,
                        "x | y (default y)")
            .field("center", &ir::BulgeDeformIR::center,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::NumberProp>(parse_number_prop(n));
                   },
                   "Number|Percent", false, true,
                   "Peak position along axis 0..1 / 0%..100% (default 0.5)");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::TaperDeformIR, DecodeContext>& taper_deform_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::TaperDeformIR, DecodeContext> c("taper deformer");
        c.missing_error_code("E221")
            .hint_fn(suggest_schema_key_hint)
            .tag("type", "taper", "'taper'")
            .field("amount", &ir::TaperDeformIR::amount,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return parse_number_prop(n);
                   },
                   "Number", true, true, "End width scale delta (e.g. -0.8 narrows to 20%)")
            .enum_field("axis", &ir::TaperDeformIR::axis, kDeformAxisXYSpec, "E221", false,
                        "x | y (default y)")
            .enum_field("anchor", &ir::TaperDeformIR::anchor, kDeformAnchorSpec, "E221", false,
                        "start | center | end (default start)")
            .field("center", &ir::TaperDeformIR::center,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::NumberProp>(parse_number_prop(n));
                   },
                   "Number|Percent", false, true, "Optional pivot position along axis 0..1");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::TwistDeformIR, DecodeContext>& twist_deform_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::TwistDeformIR, DecodeContext> c("twist deformer");
        c.missing_error_code("E221")
            .hint_fn(suggest_schema_key_hint)
            .tag("type", "twist", "'twist'")
            .field("angle", &ir::TwistDeformIR::angle,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return parse_angle_prop(n);
                   },
                   "Angle", true, true, "Progressive rotation angle from anchor")
            .enum_field("axis", &ir::TwistDeformIR::axis, kDeformAxisXYSpec, "E221", false,
                        "x | y (default y)")
            .enum_field("anchor", &ir::TwistDeformIR::anchor, kDeformAnchorSpec, "E221", false,
                        "start | center | end (default center)");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::SkewDeformIR, DecodeContext>& skew_deform_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::SkewDeformIR, DecodeContext> c("skew deformer");
        c.missing_error_code("E221")
            .hint_fn(suggest_schema_key_hint)
            .tag("type", "skew", "'skew'")
            .field("angle", &ir::SkewDeformIR::angle,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return parse_angle_prop(n);
                   },
                   "Angle", true, true, "Shear angle (-89deg..89deg)")
            .enum_field("axis", &ir::SkewDeformIR::axis, kDeformAxisXYSpec, "E221", false,
                        "x | y (default x)")
            .enum_field("anchor", &ir::SkewDeformIR::anchor, kDeformAnchorSpec, "E221", false,
                        "start | center | end (default start)");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::RoughenDeformIR, DecodeContext>& roughen_deform_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::RoughenDeformIR, DecodeContext> c("roughen deformer");
        c.missing_error_code("E221")
            .hint_fn(suggest_schema_key_hint)
            .tag("type", "roughen", "'roughen'")
            .field("amount", &ir::RoughenDeformIR::amount,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return parse_length_prop(n);
                   },
                   "Length", true, true, "Maximum hand-drawn displacement amplitude")
            .field("detail", &ir::RoughenDeformIR::detail,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::NumberProp>(parse_number_prop(n));
                   },
                   "Number", false, true, "Perturbation frequency per 100px (default 4.0)")
            .custom_field("seed", "Int", false, false, "Deterministic noise seed (default 0)",
                          [](const toon::DocNode& n, ir::RoughenDeformIR& out, DecodeContext&,
                             Diagnostics& d) {
                              if (n.is_int()) {
                                  out.seed = static_cast<int>(n.as_int());
                              } else if (n.is_number()) {
                                  out.seed = static_cast<int>(std::llround(n.as_number()));
                              } else {
                                  d.add_error("E221", "roughen 'seed' must be an integer", n.span);
                              }
                          });
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::LatticeDeformIR, DecodeContext>& lattice_deform_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::LatticeDeformIR, DecodeContext> c("lattice deformer");
        c.missing_error_code("E221")
            .hint_fn(suggest_schema_key_hint)
            .tag("type", "lattice", "'lattice'")
            .schema_field("rows", "Int", true, false, "Grid rows (>= 2)")
            .schema_field("cols", "Int", true, false, "Grid columns (>= 2)")
            .enum_field("interpolation", &ir::LatticeDeformIR::interpolation,
                        kDeformInterpolationSpec, "E221", false, "smooth | linear (default smooth)")
            .schema_field("points", "Table", true, false,
                          "points[R*C]{id,x,y}: (animatable via deform[i].points.<pid>.x/y)");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::LatticePointIR, DecodeContext>& lattice_point_row_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::LatticePointIR, DecodeContext> c("lattice point row");
        c.missing_error_code("E221")
            .hint_fn(suggest_schema_key_hint)
            .custom_field("id", "String", true, false, "",
                          [](const toon::DocNode& n, ir::LatticePointIR& out, DecodeContext&,
                             Diagnostics&) { out.id = node_to_raw_text(n); })
            .field("x", &ir::LatticePointIR::x,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return parse_length_prop(n);
                   },
                   "Length", true, true)
            .field("y", &ir::LatticePointIR::y,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return parse_length_prop(n);
                   },
                   "Length", true, true);
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::PinsDeformIR, DecodeContext>& pins_deform_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::PinsDeformIR, DecodeContext> c("pins deformer");
        c.missing_error_code("E221")
            .hint_fn(suggest_schema_key_hint)
            .tag("type", "pins", "'pins'")
            .schema_field("pins", "Table", true, false,
                          "pins[N]{id,rest_x,rest_y,x,y,radius,weight,rotate}:");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::PinControlIR, DecodeContext>& pin_row_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::PinControlIR, DecodeContext> c("pin control row");
        c.missing_error_code("E221")
            .hint_fn(suggest_schema_key_hint)
            .custom_field("id", "String", true, false, "",
                          [](const toon::DocNode& n, ir::PinControlIR& out, DecodeContext&,
                             Diagnostics&) { out.id = node_to_raw_text(n); })
            .field("rest_x", &ir::PinControlIR::rest_x,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return parse_length_prop(n);
                   },
                   "Length", true, false)
            .field("rest_y", &ir::PinControlIR::rest_y,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return parse_length_prop(n);
                   },
                   "Length", true, false)
            .field("x", &ir::PinControlIR::x,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::LengthProp>(parse_length_prop(n));
                   },
                   "Length", false, true, "Target X (defaults to rest_x)")
            .field("y", &ir::PinControlIR::y,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::LengthProp>(parse_length_prop(n));
                   },
                   "Length", false, true, "Target Y (defaults to rest_y)")
            .field("radius", &ir::PinControlIR::radius,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::LengthProp>(parse_length_prop(n));
                   },
                   "Length", false, false, "Optional Gaussian falloff radius (0 = global)")
            .field("weight", &ir::PinControlIR::weight,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::NumberProp>(parse_number_prop(n));
                   },
                   "Number", false, false, "Relative pin weight (default 1.0)")
            .field("rotate", &ir::PinControlIR::rotate,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::AngleProp>(parse_angle_prop(n));
                   },
                   "Angle", false, true, "Optional local pin rotation (default 0deg)");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::SpineDeformIR, DecodeContext>& spine_deform_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::SpineDeformIR, DecodeContext> c("spine deformer");
        c.missing_error_code("E221")
            .hint_fn(suggest_schema_key_hint)
            .tag("type", "spine", "'spine'")
            .custom_field("guide", "String", true, false,
                          "Live '#path_id' reference, '$string_var', or SVG path string",
                          [](const toon::DocNode& n, ir::SpineDeformIR& out, DecodeContext&,
                             Diagnostics& d) {
                              if (!n.is_string()) {
                                  d.add_error("E221", "spine deformer requires string field 'guide'",
                                              n.span);
                              } else {
                                  out.guide = parse_string_prop(n);
                              }
                          })
            .enum_field("rest_axis", &ir::SpineDeformIR::rest_axis, kDeformAxisXYSpec, "E221", false,
                        "x | y (default y)")
            .custom_field("stretch", "Bool", false, false,
                          "Stretch geometry to fill full guide length (default false)",
                          [](const toon::DocNode& n, ir::SpineDeformIR& out, DecodeContext&,
                             Diagnostics& d) {
                              if (n.is_bool()) {
                                  out.stretch = n.as_bool();
                              } else {
                                  d.add_error("E221", "spine 'stretch' must be a boolean", n.span);
                              }
                          });
        return c;
    }();
    return codec;
}

// ---------------------------------------------------------------------------
// Point, Timeline & Paint codecs
// ---------------------------------------------------------------------------

const toon::ObjectCodec<ir::PointExprIR, DecodeContext>& point_object_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::PointExprIR, DecodeContext> c("point");
        c.missing_error_code("E211")
            .hint_fn(suggest_schema_key_hint)
            .field("x", &ir::PointExprIR::x,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return parse_length_prop(n);
                   },
                   "Length", true, false)
            .field("y", &ir::PointExprIR::y,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return parse_length_prop(n);
                   },
                   "Length", true, false);
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::TimelineIR, DecodeContext>& timeline_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::TimelineIR, DecodeContext> c("timeline");
        c.missing_error_code("E217")
            .hint_fn(suggest_schema_key_hint)
            .schema_field("duration", "Time", true, false)
            .schema_field("loop", "Bool")
            .schema_field("tracks", "List");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::TrackIR, DecodeContext>& track_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::TrackIR, DecodeContext> c("timeline track");
        c.missing_error_code("E217")
            .hint_fn(suggest_schema_key_hint)
            .schema_field("target", "String", true, false)
            .schema_field("keyframes", "Table", true, false);
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::KeyframeIR, DecodeContext>& keyframe_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::KeyframeIR, DecodeContext> c("keyframe row");
        c.missing_error_code("E217")
            .hint_fn(suggest_schema_key_hint)
            .schema_field("time", "Time", true, false)
            .schema_field("value", "Expr", true, false)
            .schema_field("ease", "Easing");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::LinearGradientIR, DecodeContext>& linear_gradient_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::LinearGradientIR, DecodeContext> c("linear gradient");
        c.missing_error_code("E221")
            .hint_fn(suggest_schema_key_hint)
            .tag("type", "linear", "'linear'")
            .field("angle", &ir::LinearGradientIR::angle,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::AngleProp>(parse_angle_prop(n));
                   },
                   "Angle", false, true,
                   "0deg = +X (right), 90deg = +Y (down, differs from CSS 180deg), clockwise")
            .vec2_field("from", &ir::LinearGradientIR::from_x, &ir::LinearGradientIR::from_y,
                        [](const toon::DocNode& n, std::string_view label,
                           std::optional<ir::LengthProp>& ox, std::optional<ir::LengthProp>& oy,
                           DecodeContext&, Diagnostics& d) {
                            parse_vec2_length(n, label, ox, oy, d);
                        })
            .vec2_field("to", &ir::LinearGradientIR::to_x, &ir::LinearGradientIR::to_y,
                        [](const toon::DocNode& n, std::string_view label,
                           std::optional<ir::LengthProp>& ox, std::optional<ir::LengthProp>& oy,
                           DecodeContext&, Diagnostics& d) {
                            parse_vec2_length(n, label, ox, oy, d);
                        })
            .enum_field("spread", &ir::LinearGradientIR::spread, kGradientSpreadSpec, "E221")
            .schema_field("stops", "Table", true, false, "stops[N]{offset,color}:")
            .validate([](const toon::DocNode& obj, ir::LinearGradientIR& out, DecodeContext&,
                         Diagnostics& d) {
                const bool has_ang = out.angle.has_value();
                const bool has_from = obj.get("from") != nullptr;
                const bool has_to = obj.get("to") != nullptr;
                if (has_ang && (has_from || has_to)) {
                    d.add_error("E221",
                                "linear gradient cannot specify both 'angle' and 'from'/'to'",
                                obj.span);
                }
                if (has_from != has_to) {
                    d.add_error("E221", "linear gradient must specify both 'from' and 'to'",
                                obj.span);
                }
                out.stops = parse_gradient_stops(obj, d);
            });
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::RadialGradientIR, DecodeContext>& radial_gradient_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::RadialGradientIR, DecodeContext> c("radial gradient");
        c.missing_error_code("E221")
            .hint_fn(suggest_schema_key_hint)
            .tag("type", "radial", "'radial'")
            .vec2_field("center", &ir::RadialGradientIR::cx, &ir::RadialGradientIR::cy,
                        [](const toon::DocNode& n, std::string_view label,
                           std::optional<ir::LengthProp>& ox, std::optional<ir::LengthProp>& oy,
                           DecodeContext&, Diagnostics& d) {
                            parse_vec2_length(n, label, ox, oy, d);
                        },
                        "Vec2", false, false, "Gradient center (default [50%, 50%])")
            .field("r", &ir::RadialGradientIR::r,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::LengthProp>(parse_length_prop(n));
                   },
                   "Length", false, true,
                   "% resolves against normalized diagonal (50% = center-to-edge radius; mutually "
                   "exclusive with rx/ry)")
            .field("rx", &ir::RadialGradientIR::rx,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::LengthProp>(parse_length_prop(n));
                   },
                   "Length", false, true,
                   "% resolves against width (50% = center-to-edge; requires ry, mutually "
                   "exclusive with r)")
            .field("ry", &ir::RadialGradientIR::ry,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::LengthProp>(parse_length_prop(n));
                   },
                   "Length", false, true,
                   "% resolves against height (50% = center-to-edge; requires rx, mutually "
                   "exclusive with r)")
            .field("angle", &ir::RadialGradientIR::angle,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::AngleProp>(parse_angle_prop(n));
                   },
                   "Angle", false, true,
                   "Optional ellipse rotation around center in degrees (default 0deg)")
            .vec2_field("focal", &ir::RadialGradientIR::fx, &ir::RadialGradientIR::fy,
                        [](const toon::DocNode& n, std::string_view label,
                           std::optional<ir::LengthProp>& ox, std::optional<ir::LengthProp>& oy,
                           DecodeContext&, Diagnostics& d) {
                            parse_vec2_length(n, label, ox, oy, d);
                        },
                        "Vec2", false, false, "Optional focal point [fx, fy]")
            .field("fr", &ir::RadialGradientIR::fr,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::LengthProp>(parse_length_prop(n));
                   },
                   "Length", false, true, "Focal radius (default 0px)")
            .enum_field("spread", &ir::RadialGradientIR::spread, kGradientSpreadSpec, "E221", false,
                        "pad | reflect | repeat")
            .schema_field("stops", "Table", true, false, "stops[N]{offset,color}:")
            .validate([](const toon::DocNode& obj, ir::RadialGradientIR& out, DecodeContext&,
                         Diagnostics& d) {
                if (out.rx.has_value() != out.ry.has_value()) {
                    d.add_error("E221", "radial gradient 'rx' and 'ry' must be specified together",
                                obj.span);
                }
                if (out.r.has_value() && (out.rx.has_value() || out.ry.has_value())) {
                    d.add_error(
                        "E221",
                        "radial gradient cannot combine 'r' with 'rx'/'ry'; use either 'r' or "
                        "'rx' and 'ry'",
                        obj.span);
                }
                out.stops = parse_gradient_stops(obj, d);
            });
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::ConicGradientIR, DecodeContext>& conic_gradient_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::ConicGradientIR, DecodeContext> c("conic gradient");
        c.missing_error_code("E221")
            .hint_fn(suggest_schema_key_hint)
            .tag("type", "conic", "'conic'")
            .vec2_field("center", &ir::ConicGradientIR::cx, &ir::ConicGradientIR::cy,
                        [](const toon::DocNode& n, std::string_view label,
                           std::optional<ir::LengthProp>& ox, std::optional<ir::LengthProp>& oy,
                           DecodeContext&, Diagnostics& d) {
                            parse_vec2_length(n, label, ox, oy, d);
                        })
            .field("angle", &ir::ConicGradientIR::angle,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::AngleProp>(parse_angle_prop(n));
                   },
                   "Angle", false, true,
                   "0deg = +X (right), 90deg = +Y (down, differs from CSS 180deg), clockwise")
            .schema_field("stops", "Table", true, false, "stops[N]{offset,color}:")
            .validate([](const toon::DocNode& obj, ir::ConicGradientIR& out, DecodeContext&,
                         Diagnostics& d) { out.stops = parse_gradient_stops(obj, d); });
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::GradientStopIR, DecodeContext>& gradient_stop_row_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::GradientStopIR, DecodeContext> c("gradient stop row");
        c.missing_error_code("E221")
            .hint_fn(suggest_schema_key_hint)
            .field("offset", &ir::GradientStopIR::offset,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return parse_number_prop(n);
                   },
                   "Number|Percent", true, true, "Animatable via fill.stops[i].offset")
            .field("color", &ir::GradientStopIR::color,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return parse_color_prop(n);
                   },
                   "Color", true, true, "Animatable via fill.stops[i].color");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::FreeformGradientIR, DecodeContext>& freeform_gradient_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::FreeformGradientIR, DecodeContext> c("freeform gradient");
        c.missing_error_code("E221")
            .hint_fn(suggest_schema_key_hint)
            .tag("type", "freeform", "'freeform'")
            .field("power", &ir::FreeformGradientIR::power,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::NumberProp>(parse_number_prop(n));
                   },
                   "Number")
            .field("background", &ir::FreeformGradientIR::background,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::ColorProp>(parse_color_prop(n));
                   },
                   "Color")
            .schema_field("points", "Table", true, false,
                          "points[N]{x,y,color,weight,radius}:");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::FreeformPointIR, DecodeContext>& freeform_point_row_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::FreeformPointIR, DecodeContext> c("freeform point row");
        c.missing_error_code("E221")
            .hint_fn(suggest_schema_key_hint)
            .field("x", &ir::FreeformPointIR::x,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return parse_length_prop(n);
                   },
                   "Length", true, true, "Animatable via fill.points[i].x")
            .field("y", &ir::FreeformPointIR::y,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return parse_length_prop(n);
                   },
                   "Length", true, true, "Animatable via fill.points[i].y")
            .field("color", &ir::FreeformPointIR::color,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return parse_color_prop(n);
                   },
                   "Color", true, true, "Animatable via fill.points[i].color")
            .field("weight", &ir::FreeformPointIR::weight,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::NumberProp>(parse_number_prop(n));
                   },
                   "Number", false, true, "Animatable via fill.points[i].weight")
            .field("radius", &ir::FreeformPointIR::radius,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::LengthProp>(parse_length_prop(n));
                   },
                   "Length");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::MeshGradientIR, DecodeContext>& mesh_gradient_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::MeshGradientIR, DecodeContext> c("mesh gradient");
        c.missing_error_code("E221")
            .hint_fn(suggest_schema_key_hint)
            .tag("type", "mesh", "'mesh'")
            .schema_field("rows", "Int", true, false)
            .schema_field("cols", "Int", true, false)
            .enum_field("interpolation", &ir::MeshGradientIR::interpolation, kMeshInterpolationSpec,
                        "E221")
            .schema_field("points", "Table", true, false, "points[R*C]{x,y,color}:");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::MeshPointIR, DecodeContext>& mesh_point_row_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::MeshPointIR, DecodeContext> c("mesh point row");
        c.missing_error_code("E221")
            .hint_fn(suggest_schema_key_hint)
            .field("x", &ir::MeshPointIR::x,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return parse_length_prop(n);
                   },
                   "Length", true, true, "Animatable via fill.points[i].x")
            .field("y", &ir::MeshPointIR::y,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return parse_length_prop(n);
                   },
                   "Length", true, true, "Animatable via fill.points[i].y")
            .field("color", &ir::MeshPointIR::color,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return parse_color_prop(n);
                   },
                   "Color", true, true, "Animatable via fill.points[i].color");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::ImageFillIR, DecodeContext>& image_fill_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::ImageFillIR, DecodeContext> c("image fill");
        c.missing_error_code("E221")
            .hint_fn(suggest_schema_key_hint)
            .tag("type", "image", "'image'")
            .field("src", &ir::ImageFillIR::src,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return parse_string_prop(n);
                   },
                   "String", true, false, "@assets/... or @<dep>/assets/...")
            .enum_field("fit", &ir::ImageFillIR::fit, kImageFitSpec, "E221", false,
                        "cover | contain | stretch (default cover)")
            .schema_field("align", "Anchor|Vec2", false, false, "Default center ([50%, 50%])")
            .vec2_field("offset", &ir::ImageFillIR::offset_x, &ir::ImageFillIR::offset_y,
                        [](const toon::DocNode& n, std::string_view label,
                           std::optional<ir::LengthProp>& ox, std::optional<ir::LengthProp>& oy,
                           DecodeContext&, Diagnostics& d) {
                            parse_vec2_length(n, label, ox, oy, d);
                        },
                        "Vec2", false, false,
                        "Static [dx, dy] (animate via fill.offset_x / fill.offset_y)")
            .field("scale", &ir::ImageFillIR::scale,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::NumberProp>(parse_number_prop(n));
                   },
                   "Number", false, true, "Default 1.0")
            .field("rotate", &ir::ImageFillIR::rotate,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::AngleProp>(parse_angle_prop(n));
                   },
                   "Angle", false, true, "Default 0deg")
            .enum_field("filter", &ir::ImageFillIR::filter, kImageFilterSpec, "E221", false,
                        "bilinear | nearest");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::HalftoneFillIR, DecodeContext>& halftone_fill_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::HalftoneFillIR, DecodeContext> c("halftone fill");
        c.missing_error_code("E221")
            .hint_fn(suggest_schema_key_hint)
            .tag("type", "halftone", "'halftone'")
            .field("color", &ir::HalftoneFillIR::color,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return parse_color_prop(n);
                   },
                   "Color", true, true, "Dot ink color")
            .field("background", &ir::HalftoneFillIR::background,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::ColorProp>(parse_color_prop(n));
                   },
                   "Color", false, true, "Optional background color (default transparent)")
            .field("spacing", &ir::HalftoneFillIR::spacing,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::LengthProp>(parse_length_prop(n));
                   },
                   "Length", false, true, "Dot grid pitch (default 8px)")
            .field("angle", &ir::HalftoneFillIR::angle,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::AngleProp>(parse_angle_prop(n));
                   },
                   "Angle", false, true, "Screen rotation angle (default 45deg)")
            .enum_field("shape", &ir::HalftoneFillIR::shape, kHalftoneShapeSpec, "E221", false,
                        "circle | diamond | square (default circle)")
            .field("radius", &ir::HalftoneFillIR::radius,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::LengthProp>(parse_length_prop(n));
                   },
                   "Length|Percent", false, true,
                   "Dot radius in px, or % of spacing (50% = touching dots); default 25%")
            .field("radius_from", &ir::HalftoneFillIR::radius_from,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::LengthProp>(parse_length_prop(n));
                   },
                   "Length|Percent", false, true, "Fade start dot radius (pair with radius_to)")
            .field("radius_to", &ir::HalftoneFillIR::radius_to,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::LengthProp>(parse_length_prop(n));
                   },
                   "Length|Percent", false, true, "Fade end dot radius (pair with radius_from)")
            .enum_field("fade", &ir::HalftoneFillIR::fade, kHalftoneFadeModeSpec, "E221", false,
                        "linear | radial (default linear; radial if center/fade_r set)")
            .field("fade_angle", &ir::HalftoneFillIR::fade_angle,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::AngleProp>(parse_angle_prop(n));
                   },
                   "Angle", false, true, "Linear fade direction (default 90deg)")
            .vec2_field("from", &ir::HalftoneFillIR::from_x, &ir::HalftoneFillIR::from_y,
                        [](const toon::DocNode& n, std::string_view label,
                           std::optional<ir::LengthProp>& ox, std::optional<ir::LengthProp>& oy,
                           DecodeContext&, Diagnostics& d) {
                            parse_vec2_length(n, label, ox, oy, d);
                        },
                        "Vec2", false, false, "Linear fade start point [x, y] (pair with to)")
            .vec2_field("to", &ir::HalftoneFillIR::to_x, &ir::HalftoneFillIR::to_y,
                        [](const toon::DocNode& n, std::string_view label,
                           std::optional<ir::LengthProp>& ox, std::optional<ir::LengthProp>& oy,
                           DecodeContext&, Diagnostics& d) {
                            parse_vec2_length(n, label, ox, oy, d);
                        },
                        "Vec2", false, false, "Linear fade end point [x, y] (pair with from)")
            .vec2_field("center", &ir::HalftoneFillIR::center_x, &ir::HalftoneFillIR::center_y,
                        [](const toon::DocNode& n, std::string_view label,
                           std::optional<ir::LengthProp>& ox, std::optional<ir::LengthProp>& oy,
                           DecodeContext&, Diagnostics& d) {
                            parse_vec2_length(n, label, ox, oy, d);
                        },
                        "Vec2", false, false, "Radial fade center [x, y] (default [50%, 50%])")
            .field("fade_r", &ir::HalftoneFillIR::fade_r,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::LengthProp>(parse_length_prop(n));
                   },
                   "Length", false, false, "Radial fade radius (default 50% diagonal)");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::HatchFillIR, DecodeContext>& hatch_fill_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::HatchFillIR, DecodeContext> c("hatch fill");
        c.missing_error_code("E221")
            .hint_fn(suggest_schema_key_hint)
            .tag("type", "hatch", "'hatch'")
            .field("color", &ir::HatchFillIR::color,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return parse_color_prop(n);
                   },
                   "Color", true, true, "Hatch ink color")
            .field("background", &ir::HatchFillIR::background,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::ColorProp>(parse_color_prop(n));
                   },
                   "Color", false, true, "Optional background color (default transparent)")
            .field("spacing", &ir::HatchFillIR::spacing,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::LengthProp>(parse_length_prop(n));
                   },
                   "Length", false, true, "Line spacing (default 8px)")
            .field("line_width", &ir::HatchFillIR::line_width,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::LengthProp>(parse_length_prop(n));
                   },
                   "Length", false, true, "Stroke thickness (default 1.5px)")
            .field("angle", &ir::HatchFillIR::angle,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::AngleProp>(parse_angle_prop(n));
                   },
                   "Angle", false, true, "Primary line angle (default 45deg)")
            .field("cross_angle", &ir::HatchFillIR::cross_angle,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::AngleProp>(parse_angle_prop(n));
                   },
                   "Angle", false, true, "Optional second line angle for cross-hatching")
            .field("jitter", &ir::HatchFillIR::jitter,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::NumberProp>(parse_number_prop(n));
                   },
                   "Number", false, false,
                   "Deterministic hand-drawn wobble amount >= 0 (default 0.0)")
            .field("seed", &ir::HatchFillIR::seed,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::NumberProp>(parse_number_prop(n));
                   },
                   "Int", false, false, "Deterministic noise seed (default 0)");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::MaskIR, DecodeContext>& mask_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::MaskIR, DecodeContext> c("mask");
        c.missing_error_code("E221")
            .hint_fn(suggest_schema_key_hint)
            .enum_field("method", &ir::MaskIR::method, kMaskMethodSpec, "E221")
            .schema_field("node", "Node", true, false);
        return c;
    }();
    return codec;
}

// ---------------------------------------------------------------------------
// Effect codecs
// ---------------------------------------------------------------------------

const toon::ObjectCodec<ir::DropShadowEffectIR, DecodeContext>& drop_shadow_effect_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::DropShadowEffectIR, DecodeContext> c("drop_shadow effect");
        c.missing_error_code("E221")
            .hint_fn(suggest_schema_key_hint)
            .tag("type", "drop_shadow", "'drop_shadow'")
            .include_fields(make_shadow_bindings<ir::DropShadowEffectIR>())
            .override_notes("blur", "Default 12px")
            .validate([](const toon::DocNode& obj, ir::DropShadowEffectIR&, DecodeContext&,
                         Diagnostics& d) {
                if (obj.get("offset") && (obj.get("angle") || obj.get("distance"))) {
                    d.add_error(
                        "E221",
                        "shadow effect cannot specify both 'offset' and 'angle'/'distance'",
                        obj.span);
                }
            });
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::InnerShadowEffectIR, DecodeContext>& inner_shadow_effect_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::InnerShadowEffectIR, DecodeContext> c("inner_shadow effect");
        c.missing_error_code("E221")
            .hint_fn(suggest_schema_key_hint)
            .tag("type", "inner_shadow", "'inner_shadow'")
            .include_fields(make_shadow_bindings<ir::InnerShadowEffectIR>())
            .validate([](const toon::DocNode& obj, ir::InnerShadowEffectIR&, DecodeContext&,
                         Diagnostics& d) {
                if (obj.get("offset") && (obj.get("angle") || obj.get("distance"))) {
                    d.add_error(
                        "E221",
                        "shadow effect cannot specify both 'offset' and 'angle'/'distance'",
                        obj.span);
                }
            });
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::OuterGlowEffectIR, DecodeContext>& outer_glow_effect_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::OuterGlowEffectIR, DecodeContext> c("outer_glow effect");
        c.missing_error_code("E221")
            .hint_fn(suggest_schema_key_hint)
            .tag("type", "outer_glow", "'outer_glow'")
            .custom_field("color", "Color|self", false, true, "",
                          [](const toon::DocNode& n, ir::OuterGlowEffectIR& out, DecodeContext&,
                             Diagnostics&) {
                              if (n.is_string() && n.as_string() == "self") {
                                  out.self_color = true;
                              } else {
                                  out.self_color = false;
                                  out.color = parse_color_prop(n);
                              }
                          })
            .field("opacity", &ir::OuterGlowEffectIR::opacity,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::NumberProp>(parse_number_prop(n));
                   },
                   "Number", false, true)
            .field("blur", &ir::OuterGlowEffectIR::blur,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::LengthProp>(parse_length_prop(n));
                   },
                   "Length", false, true)
            .field("quality", &ir::OuterGlowEffectIR::quality,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::NumberProp>(parse_number_prop(n));
                   },
                   "Int");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::InnerGlowEffectIR, DecodeContext>& inner_glow_effect_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::InnerGlowEffectIR, DecodeContext> c("inner_glow effect");
        c.missing_error_code("E221")
            .hint_fn(suggest_schema_key_hint)
            .tag("type", "inner_glow", "'inner_glow'")
            .field("color", &ir::InnerGlowEffectIR::color,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::ColorProp>(parse_color_prop(n));
                   },
                   "Color", false, true)
            .field("opacity", &ir::InnerGlowEffectIR::opacity,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::NumberProp>(parse_number_prop(n));
                   },
                   "Number", false, true)
            .field("blur", &ir::InnerGlowEffectIR::blur,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::LengthProp>(parse_length_prop(n));
                   },
                   "Length", false, true)
            .field("quality", &ir::InnerGlowEffectIR::quality,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::NumberProp>(parse_number_prop(n));
                   },
                   "Int");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::BlurEffectIR, DecodeContext>& blur_effect_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::BlurEffectIR, DecodeContext> c("blur effect");
        c.missing_error_code("E221")
            .hint_fn(suggest_schema_key_hint)
            .tag("type", "blur", "'blur'")
            .field("sigma", &ir::BlurEffectIR::sigma,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return parse_length_prop(n);
                   },
                   "Length", true, true)
            .enum_field("direction", &ir::BlurEffectIR::direction, kBlurDirectionSpec, "E221")
            .field("quality", &ir::BlurEffectIR::quality,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::NumberProp>(parse_number_prop(n));
                   },
                   "Int");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::GrainEffectIR, DecodeContext>& grain_effect_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::GrainEffectIR, DecodeContext> c("grain effect");
        c.missing_error_code("E221")
            .hint_fn(suggest_schema_key_hint)
            .tag("type", "grain", "'grain'")
            .field("amount", &ir::GrainEffectIR::amount,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::NumberProp>(parse_number_prop(n));
                   },
                   "Number", false, true, "0.0..1.0 (default 0.15)")
            .field("scale", &ir::GrainEffectIR::scale,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::NumberProp>(parse_number_prop(n));
                   },
                   "Number", false, true, "Grain texel size in px > 0 (default 1.0)")
            .field("monochrome", &ir::GrainEffectIR::monochrome,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::BoolProp>(parse_bool_prop(n));
                   },
                   "Bool", false, false, "Monochrome grain when true (default true)")
            .enum_field("blend", &ir::GrainEffectIR::blend, kGrainBlendSpec, "E221", false,
                        "overlay | soft-light | multiply (default overlay)")
            .field("seed", &ir::GrainEffectIR::seed,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::NumberProp>(parse_number_prop(n));
                   },
                   "Int", false, true, "Deterministic noise seed (default 0)");
        return c;
    }();
    return codec;
}

// ---------------------------------------------------------------------------
// Pattern override & PolyMesh codecs
// ---------------------------------------------------------------------------

const toon::ObjectCodec<ir::PatternOverrideIR, DecodeContext>& pattern_override_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::PatternOverrideIR, DecodeContext> c("pattern override");
        c.missing_error_code("E222")
            .hint_fn(suggest_schema_key_hint)
            .field("x", &ir::PatternOverrideIR::x,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::LengthProp>(parse_length_prop(n));
                   },
                   "Length")
            .field("y", &ir::PatternOverrideIR::y,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::LengthProp>(parse_length_prop(n));
                   },
                   "Length")
            .field("origin", &ir::PatternOverrideIR::origin,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics& d) {
                       return parse_origin(n, d);
                   },
                   "Anchor|Vec2", false, false,
                   "Built-in or custom anchor name, [x, y], or $point_var")
            .field("rotate", &ir::PatternOverrideIR::rotate,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::AngleProp>(parse_angle_prop(n));
                   },
                   "Angle")
            .field("scale", &ir::PatternOverrideIR::scale,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::NumberProp>(parse_number_prop(n));
                   },
                   "Number")
            .field("scale_x", &ir::PatternOverrideIR::scale_x,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::NumberProp>(parse_number_prop(n));
                   },
                   "Number")
            .field("scale_y", &ir::PatternOverrideIR::scale_y,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::NumberProp>(parse_number_prop(n));
                   },
                   "Number")
            .field("opacity", &ir::PatternOverrideIR::opacity,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::NumberProp>(parse_number_prop(n));
                   },
                   "Number")
            .field("visible", &ir::PatternOverrideIR::visible,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::BoolProp>(parse_bool_prop(n));
                   },
                   "Bool")
            .field("fill", &ir::PatternOverrideIR::fill,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics& d) {
                       return parse_paint_prop(n, true, d);
                   },
                   "Paint")
            .custom_field("ref", "GraphicRef", false, false,
                          "Swaps component ref (only valid when prototype is type: use)",
                          [](const toon::DocNode& n, ir::PatternOverrideIR& out, DecodeContext&,
                             Diagnostics& d) {
                              if (!n.is_string() || n.as_string().empty()) {
                                  d.add_error(
                                      "E222",
                                      "pattern override 'ref' must be a non-empty component ref",
                                      n.span);
                              } else {
                                  out.ref = n.as_string();
                                  out.ref_span = n.span;
                              }
                          })
            .field("with", &ir::PatternOverrideIR::with,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics& d) {
                       return parse_with_bindings(n, d);
                   },
                   "Object");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::PolyMeshVertexIR, DecodeContext>& polymesh_vertex_row_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::PolyMeshVertexIR, DecodeContext> c("polymesh vertex row");
        c.missing_error_code("E222")
            .hint_fn(suggest_schema_key_hint)
            .custom_field("id", "String", true, false, "",
                          [](const toon::DocNode& n, ir::PolyMeshVertexIR& out, DecodeContext&,
                             Diagnostics&) { out.id = node_to_raw_text(n); })
            .field("x", &ir::PolyMeshVertexIR::x,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return parse_length_prop(n);
                   },
                   "Length", true, true, "Animatable via vertices.<id>.x")
            .field("y", &ir::PolyMeshVertexIR::y,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return parse_length_prop(n);
                   },
                   "Length", true, true, "Animatable via vertices.<id>.y");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::PolyMeshFaceIR, DecodeContext>& polymesh_face_row_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::PolyMeshFaceIR, DecodeContext> c("polymesh face row");
        c.missing_error_code("E222")
            .hint_fn(suggest_schema_key_hint)
            .schema_field("vertices", "String", true, false,
                          "Space-separated vertex IDs (e.g. \"v1 v2 v3\", >= 3)")
            .field("fill", &ir::PolyMeshFaceIR::fill,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics& d) {
                       return parse_paint_prop(n, true, d);
                   },
                   "Paint")
            .schema_field("stroke", "Stroke")
            .include_fields(make_flat_stroke_bindings<ir::PolyMeshFaceIR>(
                face_stroke_slot, "Supports 'fill' to inherit face solid fill"))
            .field("opacity", &ir::PolyMeshFaceIR::opacity,
                   [](const toon::DocNode& n, DecodeContext&, Diagnostics&) {
                       return std::optional<ir::NumberProp>(parse_number_prop(n));
                   },
                   "Number")
            .custom_field("style", "StyleRef", false, false,
                          "Overrides polymesh-level inherited style",
                          [](const toon::DocNode& n, ir::PolyMeshFaceIR& out, DecodeContext&,
                             Diagnostics&) {
                              if (n.is_string()) out.style_ref = n.as_string();
                          })
            .custom_field("id", "String", false, false, "Default face_0, face_1, ...",
                          [](const toon::DocNode& n, ir::PolyMeshFaceIR& out, DecodeContext&,
                             Diagnostics&) {
                              if (n.is_string()) out.id = n.as_string();
                          });
        return c;
    }();
    return codec;
}

// ---------------------------------------------------------------------------
// Per-node codecs (common node fields + payload fields)
// ---------------------------------------------------------------------------

const toon::ObjectCodec<ir::NodeIR, DecodeContext>& rect_node_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::NodeIR, DecodeContext> c("rect node");
        c.hint_fn(suggest_schema_key_hint)
            .include_fields(make_common_node_fields())
            .schema_field("width", "Length", true, true)
            .schema_field("height", "Length", true, true)
            .schema_field("rx", "Length", false, true)
            .schema_field("ry", "Length", false, true)
            .schema_field("fill", "Paint", false, true)
            .schema_field("stroke", "Stroke")
            .schema_field("deform", "DeformList");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::NodeIR, DecodeContext>& circle_node_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::NodeIR, DecodeContext> c("circle node");
        c.hint_fn(suggest_schema_key_hint)
            .include_fields(make_common_node_fields(
                "Top-left X of 2r x 2r box (center is x+r; use pin: { self: center, ... } to "
                "center)",
                "Top-left Y of 2r x 2r box (center is y+r; use pin: { self: center, ... } to "
                "center)"))
            .schema_field("r", "Length", true, true)
            .schema_field("fill", "Paint", false, true)
            .schema_field("stroke", "Stroke")
            .schema_field("deform", "DeformList");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::NodeIR, DecodeContext>& ellipse_node_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::NodeIR, DecodeContext> c("ellipse node");
        c.hint_fn(suggest_schema_key_hint)
            .include_fields(make_common_node_fields(
                "Top-left X of 2rx x 2ry box (center is x+rx; use pin: { self: center, ... } to "
                "center)",
                "Top-left Y of 2rx x 2ry box (center is y+ry; use pin: { self: center, ... } to "
                "center)"))
            .schema_field("rx", "Length", true, true)
            .schema_field("ry", "Length", true, true)
            .schema_field("fill", "Paint", false, true)
            .schema_field("stroke", "Stroke")
            .schema_field("deform", "DeformList");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::NodeIR, DecodeContext>& line_node_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::NodeIR, DecodeContext> c("line node");
        c.hint_fn(suggest_schema_key_hint)
            .include_fields(make_common_node_fields())
            .schema_field("x1", "Length", true, false)
            .schema_field("y1", "Length", true, false)
            .schema_field("x2", "Length", true, false)
            .schema_field("y2", "Length", true, false)
            .schema_field("stroke", "Stroke")
            .schema_field("deform", "DeformList");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::NodeIR, DecodeContext>& polygon_node_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::NodeIR, DecodeContext> c("polygon node");
        c.hint_fn(suggest_schema_key_hint)
            .include_fields(make_common_node_fields())
            .schema_field("points", "PointList", true, false)
            .schema_field("fill", "Paint", false, true)
            .schema_field("stroke", "Stroke")
            .schema_field("deform", "DeformList");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::NodeIR, DecodeContext>& path_node_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::NodeIR, DecodeContext> c("path node");
        c.hint_fn(suggest_schema_key_hint)
            .include_fields(make_common_node_fields())
            .schema_field("d", "String", false, false,
                          "SVG path string (use 'Z' to close; 'closed:' is only for "
                          "'points'/'segments')")
            .schema_field("commands", "Table", false, false,
                          "Explicit M/L/C/Z table (mutually exclusive with d/points/segments)")
            .schema_field("points", "Table|PointList", false, false,
                          "Named parametric spline/polyline points (mutually exclusive with "
                          "d/commands/segments)")
            .schema_field("curve", "String", false, false,
                          "smooth | polyline (for points:, default smooth)")
            .schema_field("closed", "Bool", false, false,
                          "Close path contour (for points: and segments:, default false)")
            .schema_field("segments", "SegmentList", false, false,
                          "Composed curve segments referencing #path_id or $var (mutually "
                          "exclusive with d/commands/points)")
            .schema_field("fill_rule", "FillRule", false, false, "nonzero | evenodd (default nonzero)")
            .schema_field("fill", "Paint", false, true)
            .schema_field("stroke", "Stroke")
            .schema_field("deform", "DeformList");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::NodeIR, DecodeContext>& text_node_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::NodeIR, DecodeContext> c("text node");
        c.hint_fn(suggest_schema_key_hint)
            .include_fields(make_common_node_fields())
            .schema_field("content", "String", true, false,
                          "Supports $var and \"${expr}\" interpolation")
            .schema_field("font", "FontRef")
            .schema_field("size", "Length", false, false, "Default 16px")
            .schema_field("fill", "Paint", false, true)
            .schema_field("stroke", "Stroke")
            .schema_field("text_align", "TextAlign", false, false, "left | center | right (default left)")
            .schema_field("max_width", "Length", false, false, "Enables word wrapping by default")
            .schema_field("max_height", "Length")
            .schema_field("wrap", "TextWrap", false, false,
                          "none | word | character | smart | ellipsis")
            .schema_field("line_height", "Number|Length", false, true,
                          "Bare Number multiplies native hhea advance (default 1.0); Length "
                          "(px/mm/pt/em) sets explicit advance")
            .schema_field("letter_spacing", "Number", false, true,
                          "Advance multiplier (default 1.0 = normal, NOT additive)")
            .schema_field("italic", "Bool|Number", false, false, "true/false or shear 0.0..0.5")
            .schema_field("path", "String", false, false,
                          "Live '#path_id' reference, SVG path string, $var, or \"${expr}\"")
            .schema_field("start_offset", "Length", false, true,
                          "Distance along path (% resolves to path arc length)")
            .schema_field("side", "TextPathSide", false, false, "left | right")
            .schema_field("path_overflow", "TextPathOverflow", false, false,
                          "clip | wrap | extend")
            .schema_field("text_baseline", "TextBaseline", false, false,
                          "alphabetic | middle | top | bottom (curved text_path, default alphabetic)")
            .schema_field("baseline_offset", "Length", false, true,
                          "Perpendicular offset on curved text_path (+ shifts upward/above path; "
                          "% resolves to font size)")
            .schema_field("text_box", "TextBox", false, false,
                          "cap | ascent | tight (default cap; trims hhea.ascent dead space above "
                          "capitals)");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::NodeIR, DecodeContext>& image_node_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::NodeIR, DecodeContext> c("image node");
        c.hint_fn(suggest_schema_key_hint)
            .include_fields(make_common_node_fields())
            .schema_field("src", "String", true, false)
            .schema_field("width", "Length", false, true)
            .schema_field("height", "Length", false, true)
            .schema_field("fit", "ImageFit")
            .schema_field("align", "Anchor|Vec2")
            .schema_field("filter", "ImageFilter");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::NodeIR, DecodeContext>& group_node_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::NodeIR, DecodeContext> c("group node");
        c.hint_fn(suggest_schema_key_hint)
            .include_fields(make_common_node_fields())
            .schema_field("width", "Length", false, true)
            .schema_field("height", "Length", false, true)
            .schema_field("rx", "Length", false, true)
            .schema_field("ry", "Length", false, true)
            .schema_field("nodes", "NodeList")
            .schema_field("deform", "DeformList");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::NodeIR, DecodeContext>& use_node_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::NodeIR, DecodeContext> c("use node");
        c.hint_fn(suggest_schema_key_hint)
            .include_fields(make_common_node_fields(
                "Unscaled bounding-box top-left X (origin only sets rotate/scale pivot; use pin "
                "to center)",
                "Unscaled bounding-box top-left Y (origin only sets rotate/scale pivot; use pin "
                "to center)"))
            .schema_field("ref", "GraphicRef", true, false)
            .schema_field("with", "Object")
            .schema_field("slots", "Object")
            .schema_field("deform", "DeformList");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::NodeIR, DecodeContext>& slot_node_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::NodeIR, DecodeContext> c("slot node");
        c.hint_fn(suggest_schema_key_hint)
            .include_fields(make_common_node_fields())
            .schema_field("name", "String", true, false)
            .schema_field("nodes", "NodeList");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::NodeIR, DecodeContext>& pattern_node_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::NodeIR, DecodeContext> c("pattern node");
        c.hint_fn(suggest_schema_key_hint)
            .include_fields(make_common_node_fields())
            .schema_field("mode", "PatternMode", true, false, "linear | polar | grid | path | items")
            .schema_field("count", "Int", false, false,
                          "Linear (required), polar (XOR items), path (XOR step/offsets), max 4096")
            .schema_field("step", "Vec2|Length", false, false,
                          "Linear/grid static [dx, dy] (animate via step_x/step_y); path scalar "
                          "Length (supports %)")
            .schema_field("offsets", "LengthList", false, false,
                          "Explicit path distances/percentages (mutually exclusive with "
                          "count/step/start_offset/end_offset/spacing_ease)")
            .schema_field("spacing_ease", "Easing", false, false,
                          "Path spacing easing: linear | ease-in | ease-out | ease-in-out | step | "
                          "cubic(x1,y1,x2,y2)")
            .schema_field("radius", "Length", false, true, "Required for polar")
            .schema_field("start_angle", "Angle", false, true,
                          "Polar start angle (default 0deg = +X)")
            .schema_field("sweep", "Angle", false, true, "Polar sweep angle (default 360deg)")
            .schema_field("rows", "Int", false, false, "Required for grid")
            .schema_field("cols", "Int", false, false, "Required for grid")
            .schema_field("path", "String", false, false,
                          "Required for path; optional for items with t/offset column (live "
                          "'#path_id', SVG string, $var, or \"${expr}\")")
            .schema_field("start_offset", "Length", false, true,
                          "Path start distance from 0 (supports %)")
            .schema_field("end_offset", "Length", false, true,
                          "Absolute distance from path start, NOT end margin (supports %, e.g. "
                          "90% or \"100% - 24px\")")
            .schema_field("align_rotation", "Bool", false, false,
                          "0deg = +X; path aligns to tangent, polar adds angle + 90deg")
            .schema_field("align_origin", "Bool", false, false,
                          "Place child origin directly on pattern point (mutually exclusive with "
                          "anchor)")
            .schema_field("anchor", "String", false, false,
                          "Place child built-in or custom anchor directly on pattern point "
                          "(mutually exclusive with align_origin)")
            .schema_field("items", "Table", false, false,
                          "Required for items; optional for polar XOR count (binds $item.<col>)")
            .schema_field("skip", "IntList", false, false, "0-based indices to omit")
            .schema_field("overrides", "Object", false, false,
                          "Per-index overrides keyed by 0-based index (x/y replace prototype x/y "
                          "before adding $step_x/$step_y)")
            .schema_field("jitter_x", "Length", false, false,
                          "Deterministic uniform X offset in [-jitter_x, +jitter_x] (default 0px)")
            .schema_field("jitter_y", "Length", false, false,
                          "Deterministic uniform Y offset in [-jitter_y, +jitter_y] (default 0px)")
            .schema_field("jitter_rotate", "Angle", false, false,
                          "Deterministic uniform rotation delta in [-jitter_rotate, "
                          "+jitter_rotate] (default 0deg)")
            .schema_field("jitter_scale", "Number", false, false,
                          "Deterministic uniform scale multiplier in [1 - jitter_scale, 1 + "
                          "jitter_scale], clamped >= 0 (default 0)")
            .schema_field("seed", "Int", false, false,
                          "Deterministic PRNG seed keyed by (seed, $i) (default 0)")
            .schema_field("node", "Node", true, false, "Prototype node instantiated per item")
            .schema_field("deform", "DeformList");
        return c;
    }();
    return codec;
}

const toon::ObjectCodec<ir::NodeIR, DecodeContext>& polymesh_node_codec() {
    static const auto codec = [] {
        toon::ObjectCodec<ir::NodeIR, DecodeContext> c("polymesh node");
        c.hint_fn(suggest_schema_key_hint)
            .include_fields(make_common_node_fields(
                "", "",
                "Inherited by all faces (e.g. stroke: { color: fill, width: 1.0px } to seal AA "
                "seams)"))
            .schema_field("vertices", "Table", true, false, "vertices[M]{id,x,y}:")
            .schema_field("faces", "Table", true, false,
                          "faces[N]{vertices,fill,...}: (space-separated vertex IDs)")
            .schema_field("deform", "DeformList");
        return c;
    }();
    return codec;
}

// ---------------------------------------------------------------------------
// High-level compound decoders (delegating to ObjectCodecs & EnumSpecs)
// ---------------------------------------------------------------------------

namespace {

void parse_image_align(const toon::DocNode& node, std::optional<ir::LengthProp>& out_x,
                       std::optional<ir::LengthProp>& out_y, Diagnostics& diags) {
    if (node.is_array()) {
        parse_vec2_length(node, "align", out_x, out_y, diags);
        return;
    }
    if (!node.is_string()) {
        diags.add_error("E221", "image 'align' must be an anchor keyword or [x, y] array",
                        node.span);
        return;
    }
    const std::string& s = node.as_string();
    auto set_pct = [&](const char* px, const char* py) {
        out_x = ir::LengthProp::expr(px, node.span);
        out_y = ir::LengthProp::expr(py, node.span);
    };
    if (s == "center") set_pct("50%", "50%");
    else if (s == "top-left") set_pct("0%", "0%");
    else if (s == "top-center") set_pct("50%", "0%");
    else if (s == "top-right") set_pct("100%", "0%");
    else if (s == "center-left") set_pct("0%", "50%");
    else if (s == "center-right") set_pct("100%", "50%");
    else if (s == "bottom-left") set_pct("0%", "100%");
    else if (s == "bottom-center") set_pct("50%", "100%");
    else if (s == "bottom-right") set_pct("100%", "100%");
    else {
        diags.add_error("E221", "unknown image align keyword '" + s + "'", node.span);
    }
}

} // namespace

std::optional<ir::OriginIR> parse_origin(const toon::DocNode& n, Diagnostics& diags) {
    ir::OriginIR out;
    out.span = n.span;
    if (n.is_string()) {
        if (is_point_var_ref(n)) {
            out.point_ref = ir::RawExpr{n.as_string(), n.span};
            return out;
        }
        const std::string& s = n.as_string();
        bool valid_name = !s.empty();
        for (char ch : s) {
            const unsigned char c = static_cast<unsigned char>(ch);
            if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                  c == '_' || c == '-')) {
                valid_name = false;
                break;
            }
        }
        if (valid_name) {
            out.keyword = s;
            return out;
        }
        diags.add_error("E214",
                        "invalid origin '" + s +
                            "' (expected anchor name, [x, y], or $point_var)",
                        n.span);
        return std::nullopt;
    }
    if (n.is_array() && n.as_array().size() == 2) {
        out.point = ir::PointExprIR{parse_length_prop(n.as_array()[0]),
                                    parse_length_prop(n.as_array()[1]), n.span};
        return out;
    }
    diags.add_error("E214", "'origin' must be an anchor name, [x, y] array, or $point_var",
                    n.span);
    return std::nullopt;
}

std::vector<ir::AnchorDeclIR> parse_anchors(const toon::DocNode& anchors_node, Diagnostics& diags) {
    std::vector<ir::AnchorDeclIR> out;
    if (!anchors_node.is_object()) {
        diags.add_error("E214", "'anchors' must be an object mapping name -> [x, y]",
                        anchors_node.span);
        return out;
    }
    for (const auto& f : anchors_node.as_object()) {
        if (is_point_var_ref(f.value)) {
            out.push_back(ir::AnchorDeclIR{
                f.key,
                ir::LengthProp::literal(0.0),
                ir::LengthProp::literal(0.0),
                f.key_span,
                ir::RawExpr{f.value.as_string(), f.value.span},
            });
            continue;
        }
        if (!f.value.is_array() || f.value.as_array().size() != 2) {
            diags.add_error(
                "E214",
                "anchor '" + f.key + "' must be a 2-element coordinate array [x, y] or $var",
                f.value.span);
            continue;
        }
        const auto& arr = f.value.as_array();
        out.push_back(
            ir::AnchorDeclIR{f.key, parse_length_prop(arr[0]), parse_length_prop(arr[1]), f.key_span});
    }
    return out;
}

std::optional<ir::AnchorLinkIR> parse_anchor_link(const toon::DocNode& link_node,
                                                  ir::AnchorMode mode, Diagnostics& diags) {
    if (!link_node.is_object()) {
        diags.add_error("E214", "anchor constraint ('pin'/'attach') must be an object",
                        link_node.span);
        return std::nullopt;
    }
    toon::validate_object_keys(link_node, anchor_link_codec().schema(), diags,
                               suggest_schema_key_hint);
    ir::AnchorLinkIR link;
    link.mode = mode;
    link.span = link_node.span;
    link.self_anchor = (mode == ir::AnchorMode::Pin) ? "top-left" : "origin";

    if (const auto* self = link_node.get("self"); self && self->is_string()) {
        link.self_anchor = self->as_string();
    }

    const auto* target = link_node.get("target");
    if (!target || !target->is_string()) {
        diags.add_error("E214", "anchor constraint requires 'target: <node_id>.<anchor>'",
                        link_node.span);
        return std::nullopt;
    }

    const std::string& tstr = target->as_string();
    const size_t dot = tstr.rfind('.');
    bool bad_segments = (dot == std::string::npos || dot == 0 || dot + 1 >= tstr.size());
    if (!bad_segments && (tstr.front() == '.' || tstr.find("..") != std::string::npos)) {
        bad_segments = true;
    }
    if (bad_segments) {
        diags.add_error("E214",
                        "invalid anchor target '" + tstr +
                            "' (expected '<node_path>.<anchor_name>')",
                        target->span);
        return std::nullopt;
    }
    link.target_node_id = tstr.substr(0, dot);
    link.target_anchor = tstr.substr(dot + 1);

    if (const auto* offset = link_node.get("offset")) {
        if (is_point_var_ref(*offset)) {
            link.offset_point_ref = ir::RawExpr{offset->as_string(), offset->span};
        } else if (!offset->is_array() || offset->as_array().size() != 2) {
            diags.add_error("E214",
                            "anchor 'offset' must be a 2-element array [dx, dy] or $point_var",
                            offset->span);
        } else {
            link.offset_x = parse_length_prop(offset->as_array()[0]);
            link.offset_y = parse_length_prop(offset->as_array()[1]);
        }
    }
    return link;
}

std::vector<ir::ParamBindingIR> parse_with_bindings(const toon::DocNode& with_node,
                                                    Diagnostics& diags) {
    std::vector<ir::ParamBindingIR> out;
    if (!with_node.is_object()) {
        diags.add_error("E203", "'with' must be a key-value object", with_node.span);
        return out;
    }
    for (const auto& f : with_node.as_object()) {
        out.push_back(ir::ParamBindingIR{
            f.key, ir::RawExpr{node_to_raw_text(f.value), f.value.span}, f.key_span});
    }
    return out;
}

std::vector<ir::SlotBindingIR> parse_slot_bindings(const toon::DocNode& slots_node,
                                                   DecodeContext& ctx, Diagnostics& diags) {
    std::vector<ir::SlotBindingIR> out;
    if (!slots_node.is_object()) {
        diags.add_error("E203", "'slots' must be an object mapping slot name -> node list",
                        slots_node.span);
        return out;
    }
    for (const auto& f : slots_node.as_object()) {
        if (!f.value.is_array()) {
            diags.add_error("E203", "slot '" + f.key + "' must contain a list of nodes",
                            f.value.span);
            continue;
        }
        ir::SlotBindingIR binding;
        binding.name = f.key;
        binding.span = f.key_span;
        binding.nodes = parse_node_list(f.value, ctx, diags);
        out.push_back(std::move(binding));
    }
    return out;
}

ir::ManifestIR parse_manifest(const toon::DocNode& root, Diagnostics& diags) {
    ir::ManifestIR manifest;
    manifest.span = root.span;
    if (!root.is_object()) {
        diags.add_error("E201", "project manifest must be a key-value object", root.span);
        return manifest;
    }
    DecodeContext ctx;
    manifest_codec().decode(root, manifest, ctx, diags, /*ignore_null_optional=*/false,
                            /*check_required=*/true);
    return manifest;
}

ir::StyleIR parse_style_obj(std::string id, const toon::DocNode& obj,
                            const toon::ObjectCodec<ir::StyleIR, DecodeContext>& codec,
                            Diagnostics& diags) {
    ir::StyleIR style;
    style.id = std::move(id);
    style.span = obj.span;
    DecodeContext ctx;
    codec.decode(obj, style, ctx, diags, /*ignore_null_optional=*/true, /*check_required=*/false);
    return style;
}

std::optional<ir::BrushIR> parse_brush_obj(
    std::string id, const toon::DocNode& obj,
    const toon::ObjectCodec<ir::BrushIR, DecodeContext>& codec,
    const std::unordered_set<std::string>& parent_custom, Diagnostics& diags) {
    if (!obj.is_object()) {
        diags.add_error("E203", "brush entry must be an object", obj.span);
        return std::nullopt;
    }
    toon::validate_object_keys(obj, codec.schema(), diags, suggest_schema_key_hint);

    ir::BrushIR brush;
    brush.id = std::move(id);
    brush.span = obj.span;

    const auto* tn = obj.get("type");
    if (!tn || !tn->is_string()) {
        diags.add_error("E203", "brush '" + brush.id + "' requires 'type'", obj.span);
        return std::nullopt;
    }
    if (auto bt = kBrushTypeSpec.decode(*tn, diags, "E221", "brush type")) {
        brush.type = *bt;
    } else {
        return std::nullopt;
    }

    const auto* mn = obj.get("medium");
    if (!mn || !mn->is_string()) {
        diags.add_error("E203", "brush '" + brush.id + "' requires 'medium'", obj.span);
        return std::nullopt;
    }
    if (auto med = kBrushMediumSpec.decode(*mn, diags, "E221", "brush medium")) {
        brush.medium = *med;
    }

    std::unordered_set<std::string> allowed_custom = parent_custom;
    if (const auto* ct = obj.get("custom_tags")) {
        brush.custom_tags = parse_string_list(*ct, "custom_tags", diags);
        for (const auto& t : brush.custom_tags) allowed_custom.insert(t);
    }
    if (const auto* tg = obj.get("tags")) {
        brush.tags = parse_string_list(*tg, "tags", diags);
        validate_brush_tags(brush.tags, allowed_custom, tg->span, diags);
    }
    if (const auto* rw = obj.get("recommended_width")) {
        brush.recommended_width = parse_recommended_width(*rw, diags);
    }
    if (const auto* desc = obj.get("description"); desc && desc->is_string()) {
        brush.description = desc->as_string();
    }

    ir::BrushVariantIR defaults;
    if (const auto* interp = obj.get("interpolation")) {
        if (auto pi = kBrushInterpolationSpec.decode(*interp, diags, "E221",
                                                     "brush interpolation")) {
            defaults.interpolation = *pi;
        }
    }
    if (const auto* bm = obj.get("body_mode")) {
        if (auto pb =
                kArtBrushBodyModeSpec.decode(*bm, diags, "E221", "art brush body_mode")) {
            defaults.body_mode = *pb;
        }
    }
    if (const auto* cs = obj.get("cap_start"); cs && cs->is_number() && cs->as_number() >= 0.0) {
        defaults.cap_start = cs->as_number();
    }
    if (const auto* ce = obj.get("cap_end"); ce && ce->is_number() && ce->as_number() >= 0.0) {
        defaults.cap_end = ce->as_number();
    }
    if (const auto* gs = obj.get("grain_scale"); gs && gs->is_number() && gs->as_number() > 0.0) {
        defaults.grain_scale = gs->as_number();
    }

    const auto* variants = obj.get("variants");
    const bool has_top_geom = obj.get("profile") != nullptr || obj.get("silhouette") != nullptr;
    if (variants && has_top_geom) {
        diags.add_error("E221",
                        "brush '" + brush.id +
                            "' cannot mix top-level 'profile'/'silhouette' with 'variants'",
                        variants->span);
        return std::nullopt;
    }
    if (variants) {
        if (!variants->is_array() || variants->as_array().empty()) {
            diags.add_error("E221",
                            "brush '" + brush.id + "' 'variants' must be a non-empty list",
                            variants->span);
            return std::nullopt;
        }
        for (const auto& vnode : variants->as_array()) {
            if (!vnode.is_object()) {
                diags.add_error("E221", "brush variant must be an object", vnode.span);
                continue;
            }
            toon::validate_object_keys(vnode, brush_variant_codec().schema(), diags,
                                       suggest_schema_key_hint);
            ir::BrushVariantIR var = defaults;
            if (parse_brush_variant_fields(vnode, brush.type, var, diags)) {
                brush.variants.push_back(std::move(var));
            }
        }
    } else {
        ir::BrushVariantIR single = defaults;
        if (parse_brush_variant_fields(obj, brush.type, single, diags)) {
            brush.variants.push_back(std::move(single));
        }
    }
    return brush;
}

std::optional<ir::FontDeclIR> parse_font_entry(
    std::string id, const toon::DocNode& obj,
    const toon::ObjectCodec<ir::FontDeclIR, DecodeContext>& codec, Diagnostics& diags) {
    ir::FontDeclIR font;
    font.id = std::move(id);
    font.span = obj.span;
    toon::validate_object_keys(obj, codec.schema(), diags, suggest_schema_key_hint);

    const auto* src = obj.get("source");
    if (!src || !src->is_string()) {
        diags.add_error("E203", "font entry requires 'source' ('file' or 'system')", obj.span);
        return std::nullopt;
    }
    if (auto fs_opt = kFontSourceSpec.decode(*src, diags, "E203", "font source")) {
        font.source = *fs_opt;
    } else {
        return std::nullopt;
    }
    if (font.source == ir::FontSource::File) {
        const auto* p = obj.get("path");
        if (!p || !p->is_string()) {
            diags.add_error("E203", "file font requires 'path'", obj.span);
            return std::nullopt;
        }
        font.path = p->as_string();
    } else {
        const auto* fam = obj.get("family");
        if (!fam || !fam->is_string()) {
            diags.add_error("E203", "system font requires 'family'", obj.span);
            return std::nullopt;
        }
        font.family = fam->as_string();
    }
    if (const auto* w = obj.get("weight"); w && w->is_int() && w->as_int() > 0) {
        font.weight = static_cast<uint32_t>(w->as_int());
    }
    if (const auto* it = obj.get("italic"); it && it->is_bool()) {
        font.italic = it->as_bool();
    }
    return font;
}

ir::StrokeIR parse_stroke(const toon::DocNode& node, Diagnostics& diags) {
    ir::StrokeIR stroke;
    stroke.span = node.span;
    if (!node.is_object()) {
        diags.add_error("E203", "'stroke' must be an object", node.span);
        return stroke;
    }
    DecodeContext ctx;
    stroke_codec().decode(node, stroke, ctx, diags);
    return stroke;
}

ir::StrokeIR parse_flat_stroke_fields(const toon::DocNode& obj, bool& out_has_flat,
                                      Diagnostics& diags) {
    ir::StyleIR tmp;
    DecodeContext ctx;
    const auto bindings = make_flat_stroke_bindings<ir::StyleIR>(style_stroke_slot);
    for (const auto& b : bindings) {
        const auto* n = obj.get(b.meta.name);
        if (n && !n->is_null()) {
            b.decode_fn(*n, tmp, ctx, diags);
        }
    }
    out_has_flat = ctx.has_flat_stroke;
    return tmp.stroke.value_or(ir::StrokeIR{});
}

std::optional<ir::PaintIR> parse_paint_prop(const toon::DocNode& node, bool allow_raster_gradients,
                                            Diagnostics& diags) {
    if (!node.is_object()) {
        return ir::PaintIR::solid(parse_color_prop(node));
    }
    const auto* type_node = node.get("type");
    if (!type_node || !type_node->is_string()) {
        diags.add_error("E221", "gradient object requires string field 'type'", node.span);
        return std::nullopt;
    }
    const std::string& type = type_node->as_string();
    DecodeContext ctx;

    if (type == "linear") {
        ir::LinearGradientIR g;
        g.span = node.span;
        linear_gradient_codec().decode(node, g, ctx, diags, false, false);
        return ir::PaintIR{std::move(g), node.span};
    }
    if (type == "radial") {
        ir::RadialGradientIR g;
        g.span = node.span;
        radial_gradient_codec().decode(node, g, ctx, diags, false, false);
        return ir::PaintIR{std::move(g), node.span};
    }
    if (type == "conic") {
        ir::ConicGradientIR g;
        g.span = node.span;
        conic_gradient_codec().decode(node, g, ctx, diags, false, false);
        return ir::PaintIR{std::move(g), node.span};
    }
    if (type == "freeform") {
        if (!allow_raster_gradients) {
            diags.add_error("E221",
                            "freeform gradient is not supported on 'stroke.color' (use 'linear', "
                            "'radial', or 'conic')",
                            type_node->span);
            return std::nullopt;
        }
        ir::FreeformGradientIR g;
        g.span = node.span;
        freeform_gradient_codec().decode(node, g, ctx, diags, false, false);
        const auto* pts = node.get("points");
        if (!pts || !pts->is_array() || pts->as_array().size() < 2) {
            diags.add_error("E221",
                            "freeform gradient requires 'points' table with at least 2 points",
                            pts ? pts->span : node.span);
        } else {
            g.points.reserve(pts->as_array().size());
            for (const auto& row : pts->as_array()) {
                toon::validate_object_keys(row, freeform_point_row_codec().schema(), diags,
                                           suggest_schema_key_hint);
                const auto* px = row.get("x");
                const auto* py = row.get("y");
                const auto* col = row.get("color");
                if (!px || !py || !col) {
                    diags.add_error("E221", "freeform point row requires 'x', 'y', and 'color'",
                                    row.span);
                    continue;
                }
                ir::FreeformPointIR fp{parse_length_prop(*px), parse_length_prop(*py),
                                       parse_color_prop(*col), std::nullopt, std::nullopt,
                                       row.span};
                if (const auto* w = row.get("weight")) fp.weight = parse_number_prop(*w);
                if (const auto* rad = row.get("radius")) fp.radius = parse_length_prop(*rad);
                g.points.push_back(std::move(fp));
            }
        }
        return ir::PaintIR{std::move(g), node.span};
    }
    if (type == "mesh") {
        if (!allow_raster_gradients) {
            diags.add_error("E221",
                            "mesh gradient is not supported on 'stroke.color' (use 'linear', "
                            "'radial', or 'conic')",
                            type_node->span);
            return std::nullopt;
        }
        ir::MeshGradientIR g;
        g.span = node.span;
        mesh_gradient_codec().decode(node, g, ctx, diags, false, false);
        const auto* rows_node = node.get("rows");
        const auto* cols_node = node.get("cols");
        if (!rows_node || !rows_node->is_int() || rows_node->as_int() < 2) {
            diags.add_error("E221", "mesh gradient requires integer 'rows' >= 2",
                            rows_node ? rows_node->span : node.span);
        } else {
            g.rows = static_cast<uint32_t>(rows_node->as_int());
        }
        if (!cols_node || !cols_node->is_int() || cols_node->as_int() < 2) {
            diags.add_error("E221", "mesh gradient requires integer 'cols' >= 2",
                            cols_node ? cols_node->span : node.span);
        } else {
            g.cols = static_cast<uint32_t>(cols_node->as_int());
        }
        const auto* pts = node.get("points");
        const size_t expected = static_cast<size_t>(g.rows) * static_cast<size_t>(g.cols);
        if (!pts || !pts->is_array()) {
            diags.add_error("E221", "mesh gradient requires 'points' table",
                            pts ? pts->span : node.span);
        } else {
            if (expected >= 4 && pts->as_array().size() != expected) {
                diags.add_error("E221",
                                "mesh gradient expects rows * cols (" + std::to_string(expected) +
                                    ") points, found " + std::to_string(pts->as_array().size()),
                                pts->span);
            }
            g.points.reserve(pts->as_array().size());
            for (const auto& row : pts->as_array()) {
                toon::validate_object_keys(row, mesh_point_row_codec().schema(), diags,
                                           suggest_schema_key_hint);
                const auto* px = row.get("x");
                const auto* py = row.get("y");
                const auto* col = row.get("color");
                if (!px || !py || !col) {
                    diags.add_error("E221", "mesh point row requires 'x', 'y', and 'color'",
                                    row.span);
                    continue;
                }
                g.points.push_back(ir::MeshPointIR{parse_length_prop(*px), parse_length_prop(*py),
                                                   parse_color_prop(*col), row.span});
            }
        }
        return ir::PaintIR{std::move(g), node.span};
    }
    if (type == "image") {
        if (!allow_raster_gradients) {
            diags.add_error("E221",
                            "image fill is not supported on 'stroke.color' (use solid color or "
                            "'linear', 'radial', 'conic' gradient)",
                            type_node->span);
            return std::nullopt;
        }
        ir::ImageFillIR img;
        img.span = node.span;
        if (!node.get("src")) {
            diags.add_error("E221", "image fill requires 'src'", node.span);
            return std::nullopt;
        }
        image_fill_codec().decode(node, img, ctx, diags, false, false);
        if (const auto* al = node.get("align")) {
            parse_image_align(*al, img.align_x, img.align_y, diags);
        }
        return ir::PaintIR{std::move(img), node.span};
    }
    if (type == "halftone") {
        if (!allow_raster_gradients) {
            diags.add_error("E221",
                            "halftone fill is not supported on 'stroke.color' (use solid color or "
                            "'linear', 'radial', 'conic' gradient)",
                            type_node->span);
            return std::nullopt;
        }
        ir::HalftoneFillIR hf;
        hf.span = node.span;
        if (!node.get("color")) {
            diags.add_error("E221", "halftone fill requires 'color'", node.span);
            return std::nullopt;
        }
        halftone_fill_codec().decode(node, hf, ctx, diags, false, false);
        const bool explicit_linear =
            (node.get("fade") && node.get("fade")->is_string() &&
             node.get("fade")->as_string() == "linear");
        const bool explicit_radial =
            (node.get("fade") && node.get("fade")->is_string() &&
             node.get("fade")->as_string() == "radial");
        const auto* rad = node.get("radius");
        const auto* rad_from = node.get("radius_from");
        const auto* rad_to = node.get("radius_to");
        if (rad && (rad_from || rad_to)) {
            diags.add_error(
                "E221", "halftone fill cannot specify both 'radius' and 'radius_from'/'radius_to'",
                node.span);
        }
        if ((rad_from != nullptr) != (rad_to != nullptr)) {
            diags.add_error("E221",
                            "halftone fill must specify both 'radius_from' and 'radius_to'",
                            node.span);
        }
        const auto* fade_angle = node.get("fade_angle");
        const auto* from = node.get("from");
        const auto* to = node.get("to");
        const auto* center = node.get("center");
        const auto* fade_r = node.get("fade_r");
        const bool has_linear_fields = (fade_angle || from || to);
        const bool has_radial_fields = (center || fade_r);
        if (fade_angle && (from || to)) {
            diags.add_error("E221",
                            "halftone fill cannot specify both 'fade_angle' and 'from'/'to'",
                            node.span);
        }
        if ((from != nullptr) != (to != nullptr)) {
            diags.add_error("E221", "halftone fill must specify both 'from' and 'to'", node.span);
        }
        if (has_radial_fields && has_linear_fields) {
            diags.add_error("E221",
                            "halftone fill cannot mix radial fade fields ('center'/'fade_r') with "
                            "linear fade fields ('fade_angle'/'from'/'to')",
                            node.span);
        }
        if (explicit_linear && has_radial_fields) {
            diags.add_error(
                "E221",
                "halftone fill with 'fade: linear' cannot specify 'center' or 'fade_r'", node.span);
        }
        if (explicit_radial && has_linear_fields) {
            diags.add_error("E221",
                            "halftone fill with 'fade: radial' cannot specify 'fade_angle', "
                            "'from', or 'to'",
                            node.span);
        }
        if (!node.get("fade") && has_radial_fields && !has_linear_fields) {
            hf.fade = ir::HalftoneFadeMode::Radial;
        }
        return ir::PaintIR{std::move(hf), node.span};
    }
    if (type == "hatch") {
        if (!allow_raster_gradients) {
            diags.add_error("E221",
                            "hatch fill is not supported on 'stroke.color' (use solid color or "
                            "'linear', 'radial', 'conic' gradient)",
                            type_node->span);
            return std::nullopt;
        }
        ir::HatchFillIR ht;
        ht.span = node.span;
        if (!node.get("color")) {
            diags.add_error("E221", "hatch fill requires 'color'", node.span);
            return std::nullopt;
        }
        hatch_fill_codec().decode(node, ht, ctx, diags, false, false);
        return ir::PaintIR{std::move(ht), node.span};
    }

    diags.add_error("E221",
                    "unknown fill/gradient type '" + type +
                        "' (expected 'linear', 'radial', 'conic', 'freeform', 'mesh', 'image', "
                        "'halftone', or 'hatch')",
                    type_node->span);
    return std::nullopt;
}

std::vector<ir::EffectIR> parse_effects_list(const toon::DocNode& list_node, Diagnostics& diags) {
    std::vector<ir::EffectIR> out;
    if (!list_node.is_array()) {
        diags.add_error("E221", "'effects' must be a list of effect objects", list_node.span);
        return out;
    }
    DecodeContext ctx;
    for (const auto& item : list_node.as_array()) {
        if (!item.is_object()) {
            diags.add_error("E221", "effect entry must be an object", item.span);
            continue;
        }
        const auto* tnode = item.get("type");
        if (!tnode || !tnode->is_string()) {
            diags.add_error("E221", "effect entry requires string field 'type'", item.span);
            continue;
        }
        const std::string& type = tnode->as_string();
        if (type == "drop_shadow") {
            ir::DropShadowEffectIR eff;
            eff.span = item.span;
            drop_shadow_effect_codec().decode(item, eff, ctx, diags);
            out.push_back(ir::EffectIR{std::move(eff), item.span});
        } else if (type == "inner_shadow") {
            ir::InnerShadowEffectIR eff;
            eff.span = item.span;
            inner_shadow_effect_codec().decode(item, eff, ctx, diags);
            out.push_back(ir::EffectIR{std::move(eff), item.span});
        } else if (type == "outer_glow") {
            ir::OuterGlowEffectIR eff;
            eff.span = item.span;
            outer_glow_effect_codec().decode(item, eff, ctx, diags);
            out.push_back(ir::EffectIR{std::move(eff), item.span});
        } else if (type == "inner_glow") {
            ir::InnerGlowEffectIR eff;
            eff.span = item.span;
            inner_glow_effect_codec().decode(item, eff, ctx, diags);
            out.push_back(ir::EffectIR{std::move(eff), item.span});
        } else if (type == "blur") {
            ir::BlurEffectIR eff;
            eff.span = item.span;
            if (!item.get("sigma")) {
                diags.add_error("E221", "blur effect requires 'sigma'", item.span);
                toon::validate_object_keys(item, blur_effect_codec().schema(), diags,
                                           suggest_schema_key_hint);
                continue;
            }
            blur_effect_codec().decode(item, eff, ctx, diags);
            out.push_back(ir::EffectIR{std::move(eff), item.span});
        } else if (type == "grain") {
            ir::GrainEffectIR eff;
            eff.span = item.span;
            grain_effect_codec().decode(item, eff, ctx, diags);
            out.push_back(ir::EffectIR{std::move(eff), item.span});
        } else {
            diags.add_error(
                "E221",
                "unknown effect type '" + type +
                    "' (expected 'drop_shadow', 'inner_shadow', 'outer_glow', 'inner_glow', "
                    "'blur', or 'grain')",
                tnode->span);
        }
    }
    return out;
}

std::vector<ir::DeformIR> parse_deforms_list(const toon::DocNode& list_node, Diagnostics& diags) {
    std::vector<ir::DeformIR> out;
    if (!list_node.is_array()) {
        diags.add_error("E221", "'deform' must be a list of deformer objects", list_node.span);
        return out;
    }
    DecodeContext ctx;
    for (const auto& item : list_node.as_array()) {
        if (!item.is_object()) {
            diags.add_error("E221", "deform entry must be an object", item.span);
            continue;
        }
        const auto* tnode = item.get("type");
        if (!tnode || !tnode->is_string()) {
            diags.add_error("E221", "deform entry requires string field 'type'", item.span);
            continue;
        }
        const std::string& type = tnode->as_string();
        if (type == "sway") {
            ir::SwayDeformIR d;
            d.span = item.span;
            if (!item.get("amplitude")) {
                diags.add_error("E221", "sway deformer requires 'amplitude'", item.span);
                toon::validate_object_keys(item, sway_deform_codec().schema(), diags,
                                           suggest_schema_key_hint);
                continue;
            }
            sway_deform_codec().decode(item, d, ctx, diags);
            out.push_back(ir::DeformIR{std::move(d), item.span});
        } else if (type == "wave") {
            ir::WaveDeformIR d;
            d.span = item.span;
            if (!item.get("amplitude")) {
                diags.add_error("E221", "wave deformer requires 'amplitude'", item.span);
                toon::validate_object_keys(item, wave_deform_codec().schema(), diags,
                                           suggest_schema_key_hint);
                continue;
            }
            wave_deform_codec().decode(item, d, ctx, diags);
            out.push_back(ir::DeformIR{std::move(d), item.span});
        } else if (type == "bend") {
            ir::BendDeformIR d;
            d.span = item.span;
            if (!item.get("angle")) {
                diags.add_error("E221", "bend deformer requires 'angle'", item.span);
                toon::validate_object_keys(item, bend_deform_codec().schema(), diags,
                                           suggest_schema_key_hint);
                continue;
            }
            bend_deform_codec().decode(item, d, ctx, diags);
            out.push_back(ir::DeformIR{std::move(d), item.span});
        } else if (type == "bulge") {
            ir::BulgeDeformIR d;
            d.span = item.span;
            if (!item.get("amount")) {
                diags.add_error("E221", "bulge deformer requires 'amount'", item.span);
                toon::validate_object_keys(item, bulge_deform_codec().schema(), diags,
                                           suggest_schema_key_hint);
                continue;
            }
            bulge_deform_codec().decode(item, d, ctx, diags);
            out.push_back(ir::DeformIR{std::move(d), item.span});
        } else if (type == "taper") {
            ir::TaperDeformIR d;
            d.span = item.span;
            if (!item.get("amount")) {
                diags.add_error("E221", "taper deformer requires 'amount'", item.span);
                toon::validate_object_keys(item, taper_deform_codec().schema(), diags,
                                           suggest_schema_key_hint);
                continue;
            }
            taper_deform_codec().decode(item, d, ctx, diags);
            out.push_back(ir::DeformIR{std::move(d), item.span});
        } else if (type == "twist") {
            ir::TwistDeformIR d;
            d.span = item.span;
            if (!item.get("angle")) {
                diags.add_error("E221", "twist deformer requires 'angle'", item.span);
                toon::validate_object_keys(item, twist_deform_codec().schema(), diags,
                                           suggest_schema_key_hint);
                continue;
            }
            twist_deform_codec().decode(item, d, ctx, diags);
            out.push_back(ir::DeformIR{std::move(d), item.span});
        } else if (type == "skew") {
            ir::SkewDeformIR d;
            d.span = item.span;
            if (!item.get("angle")) {
                diags.add_error("E221", "skew deformer requires 'angle'", item.span);
                toon::validate_object_keys(item, skew_deform_codec().schema(), diags,
                                           suggest_schema_key_hint);
                continue;
            }
            skew_deform_codec().decode(item, d, ctx, diags);
            out.push_back(ir::DeformIR{std::move(d), item.span});
        } else if (type == "roughen") {
            ir::RoughenDeformIR d;
            d.span = item.span;
            if (!item.get("amount")) {
                diags.add_error("E221", "roughen deformer requires 'amount'", item.span);
                toon::validate_object_keys(item, roughen_deform_codec().schema(), diags,
                                           suggest_schema_key_hint);
                continue;
            }
            roughen_deform_codec().decode(item, d, ctx, diags);
            out.push_back(ir::DeformIR{std::move(d), item.span});
        } else if (type == "lattice") {
            ir::LatticeDeformIR d;
            d.span = item.span;
            lattice_deform_codec().decode(item, d, ctx, diags, false, false);
            const auto* rn = item.get("rows");
            const auto* cn = item.get("cols");
            const auto* pn = item.get("points");
            if (!rn || !cn || !pn || !pn->is_array()) {
                diags.add_error("E221",
                                "lattice deformer requires 'rows', 'cols', and 'points' table",
                                item.span);
                continue;
            }
            const int64_t r = rn->is_int() ? rn->as_int() : 0;
            const int64_t c = cn->is_int() ? cn->as_int() : 0;
            if (r < 2 || c < 2) {
                diags.add_error("E221", "lattice 'rows' and 'cols' must be integers >= 2",
                                item.span);
                continue;
            }
            d.rows = static_cast<uint32_t>(r);
            d.cols = static_cast<uint32_t>(c);
            std::unordered_set<std::string> seen_pids;
            for (const auto& row : pn->as_array()) {
                if (!row.is_object()) {
                    diags.add_error("E221", "lattice point row must be an object", row.span);
                    continue;
                }
                toon::validate_object_keys(row, lattice_point_row_codec().schema(), diags,
                                           suggest_schema_key_hint);
                const auto* idn = row.get("id");
                const auto* xn = row.get("x");
                const auto* yn = row.get("y");
                if (!idn || !xn || !yn) {
                    diags.add_error("E221", "lattice point row requires 'id', 'x', and 'y'",
                                    row.span);
                    continue;
                }
                const std::string pid = node_to_raw_text(*idn);
                if (!seen_pids.insert(pid).second) {
                    diags.add_error("E221", "duplicate lattice point id '" + pid + "'", idn->span);
                }
                d.points.push_back(
                    ir::LatticePointIR{pid, parse_length_prop(*xn), parse_length_prop(*yn), row.span});
            }
            if (d.points.size() != static_cast<size_t>(d.rows) * static_cast<size_t>(d.cols)) {
                diags.add_error("E221",
                                "lattice deformer requires rows * cols (" +
                                    std::to_string(d.rows * d.cols) + ") points, got " +
                                    std::to_string(d.points.size()),
                                pn->span);
                continue;
            }
            out.push_back(ir::DeformIR{std::move(d), item.span});
        } else if (type == "pins") {
            ir::PinsDeformIR d;
            d.span = item.span;
            pins_deform_codec().decode(item, d, ctx, diags, false, false);
            const auto* pn = item.get("pins");
            if (!pn || !pn->is_array() || pn->as_array().empty()) {
                diags.add_error("E221", "pins deformer requires non-empty 'pins' table", item.span);
                continue;
            }
            std::unordered_set<std::string> seen_pids;
            for (const auto& row : pn->as_array()) {
                if (!row.is_object()) {
                    diags.add_error("E221", "pin row must be an object", row.span);
                    continue;
                }
                toon::validate_object_keys(row, pin_row_codec().schema(), diags,
                                           suggest_schema_key_hint);
                const auto* idn = row.get("id");
                const auto* rxn = row.get("rest_x");
                const auto* ryn = row.get("rest_y");
                if (!idn || !rxn || !ryn) {
                    diags.add_error("E221", "pin row requires 'id', 'rest_x', and 'rest_y'",
                                    row.span);
                    continue;
                }
                const std::string pid = node_to_raw_text(*idn);
                if (!seen_pids.insert(pid).second) {
                    diags.add_error("E221", "duplicate pin id '" + pid + "'", idn->span);
                }
                ir::PinControlIR pin;
                pin.id = pid;
                pin.rest_x = parse_length_prop(*rxn);
                pin.rest_y = parse_length_prop(*ryn);
                if (const auto* xn = row.get("x"); xn && !xn->is_null()) pin.x = parse_length_prop(*xn);
                if (const auto* yn = row.get("y"); yn && !yn->is_null()) pin.y = parse_length_prop(*yn);
                if (const auto* rad = row.get("radius"); rad && !rad->is_null()) {
                    pin.radius = parse_length_prop(*rad);
                }
                if (const auto* w = row.get("weight"); w && !w->is_null()) {
                    pin.weight = parse_number_prop(*w);
                }
                if (const auto* rot = row.get("rotate"); rot && !rot->is_null()) {
                    pin.rotate = parse_angle_prop(*rot);
                }
                pin.span = row.span;
                d.pins.push_back(std::move(pin));
            }
            if (!d.pins.empty()) out.push_back(ir::DeformIR{std::move(d), item.span});
        } else if (type == "spine") {
            ir::SpineDeformIR d;
            d.span = item.span;
            if (!item.get("guide")) {
                diags.add_error("E221", "spine deformer requires string field 'guide'", item.span);
                toon::validate_object_keys(item, spine_deform_codec().schema(), diags,
                                           suggest_schema_key_hint);
                continue;
            }
            spine_deform_codec().decode(item, d, ctx, diags);
            out.push_back(ir::DeformIR{std::move(d), item.span});
        } else {
            diags.add_error(
                "E221",
                "unknown deformer type '" + type +
                    "' (expected sway|wave|bend|bulge|taper|twist|skew|roughen|lattice|pins|spine)",
                tnode->span);
        }
    }
    return out;
}

std::optional<ir::PathDataIR> parse_path_data(const toon::DocNode& node, Diagnostics& diags) {
    const auto* d_field = node.get("d");
    const auto* cmds_field = node.get("commands");
    const auto* pts_field = node.get("points");
    const auto* segs_field = node.get("segments");
    const auto* curve_field = node.get("curve");
    const auto* closed_field = node.get("closed");

    const int mode_count = (d_field ? 1 : 0) + (cmds_field ? 1 : 0) + (pts_field ? 1 : 0) +
                           (segs_field ? 1 : 0);
    if (mode_count > 1) {
        diags.add_error(
            "E212",
            "path node cannot mix geometry modes ('d', 'commands', 'points', 'segments' are "
            "mutually exclusive)",
            node.span);
        return std::nullopt;
    }
    if (mode_count == 0) {
        diags.add_error("E212",
                        "path node requires one of 'd', 'commands', 'points', or 'segments'",
                        node.span);
        return std::nullopt;
    }
    if (curve_field && !pts_field) {
        diags.add_error("E212", "path 'curve' is only valid with 'points'", curve_field->span);
    }
    if (closed_field && !pts_field && !segs_field) {
        diags.add_error("E212", "path 'closed' is only valid with 'points' or 'segments'",
                        closed_field->span);
    }
    bool closed = false;
    std::optional<bool> closed_opt;
    if (closed_field) {
        if (closed_field->is_bool()) {
            closed = closed_field->as_bool();
            closed_opt = closed;
        } else {
            diags.add_error("E212", "path 'closed' must be a boolean", closed_field->span);
        }
    }

    if (d_field) {
        if (!d_field->is_string()) {
            diags.add_error("E212", "path 'd' must be a string", d_field->span);
            return std::nullopt;
        }
        return ir::PathDataIR{parse_string_prop(*d_field), d_field->span};
    }

    if (cmds_field) {
        if (!cmds_field->is_array()) {
            diags.add_error("E212", "path 'commands' must be a tabular array", cmds_field->span);
            return std::nullopt;
        }
        std::vector<ir::PathCommandIR> cmds;
        cmds.reserve(cmds_field->as_array().size());
        DecodeContext ctx;
        for (const auto& row : cmds_field->as_array()) {
            const auto* op_node = row.get("op");
            if (!op_node || !op_node->is_string() || op_node->as_string().size() != 1) {
                toon::validate_object_keys(row, path_command_row_codec().schema(), diags,
                                           suggest_schema_key_hint);
                diags.add_error("E212", "path command row requires single-character 'op'",
                                row.span);
                continue;
            }
            ir::PathCommandIR cmd;
            cmd.op = op_node->as_string()[0];
            cmd.span = row.span;
            path_command_row_codec().decode(row, cmd, ctx, diags, false, false);
            cmds.push_back(std::move(cmd));
        }
        return ir::PathDataIR{std::move(cmds), cmds_field->span};
    }

    if (pts_field) {
        if (!pts_field->is_array()) {
            diags.add_error("E212", "path 'points' must be a table or list of points",
                            pts_field->span);
            return std::nullopt;
        }
        ir::PathPointsIR ppts;
        ppts.closed = closed;
        ppts.span = pts_field->span;
        if (curve_field) {
            if (auto cm = kPathCurveModeSpec.decode(*curve_field, diags, "E212", "path curve")) {
                ppts.curve = *cm;
            }
        }
        std::unordered_set<std::string> seen_pids;
        const auto& arr = pts_field->as_array();
        ppts.points.reserve(arr.size());
        for (size_t i = 0; i < arr.size(); ++i) {
            const auto& row = arr[i];
            ir::PathPointIR pt;
            pt.span = row.span;
            if (is_point_var_ref(row)) {
                pt.id = "p" + std::to_string(i);
                pt.point_ref = ir::RawExpr{row.as_string(), row.span};
            } else if (row.is_array() && row.as_array().size() == 2) {
                pt.id = "p" + std::to_string(i);
                pt.x = parse_length_prop(row.as_array()[0]);
                pt.y = parse_length_prop(row.as_array()[1]);
            } else if (row.is_object()) {
                toon::validate_object_keys(row, path_point_row_codec().schema(), diags,
                                           suggest_schema_key_hint);
                if (const auto* idn = row.get("id"); idn && !idn->is_null()) {
                    pt.id = node_to_raw_text(*idn);
                } else {
                    pt.id = "p" + std::to_string(i);
                }
                const auto* pref = row.get("point");
                const auto* xn = row.get("x");
                const auto* yn = row.get("y");
                if (pref && !pref->is_null()) {
                    if (!is_point_var_ref(*pref)) {
                        diags.add_error("E212",
                                        "path point 'point' must be a $point_var reference",
                                        pref->span);
                    } else {
                        pt.point_ref = ir::RawExpr{pref->as_string(), pref->span};
                    }
                } else if (xn && !xn->is_null() && yn && !yn->is_null()) {
                    pt.x = parse_length_prop(*xn);
                    pt.y = parse_length_prop(*yn);
                } else {
                    diags.add_error("E212",
                                    "path point row requires 'x' and 'y' (or 'point: $var')",
                                    row.span);
                    continue;
                }
                if (const auto* v = row.get("in_x"); v && !v->is_null()) pt.in_x = parse_length_prop(*v);
                if (const auto* v = row.get("in_y"); v && !v->is_null()) pt.in_y = parse_length_prop(*v);
                if (const auto* v = row.get("out_x"); v && !v->is_null()) pt.out_x = parse_length_prop(*v);
                if (const auto* v = row.get("out_y"); v && !v->is_null()) pt.out_y = parse_length_prop(*v);
            } else {
                diags.add_error("E212",
                                "path point entry must be a row object, [x, y], or $point_var",
                                row.span);
                continue;
            }
            if (!seen_pids.insert(pt.id).second) {
                diags.add_error("E212", "duplicate path point id '" + pt.id + "'", pt.span);
            }
            ppts.points.push_back(std::move(pt));
        }
        if (ppts.points.size() < 2) {
            diags.add_error("E212", "path 'points' requires at least 2 points", pts_field->span);
            return std::nullopt;
        }
        return ir::PathDataIR{std::move(ppts), pts_field->span};
    }

    if (!segs_field->is_array() || segs_field->as_array().empty()) {
        diags.add_error("E212", "path 'segments' must be a non-empty list of segment objects",
                        segs_field->span);
        return std::nullopt;
    }
    ir::PathSegmentsIR psegs;
    psegs.closed = closed_opt;
    psegs.span = segs_field->span;
    for (const auto& item : segs_field->as_array()) {
        if (!item.is_object()) {
            diags.add_error("E212", "path segment entry must be an object", item.span);
            continue;
        }
        toon::validate_object_keys(item, path_segment_codec().schema(), diags,
                                   suggest_schema_key_hint);
        const auto* ref = item.get("ref");
        if (!ref || !ref->is_string()) {
            diags.add_error("E212", "path segment requires string field 'ref'", item.span);
            continue;
        }
        ir::PathSegmentIR seg;
        seg.ref = parse_string_prop(*ref);
        seg.span = item.span;
        if (const auto* rev = item.get("reverse")) seg.reverse = parse_bool_prop(*rev);
        if (const auto* rng = item.get("range")) {
            if (!rng->is_array() || rng->as_array().size() != 2) {
                diags.add_error("E212", "path segment 'range' must be [start, end]", rng->span);
            } else {
                seg.range_start = parse_length_prop(rng->as_array()[0]);
                seg.range_end = parse_length_prop(rng->as_array()[1]);
            }
        }
        psegs.segments.push_back(std::move(seg));
    }
    if (psegs.segments.empty()) return std::nullopt;
    return ir::PathDataIR{std::move(psegs), segs_field->span};
}

std::vector<ir::NodeIR> parse_node_list(const toon::DocNode& list_node, DecodeContext& ctx,
                                        Diagnostics& diags) {
    std::vector<ir::NodeIR> out;
    if (!list_node.is_array()) {
        diags.add_error("E203", "expected a list of nodes", list_node.span);
        return out;
    }
    for (const auto& item : list_node.as_array()) {
        if (auto parsed = parse_node(item, ctx, diags)) {
            out.push_back(std::move(*parsed));
        }
    }
    return out;
}

static const toon::ObjectCodec<ir::NodeIR, DecodeContext>* node_codec_for_type(
    std::string_view type) noexcept {
    if (type == "rect") return &rect_node_codec();
    if (type == "circle") return &circle_node_codec();
    if (type == "ellipse") return &ellipse_node_codec();
    if (type == "line") return &line_node_codec();
    if (type == "polygon") return &polygon_node_codec();
    if (type == "path") return &path_node_codec();
    if (type == "text") return &text_node_codec();
    if (type == "image") return &image_node_codec();
    if (type == "group") return &group_node_codec();
    if (type == "use") return &use_node_codec();
    if (type == "slot") return &slot_node_codec();
    if (type == "pattern") return &pattern_node_codec();
    if (type == "polymesh") return &polymesh_node_codec();
    return nullptr;
}

std::optional<ir::NodeIR> parse_node(const toon::DocNode& obj, DecodeContext& ctx,
                                     Diagnostics& diags) {
    if (!obj.is_object()) {
        diags.add_error("E203", "node entry must be an object", obj.span);
        return std::nullopt;
    }
    ir::NodeIR node;
    node.span = obj.span;

    if (const auto* id_field = obj.find_field("id")) {
        node.id = node_to_raw_text(id_field->value);
        if (!node.id.empty() && ctx.seen_ids) {
            if (auto it = ctx.seen_ids->find(node.id); it != ctx.seen_ids->end()) {
                diags.add_error("E216", "duplicate node id '" + node.id + "'",
                                id_field->value.span,
                                {DiagnosticNote{"first defined here", it->second}});
            } else {
                ctx.seen_ids->emplace(node.id, id_field->value.span);
            }
        }
    }

    // Decode common node fields via the shared common bindings.
    static const auto kCommonBindings = make_common_node_fields();
    for (const auto& b : kCommonBindings) {
        if (!b.decode_fn) continue;
        if (const auto* val = obj.get(b.meta.name)) {
            b.decode_fn(*val, node, ctx, diags);
        }
    }
    if (const auto* defs = obj.get("deform")) {
        node.deforms = parse_deforms_list(*defs, diags);
    }

    const auto* pin = obj.get("pin");
    const auto* attach = obj.get("attach");
    if (pin && attach) {
        diags.add_error("E213", "node cannot specify both 'pin' and 'attach'", obj.span);
    } else if (pin) {
        node.anchor_link = parse_anchor_link(*pin, ir::AnchorMode::Pin, diags);
    } else if (attach) {
        node.anchor_link = parse_anchor_link(*attach, ir::AnchorMode::Attach, diags);
    }

    const auto* type_node = obj.get("type");
    if (!type_node || !type_node->is_string()) {
        diags.add_error("E210", "node requires string field 'type'", obj.span);
        return std::nullopt;
    }
    const std::string& type = type_node->as_string();
    if (const auto* ncodec = node_codec_for_type(type)) {
        toon::validate_object_keys(obj, ncodec->schema(), diags, suggest_schema_key_hint);
    }

    if (const auto* clip = obj.get("clip")) {
        if (clip->is_bool()) {
            if (type != "group") {
                diags.add_error(
                    "E221",
                    "'clip: true/false' is only supported on 'group' nodes (use 'clip: { type: "
                    "... }' for shape clipping)",
                    clip->span);
            }
        } else if (clip->is_object()) {
            if (auto parsed_clip = parse_node(*clip, ctx, diags)) {
                const bool is_shape =
                    std::holds_alternative<ir::RectIR>(parsed_clip->payload) ||
                    std::holds_alternative<ir::CircleIR>(parsed_clip->payload) ||
                    std::holds_alternative<ir::EllipseIR>(parsed_clip->payload) ||
                    std::holds_alternative<ir::PolygonIR>(parsed_clip->payload) ||
                    std::holds_alternative<ir::PathIR>(parsed_clip->payload);
                if (!is_shape) {
                    diags.add_error(
                        "E221",
                        "'clip' node must be a vector shape (rect, circle, ellipse, polygon, or "
                        "path)",
                        clip->span);
                } else {
                    node.clip_node = std::make_shared<ir::NodeIR>(std::move(*parsed_clip));
                }
            }
        } else if (clip->is_string()) {
            std::string_view sv = clip->as_string();
            while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t')) sv.remove_prefix(1);
            while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t')) sv.remove_suffix(1);
            if (sv.find('$') == std::string_view::npos && !sv.starts_with('#')) {
                diags.add_error("E221", "'clip' string must be a live '#node_id' reference",
                                clip->span);
            } else {
                node.clip_ref = parse_string_prop(*clip);
            }
        } else {
            diags.add_error(
                "E221",
                "'clip' must be a boolean (on group), a shape node object, or a live '#node_id' "
                "reference",
                clip->span);
        }
    }

    if (type == "rect") {
        const auto* w = obj.get("width");
        const auto* h = obj.get("height");
        if (!w || !h) {
            diags.add_error("E211", "rect node requires 'width' and 'height'", obj.span);
            return std::nullopt;
        }
        ir::RectIR r;
        r.width = parse_length_prop(*w);
        r.height = parse_length_prop(*h);
        if (const auto* rx = obj.get("rx")) r.rx = parse_length_prop(*rx);
        if (const auto* ry = obj.get("ry")) r.ry = parse_length_prop(*ry);
        if (const auto* fill = obj.get("fill")) r.fill = parse_paint_prop(*fill, true, diags);
        if (const auto* stroke = obj.get("stroke")) r.stroke = parse_stroke(*stroke, diags);
        node.payload = std::move(r);
    } else if (type == "circle") {
        const auto* r = obj.get("r");
        if (!r) {
            diags.add_error("E211", "circle node requires 'r'", obj.span);
            return std::nullopt;
        }
        ir::CircleIR c;
        c.r = parse_length_prop(*r);
        if (const auto* fill = obj.get("fill")) c.fill = parse_paint_prop(*fill, true, diags);
        if (const auto* stroke = obj.get("stroke")) c.stroke = parse_stroke(*stroke, diags);
        node.payload = std::move(c);
    } else if (type == "ellipse") {
        const auto* rx = obj.get("rx");
        const auto* ry = obj.get("ry");
        if (!rx || !ry) {
            diags.add_error("E211", "ellipse node requires 'rx' and 'ry'", obj.span);
            return std::nullopt;
        }
        ir::EllipseIR e;
        e.rx = parse_length_prop(*rx);
        e.ry = parse_length_prop(*ry);
        if (const auto* fill = obj.get("fill")) e.fill = parse_paint_prop(*fill, true, diags);
        if (const auto* stroke = obj.get("stroke")) e.stroke = parse_stroke(*stroke, diags);
        node.payload = std::move(e);
    } else if (type == "line") {
        const auto* x1 = obj.get("x1");
        const auto* y1 = obj.get("y1");
        const auto* x2 = obj.get("x2");
        const auto* y2 = obj.get("y2");
        if (!x1 || !y1 || !x2 || !y2) {
            diags.add_error("E211", "line node requires 'x1', 'y1', 'x2', and 'y2'", obj.span);
            return std::nullopt;
        }
        ir::LineIR l;
        l.x1 = parse_length_prop(*x1);
        l.y1 = parse_length_prop(*y1);
        l.x2 = parse_length_prop(*x2);
        l.y2 = parse_length_prop(*y2);
        if (const auto* stroke = obj.get("stroke")) l.stroke = parse_stroke(*stroke, diags);
        node.payload = std::move(l);
    } else if (type == "polygon") {
        const auto* pts = obj.get("points");
        if (!pts || !pts->is_array()) {
            diags.add_error("E211", "polygon node requires 'points' array", obj.span);
            return std::nullopt;
        }
        ir::PolygonIR p;
        for (const auto& pt : pts->as_array()) {
            if (is_point_var_ref(pt)) {
                p.points.push_back(ir::PointExprIR{ir::LengthProp::literal(0.0),
                                                   ir::LengthProp::literal(0.0), pt.span,
                                                   ir::RawExpr{pt.as_string(), pt.span}});
            } else if (pt.is_array() && pt.as_array().size() == 2) {
                p.points.push_back(ir::PointExprIR{parse_length_prop(pt.as_array()[0]),
                                                   parse_length_prop(pt.as_array()[1]), pt.span});
            } else if (pt.is_object() && pt.get("x") && pt.get("y")) {
                toon::validate_object_keys(pt, point_object_codec().schema(), diags,
                                           suggest_schema_key_hint);
                p.points.push_back(ir::PointExprIR{parse_length_prop(*pt.get("x")),
                                                   parse_length_prop(*pt.get("y")), pt.span});
            } else {
                diags.add_error("E211", "polygon point must be [x, y], {x, y}, or $point_var",
                                pt.span);
            }
        }
        if (const auto* fill = obj.get("fill")) p.fill = parse_paint_prop(*fill, true, diags);
        if (const auto* stroke = obj.get("stroke")) p.stroke = parse_stroke(*stroke, diags);
        node.payload = std::move(p);
    } else if (type == "path") {
        auto pdata = parse_path_data(obj, diags);
        if (!pdata.has_value()) return std::nullopt;
        ir::PathIR p;
        p.path = std::move(*pdata);
        if (const auto* fr = obj.get("fill_rule")) {
            if (auto v = kFillRuleSpec.decode(*fr, diags, "E222", "fill_rule")) p.fill_rule = *v;
        }
        if (const auto* fill = obj.get("fill")) p.fill = parse_paint_prop(*fill, true, diags);
        if (const auto* stroke = obj.get("stroke")) p.stroke = parse_stroke(*stroke, diags);
        node.payload = std::move(p);
    } else if (type == "text") {
        const auto* content = obj.get("content");
        if (!content) {
            diags.add_error("E211", "text node requires 'content'", obj.span);
            return std::nullopt;
        }
        ir::TextIR t;
        t.content = parse_string_prop(*content);
        if (const auto* font = obj.get("font"); font && font->is_string()) t.font = font->as_string();
        if (const auto* size = obj.get("size")) t.size = parse_length_prop(*size);
        if (const auto* fill = obj.get("fill")) t.fill = parse_paint_prop(*fill, true, diags);
        if (const auto* stroke = obj.get("stroke")) t.stroke = parse_stroke(*stroke, diags);
        if (const auto* ta = obj.get("text_align")) {
            if (auto v = kTextAlignSpec.decode(*ta, diags, "E222", "text_align")) t.text_align = *v;
        }
        if (const auto* mw = obj.get("max_width")) t.max_width = parse_length_prop(*mw);
        if (const auto* mh = obj.get("max_height")) t.max_height = parse_length_prop(*mh);
        if (const auto* wr = obj.get("wrap")) {
            if (auto v = kTextWrapModeSpec.decode(*wr, diags, "E222", "wrap mode")) t.wrap = *v;
        }
        if (const auto* lh = obj.get("line_height")) t.line_height = parse_number_prop(*lh);
        if (const auto* ls = obj.get("letter_spacing")) t.letter_spacing = parse_number_prop(*ls);
        if (const auto* it = obj.get("italic")) t.italic = parse_italic_prop(*it);
        if (const auto* pth = obj.get("path")) t.path = parse_string_prop(*pth);
        if (const auto* so = obj.get("start_offset")) t.start_offset = parse_length_prop(*so);
        if (const auto* sd = obj.get("side")) {
            if (auto v = kTextPathSideSpec.decode(*sd, diags, "E222", "text path side")) {
                t.side = *v;
            }
        }
        if (const auto* po = obj.get("path_overflow")) {
            if (auto v = kTextPathOverflowSpec.decode(*po, diags, "E222", "path_overflow")) {
                t.path_overflow = *v;
            }
        }
        if (const auto* tb = obj.get("text_baseline")) {
            if (auto v = kTextBaselineSpec.decode(*tb, diags, "E222", "text_baseline")) {
                t.text_baseline = *v;
            }
        }
        if (const auto* bo = obj.get("baseline_offset")) t.baseline_offset = parse_length_prop(*bo);
        if (const auto* tbx = obj.get("text_box")) {
            if (auto v = kTextBoxModeSpec.decode(*tbx, diags, "E222", "text_box")) t.text_box = *v;
        }
        node.payload = std::move(t);
    } else if (type == "image") {
        const auto* src = obj.get("src");
        if (!src) {
            diags.add_error("E211", "image node requires 'src'", obj.span);
            return std::nullopt;
        }
        ir::ImageIR img;
        img.src = parse_string_prop(*src);
        if (const auto* w = obj.get("width")) img.width = parse_length_prop(*w);
        if (const auto* h = obj.get("height")) img.height = parse_length_prop(*h);
        if (const auto* fit = obj.get("fit")) {
            if (auto v = kImageFitSpec.decode(*fit, diags, "E221", "image fit")) img.fit = *v;
        }
        if (const auto* al = obj.get("align")) {
            parse_image_align(*al, img.align_x, img.align_y, diags);
        }
        if (const auto* flt = obj.get("filter")) {
            if (auto v = kImageFilterSpec.decode(*flt, diags, "E221", "image filter")) {
                img.filter = *v;
            }
        }
        node.payload = std::move(img);
    } else if (type == "group") {
        ir::GroupIR g;
        if (const auto* w = obj.get("width")) g.width = parse_length_prop(*w);
        if (const auto* h = obj.get("height")) g.height = parse_length_prop(*h);
        if (const auto* rx = obj.get("rx")) g.rx = parse_length_prop(*rx);
        if (const auto* ry = obj.get("ry")) g.ry = parse_length_prop(*ry);
        if (const auto* clip = obj.get("clip"); clip && clip->is_bool()) g.clip = clip->as_bool();
        if (const auto* children = obj.get("nodes")) {
            g.children = parse_node_list(*children, ctx, diags);
        }
        node.payload = std::move(g);
    } else if (type == "use") {
        const auto* ref = obj.get("ref");
        if (!ref || !ref->is_string()) {
            diags.add_error("E211", "use node requires string field 'ref'", obj.span);
            return std::nullopt;
        }
        ir::UseIR u;
        u.ref = ref->as_string();
        u.ref_span = ref->span;
        if (const auto* with = obj.get("with")) u.with = parse_with_bindings(*with, diags);
        if (const auto* slots = obj.get("slots")) u.slots = parse_slot_bindings(*slots, ctx, diags);
        node.payload = std::move(u);
    } else if (type == "slot") {
        const auto* name = obj.get("name");
        if (!name || !name->is_string()) {
            diags.add_error("E211", "slot node requires string field 'name'", obj.span);
            return std::nullopt;
        }
        ir::SlotIR s;
        s.name = name->as_string();
        if (const auto* fb = obj.get("nodes")) s.fallback = parse_node_list(*fb, ctx, diags);
        node.payload = std::move(s);
    } else if (type == "pattern") {
        ir::PatternIR pat;
        pat.span = obj.span;
        const auto* mode_node = obj.get("mode");
        if (!mode_node || !mode_node->is_string()) {
            diags.add_error(
                "E222",
                "pattern node requires 'mode' ('linear', 'polar', 'grid', 'path', or 'items')",
                obj.span);
            return std::nullopt;
        }
        if (auto pm = kPatternModeSpec.decode(*mode_node, diags, "E222", "pattern mode")) {
            pat.mode = *pm;
        } else {
            return std::nullopt;
        }
        const std::string& m = mode_node->as_string();

        if (const auto* cnt = obj.get("count")) pat.count = parse_number_prop(*cnt);
        if (const auto* st = obj.get("step")) {
            if (pat.mode == ir::PatternMode::Path) {
                if (st->is_array()) {
                    diags.add_error("E222",
                                    "path pattern 'step' must be a scalar Length, not [dx, dy]",
                                    st->span);
                } else {
                    pat.path_step = parse_length_prop(*st);
                }
            } else {
                parse_vec2_length(*st, "step", pat.step_x, pat.step_y, diags);
            }
        }
        if (const auto* offs = obj.get("offsets")) {
            if (!offs->is_array() || offs->as_array().empty()) {
                diags.add_error("E222", "pattern 'offsets' must be a non-empty array of lengths",
                                offs->span);
            } else {
                pat.offsets.reserve(offs->as_array().size());
                for (const auto& el : offs->as_array()) pat.offsets.push_back(parse_length_prop(el));
            }
        }
        if (const auto* se = obj.get("spacing_ease")) {
            if (!se->is_string()) {
                diags.add_error("E222",
                                "pattern 'spacing_ease' must be an easing string (linear, ease-in, "
                                "ease-out, ease-in-out, step, or cubic(x1,y1,x2,y2))",
                                se->span);
            } else if (auto parsed_ease = parse_easing_spec(se->as_string())) {
                pat.spacing_ease = *parsed_ease;
            } else {
                diags.add_error("E222",
                                "invalid pattern 'spacing_ease' '" + se->as_string() +
                                    "' (expected linear, ease-in, ease-out, ease-in-out, step, or "
                                    "cubic(x1,y1,x2,y2))",
                                se->span);
            }
        }
        if (const auto* rad = obj.get("radius")) pat.radius = parse_length_prop(*rad);
        if (const auto* sa = obj.get("start_angle")) pat.start_angle = parse_angle_prop(*sa);
        if (const auto* sw = obj.get("sweep")) pat.sweep = parse_angle_prop(*sw);
        if (const auto* rw = obj.get("rows")) pat.rows = parse_number_prop(*rw);
        if (const auto* cl = obj.get("cols")) pat.cols = parse_number_prop(*cl);
        if (const auto* pth = obj.get("path")) pat.path = parse_string_prop(*pth);
        if (const auto* so = obj.get("start_offset")) pat.start_offset = parse_length_prop(*so);
        if (const auto* eo = obj.get("end_offset")) pat.end_offset = parse_length_prop(*eo);
        if (const auto* jx = obj.get("jitter_x")) pat.jitter_x = parse_length_prop(*jx);
        if (const auto* jy = obj.get("jitter_y")) pat.jitter_y = parse_length_prop(*jy);
        if (const auto* jr = obj.get("jitter_rotate")) pat.jitter_rotate = parse_angle_prop(*jr);
        if (const auto* js = obj.get("jitter_scale")) pat.jitter_scale = parse_number_prop(*js);
        if (const auto* sd = obj.get("seed")) pat.seed = parse_number_prop(*sd);
        if (const auto* ar = obj.get("align_rotation")) {
            if (ar->is_bool()) pat.align_rotation = ar->as_bool();
            else diags.add_error("E222", "pattern 'align_rotation' must be a boolean", ar->span);
        }
        if (const auto* ao = obj.get("align_origin")) {
            if (ao->is_bool()) pat.align_origin = ao->as_bool();
            else diags.add_error("E222", "pattern 'align_origin' must be a boolean", ao->span);
        }
        if (const auto* anc = obj.get("anchor")) {
            if (!anc->is_string() || anc->as_string().empty()) {
                diags.add_error("E222", "pattern 'anchor' must be a non-empty anchor name",
                                anc->span);
            } else {
                const std::string& aname = anc->as_string();
                bool valid_name = true;
                for (char ch : aname) {
                    const unsigned char c = static_cast<unsigned char>(ch);
                    if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                          (c >= '0' && c <= '9') || c == '_' || c == '-')) {
                        valid_name = false;
                        break;
                    }
                }
                if (!valid_name) {
                    diags.add_error("E222",
                                    "invalid pattern 'anchor' name '" + aname +
                                        "' (expected [A-Za-z0-9_-]+)",
                                    anc->span);
                } else {
                    pat.anchor = aname;
                    pat.anchor_span = anc->span;
                }
            }
        }
        if (pat.align_origin && pat.anchor.has_value()) {
            diags.add_error("E222",
                            "pattern cannot specify both 'align_origin: true' and 'anchor'; use one",
                            pat.anchor_span);
        }

        if (const auto* items = obj.get("items")) {
            if (!items->is_array()) {
                diags.add_error("E222", "pattern 'items' must be a table/array", items->span);
            } else {
                for (const auto& row : items->as_array()) {
                    if (!row.is_object()) {
                        diags.add_error("E222", "pattern item row must be an object", row.span);
                        continue;
                    }
                    ir::PatternItemRowIR prow;
                    prow.span = row.span;
                    for (const auto& f : row.as_object()) {
                        prow.columns.push_back(ir::ParamBindingIR{
                            f.key, ir::RawExpr{node_to_raw_text(f.value), f.value.span}, f.key_span});
                    }
                    pat.items.push_back(std::move(prow));
                }
            }
        }
        if (const auto* skip = obj.get("skip")) {
            if (!skip->is_array()) {
                diags.add_error("E222", "pattern 'skip' must be an array of indices", skip->span);
            } else {
                for (const auto& el : skip->as_array()) {
                    if (!el.is_int() || el.as_int() < 0) {
                        diags.add_error("E222", "pattern 'skip' entries must be integers >= 0",
                                        el.span);
                    } else {
                        pat.skip.push_back(static_cast<size_t>(el.as_int()));
                    }
                }
            }
        }
        if (const auto* ovs = obj.get("overrides")) {
            if (!ovs->is_object()) {
                diags.add_error("E222", "pattern 'overrides' must be an object keyed by index",
                                ovs->span);
            } else {
                for (const auto& f : ovs->as_object()) {
                    size_t idx_val = 0;
                    bool valid_idx = !f.key.empty();
                    for (char ch : f.key) {
                        if (ch < '0' || ch > '9') {
                            valid_idx = false;
                            break;
                        }
                        idx_val = idx_val * 10u + static_cast<size_t>(ch - '0');
                    }
                    if (!valid_idx) {
                        diags.add_error("E222",
                                        "pattern override key '" + f.key +
                                            "' must be a non-negative integer index",
                                        f.key_span);
                        continue;
                    }
                    if (!f.value.is_object()) {
                        diags.add_error("E222", "pattern override entry must be an object",
                                        f.value.span);
                        continue;
                    }
                    ir::PatternOverrideIR ov;
                    ov.index = idx_val;
                    ov.span = f.value.span;
                    pattern_override_codec().decode(f.value, ov, ctx, diags);
                    pat.overrides.push_back(std::move(ov));
                }
            }
        }

        const bool has_count_key = (obj.get("count") != nullptr);
        const bool has_step_key = (obj.get("step") != nullptr);
        const bool has_offsets_key = (obj.get("offsets") != nullptr);
        const bool has_items_key = (obj.get("items") != nullptr);
        if (pat.mode == ir::PatternMode::Linear && (!pat.count || !pat.step_x)) {
            diags.add_error("E222", "linear pattern requires 'count' and 'step'", obj.span);
        } else if (pat.mode == ir::PatternMode::Polar) {
            if (!pat.radius) diags.add_error("E222", "polar pattern requires 'radius'", obj.span);
            if (has_count_key && has_items_key) {
                diags.add_error("E222",
                                "polar pattern cannot specify both 'count' and 'items'; use one",
                                obj.span);
            } else if (!has_count_key && !has_items_key) {
                diags.add_error("E222", "polar pattern requires either 'count' or 'items'",
                                obj.span);
            } else if (has_items_key && pat.items.empty()) {
                diags.add_error("E222", "polar pattern 'items' must be non-empty",
                                obj.get("items")->span);
            }
        } else if (pat.mode == ir::PatternMode::Grid && (!pat.rows || !pat.cols || !pat.step_x)) {
            diags.add_error("E222", "grid pattern requires 'rows', 'cols', and 'step'", obj.span);
        } else if (pat.mode == ir::PatternMode::Path) {
            if (!pat.path) diags.add_error("E222", "path pattern requires 'path'", obj.span);
            const int placement_modes =
                (has_count_key ? 1 : 0) + (has_step_key ? 1 : 0) + (has_offsets_key ? 1 : 0);
            if (placement_modes != 1) {
                diags.add_error(
                    "E222", "path pattern requires exactly one of 'count', 'step', or 'offsets'",
                    obj.span);
            }
            if (has_offsets_key) {
                if (const auto* f = obj.get("start_offset")) {
                    diags.add_error("E222",
                                    "path pattern 'start_offset' cannot be combined with 'offsets'",
                                    f->span);
                }
                if (const auto* f = obj.get("end_offset")) {
                    diags.add_error("E222",
                                    "path pattern 'end_offset' cannot be combined with 'offsets'",
                                    f->span);
                }
                if (const auto* f = obj.get("spacing_ease")) {
                    diags.add_error("E222",
                                    "path pattern 'spacing_ease' cannot be combined with 'offsets'",
                                    f->span);
                }
            }
        } else if (pat.mode == ir::PatternMode::Items) {
            if (pat.items.empty()) {
                diags.add_error("E222", "items pattern requires a non-empty 'items' table",
                                obj.span);
            }
            if (pat.path.has_value()) {
                for (size_t ri = 0; ri < pat.items.size(); ++ri) {
                    bool has_t = false;
                    bool has_off = false;
                    for (const auto& col : pat.items[ri].columns) {
                        if (col.name == "t") has_t = true;
                        else if (col.name == "offset") has_off = true;
                    }
                    if (has_t && has_off) {
                        diags.add_error("E222",
                                        "items+path row " + std::to_string(ri) +
                                            " cannot specify both 't' and 'offset' columns",
                                        pat.items[ri].span);
                    } else if (!has_t && !has_off) {
                        diags.add_error("E222",
                                        "items+path row " + std::to_string(ri) +
                                            " requires either a 't' or 'offset' column",
                                        pat.items[ri].span);
                    }
                }
            }
        }

        auto check_mode_field = [&](std::string_view field_name, bool allowed) {
            if (allowed) return;
            if (const auto* f = obj.get(field_name)) {
                diags.add_error("E222",
                                "field '" + std::string(field_name) + "' is not valid for '" + m +
                                    "' pattern",
                                f->span);
            }
        };
        check_mode_field("count", pat.mode == ir::PatternMode::Linear ||
                                      pat.mode == ir::PatternMode::Polar ||
                                      pat.mode == ir::PatternMode::Path);
        check_mode_field("step", pat.mode == ir::PatternMode::Linear ||
                                     pat.mode == ir::PatternMode::Grid ||
                                     pat.mode == ir::PatternMode::Path);
        check_mode_field("offsets", pat.mode == ir::PatternMode::Path);
        check_mode_field("spacing_ease", pat.mode == ir::PatternMode::Path);
        check_mode_field("radius", pat.mode == ir::PatternMode::Polar);
        check_mode_field("start_angle", pat.mode == ir::PatternMode::Polar);
        check_mode_field("sweep", pat.mode == ir::PatternMode::Polar);
        check_mode_field("rows", pat.mode == ir::PatternMode::Grid);
        check_mode_field("cols", pat.mode == ir::PatternMode::Grid);
        check_mode_field("path", pat.mode == ir::PatternMode::Path ||
                                     pat.mode == ir::PatternMode::Items);
        check_mode_field("start_offset",
                         pat.mode == ir::PatternMode::Path ||
                             (pat.mode == ir::PatternMode::Items && pat.path.has_value()));
        check_mode_field("end_offset",
                         pat.mode == ir::PatternMode::Path ||
                             (pat.mode == ir::PatternMode::Items && pat.path.has_value()));
        check_mode_field("align_rotation",
                         pat.mode == ir::PatternMode::Polar || pat.mode == ir::PatternMode::Path ||
                             (pat.mode == ir::PatternMode::Items && pat.path.has_value()));
        check_mode_field("items", pat.mode == ir::PatternMode::Items ||
                                      pat.mode == ir::PatternMode::Polar);

        const auto* proto = obj.get("node");
        if (!proto || !proto->is_object()) {
            diags.add_error("E211", "pattern node requires prototype object 'node'", obj.span);
            return std::nullopt;
        }
        std::unordered_map<std::string, SourceSpan> proto_seen_ids;
        DecodeContext proto_ctx;
        proto_ctx.seen_ids = &proto_seen_ids;
        if (auto parsed_proto = parse_node(*proto, proto_ctx, diags)) {
            pat.template_node = std::make_shared<ir::NodeIR>(std::move(*parsed_proto));
        } else {
            return std::nullopt;
        }
        for (const auto& ov : pat.overrides) {
            if (ov.ref.has_value() &&
                !std::holds_alternative<ir::UseIR>(pat.template_node->payload)) {
                diags.add_error(
                    "E222",
                    "pattern override 'ref' is only valid when prototype node has 'type: use'",
                    ov.ref_span);
            }
        }
        node.payload = std::move(pat);
    } else if (type == "polymesh") {
        ir::PolyMeshIR pm;
        pm.span = obj.span;
        const auto* verts = obj.get("vertices");
        const auto* faces = obj.get("faces");
        if (!verts || !verts->is_array() || verts->as_array().empty()) {
            diags.add_error("E222", "polymesh requires a non-empty 'vertices' table",
                            verts ? verts->span : obj.span);
            return std::nullopt;
        }
        if (!faces || !faces->is_array() || faces->as_array().empty()) {
            diags.add_error("E222", "polymesh requires a non-empty 'faces' table",
                            faces ? faces->span : obj.span);
            return std::nullopt;
        }
        std::unordered_map<std::string, SourceSpan> seen_verts;
        for (const auto& vrow : verts->as_array()) {
            toon::validate_object_keys(vrow, polymesh_vertex_row_codec().schema(), diags,
                                       suggest_schema_key_hint);
            const auto* vid = vrow.get("id");
            const auto* vx = vrow.get("x");
            const auto* vy = vrow.get("y");
            if (!vid || !vx || !vy) {
                diags.add_error("E222", "polymesh vertex row requires 'id', 'x', and 'y'",
                                vrow.span);
                continue;
            }
            const std::string id_str = node_to_raw_text(*vid);
            if (auto it = seen_verts.find(id_str); it != seen_verts.end()) {
                diags.add_error("E222", "duplicate polymesh vertex id '" + id_str + "'", vid->span,
                                {DiagnosticNote{"first defined here", it->second}});
                continue;
            }
            seen_verts.emplace(id_str, vid->span);
            pm.vertices.push_back(ir::PolyMeshVertexIR{id_str, parse_length_prop(*vx),
                                                       parse_length_prop(*vy), vrow.span});
        }
        for (const auto& frow : faces->as_array()) {
            DecodeContext fctx;
            ir::PolyMeshFaceIR face;
            face.span = frow.span;
            const auto* fverts = frow.get("vertices");
            if (!fverts || !fverts->is_string()) {
                toon::validate_object_keys(frow, polymesh_face_row_codec().schema(), diags,
                                           suggest_schema_key_hint);
                diags.add_error("E222", "polymesh face row requires 'vertices' string", frow.span);
                continue;
            }
            const std::string& vlist = fverts->as_string();
            size_t p = 0;
            while (p < vlist.size()) {
                while (p < vlist.size() && (vlist[p] == ' ' || vlist[p] == '\t')) ++p;
                size_t start = p;
                while (p < vlist.size() && vlist[p] != ' ' && vlist[p] != '\t') ++p;
                if (p > start) {
                    std::string vname = vlist.substr(start, p - start);
                    if (seen_verts.count(vname) == 0) {
                        std::string msg = "unknown vertex '" + vname + "' referenced in face";
                        if (vname.find(',') != std::string::npos) {
                            msg += " (hint: separate vertex IDs with spaces, e.g. \"v1 v2 v3\")";
                        }
                        diags.add_error("E222", std::move(msg), fverts->span);
                    }
                    face.vertex_ids.push_back(std::move(vname));
                }
            }
            if (face.vertex_ids.size() < 3) {
                diags.add_error("E222", "polymesh face requires at least 3 vertices", fverts->span);
                continue;
            }
            polymesh_face_row_codec().decode(frow, face, fctx, diags,
                                             /*ignore_null_optional=*/true,
                                             /*check_required=*/false);
            const auto* nested_st = frow.get("stroke");
            if (nested_st && nested_st->is_null()) nested_st = nullptr;
            if (nested_st && fctx.has_flat_stroke) {
                diags.add_error(
                    "E203",
                    "cannot mix nested 'stroke' object with flat 'stroke.*' fields on polymesh "
                    "face",
                    frow.span);
            } else if (nested_st) {
                face.stroke = parse_stroke(*nested_st, diags);
            }
            pm.faces.push_back(std::move(face));
        }
        node.payload = std::move(pm);
    } else {
        diags.add_error("E210", "unknown node type '" + type + "'", type_node->span);
        return std::nullopt;
    }

    return node;
}

} // namespace codlustrator::schema

namespace codlustrator::schema {

std::optional<ir::TimelineIR> parse_timeline(const toon::DocNode& tl_node, Diagnostics& diags) {
    if (!tl_node.is_object()) {
        diags.add_error("E217", "'timeline' must be an object", tl_node.span);
        return std::nullopt;
    }
    toon::validate_object_keys(tl_node, timeline_codec().schema(), diags, suggest_schema_key_hint);

    ir::TimelineIR tl;
    tl.span = tl_node.span;

    const auto* dur = tl_node.get("duration");
    if (!dur) {
        diags.add_error("E217", "'timeline' requires 'duration' (e.g. 2.5s)", tl_node.span);
        return std::nullopt;
    }
    const auto dur_sec = parse_time_seconds(node_to_raw_text(*dur));
    if (!dur_sec.has_value() || *dur_sec <= 0.0) {
        diags.add_error("E217", "timeline 'duration' must be a positive time value (e.g. 2.0s)",
                        dur->span);
        return std::nullopt;
    }
    tl.duration_sec = *dur_sec;

    if (const auto* lp = tl_node.get("loop")) {
        if (lp->is_bool()) tl.loop = lp->as_bool();
        else diags.add_error("E217", "timeline 'loop' must be a boolean", lp->span);
    }

    if (const auto* tracks = tl_node.get("tracks")) {
        if (!tracks->is_array()) {
            diags.add_error("E217", "timeline 'tracks' must be a list", tracks->span);
            return tl;
        }
        std::unordered_map<std::string, SourceSpan> seen_targets;
        for (const auto& tnode : tracks->as_array()) {
            if (!tnode.is_object()) {
                diags.add_error("E217", "timeline track entry must be an object", tnode.span);
                continue;
            }
            toon::validate_object_keys(tnode, track_codec().schema(), diags,
                                       suggest_schema_key_hint);
            const auto* target = tnode.get("target");
            if (!target || !target->is_string()) {
                diags.add_error("E217", "timeline track requires 'target: <node_id>.<prop>'",
                                tnode.span);
                continue;
            }
            const std::string& tstr = target->as_string();
            size_t split_dot = std::string::npos;
            for (size_t pos = tstr.find('.'); pos != std::string::npos;
                 pos = tstr.find('.', pos + 1)) {
                if (pos == 0 || pos + 1 >= tstr.size()) continue;
                if (is_known_animatable_property(std::string_view(tstr).substr(pos + 1))) {
                    split_dot = pos;
                    break;
                }
            }
            if (split_dot == std::string::npos) {
                const size_t first_dot = tstr.find('.');
                if (first_dot == std::string::npos || first_dot == 0 ||
                    first_dot + 1 >= tstr.size()) {
                    diags.add_error("E217",
                                    "invalid track target '" + tstr +
                                        "' (expected '<node_id>.<property>')",
                                    target->span);
                } else {
                    diags.add_error("E217",
                                    "unsupported animated property '" + tstr.substr(first_dot + 1) +
                                        "'",
                                    target->span);
                }
                continue;
            }
            ir::TrackIR track;
            track.target_node_id = tstr.substr(0, split_dot);
            track.property_name = tstr.substr(split_dot + 1);
            track.span = tnode.span;

            const std::string target_key = track.target_node_id + "." + track.property_name;
            if (auto it = seen_targets.find(target_key); it != seen_targets.end()) {
                diags.add_error("E217", "duplicate timeline track target '" + target_key + "'",
                                target->span, {DiagnosticNote{"first defined here", it->second}});
                continue;
            }
            seen_targets.emplace(target_key, target->span);

            const auto* kfs = tnode.get("keyframes");
            if (!kfs || !kfs->is_array() || kfs->as_array().empty()) {
                diags.add_error("E217", "timeline track requires non-empty 'keyframes'",
                                tnode.span);
                continue;
            }

            double prev_t = -1.0;
            for (const auto& row : kfs->as_array()) {
                toon::validate_object_keys(row, keyframe_codec().schema(), diags,
                                           suggest_schema_key_hint);
                const auto* kt = row.get("time");
                const auto* kv = row.get("value");
                if (!kt || !kv) {
                    diags.add_error("E217", "keyframe row requires 'time' and 'value'", row.span);
                    continue;
                }
                const auto tsec = parse_time_seconds(node_to_raw_text(*kt));
                if (!tsec.has_value() || *tsec < 0.0) {
                    diags.add_error("E217",
                                    "invalid keyframe time '" + node_to_raw_text(*kt) + "'",
                                    kt->span);
                    continue;
                }
                if (*tsec < prev_t) {
                    diags.add_error("E217", "keyframe times must be monotonically non-decreasing",
                                    kt->span);
                    continue;
                }
                prev_t = *tsec;

                ir::EasingIR ease;
                if (const auto* ke = row.get("ease")) {
                    auto parsed_ease = parse_easing_spec(node_to_raw_text(*ke));
                    if (!parsed_ease.has_value()) {
                        diags.add_error("E217", "invalid easing '" + node_to_raw_text(*ke) + "'",
                                        ke->span);
                        continue;
                    }
                    ease = *parsed_ease;
                }

                track.keyframes.push_back(ir::KeyframeIR{
                    *tsec, ir::RawExpr{node_to_raw_text(*kv), kv->span}, ease, row.span});
            }

            if (!track.keyframes.empty()) tl.tracks.push_back(std::move(track));
        }
    }
    return tl;
}

} // namespace codlustrator::schema
