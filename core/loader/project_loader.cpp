#include "loader/project_loader.h"

#include "eval/path_utils.h"
#include "ir/brush_catalog.h"
#include "ir/schema_registry.h"
#include "toon/parser.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace codlustrator::loader {

namespace fs = std::filesystem;

namespace {

std::string node_to_raw_text(const toon::DocNode& node) {
    if (node.is_string()) {
        return node.as_string();
    }
    if (node.is_int()) {
        return std::to_string(node.as_int());
    }
    if (node.is_double()) {
        return std::to_string(node.as_number());
    }
    if (node.is_bool()) {
        return node.as_bool() ? "true" : "false";
    }
    return {};
}

ir::LengthProp parse_length_prop(const toon::DocNode& node) {
    if (node.is_number()) {
        return ir::LengthProp::literal(node.as_number(), node.span);
    }
    return ir::LengthProp::expr(node_to_raw_text(node), node.span);
}

ir::NumberProp parse_number_prop(const toon::DocNode& node) {
    if (node.is_number()) {
        return ir::NumberProp::literal(node.as_number(), node.span);
    }
    return ir::NumberProp::expr(node_to_raw_text(node), node.span);
}

ir::AngleProp parse_angle_prop(const toon::DocNode& node) {
    if (node.is_number()) {
        return ir::AngleProp::literal(node.as_number(), node.span);
    }
    return ir::AngleProp::expr(node_to_raw_text(node), node.span);
}

ir::ColorProp parse_color_prop(const toon::DocNode& node) {
    std::string text = node_to_raw_text(node);
    if (!text.empty() && text[0] == '#') {
        return ir::ColorProp::literal(std::move(text), node.span);
    }
    return ir::ColorProp::expr(std::move(text), node.span);
}

bool is_direct_var_ref(std::string_view sv) noexcept {
    if (sv.size() < 2 || sv[0] != '$') return false;
    const unsigned char c1 = static_cast<unsigned char>(sv[1]);
    if (!((c1 >= 'A' && c1 <= 'Z') || (c1 >= 'a' && c1 <= 'z') || c1 == '_')) {
        return false;
    }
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
    if (node.is_bool()) {
        return ir::BoolProp::literal(node.as_bool(), node.span);
    }
    return ir::BoolProp::expr(node_to_raw_text(node), node.span);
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
    if (end != tmp.c_str() + tmp.size() || !std::isfinite(val)) {
        return std::nullopt;
    }
    return val * scale;
}

bool is_animatable_property(std::string_view prop) noexcept {
    return ir::is_known_animatable_property(prop);
}

std::optional<ir::EasingIR> parse_easing_spec(std::string_view sv) {
    while (!sv.empty() && sv.front() == ' ') sv.remove_prefix(1);
    while (!sv.empty() && sv.back() == ' ') sv.remove_suffix(1);
    if (sv.empty() || sv == "linear") {
        return ir::EasingIR{ir::EaseKind::Linear, 0.0, 0.0, 1.0, 1.0};
    }
    if (sv == "ease-in") {
        return ir::EasingIR{ir::EaseKind::EaseIn, 0.42, 0.0, 1.0, 1.0};
    }
    if (sv == "ease-out") {
        return ir::EasingIR{ir::EaseKind::EaseOut, 0.0, 0.0, 0.58, 1.0};
    }
    if (sv == "ease-in-out") {
        return ir::EasingIR{ir::EaseKind::EaseInOut, 0.42, 0.0, 0.58, 1.0};
    }
    if (sv == "step") {
        return ir::EasingIR{ir::EaseKind::Step, 0.0, 0.0, 1.0, 1.0};
    }
    if (sv.starts_with("cubic(") && sv.ends_with(")")) {
        std::string_view inner = sv.substr(6, sv.size() - 7);
        double vals[4] = {};
        size_t pos = 0;
        for (int k = 0; k < 4; ++k) {
            size_t comma = inner.find(',', pos);
            if (k < 3 && comma == std::string_view::npos) return std::nullopt;
            if (k == 3 && comma != std::string_view::npos) return std::nullopt;
            std::string_view part =
                (comma == std::string_view::npos) ? inner.substr(pos) : inner.substr(pos, comma - pos);
            while (!part.empty() && part.front() == ' ') part.remove_prefix(1);
            while (!part.empty() && part.back() == ' ') part.remove_suffix(1);
            if (part.empty()) return std::nullopt;
            std::string tmp(part);
            char* end = nullptr;
            vals[k] = std::strtod(tmp.c_str(), &end);
            if (end != tmp.c_str() + tmp.size() || !std::isfinite(vals[k])) return std::nullopt;
            if (comma != std::string_view::npos) pos = comma + 1;
        }
        if (vals[0] < 0.0 || vals[0] > 1.0 || vals[2] < 0.0 || vals[2] > 1.0) {
            return std::nullopt;
        }
        return ir::EasingIR{ir::EaseKind::CubicBezier, vals[0], vals[1], vals[2], vals[3]};
    }
    return std::nullopt;
}

std::optional<ir::ParamType> parse_param_type(std::string_view sv) noexcept {
    if (sv == "Length") {
        return ir::ParamType::Length;
    }
    if (sv == "Number") {
        return ir::ParamType::Number;
    }
    if (sv == "String") {
        return ir::ParamType::String;
    }
    if (sv == "Color") {
        return ir::ParamType::Color;
    }
    if (sv == "Bool") {
        return ir::ParamType::Bool;
    }
    if (sv == "Palette") {
        return ir::ParamType::Palette;
    }
    if (sv == "Font") {
        return ir::ParamType::Font;
    }
    if (sv == "Style") {
        return ir::ParamType::Style;
    }
    if (sv == "Brush") {
        return ir::ParamType::Brush;
    }
    return std::nullopt;
}

std::vector<fs::path> collect_toon_files(const fs::path& dir, bool recursive) {
    std::vector<fs::path> files;
    std::error_code ec;
    if (!fs::exists(dir, ec) || !fs::is_directory(dir, ec)) {
        return files;
    }
    if (recursive) {
        for (const auto& entry : fs::recursive_directory_iterator(dir, ec)) {
            if (!ec && entry.is_regular_file() && entry.path().extension() == ".toon") {
                files.push_back(entry.path());
            }
        }
    } else {
        for (const auto& entry : fs::directory_iterator(dir, ec)) {
            if (!ec && entry.is_regular_file() && entry.path().extension() == ".toon") {
                files.push_back(entry.path());
            }
        }
    }
    std::sort(files.begin(), files.end());
    return files;
}

class ProjectLoader {
public:
    explicit ProjectLoader(fs::path root_dir) : root_dir_(std::move(root_dir)) {}

    Result<ir::ProjectIR> load() {
        ir::ProjectIR project;
        project.root_dir = root_dir_;

        const fs::path manifest_path = root_dir_ / "project.toon";
        std::error_code ec;
        if (!fs::exists(manifest_path, ec)) {
            diags_.add_error("E200", "missing project manifest 'project.toon'",
                             SourceSpan{manifest_path.string(), 0, 0, 0});
            return Result<ir::ProjectIR>::err(std::move(diags_));
        }

        auto manifest_doc = toon::parse_file(manifest_path);
        diags_.append(manifest_doc.take_diagnostics());
        if (!manifest_doc.has_value()) {
            return Result<ir::ProjectIR>::err(std::move(diags_));
        }

        project.manifest = load_manifest(manifest_doc.value());

        load_palettes(root_dir_ / project.manifest.paths.palettes, project);
        load_styles(root_dir_ / project.manifest.paths.styles, project);
        load_brushes(root_dir_ / project.manifest.paths.brushes, project);
        load_fonts(root_dir_ / project.manifest.paths.fonts, project);
        load_graphics(root_dir_ / project.manifest.paths.art, project);

        if (diags_.has_errors()) {
            return Result<ir::ProjectIR>::err(std::move(diags_));
        }
        return Result<ir::ProjectIR>::ok(std::move(project), std::move(diags_));
    }

private:
    ir::ManifestIR load_manifest(const toon::DocNode& root) {
        ir::ManifestIR manifest;
        manifest.span = root.span;

        if (!root.is_object()) {
            diags_.add_error("E201", "project manifest must be a key-value object", root.span);
            return manifest;
        }
        ir::validate_object_keys(root, ir::manifest_schema(), diags_);

        if (const auto* name = root.get("name"); name && name->is_string()) {
            manifest.name = name->as_string();
        } else {
            diags_.add_error("E201", "project manifest requires string field 'name'", root.span);
        }

        if (const auto* ver = root.get("version"); ver) {
            manifest.version = node_to_raw_text(*ver);
        }

        if (const auto* paths = root.get("paths")) {
            if (!paths->is_object()) {
                diags_.add_error("E201", "'paths' in project.toon must be an object", paths->span);
            } else {
                ir::validate_object_keys(*paths, ir::manifest_paths_schema(), diags_);
                if (const auto* v = paths->get("art"); v && v->is_string()) {
                    manifest.paths.art = v->as_string();
                }
                if (const auto* v = paths->get("palettes"); v && v->is_string()) {
                    manifest.paths.palettes = v->as_string();
                }
                if (const auto* v = paths->get("styles"); v && v->is_string()) {
                    manifest.paths.styles = v->as_string();
                }
                if (const auto* v = paths->get("brushes"); v && v->is_string()) {
                    manifest.paths.brushes = v->as_string();
                }
                if (const auto* v = paths->get("fonts"); v && v->is_string()) {
                    manifest.paths.fonts = v->as_string();
                }
                if (const auto* v = paths->get("assets"); v && v->is_string()) {
                    manifest.paths.assets = v->as_string();
                }
                if (const auto* v = paths->get("renders"); v && v->is_string()) {
                    manifest.paths.renders = v->as_string();
                }
            }
        }

        if (const auto* defaults = root.get("defaults")) {
            if (!defaults->is_object()) {
                diags_.add_error("E201", "'defaults' in project.toon must be an object",
                                 defaults->span);
            } else {
                ir::validate_object_keys(*defaults, ir::manifest_defaults_schema(), diags_);
                if (const auto* dpi = defaults->get("dpi")) {
                    if (!dpi->is_number() || dpi->as_number() <= 0.0) {
                        diags_.add_error("E201", "'defaults.dpi' must be a positive number",
                                         dpi->span);
                    } else {
                        manifest.defaults.dpi = dpi->as_number();
                    }
                }
                if (const auto* pal = defaults->get("palette"); pal && pal->is_string()) {
                    manifest.defaults.palette = pal->as_string();
                }
            }
        }

        if (const auto* deps = root.get("deps")) {
            if (!deps->is_object()) {
                diags_.add_error("E201", "'deps' in project.toon must be an object", deps->span);
            } else {
                for (const auto& f : deps->as_object()) {
                    manifest.deps.push_back(
                        ir::NamedEntry{f.key, node_to_raw_text(f.value), f.key_span});
                }
            }
        }

        if (const auto* entries = root.get("entries")) {
            if (!entries->is_object()) {
                diags_.add_error("E201", "'entries' in project.toon must be an object",
                                 entries->span);
            } else {
                for (const auto& f : entries->as_object()) {
                    manifest.entries.push_back(
                        ir::NamedEntry{f.key, node_to_raw_text(f.value), f.key_span});
                }
            }
        }

        return manifest;
    }

    ir::ImageFit parse_image_fit(const toon::DocNode* node, ir::ImageFit def) {
        if (!node) return def;
        if (!node->is_string()) {
            diags_.add_error("E221", "image 'fit' must be 'contain', 'cover', or 'stretch'",
                             node->span);
            return def;
        }
        const std::string& s = node->as_string();
        if (s == "contain") return ir::ImageFit::Contain;
        if (s == "cover") return ir::ImageFit::Cover;
        if (s == "stretch") return ir::ImageFit::Stretch;
        diags_.add_error("E221",
                         "unknown image fit '" + s + "' (expected 'contain', 'cover', or 'stretch')",
                         node->span);
        return def;
    }

    ir::ImageFilter parse_image_filter(const toon::DocNode* node) {
        if (!node) return ir::ImageFilter::Bilinear;
        if (!node->is_string()) {
            diags_.add_error("E221", "image 'filter' must be 'bilinear' or 'nearest'", node->span);
            return ir::ImageFilter::Bilinear;
        }
        const std::string& s = node->as_string();
        if (s == "bilinear") return ir::ImageFilter::Bilinear;
        if (s == "nearest") return ir::ImageFilter::Nearest;
        diags_.add_error("E221", "unknown image filter '" + s + "' (expected 'bilinear' or 'nearest')",
                         node->span);
        return ir::ImageFilter::Bilinear;
    }

    void parse_image_align(const toon::DocNode& node, std::optional<ir::LengthProp>& out_x,
                           std::optional<ir::LengthProp>& out_y) {
        if (node.is_array()) {
            parse_vec2_length(node, "align", out_x, out_y);
            return;
        }
        if (!node.is_string()) {
            diags_.add_error("E221", "image 'align' must be an anchor keyword or [x, y] array",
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
            diags_.add_error("E221", "unknown image align keyword '" + s + "'", node.span);
        }
    }

    std::optional<ir::BlendMode> parse_blend_mode(const toon::DocNode& node) {
        if (!node.is_string()) {
            diags_.add_error("E221", "'blend' must be a blend mode string", node.span);
            return std::nullopt;
        }
        const std::string& s = node.as_string();
        if (s == "normal") return ir::BlendMode::Normal;
        if (s == "multiply") return ir::BlendMode::Multiply;
        if (s == "screen") return ir::BlendMode::Screen;
        if (s == "overlay") return ir::BlendMode::Overlay;
        if (s == "darken") return ir::BlendMode::Darken;
        if (s == "lighten") return ir::BlendMode::Lighten;
        if (s == "color-dodge") return ir::BlendMode::ColorDodge;
        if (s == "color-burn") return ir::BlendMode::ColorBurn;
        if (s == "hard-light") return ir::BlendMode::HardLight;
        if (s == "soft-light") return ir::BlendMode::SoftLight;
        if (s == "difference") return ir::BlendMode::Difference;
        if (s == "exclusion") return ir::BlendMode::Exclusion;
        if (s == "hue") return ir::BlendMode::Hue;
        if (s == "saturation") return ir::BlendMode::Saturation;
        if (s == "color") return ir::BlendMode::Color;
        if (s == "luminosity") return ir::BlendMode::Luminosity;
        if (s == "add") return ir::BlendMode::Add;
        diags_.add_error("E221", "unknown blend mode '" + s + "'", node.span);
        return std::nullopt;
    }

    ir::MaskMethod parse_mask_method(const toon::DocNode* node) {
        if (!node) return ir::MaskMethod::Alpha;
        if (!node->is_string()) {
            diags_.add_error("E221", "mask 'method' must be a string", node->span);
            return ir::MaskMethod::Alpha;
        }
        const std::string& s = node->as_string();
        if (s == "alpha") return ir::MaskMethod::Alpha;
        if (s == "inv-alpha") return ir::MaskMethod::InvAlpha;
        if (s == "luma") return ir::MaskMethod::Luma;
        if (s == "inv-luma") return ir::MaskMethod::InvLuma;
        if (s == "add") return ir::MaskMethod::Add;
        if (s == "subtract") return ir::MaskMethod::Subtract;
        if (s == "intersect") return ir::MaskMethod::Intersect;
        if (s == "difference") return ir::MaskMethod::Difference;
        if (s == "lighten") return ir::MaskMethod::Lighten;
        if (s == "darken") return ir::MaskMethod::Darken;
        diags_.add_error("E221", "unknown mask method '" + s + "'", node->span);
        return ir::MaskMethod::Alpha;
    }

    std::vector<ir::EffectIR> parse_effects_list(const toon::DocNode& list_node) {
        std::vector<ir::EffectIR> out;
        if (!list_node.is_array()) {
            diags_.add_error("E221", "'effects' must be a list of effect objects", list_node.span);
            return out;
        }
        for (const auto& item : list_node.as_array()) {
            if (!item.is_object()) {
                diags_.add_error("E221", "effect entry must be an object", item.span);
                continue;
            }
            const auto* tnode = item.get("type");
            if (!tnode || !tnode->is_string()) {
                diags_.add_error("E221", "effect entry requires string field 'type'", item.span);
                continue;
            }
            const std::string& type = tnode->as_string();
            auto parse_shadow_common = [&](auto& eff, const ir::ObjectSchema& schema) {
                ir::validate_object_keys(item, schema, diags_);
                eff.span = item.span;
                if (const auto* c = item.get("color")) eff.color = parse_color_prop(*c);
                if (const auto* op = item.get("opacity")) eff.opacity = parse_number_prop(*op);
                const auto* off = item.get("offset");
                const auto* ang = item.get("angle");
                const auto* dist = item.get("distance");
                if (off && (ang || dist)) {
                    diags_.add_error("E221",
                                     "shadow effect cannot specify both 'offset' and 'angle'/'distance'",
                                     item.span);
                }
                if (off) parse_vec2_length(*off, "offset", eff.offset_x, eff.offset_y);
                if (ang) eff.angle = parse_angle_prop(*ang);
                if (dist) eff.distance = parse_length_prop(*dist);
                if (const auto* b = item.get("blur")) eff.blur = parse_length_prop(*b);
                if (const auto* q = item.get("quality")) eff.quality = parse_number_prop(*q);
            };

            if (type == "drop_shadow") {
                ir::DropShadowEffectIR eff;
                parse_shadow_common(eff, ir::drop_shadow_effect_schema());
                out.push_back(ir::EffectIR{std::move(eff), item.span});
            } else if (type == "inner_shadow") {
                ir::InnerShadowEffectIR eff;
                parse_shadow_common(eff, ir::inner_shadow_effect_schema());
                out.push_back(ir::EffectIR{std::move(eff), item.span});
            } else if (type == "outer_glow") {
                ir::validate_object_keys(item, ir::outer_glow_effect_schema(), diags_);
                ir::OuterGlowEffectIR eff;
                eff.span = item.span;
                if (const auto* c = item.get("color")) {
                    if (c->is_string() && c->as_string() == "self") {
                        eff.self_color = true;
                    } else {
                        eff.self_color = false;
                        eff.color = parse_color_prop(*c);
                    }
                }
                if (const auto* op = item.get("opacity")) eff.opacity = parse_number_prop(*op);
                if (const auto* b = item.get("blur")) eff.blur = parse_length_prop(*b);
                if (const auto* q = item.get("quality")) eff.quality = parse_number_prop(*q);
                out.push_back(ir::EffectIR{std::move(eff), item.span});
            } else if (type == "inner_glow") {
                ir::validate_object_keys(item, ir::inner_glow_effect_schema(), diags_);
                ir::InnerGlowEffectIR eff;
                eff.span = item.span;
                if (const auto* c = item.get("color")) eff.color = parse_color_prop(*c);
                if (const auto* op = item.get("opacity")) eff.opacity = parse_number_prop(*op);
                if (const auto* b = item.get("blur")) eff.blur = parse_length_prop(*b);
                if (const auto* q = item.get("quality")) eff.quality = parse_number_prop(*q);
                out.push_back(ir::EffectIR{std::move(eff), item.span});
            } else if (type == "blur") {
                ir::validate_object_keys(item, ir::blur_effect_schema(), diags_);
                const auto* sig = item.get("sigma");
                if (!sig) {
                    diags_.add_error("E221", "blur effect requires 'sigma'", item.span);
                    continue;
                }
                ir::BlurEffectIR eff;
                eff.span = item.span;
                eff.sigma = parse_length_prop(*sig);
                if (const auto* dir = item.get("direction")) {
                    if (!dir->is_string()) {
                        diags_.add_error("E221",
                                         "blur 'direction' must be 'both', 'horizontal', or 'vertical'",
                                         dir->span);
                    } else if (dir->as_string() == "both") {
                        eff.direction = ir::BlurDirection::Both;
                    } else if (dir->as_string() == "horizontal") {
                        eff.direction = ir::BlurDirection::Horizontal;
                    } else if (dir->as_string() == "vertical") {
                        eff.direction = ir::BlurDirection::Vertical;
                    } else {
                        diags_.add_error("E221",
                                         "unknown blur direction '" + dir->as_string() + "'",
                                         dir->span);
                    }
                }
                if (const auto* q = item.get("quality")) eff.quality = parse_number_prop(*q);
                out.push_back(ir::EffectIR{std::move(eff), item.span});
            } else if (type == "grain") {
                ir::validate_object_keys(item, ir::grain_effect_schema(), diags_);
                ir::GrainEffectIR eff;
                eff.span = item.span;
                if (const auto* amt = item.get("amount")) eff.amount = parse_number_prop(*amt);
                if (const auto* sc = item.get("scale")) eff.scale = parse_number_prop(*sc);
                if (const auto* mono = item.get("monochrome")) {
                    eff.monochrome = parse_bool_prop(*mono);
                }
                if (const auto* bl = item.get("blend")) {
                    if (!bl->is_string()) {
                        diags_.add_error(
                            "E221",
                            "grain 'blend' must be 'overlay', 'soft-light', or 'multiply'",
                            bl->span);
                    } else if (bl->as_string() == "overlay") {
                        eff.blend = ir::GrainBlend::Overlay;
                    } else if (bl->as_string() == "soft-light") {
                        eff.blend = ir::GrainBlend::SoftLight;
                    } else if (bl->as_string() == "multiply") {
                        eff.blend = ir::GrainBlend::Multiply;
                    } else {
                        diags_.add_error(
                            "E221",
                            "unknown grain blend '" + bl->as_string() +
                                "' (expected 'overlay', 'soft-light', or 'multiply')",
                            bl->span);
                    }
                }
                if (const auto* sd = item.get("seed")) eff.seed = parse_number_prop(*sd);
                out.push_back(ir::EffectIR{std::move(eff), item.span});
            } else {
                diags_.add_error(
                    "E221",
                    "unknown effect type '" + type +
                        "' (expected 'drop_shadow', 'inner_shadow', 'outer_glow', 'inner_glow', 'blur', or 'grain')",
                    tnode->span);
            }
        }
        return out;
    }

    ir::DeformAnchor parse_deform_anchor(const toon::DocNode* node, ir::DeformAnchor def) {
        if (!node) return def;
        if (!node->is_string()) {
            diags_.add_error("E221", "deform 'anchor' must be 'start', 'center', or 'end'",
                             node->span);
            return def;
        }
        const std::string& s = node->as_string();
        if (s == "start") return ir::DeformAnchor::Start;
        if (s == "center") return ir::DeformAnchor::Center;
        if (s == "end") return ir::DeformAnchor::End;
        diags_.add_error("E221", "unknown deform anchor '" + s + "' (expected start|center|end)",
                         node->span);
        return def;
    }

    ir::DeformAxis parse_deform_axis(const toon::DocNode* node, ir::DeformAxis def,
                                     bool allow_normal) {
        if (!node) return def;
        if (!node->is_string()) {
            diags_.add_error(
                "E221",
                allow_normal ? "deform 'axis' must be 'x', 'y', or 'normal'"
                             : "deform 'axis' must be 'x' or 'y'",
                node->span);
            return def;
        }
        const std::string& s = node->as_string();
        if (s == "x") return ir::DeformAxis::X;
        if (s == "y") return ir::DeformAxis::Y;
        if (allow_normal && s == "normal") return ir::DeformAxis::Normal;
        diags_.add_error(
            "E221",
            "unknown deform axis '" + s +
                (allow_normal ? "' (expected x|y|normal)" : "' (expected x|y)"),
            node->span);
        return def;
    }

    ir::DeformFade parse_deform_fade(const toon::DocNode* node) {
        if (!node) return ir::DeformFade::None;
        if (!node->is_string()) {
            diags_.add_error("E221", "wave 'fade' must be 'none', 'start', 'end', or 'both'",
                             node->span);
            return ir::DeformFade::None;
        }
        const std::string& s = node->as_string();
        if (s == "none") return ir::DeformFade::None;
        if (s == "start") return ir::DeformFade::Start;
        if (s == "end") return ir::DeformFade::End;
        if (s == "both") return ir::DeformFade::Both;
        diags_.add_error("E221", "unknown wave fade '" + s + "' (expected none|start|end|both)",
                         node->span);
        return ir::DeformFade::None;
    }

    std::vector<ir::DeformIR> parse_deforms_list(const toon::DocNode& list_node) {
        std::vector<ir::DeformIR> out;
        if (!list_node.is_array()) {
            diags_.add_error("E221", "'deform' must be a list of deformer objects", list_node.span);
            return out;
        }
        for (const auto& item : list_node.as_array()) {
            if (!item.is_object()) {
                diags_.add_error("E221", "deform entry must be an object", item.span);
                continue;
            }
            const auto* tnode = item.get("type");
            if (!tnode || !tnode->is_string()) {
                diags_.add_error("E221", "deform entry requires string field 'type'", item.span);
                continue;
            }
            const std::string& type = tnode->as_string();
            if (type == "sway") {
                ir::validate_object_keys(item, ir::sway_deform_schema(), diags_);
                const auto* amp = item.get("amplitude");
                if (!amp) {
                    diags_.add_error("E221", "sway deformer requires 'amplitude'", item.span);
                    continue;
                }
                ir::SwayDeformIR d;
                d.amplitude = parse_length_prop(*amp);
                d.anchor = parse_deform_anchor(item.get("anchor"), ir::DeformAnchor::Start);
                d.axis = parse_deform_axis(item.get("axis"), ir::DeformAxis::X, true);
                if (const auto* pw = item.get("power")) d.power = parse_number_prop(*pw);
                d.span = item.span;
                out.push_back(ir::DeformIR{std::move(d), item.span});
            } else if (type == "wave") {
                ir::validate_object_keys(item, ir::wave_deform_schema(), diags_);
                const auto* amp = item.get("amplitude");
                if (!amp) {
                    diags_.add_error("E221", "wave deformer requires 'amplitude'", item.span);
                    continue;
                }
                ir::WaveDeformIR d;
                d.amplitude = parse_length_prop(*amp);
                if (const auto* fr = item.get("frequency")) d.frequency = parse_number_prop(*fr);
                if (const auto* ph = item.get("phase")) d.phase = parse_angle_prop(*ph);
                d.fade = parse_deform_fade(item.get("fade"));
                d.axis = parse_deform_axis(item.get("axis"), ir::DeformAxis::Y, true);
                d.span = item.span;
                out.push_back(ir::DeformIR{std::move(d), item.span});
            } else if (type == "bend") {
                ir::validate_object_keys(item, ir::bend_deform_schema(), diags_);
                const auto* ang = item.get("angle");
                if (!ang) {
                    diags_.add_error("E221", "bend deformer requires 'angle'", item.span);
                    continue;
                }
                ir::BendDeformIR d;
                d.angle = parse_angle_prop(*ang);
                d.axis = parse_deform_axis(item.get("axis"), ir::DeformAxis::X, false);
                d.anchor = parse_deform_anchor(item.get("anchor"), ir::DeformAnchor::Center);
                d.span = item.span;
                out.push_back(ir::DeformIR{std::move(d), item.span});
            } else if (type == "bulge") {
                ir::validate_object_keys(item, ir::bulge_deform_schema(), diags_);
                const auto* amt = item.get("amount");
                if (!amt) {
                    diags_.add_error("E221", "bulge deformer requires 'amount'", item.span);
                    continue;
                }
                ir::BulgeDeformIR d;
                d.amount = parse_number_prop(*amt);
                d.axis = parse_deform_axis(item.get("axis"), ir::DeformAxis::Y, false);
                if (const auto* c = item.get("center")) d.center = parse_number_prop(*c);
                d.span = item.span;
                out.push_back(ir::DeformIR{std::move(d), item.span});
            } else if (type == "taper") {
                ir::validate_object_keys(item, ir::taper_deform_schema(), diags_);
                const auto* amt = item.get("amount");
                if (!amt) {
                    diags_.add_error("E221", "taper deformer requires 'amount'", item.span);
                    continue;
                }
                ir::TaperDeformIR d;
                d.amount = parse_number_prop(*amt);
                d.axis = parse_deform_axis(item.get("axis"), ir::DeformAxis::Y, false);
                d.anchor = parse_deform_anchor(item.get("anchor"), ir::DeformAnchor::Start);
                if (const auto* c = item.get("center")) d.center = parse_number_prop(*c);
                d.span = item.span;
                out.push_back(ir::DeformIR{std::move(d), item.span});
            } else if (type == "twist") {
                ir::validate_object_keys(item, ir::twist_deform_schema(), diags_);
                const auto* ang = item.get("angle");
                if (!ang) {
                    diags_.add_error("E221", "twist deformer requires 'angle'", item.span);
                    continue;
                }
                ir::TwistDeformIR d;
                d.angle = parse_angle_prop(*ang);
                d.axis = parse_deform_axis(item.get("axis"), ir::DeformAxis::Y, false);
                d.anchor = parse_deform_anchor(item.get("anchor"), ir::DeformAnchor::Center);
                d.span = item.span;
                out.push_back(ir::DeformIR{std::move(d), item.span});
            } else if (type == "skew") {
                ir::validate_object_keys(item, ir::skew_deform_schema(), diags_);
                const auto* ang = item.get("angle");
                if (!ang) {
                    diags_.add_error("E221", "skew deformer requires 'angle'", item.span);
                    continue;
                }
                ir::SkewDeformIR d;
                d.angle = parse_angle_prop(*ang);
                d.axis = parse_deform_axis(item.get("axis"), ir::DeformAxis::X, false);
                d.anchor = parse_deform_anchor(item.get("anchor"), ir::DeformAnchor::Start);
                d.span = item.span;
                out.push_back(ir::DeformIR{std::move(d), item.span});
            } else if (type == "roughen") {
                ir::validate_object_keys(item, ir::roughen_deform_schema(), diags_);
                const auto* amt = item.get("amount");
                if (!amt) {
                    diags_.add_error("E221", "roughen deformer requires 'amount'", item.span);
                    continue;
                }
                ir::RoughenDeformIR d;
                d.amount = parse_length_prop(*amt);
                if (const auto* det = item.get("detail")) d.detail = parse_number_prop(*det);
                if (const auto* sd = item.get("seed")) {
                    if (sd->is_int()) {
                        d.seed = static_cast<int>(sd->as_int());
                    } else if (sd->is_number()) {
                        d.seed = static_cast<int>(std::llround(sd->as_number()));
                    } else {
                        diags_.add_error("E221", "roughen 'seed' must be an integer", sd->span);
                    }
                }
                d.span = item.span;
                out.push_back(ir::DeformIR{std::move(d), item.span});
            } else if (type == "lattice") {
                ir::validate_object_keys(item, ir::lattice_deform_schema(), diags_);
                const auto* rn = item.get("rows");
                const auto* cn = item.get("cols");
                const auto* pn = item.get("points");
                if (!rn || !cn || !pn || !pn->is_array()) {
                    diags_.add_error(
                        "E221", "lattice deformer requires 'rows', 'cols', and 'points' table",
                        item.span);
                    continue;
                }
                const int64_t r = rn->is_int() ? rn->as_int() : 0;
                const int64_t c = cn->is_int() ? cn->as_int() : 0;
                if (r < 2 || c < 2) {
                    diags_.add_error("E221", "lattice 'rows' and 'cols' must be integers >= 2",
                                     item.span);
                    continue;
                }
                ir::LatticeDeformIR d;
                d.rows = static_cast<uint32_t>(r);
                d.cols = static_cast<uint32_t>(c);
                d.span = item.span;
                if (const auto* interp = item.get("interpolation")) {
                    if (!interp->is_string()) {
                        diags_.add_error("E221",
                                         "lattice 'interpolation' must be 'smooth' or 'linear'",
                                         interp->span);
                    } else if (interp->as_string() == "smooth") {
                        d.interpolation = ir::DeformInterpolation::Smooth;
                    } else if (interp->as_string() == "linear") {
                        d.interpolation = ir::DeformInterpolation::Linear;
                    } else {
                        diags_.add_error("E221",
                                         "unknown lattice interpolation '" + interp->as_string() +
                                             "' (expected smooth|linear)",
                                         interp->span);
                    }
                }
                std::unordered_set<std::string> seen_pids;
                for (const auto& row : pn->as_array()) {
                    if (!row.is_object()) {
                        diags_.add_error("E221", "lattice point row must be an object", row.span);
                        continue;
                    }
                    ir::validate_object_keys(row, ir::lattice_point_row_schema(), diags_);
                    const auto* idn = row.get("id");
                    const auto* xn = row.get("x");
                    const auto* yn = row.get("y");
                    if (!idn || !xn || !yn) {
                        diags_.add_error("E221", "lattice point row requires 'id', 'x', and 'y'",
                                         row.span);
                        continue;
                    }
                    const std::string pid = node_to_raw_text(*idn);
                    if (!seen_pids.insert(pid).second) {
                        diags_.add_error("E221", "duplicate lattice point id '" + pid + "'",
                                         idn->span);
                    }
                    d.points.push_back(ir::LatticePointIR{
                        pid, parse_length_prop(*xn), parse_length_prop(*yn), row.span});
                }
                if (d.points.size() != static_cast<size_t>(d.rows) * static_cast<size_t>(d.cols)) {
                    diags_.add_error("E221",
                                     "lattice deformer requires rows * cols (" +
                                         std::to_string(d.rows * d.cols) + ") points, got " +
                                         std::to_string(d.points.size()),
                                     pn->span);
                    continue;
                }
                out.push_back(ir::DeformIR{std::move(d), item.span});
            } else if (type == "pins") {
                ir::validate_object_keys(item, ir::pins_deform_schema(), diags_);
                const auto* pn = item.get("pins");
                if (!pn || !pn->is_array() || pn->as_array().empty()) {
                    diags_.add_error("E221", "pins deformer requires non-empty 'pins' table",
                                     item.span);
                    continue;
                }
                ir::PinsDeformIR d;
                d.span = item.span;
                std::unordered_set<std::string> seen_pids;
                for (const auto& row : pn->as_array()) {
                    if (!row.is_object()) {
                        diags_.add_error("E221", "pin row must be an object", row.span);
                        continue;
                    }
                    ir::validate_object_keys(row, ir::pin_row_schema(), diags_);
                    const auto* idn = row.get("id");
                    const auto* rxn = row.get("rest_x");
                    const auto* ryn = row.get("rest_y");
                    if (!idn || !rxn || !ryn) {
                        diags_.add_error("E221",
                                         "pin row requires 'id', 'rest_x', and 'rest_y'", row.span);
                        continue;
                    }
                    const std::string pid = node_to_raw_text(*idn);
                    if (!seen_pids.insert(pid).second) {
                        diags_.add_error("E221", "duplicate pin id '" + pid + "'", idn->span);
                    }
                    ir::PinControlIR pin;
                    pin.id = pid;
                    pin.rest_x = parse_length_prop(*rxn);
                    pin.rest_y = parse_length_prop(*ryn);
                    if (const auto* xn = row.get("x"); xn && !xn->is_null()) {
                        pin.x = parse_length_prop(*xn);
                    }
                    if (const auto* yn = row.get("y"); yn && !yn->is_null()) {
                        pin.y = parse_length_prop(*yn);
                    }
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
                if (!d.pins.empty()) {
                    out.push_back(ir::DeformIR{std::move(d), item.span});
                }
            } else if (type == "spine") {
                ir::validate_object_keys(item, ir::spine_deform_schema(), diags_);
                const auto* gd = item.get("guide");
                if (!gd || !gd->is_string()) {
                    diags_.add_error("E221", "spine deformer requires string field 'guide'",
                                     item.span);
                    continue;
                }
                ir::SpineDeformIR d;
                d.guide = parse_string_prop(*gd);
                d.rest_axis = parse_deform_axis(item.get("rest_axis"), ir::DeformAxis::Y, false);
                if (const auto* st = item.get("stretch")) {
                    if (st->is_bool()) {
                        d.stretch = st->as_bool();
                    } else {
                        diags_.add_error("E221", "spine 'stretch' must be a boolean", st->span);
                    }
                }
                d.span = item.span;
                out.push_back(ir::DeformIR{std::move(d), item.span});
            } else {
                diags_.add_error(
                    "E221",
                    "unknown deformer type '" + type +
                        "' (expected sway|wave|bend|bulge|taper|twist|skew|roughen|lattice|pins|spine)",
                    tnode->span);
            }
        }
        return out;
    }

    ir::GradientSpread parse_gradient_spread(const toon::DocNode* node) {
        if (!node) return ir::GradientSpread::Pad;
        if (!node->is_string()) {
            diags_.add_error("E221", "gradient 'spread' must be 'pad', 'reflect', or 'repeat'",
                             node->span);
            return ir::GradientSpread::Pad;
        }
        const std::string& s = node->as_string();
        if (s == "pad") return ir::GradientSpread::Pad;
        if (s == "reflect") return ir::GradientSpread::Reflect;
        if (s == "repeat") return ir::GradientSpread::Repeat;
        diags_.add_error("E221", "unknown gradient spread '" + s +
                                     "' (expected 'pad', 'reflect', or 'repeat')",
                         node->span);
        return ir::GradientSpread::Pad;
    }

    bool parse_vec2_length(const toon::DocNode& node, std::string_view label,
                           std::optional<ir::LengthProp>& out_x,
                           std::optional<ir::LengthProp>& out_y) {
        if (!node.is_array() || node.as_array().size() != 2) {
            diags_.add_error("E221",
                             "gradient '" + std::string(label) +
                                 "' must be a 2-element coordinate array [x, y]",
                             node.span);
            return false;
        }
        out_x = parse_length_prop(node.as_array()[0]);
        out_y = parse_length_prop(node.as_array()[1]);
        return true;
    }

    std::vector<ir::GradientStopIR> parse_gradient_stops(const toon::DocNode& grad_node) {
        std::vector<ir::GradientStopIR> stops;
        const auto* stops_node = grad_node.get("stops");
        if (!stops_node || !stops_node->is_array() || stops_node->as_array().size() < 2) {
            diags_.add_error("E221", "gradient requires 'stops' table/array with at least 2 stops",
                             stops_node ? stops_node->span : grad_node.span);
            return stops;
        }
        stops.reserve(stops_node->as_array().size());
        for (const auto& row : stops_node->as_array()) {
            ir::validate_object_keys(row, ir::gradient_stop_row_schema(), diags_);
            const auto* off = row.get("offset");
            const auto* col = row.get("color");
            if (!off || !col) {
                diags_.add_error("E221", "gradient stop row requires 'offset' and 'color'",
                                 row.span);
                continue;
            }
            stops.push_back(
                ir::GradientStopIR{parse_number_prop(*off), parse_color_prop(*col), row.span});
        }
        return stops;
    }

    std::optional<ir::PaintIR> parse_paint_prop(const toon::DocNode& node,
                                                bool allow_raster_gradients = true) {
        if (!node.is_object()) {
            return ir::PaintIR::solid(parse_color_prop(node));
        }

        const auto* type_node = node.get("type");
        if (!type_node || !type_node->is_string()) {
            diags_.add_error("E221", "gradient object requires string field 'type'", node.span);
            return std::nullopt;
        }
        const std::string& type = type_node->as_string();

        if (type == "linear") {
            ir::validate_object_keys(node, ir::linear_gradient_schema(), diags_);
            ir::LinearGradientIR g;
            g.span = node.span;
            const auto* angle = node.get("angle");
            const auto* from = node.get("from");
            const auto* to = node.get("to");
            if (angle && (from || to)) {
                diags_.add_error("E221",
                                 "linear gradient cannot specify both 'angle' and 'from'/'to'",
                                 node.span);
            }
            if ((from != nullptr) != (to != nullptr)) {
                diags_.add_error("E221", "linear gradient must specify both 'from' and 'to'",
                                 node.span);
            }
            if (angle) g.angle = parse_angle_prop(*angle);
            if (from) parse_vec2_length(*from, "from", g.from_x, g.from_y);
            if (to) parse_vec2_length(*to, "to", g.to_x, g.to_y);
            g.spread = parse_gradient_spread(node.get("spread"));
            g.stops = parse_gradient_stops(node);
            return ir::PaintIR{std::move(g), node.span};
        }

        if (type == "radial") {
            ir::validate_object_keys(node, ir::radial_gradient_schema(), diags_);
            ir::RadialGradientIR g;
            g.span = node.span;
            if (const auto* center = node.get("center")) {
                parse_vec2_length(*center, "center", g.cx, g.cy);
            }
            if (const auto* r = node.get("r")) g.r = parse_length_prop(*r);
            if (const auto* rx = node.get("rx")) g.rx = parse_length_prop(*rx);
            if (const auto* ry = node.get("ry")) g.ry = parse_length_prop(*ry);
            if (const auto* angle = node.get("angle")) g.angle = parse_angle_prop(*angle);
            if (g.rx.has_value() != g.ry.has_value()) {
                diags_.add_error("E221",
                                 "radial gradient 'rx' and 'ry' must be specified together",
                                 node.span);
            }
            if (g.r.has_value() && (g.rx.has_value() || g.ry.has_value())) {
                diags_.add_error(
                    "E221",
                    "radial gradient cannot combine 'r' with 'rx'/'ry'; use either 'r' or 'rx' "
                    "and 'ry'",
                    node.span);
            }
            if (const auto* focal = node.get("focal")) {
                parse_vec2_length(*focal, "focal", g.fx, g.fy);
            }
            if (const auto* fr = node.get("fr")) g.fr = parse_length_prop(*fr);
            g.spread = parse_gradient_spread(node.get("spread"));
            g.stops = parse_gradient_stops(node);
            return ir::PaintIR{std::move(g), node.span};
        }

        if (type == "conic") {
            ir::validate_object_keys(node, ir::conic_gradient_schema(), diags_);
            ir::ConicGradientIR g;
            g.span = node.span;
            if (const auto* center = node.get("center")) {
                parse_vec2_length(*center, "center", g.cx, g.cy);
            }
            if (const auto* angle = node.get("angle")) g.angle = parse_angle_prop(*angle);
            g.stops = parse_gradient_stops(node);
            return ir::PaintIR{std::move(g), node.span};
        }

        if (type == "freeform") {
            if (!allow_raster_gradients) {
                diags_.add_error("E221",
                                 "freeform gradient is not supported on 'stroke.color' (use "
                                 "'linear', 'radial', or 'conic')",
                                 type_node->span);
                return std::nullopt;
            }
            ir::validate_object_keys(node, ir::freeform_gradient_schema(), diags_);
            ir::FreeformGradientIR g;
            g.span = node.span;
            if (const auto* p = node.get("power")) g.power = parse_number_prop(*p);
            if (const auto* bg = node.get("background")) g.background = parse_color_prop(*bg);
            const auto* pts = node.get("points");
            if (!pts || !pts->is_array() || pts->as_array().size() < 2) {
                diags_.add_error("E221",
                                 "freeform gradient requires 'points' table with at least 2 points",
                                 pts ? pts->span : node.span);
            } else {
                g.points.reserve(pts->as_array().size());
                for (const auto& row : pts->as_array()) {
                    ir::validate_object_keys(row, ir::freeform_point_row_schema(), diags_);
                    const auto* px = row.get("x");
                    const auto* py = row.get("y");
                    const auto* col = row.get("color");
                    if (!px || !py || !col) {
                        diags_.add_error("E221",
                                         "freeform point row requires 'x', 'y', and 'color'",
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
                diags_.add_error("E221",
                                 "mesh gradient is not supported on 'stroke.color' (use 'linear', "
                                 "'radial', or 'conic')",
                                 type_node->span);
                return std::nullopt;
            }
            ir::validate_object_keys(node, ir::mesh_gradient_schema(), diags_);
            ir::MeshGradientIR g;
            g.span = node.span;
            const auto* rows_node = node.get("rows");
            const auto* cols_node = node.get("cols");
            if (!rows_node || !rows_node->is_int() || rows_node->as_int() < 2) {
                diags_.add_error("E221", "mesh gradient requires integer 'rows' >= 2",
                                 rows_node ? rows_node->span : node.span);
            } else {
                g.rows = static_cast<uint32_t>(rows_node->as_int());
            }
            if (!cols_node || !cols_node->is_int() || cols_node->as_int() < 2) {
                diags_.add_error("E221", "mesh gradient requires integer 'cols' >= 2",
                                 cols_node ? cols_node->span : node.span);
            } else {
                g.cols = static_cast<uint32_t>(cols_node->as_int());
            }
            if (const auto* interp = node.get("interpolation")) {
                if (!interp->is_string() ||
                    (interp->as_string() != "smooth" && interp->as_string() != "linear")) {
                    diags_.add_error("E221",
                                     "mesh 'interpolation' must be 'smooth' or 'linear'",
                                     interp->span);
                } else {
                    g.interpolation = (interp->as_string() == "linear")
                                          ? ir::MeshInterpolation::Linear
                                          : ir::MeshInterpolation::Smooth;
                }
            }
            const auto* pts = node.get("points");
            const size_t expected = static_cast<size_t>(g.rows) * static_cast<size_t>(g.cols);
            if (!pts || !pts->is_array()) {
                diags_.add_error("E221", "mesh gradient requires 'points' table",
                                 pts ? pts->span : node.span);
            } else {
                if (expected >= 4 && pts->as_array().size() != expected) {
                    diags_.add_error("E221",
                                     "mesh gradient expects rows * cols (" +
                                         std::to_string(expected) + ") points, found " +
                                         std::to_string(pts->as_array().size()),
                                     pts->span);
                }
                g.points.reserve(pts->as_array().size());
                for (const auto& row : pts->as_array()) {
                    ir::validate_object_keys(row, ir::mesh_point_row_schema(), diags_);
                    const auto* px = row.get("x");
                    const auto* py = row.get("y");
                    const auto* col = row.get("color");
                    if (!px || !py || !col) {
                        diags_.add_error("E221", "mesh point row requires 'x', 'y', and 'color'",
                                         row.span);
                        continue;
                    }
                    g.points.push_back(ir::MeshPointIR{
                        parse_length_prop(*px), parse_length_prop(*py), parse_color_prop(*col),
                        row.span});
                }
            }
            return ir::PaintIR{std::move(g), node.span};
        }

        if (type == "image") {
            if (!allow_raster_gradients) {
                diags_.add_error("E221",
                                 "image fill is not supported on 'stroke.color' (use solid color "
                                 "or 'linear', 'radial', 'conic' gradient)",
                                 type_node->span);
                return std::nullopt;
            }
            ir::validate_object_keys(node, ir::image_fill_schema(), diags_);
            const auto* src = node.get("src");
            if (!src) {
                diags_.add_error("E221", "image fill requires 'src'", node.span);
                return std::nullopt;
            }
            ir::ImageFillIR img;
            img.span = node.span;
            img.src = parse_string_prop(*src);
            img.fit = parse_image_fit(node.get("fit"), ir::ImageFit::Cover);
            if (const auto* al = node.get("align")) parse_image_align(*al, img.align_x, img.align_y);
            if (const auto* off = node.get("offset")) {
                parse_vec2_length(*off, "offset", img.offset_x, img.offset_y);
            }
            if (const auto* sc = node.get("scale")) img.scale = parse_number_prop(*sc);
            if (const auto* rot = node.get("rotate")) img.rotate = parse_angle_prop(*rot);
            img.filter = parse_image_filter(node.get("filter"));
            return ir::PaintIR{std::move(img), node.span};
        }

        if (type == "halftone") {
            if (!allow_raster_gradients) {
                diags_.add_error("E221",
                                 "halftone fill is not supported on 'stroke.color' (use solid "
                                 "color or 'linear', 'radial', 'conic' gradient)",
                                 type_node->span);
                return std::nullopt;
            }
            ir::validate_object_keys(node, ir::halftone_fill_schema(), diags_);
            const auto* col = node.get("color");
            if (!col) {
                diags_.add_error("E221", "halftone fill requires 'color'", node.span);
                return std::nullopt;
            }
            ir::HalftoneFillIR hf;
            hf.span = node.span;
            hf.color = parse_color_prop(*col);
            if (const auto* bg = node.get("background")) hf.background = parse_color_prop(*bg);
            if (const auto* sp = node.get("spacing")) hf.spacing = parse_length_prop(*sp);
            if (const auto* ang = node.get("angle")) hf.angle = parse_angle_prop(*ang);
            if (const auto* sh = node.get("shape")) {
                if (!sh->is_string()) {
                    diags_.add_error("E221",
                                     "halftone 'shape' must be 'circle', 'diamond', or 'square'",
                                     sh->span);
                } else if (sh->as_string() == "circle") {
                    hf.shape = ir::HalftoneShape::Circle;
                } else if (sh->as_string() == "diamond") {
                    hf.shape = ir::HalftoneShape::Diamond;
                } else if (sh->as_string() == "square") {
                    hf.shape = ir::HalftoneShape::Square;
                } else {
                    diags_.add_error("E221",
                                     "unknown halftone shape '" + sh->as_string() +
                                         "' (expected 'circle', 'diamond', or 'square')",
                                     sh->span);
                }
            }

            const auto* fade_node = node.get("fade");
            bool explicit_linear = false;
            bool explicit_radial = false;
            if (fade_node) {
                if (!fade_node->is_string()) {
                    diags_.add_error("E221", "halftone 'fade' must be 'linear' or 'radial'",
                                     fade_node->span);
                } else if (fade_node->as_string() == "linear") {
                    hf.fade = ir::HalftoneFadeMode::Linear;
                    explicit_linear = true;
                } else if (fade_node->as_string() == "radial") {
                    hf.fade = ir::HalftoneFadeMode::Radial;
                    explicit_radial = true;
                } else {
                    diags_.add_error("E221",
                                     "unknown halftone fade mode '" + fade_node->as_string() +
                                         "' (expected 'linear' or 'radial')",
                                     fade_node->span);
                }
            }

            const auto* rad = node.get("radius");
            const auto* rad_from = node.get("radius_from");
            const auto* rad_to = node.get("radius_to");
            if (rad && (rad_from || rad_to)) {
                diags_.add_error("E221",
                                 "halftone fill cannot specify both 'radius' and "
                                 "'radius_from'/'radius_to'",
                                 node.span);
            }
            if ((rad_from != nullptr) != (rad_to != nullptr)) {
                diags_.add_error("E221",
                                 "halftone fill must specify both 'radius_from' and 'radius_to'",
                                 node.span);
            }
            if (rad) hf.radius = parse_length_prop(*rad);
            if (rad_from) hf.radius_from = parse_length_prop(*rad_from);
            if (rad_to) hf.radius_to = parse_length_prop(*rad_to);

            const auto* fade_angle = node.get("fade_angle");
            const auto* from = node.get("from");
            const auto* to = node.get("to");
            const auto* center = node.get("center");
            const auto* fade_r = node.get("fade_r");

            const bool has_linear_fields = (fade_angle || from || to);
            const bool has_radial_fields = (center || fade_r);

            if (fade_angle && (from || to)) {
                diags_.add_error("E221",
                                 "halftone fill cannot specify both 'fade_angle' and 'from'/'to'",
                                 node.span);
            }
            if ((from != nullptr) != (to != nullptr)) {
                diags_.add_error("E221", "halftone fill must specify both 'from' and 'to'",
                                 node.span);
            }
            if (has_radial_fields && has_linear_fields) {
                diags_.add_error("E221",
                                 "halftone fill cannot mix radial fade fields "
                                 "('center'/'fade_r') with linear fade fields "
                                 "('fade_angle'/'from'/'to')",
                                 node.span);
            }
            if (explicit_linear && has_radial_fields) {
                diags_.add_error("E221",
                                 "halftone fill with 'fade: linear' cannot specify 'center' or "
                                 "'fade_r'",
                                 node.span);
            }
            if (explicit_radial && has_linear_fields) {
                diags_.add_error("E221",
                                 "halftone fill with 'fade: radial' cannot specify 'fade_angle', "
                                 "'from', or 'to'",
                                 node.span);
            }
            if (!fade_node && has_radial_fields && !has_linear_fields) {
                hf.fade = ir::HalftoneFadeMode::Radial;
            }

            if (fade_angle) hf.fade_angle = parse_angle_prop(*fade_angle);
            if (from) parse_vec2_length(*from, "from", hf.from_x, hf.from_y);
            if (to) parse_vec2_length(*to, "to", hf.to_x, hf.to_y);
            if (center) parse_vec2_length(*center, "center", hf.center_x, hf.center_y);
            if (fade_r) hf.fade_r = parse_length_prop(*fade_r);
            return ir::PaintIR{std::move(hf), node.span};
        }

        if (type == "hatch") {
            if (!allow_raster_gradients) {
                diags_.add_error("E221",
                                 "hatch fill is not supported on 'stroke.color' (use solid color "
                                 "or 'linear', 'radial', 'conic' gradient)",
                                 type_node->span);
                return std::nullopt;
            }
            ir::validate_object_keys(node, ir::hatch_fill_schema(), diags_);
            const auto* col = node.get("color");
            if (!col) {
                diags_.add_error("E221", "hatch fill requires 'color'", node.span);
                return std::nullopt;
            }
            ir::HatchFillIR ht;
            ht.span = node.span;
            ht.color = parse_color_prop(*col);
            if (const auto* bg = node.get("background")) ht.background = parse_color_prop(*bg);
            if (const auto* sp = node.get("spacing")) ht.spacing = parse_length_prop(*sp);
            if (const auto* lw = node.get("line_width")) ht.line_width = parse_length_prop(*lw);
            if (const auto* ang = node.get("angle")) ht.angle = parse_angle_prop(*ang);
            if (const auto* ca = node.get("cross_angle")) ht.cross_angle = parse_angle_prop(*ca);
            if (const auto* jit = node.get("jitter")) ht.jitter = parse_number_prop(*jit);
            if (const auto* sd = node.get("seed")) ht.seed = parse_number_prop(*sd);
            return ir::PaintIR{std::move(ht), node.span};
        }

        diags_.add_error("E221",
                         "unknown fill/gradient type '" + type +
                             "' (expected 'linear', 'radial', 'conic', 'freeform', 'mesh', "
                             "'image', 'halftone', or 'hatch')",
                         type_node->span);
        return std::nullopt;
    }

    ir::FillRule parse_fill_rule(const toon::DocNode& n) {
        if (!n.is_string()) {
            diags_.add_error("E222", "'fill_rule' must be 'nonzero' or 'evenodd'", n.span);
            return ir::FillRule::NonZero;
        }
        const std::string& s = n.as_string();
        if (s == "nonzero") return ir::FillRule::NonZero;
        if (s == "evenodd") return ir::FillRule::EvenOdd;
        diags_.add_error("E222",
                         "unknown fill_rule '" + s + "' (expected 'nonzero' or 'evenodd')",
                         n.span);
        return ir::FillRule::NonZero;
    }

    ir::TextAlign parse_text_align(const toon::DocNode& n) {
        if (!n.is_string()) {
            diags_.add_error("E222", "'text_align' must be 'left', 'center', or 'right'", n.span);
            return ir::TextAlign::Left;
        }
        const std::string& s = n.as_string();
        if (s == "left") return ir::TextAlign::Left;
        if (s == "center") return ir::TextAlign::Center;
        if (s == "right") return ir::TextAlign::Right;
        diags_.add_error("E222",
                         "unknown text_align '" + s + "' (expected 'left', 'center', or 'right')",
                         n.span);
        return ir::TextAlign::Left;
    }

    ir::TextWrapMode parse_text_wrap(const toon::DocNode& n) {
        if (!n.is_string()) {
            diags_.add_error(
                "E222", "'wrap' must be 'none', 'word', 'character', 'smart', or 'ellipsis'",
                n.span);
            return ir::TextWrapMode::None;
        }
        const std::string& s = n.as_string();
        if (s == "none") return ir::TextWrapMode::None;
        if (s == "word") return ir::TextWrapMode::Word;
        if (s == "character") return ir::TextWrapMode::Character;
        if (s == "smart") return ir::TextWrapMode::Smart;
        if (s == "ellipsis") return ir::TextWrapMode::Ellipsis;
        diags_.add_error("E222",
                         "unknown wrap mode '" + s +
                             "' (expected 'none', 'word', 'character', 'smart', or 'ellipsis')",
                         n.span);
        return ir::TextWrapMode::None;
    }

    ir::TextPathSide parse_text_path_side(const toon::DocNode& n) {
        if (!n.is_string()) {
            diags_.add_error("E222", "'side' must be 'left' or 'right'", n.span);
            return ir::TextPathSide::Left;
        }
        const std::string& s = n.as_string();
        if (s == "left") return ir::TextPathSide::Left;
        if (s == "right") return ir::TextPathSide::Right;
        diags_.add_error("E222", "unknown text path side '" + s + "' (expected 'left' or 'right')",
                         n.span);
        return ir::TextPathSide::Left;
    }

    ir::TextPathOverflow parse_text_path_overflow(const toon::DocNode& n) {
        if (!n.is_string()) {
            diags_.add_error("E222", "'path_overflow' must be 'clip', 'wrap', or 'extend'", n.span);
            return ir::TextPathOverflow::Auto;
        }
        const std::string& s = n.as_string();
        if (s == "clip") return ir::TextPathOverflow::Clip;
        if (s == "wrap") return ir::TextPathOverflow::Wrap;
        if (s == "extend") return ir::TextPathOverflow::Extend;
        diags_.add_error("E222",
                         "unknown path_overflow '" + s + "' (expected 'clip', 'wrap', or 'extend')",
                         n.span);
        return ir::TextPathOverflow::Auto;
    }

    ir::TextBaseline parse_text_baseline(const toon::DocNode& n) {
        if (!n.is_string()) {
            diags_.add_error("E222",
                             "'text_baseline' must be 'alphabetic', 'middle', 'top', or 'bottom'",
                             n.span);
            return ir::TextBaseline::Alphabetic;
        }
        const std::string& s = n.as_string();
        if (s == "alphabetic") return ir::TextBaseline::Alphabetic;
        if (s == "middle") return ir::TextBaseline::Middle;
        if (s == "top") return ir::TextBaseline::Top;
        if (s == "bottom") return ir::TextBaseline::Bottom;
        diags_.add_error("E222",
                         "unknown text_baseline '" + s +
                             "' (expected 'alphabetic', 'middle', 'top', or 'bottom')",
                         n.span);
        return ir::TextBaseline::Alphabetic;
    }

    ir::TextBoxMode parse_text_box(const toon::DocNode& n) {
        if (!n.is_string()) {
            diags_.add_error("E222", "'text_box' must be 'cap', 'ascent', or 'tight'", n.span);
            return ir::TextBoxMode::Cap;
        }
        const std::string& s = n.as_string();
        if (s == "cap") return ir::TextBoxMode::Cap;
        if (s == "ascent") return ir::TextBoxMode::Ascent;
        if (s == "tight") return ir::TextBoxMode::Tight;
        diags_.add_error("E222",
                         "unknown text_box '" + s + "' (expected 'cap', 'ascent', or 'tight')",
                         n.span);
        return ir::TextBoxMode::Cap;
    }

    ir::NumberProp parse_italic_prop(const toon::DocNode& n) {
        if (n.is_bool()) {
            return ir::NumberProp::literal(n.as_bool() ? 0.18 : 0.0, n.span);
        }
        return parse_number_prop(n);
    }

    static bool is_builtin_anchor_keyword(std::string_view s) noexcept {
        return s == "origin" || s == "top-left" || s == "top-center" || s == "top-right" ||
               s == "center-left" || s == "center" || s == "center-right" || s == "bottom-left" ||
               s == "bottom-center" || s == "bottom-right";
    }

    static bool is_point_var_ref(const toon::DocNode& n) noexcept {
        return n.is_string() && n.as_string().size() >= 2 && n.as_string()[0] == '$';
    }

    std::optional<ir::OriginIR> parse_origin(const toon::DocNode& n) {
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
                if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                      (c >= '0' && c <= '9') || c == '_' || c == '-')) {
                    valid_name = false;
                    break;
                }
            }
            if (valid_name) {
                out.keyword = s;
                return out;
            }
            diags_.add_error("E214",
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
        diags_.add_error("E214", "'origin' must be an anchor name, [x, y] array, or $point_var",
                         n.span);
        return std::nullopt;
    }

    std::optional<ir::StrokeOrder> parse_stroke_order(const toon::DocNode& node) {
        if (!node.is_string()) {
            diags_.add_error("E221", "stroke 'order' must be 'over' or 'under'", node.span);
            return std::nullopt;
        }
        const std::string& s = node.as_string();
        if (s == "over") return ir::StrokeOrder::Over;
        if (s == "under") return ir::StrokeOrder::Under;
        diags_.add_error("E221",
                         "unknown stroke order '" + s + "' (expected 'over' or 'under')",
                         node.span);
        return std::nullopt;
    }

    std::optional<ir::StrokeAlign> parse_stroke_align(const toon::DocNode& node) {
        if (!node.is_string()) {
            diags_.add_error(
                "E221",
                "stroke 'align' must be 'center', 'inside', 'outside', 'left', or 'right'",
                node.span);
            return std::nullopt;
        }
        const std::string& s = node.as_string();
        if (s == "center") return ir::StrokeAlign::Center;
        if (s == "inside") return ir::StrokeAlign::Inside;
        if (s == "outside") return ir::StrokeAlign::Outside;
        if (s == "left") return ir::StrokeAlign::Left;
        if (s == "right") return ir::StrokeAlign::Right;
        diags_.add_error(
            "E221",
            "unknown stroke align '" + s +
                "' (expected 'center', 'inside', 'outside', 'left', or 'right')",
            node.span);
        return std::nullopt;
    }

    ir::StrokeIR parse_stroke(const toon::DocNode& node) {
        ir::StrokeIR stroke;
        stroke.span = node.span;
        if (!node.is_object()) {
            diags_.add_error("E203", "'stroke' must be an object", node.span);
            return stroke;
        }
        ir::validate_object_keys(node, ir::stroke_schema(), diags_);
        if (const auto* c = node.get("color")) {
            if (c->is_string() && c->as_string() == "fill") {
                stroke.color_from_fill = true;
            } else {
                stroke.color = parse_paint_prop(*c, /*allow_raster_gradients=*/false);
            }
        }
        if (const auto* w = node.get("width")) {
            stroke.width = parse_length_prop(*w);
        }
        if (const auto* cap = node.get("cap"); cap && cap->is_string()) {
            stroke.cap = cap->as_string();
        }
        if (const auto* join = node.get("join"); join && join->is_string()) {
            stroke.join = join->as_string();
        }
        if (const auto* dash = node.get("dash")) {
            if (!dash->is_array() || dash->as_array().empty()) {
                diags_.add_error("E221", "stroke 'dash' must be a non-empty array of lengths",
                                 dash->span);
            } else {
                for (const auto& d : dash->as_array()) {
                    stroke.dash.push_back(parse_length_prop(d));
                }
            }
        }
        if (const auto* doff = node.get("dash_offset")) {
            stroke.dash_offset = parse_length_prop(*doff);
        }
        if (const auto* ml = node.get("miter_limit")) {
            stroke.miter_limit = parse_number_prop(*ml);
            if (ml->is_number() && ml->as_number() < 0.0) {
                diags_.add_error("E221", "stroke 'miter_limit' must be >= 0", ml->span);
            }
        }
        if (const auto* ord = node.get("order")) {
            stroke.order = parse_stroke_order(*ord);
        }
        if (const auto* al = node.get("align")) {
            stroke.align = parse_stroke_align(*al);
        }
        if (const auto* ts = node.get("trim_start")) {
            stroke.trim_start = parse_length_prop(*ts);
        }
        if (const auto* te = node.get("trim_end")) {
            stroke.trim_end = parse_length_prop(*te);
        }
        if (const auto* br = node.get("brush")) {
            stroke.brush = parse_string_prop(*br);
        }
        if (const auto* bs = node.get("brush_seed")) {
            stroke.brush_seed = parse_number_prop(*bs);
        }
        if (const auto* bv = node.get("brush_variant")) {
            stroke.brush_variant = parse_number_prop(*bv);
        }
        if (const auto* bi = node.get("brush_index")) {
            stroke.brush_index = parse_number_prop(*bi);
        }
        return stroke;
    }

    ir::StrokeIR parse_flat_stroke_fields(const toon::DocNode& obj, bool& out_has_flat) {
        ir::StrokeIR st;
        st.span = obj.span;
        auto get_nn = [&](const char* key) -> const toon::DocNode* {
            const auto* n = obj.get(key);
            return (n && !n->is_null()) ? n : nullptr;
        };
        const auto* fc = get_nn("stroke.color");
        const auto* fw = get_nn("stroke.width");
        const auto* fcap = get_nn("stroke.cap");
        const auto* fjoin = get_nn("stroke.join");
        const auto* fdoff = get_nn("stroke.dash_offset");
        const auto* fml = get_nn("stroke.miter_limit");
        const auto* ford = get_nn("stroke.order");
        const auto* fal = get_nn("stroke.align");
        const auto* fts = get_nn("stroke.trim_start");
        const auto* fte = get_nn("stroke.trim_end");
        const auto* fbr = get_nn("stroke.brush");
        const auto* fbs = get_nn("stroke.brush_seed");
        const auto* fbv = get_nn("stroke.brush_variant");
        const auto* fbi = get_nn("stroke.brush_index");

        out_has_flat = fc || fw || fcap || fjoin || fdoff || fml || ford || fal || fts || fte ||
                       fbr || fbs || fbv || fbi;
        if (!out_has_flat) return st;

        if (fc) {
            if (fc->is_string() && fc->as_string() == "fill") {
                st.color_from_fill = true;
            } else {
                st.color = parse_paint_prop(*fc, false);
            }
        }
        if (fw) st.width = parse_length_prop(*fw);
        if (fcap && fcap->is_string()) st.cap = fcap->as_string();
        if (fjoin && fjoin->is_string()) st.join = fjoin->as_string();
        if (fdoff) st.dash_offset = parse_length_prop(*fdoff);
        if (fml) {
            st.miter_limit = parse_number_prop(*fml);
            if (fml->is_number() && fml->as_number() < 0.0) {
                diags_.add_error("E221", "stroke 'miter_limit' must be >= 0", fml->span);
            }
        }
        if (ford) st.order = parse_stroke_order(*ford);
        if (fal) st.align = parse_stroke_align(*fal);
        if (fts) st.trim_start = parse_length_prop(*fts);
        if (fte) st.trim_end = parse_length_prop(*fte);
        if (fbr) st.brush = parse_string_prop(*fbr);
        if (fbs) st.brush_seed = parse_number_prop(*fbs);
        if (fbv) st.brush_variant = parse_number_prop(*fbv);
        if (fbi) st.brush_index = parse_number_prop(*fbi);
        return st;
    }

    void load_palettes(const fs::path& dir, ir::ProjectIR& project) {
        std::unordered_map<std::string, SourceSpan> seen;
        for (const auto& file : collect_toon_files(dir, false)) {
            auto doc_res = toon::parse_file(file);
            diags_.append(doc_res.take_diagnostics());
            if (!doc_res.has_value()) {
                continue;
            }
            const auto& root = doc_res.value();
            const std::string stem = file.stem().string();
            const auto* kind = root.get("kind");
            if (!kind || !kind->is_string() || kind->as_string() != "palette") {
                diags_.add_error("E203", "palette file must declare 'kind: palette'", root.span);
                continue;
            }
            ir::validate_object_keys(root, ir::palette_schema(), diags_);

            if (auto it = seen.find(stem); it != seen.end()) {
                diags_.add_error("E202", "duplicate palette id '" + stem + "'", root.span,
                                 {DiagnosticNote{"first defined here", it->second}});
                continue;
            }
            seen.emplace(stem, root.span);

            ir::PaletteIR pal;
            pal.id = stem;
            pal.span = root.span;

            const auto* colors = root.get("colors");
            if (!colors) {
                diags_.add_error("E203", "palette '" + stem + "' requires 'colors'", root.span);
                continue;
            }

            if (colors->is_array()) {
                for (const auto& row : colors->as_array()) {
                    ir::validate_object_keys(row, ir::palette_row_schema(), diags_);
                    const auto* cid = row.get("id");
                    const auto* cval = row.get("value");
                    if (!cid || !cval) {
                        diags_.add_error("E203", "palette color row requires 'id' and 'value'",
                                         row.span);
                        continue;
                    }
                    pal.colors.push_back(
                        ir::PaletteColorIR{cid->as_string(), parse_color_prop(*cval), row.span});
                }
            } else if (colors->is_object()) {
                for (const auto& f : colors->as_object()) {
                    pal.colors.push_back(
                        ir::PaletteColorIR{f.key, parse_color_prop(f.value), f.key_span});
                }
            } else {
                diags_.add_error("E203", "'colors' in palette must be a table/array or object",
                                 colors->span);
            }

            project.palettes.push_back(std::move(pal));
        }
    }

    ir::StyleIR parse_style_obj(std::string id, const toon::DocNode& obj,
                                const ir::ObjectSchema& schema) {
        ir::StyleIR style;
        style.id = std::move(id);
        style.span = obj.span;
        ir::validate_object_keys(obj, schema, diags_);
        auto get_nn = [&](const char* key) -> const toon::DocNode* {
            const auto* n = obj.get(key);
            return (n && !n->is_null()) ? n : nullptr;
        };
        if (const auto* fill = get_nn("fill")) {
            style.fill = parse_paint_prop(*fill, true);
        }
        if (const auto* fr = get_nn("fill_rule")) {
            style.fill_rule = parse_fill_rule(*fr);
        }

        const auto* nested_stroke = get_nn("stroke");
        bool has_flat_stroke = false;
        ir::StrokeIR flat_stroke = parse_flat_stroke_fields(obj, has_flat_stroke);

        if (nested_stroke && has_flat_stroke) {
            diags_.add_error("E203",
                             "cannot mix nested 'stroke' object with flat 'stroke.*' fields",
                             obj.span);
        } else if (nested_stroke) {
            if (nested_stroke->is_string()) {
                diags_.add_error(
                    "E203",
                    "'stroke' must be an object (hint: object fields cannot be quoted strings in "
                    "tabular style_collection rows; use 'kind: style' or object-map 'styles:')",
                    nested_stroke->span);
            } else {
                style.stroke = parse_stroke(*nested_stroke);
            }
        } else if (has_flat_stroke) {
            style.stroke = std::move(flat_stroke);
        }

        if (const auto* opacity = get_nn("opacity")) {
            style.opacity = parse_number_prop(*opacity);
        }
        if (const auto* font = get_nn("font"); font && font->is_string()) {
            style.font = font->as_string();
        }
        if (const auto* size = get_nn("size")) {
            style.font_size = parse_length_prop(*size);
        }
        if (const auto* ta = get_nn("text_align")) {
            style.text_align = parse_text_align(*ta);
        }
        if (const auto* wr = get_nn("wrap")) {
            style.wrap = parse_text_wrap(*wr);
        }
        if (const auto* lh = get_nn("line_height")) {
            style.line_height = parse_number_prop(*lh);
        }
        if (const auto* ls = get_nn("letter_spacing")) {
            style.letter_spacing = parse_number_prop(*ls);
        }
        if (const auto* it = get_nn("italic")) {
            style.italic = parse_italic_prop(*it);
        }
        if (const auto* tb = get_nn("text_baseline")) {
            style.text_baseline = parse_text_baseline(*tb);
        }
        if (const auto* bo = get_nn("baseline_offset")) {
            style.baseline_offset = parse_length_prop(*bo);
        }
        if (const auto* tbx = get_nn("text_box")) {
            style.text_box = parse_text_box(*tbx);
        }
        if (const auto* effs = get_nn("effects")) {
            if (effs->is_string()) {
                diags_.add_error(
                    "E221",
                    "'effects' must be a list of effect objects (hint: list fields cannot be "
                    "quoted strings in tabular style_collection rows; use 'kind: style' or "
                    "object-map 'styles:')",
                    effs->span);
            } else {
                style.effects = parse_effects_list(*effs);
            }
        }
        if (const auto* bl = get_nn("blend")) {
            style.blend = parse_blend_mode(*bl);
        }
        return style;
    }

    void load_styles(const fs::path& dir, ir::ProjectIR& project) {
        std::unordered_map<std::string, SourceSpan> seen;
        auto register_style = [&](ir::StyleIR style) {
            if (auto it = seen.find(style.id); it != seen.end()) {
                diags_.add_error("E202", "duplicate style id '" + style.id + "'", style.span,
                                 {DiagnosticNote{"first defined here", it->second}});
                return;
            }
            seen.emplace(style.id, style.span);
            project.styles.push_back(std::move(style));
        };

        for (const auto& file : collect_toon_files(dir, false)) {
            auto doc_res = toon::parse_file(file);
            diags_.append(doc_res.take_diagnostics());
            if (!doc_res.has_value()) {
                continue;
            }
            const auto& root = doc_res.value();
            const std::string stem = file.stem().string();
            const auto* kind = root.get("kind");
            if (!kind || !kind->is_string()) {
                diags_.add_error("E203", "style file must declare 'kind: style' or 'style_collection'",
                                 root.span);
                continue;
            }

            if (kind->as_string() == "style") {
                register_style(parse_style_obj(stem, root, ir::style_schema()));
            } else if (kind->as_string() == "style_collection") {
                ir::validate_object_keys(root, ir::style_collection_schema(), diags_);
                const auto* styles = root.get("styles");
                if (!styles) {
                    diags_.add_error("E203", "style_collection requires 'styles'", root.span);
                    continue;
                }
                if (styles->is_object()) {
                    for (const auto& f : styles->as_object()) {
                        register_style(
                            parse_style_obj(stem + "." + f.key, f.value, ir::style_entry_schema()));
                    }
                } else if (styles->is_array()) {
                    for (const auto& row : styles->as_array()) {
                        const auto* sid = row.get("id");
                        if (!sid || !sid->is_string()) {
                            diags_.add_error("E203", "style_collection row requires 'id'", row.span);
                            continue;
                        }
                        register_style(parse_style_obj(stem + "." + sid->as_string(), row,
                                                       ir::style_row_schema()));
                    }
                }
            } else {
                diags_.add_error("E203", "unknown style file kind '" + kind->as_string() + "'",
                                 kind->span);
            }
        }
    }

    static std::optional<double> parse_angle_deg_literal(const toon::DocNode& n) {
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

    std::vector<std::string> parse_string_list(const toon::DocNode& node,
                                               std::string_view field_name) {
        std::vector<std::string> out;
        if (!node.is_array()) {
            diags_.add_error("E221", "'" + std::string(field_name) + "' must be an array of strings",
                             node.span);
            return out;
        }
        for (const auto& item : node.as_array()) {
            if (!item.is_string() || item.as_string().empty()) {
                diags_.add_error("E221",
                                 "'" + std::string(field_name) +
                                     "' entries must be non-empty strings",
                                 item.span);
                continue;
            }
            out.push_back(item.as_string());
        }
        return out;
    }

    std::optional<std::pair<double, double>> parse_recommended_width(const toon::DocNode& node) {
        if (!node.is_array() || node.as_array().size() != 2 || !node.as_array()[0].is_number() ||
            !node.as_array()[1].is_number()) {
            diags_.add_error("E221", "'recommended_width' must be a 2-number array [min, max]",
                             node.span);
            return std::nullopt;
        }
        const double mn = node.as_array()[0].as_number();
        const double mx = node.as_array()[1].as_number();
        if (mn <= 0.0 || mx < mn) {
            diags_.add_error("E221", "'recommended_width' requires 0 < min <= max", node.span);
            return std::nullopt;
        }
        return std::make_pair(mn, mx);
    }

    std::optional<ir::BrushInterpolation> parse_brush_interpolation(const toon::DocNode& node) {
        if (!node.is_string()) {
            diags_.add_error("E221", "brush 'interpolation' must be 'smooth' or 'linear'",
                             node.span);
            return std::nullopt;
        }
        const std::string& s = node.as_string();
        if (s == "smooth") return ir::BrushInterpolation::Smooth;
        if (s == "linear") return ir::BrushInterpolation::Linear;
        diags_.add_error(
            "E221", "unknown brush interpolation '" + s + "' (expected 'smooth' or 'linear')",
            node.span);
        return std::nullopt;
    }

    std::optional<ir::ArtBrushBodyMode> parse_art_brush_body_mode(const toon::DocNode& node) {
        if (!node.is_string()) {
            diags_.add_error("E221", "art brush 'body_mode' must be 'stretch' or 'repeat'",
                             node.span);
            return std::nullopt;
        }
        const std::string& s = node.as_string();
        if (s == "stretch") return ir::ArtBrushBodyMode::Stretch;
        if (s == "repeat") return ir::ArtBrushBodyMode::Repeat;
        diags_.add_error(
            "E221", "unknown art brush body_mode '" + s + "' (expected 'stretch' or 'repeat')",
            node.span);
        return std::nullopt;
    }

    bool parse_brush_variant_fields(const toon::DocNode& obj, ir::BrushType btype,
                                    ir::BrushVariantIR& var) {
        var.span = obj.span;
        bool ok = true;

        if (const auto* interp = obj.get("interpolation")) {
            if (auto pi = parse_brush_interpolation(*interp)) var.interpolation = *pi;
            else ok = false;
        }
        if (const auto* bm = obj.get("body_mode")) {
            if (auto pb = parse_art_brush_body_mode(*bm)) var.body_mode = *pb;
            else ok = false;
        }
        if (const auto* cs = obj.get("cap_start")) {
            if (!cs->is_number() || cs->as_number() < 0.0) {
                diags_.add_error("E221", "art brush 'cap_start' must be a number >= 0", cs->span);
                ok = false;
            } else {
                var.cap_start = cs->as_number();
            }
        }
        if (const auto* ce = obj.get("cap_end")) {
            if (!ce->is_number() || ce->as_number() < 0.0) {
                diags_.add_error("E221", "art brush 'cap_end' must be a number >= 0", ce->span);
                ok = false;
            } else {
                var.cap_end = ce->as_number();
            }
        }
        if (var.cap_start + var.cap_end >= 0.95) {
            diags_.add_error("E221", "art brush 'cap_start + cap_end' must be < 0.95", obj.span);
            ok = false;
        }
        if (const auto* gs = obj.get("grain_scale")) {
            if (!gs->is_number() || gs->as_number() <= 0.0) {
                diags_.add_error("E221", "art brush 'grain_scale' must be > 0", gs->span);
                ok = false;
            } else {
                var.grain_scale = gs->as_number();
            }
        }

        if (btype == ir::BrushType::WidthProfile) {
            const auto* prof = obj.get("profile");
            if (!prof || !prof->is_array() || prof->as_array().size() < 2) {
                diags_.add_error("E221",
                                 "width_profile brush requires 'profile' table with at least 2 rows",
                                 prof ? prof->span : obj.span);
                return false;
            }
            double prev_t = -1.0;
            var.profile.clear();
            var.profile.reserve(prof->as_array().size());
            for (const auto& row : prof->as_array()) {
                if (!row.is_object()) {
                    diags_.add_error("E221", "brush profile row must be an object", row.span);
                    ok = false;
                    continue;
                }
                ir::validate_object_keys(row, ir::brush_profile_row_schema(), diags_);
                const auto* tn = row.get("t");
                if (!tn || !tn->is_number() || tn->as_number() < 0.0 || tn->as_number() > 1.0) {
                    diags_.add_error("E221", "brush profile 't' must be a number in [0, 1]",
                                     tn ? tn->span : row.span);
                    ok = false;
                    continue;
                }
                const double tval = tn->as_number();
                if (tval < prev_t - 1e-9) {
                    diags_.add_error("E221", "brush profile 't' values must be non-decreasing",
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
                    diags_.add_error(
                        "E221",
                        "brush profile row cannot mix 'width' with asymmetric 'left'/'right'",
                        row.span);
                    ok = false;
                } else if (wn) {
                    if (!wn->is_number() || wn->as_number() < 0.0) {
                        diags_.add_error("E221", "brush profile 'width' must be >= 0", wn->span);
                        ok = false;
                    } else {
                        sample.width = wn->as_number();
                    }
                } else if (ln || rn) {
                    if (ln) {
                        if (!ln->is_number() || ln->as_number() < 0.0) {
                            diags_.add_error("E221", "brush profile 'left' must be >= 0", ln->span);
                            ok = false;
                        } else {
                            sample.left = ln->as_number();
                        }
                    }
                    if (rn) {
                        if (!rn->is_number() || rn->as_number() < 0.0) {
                            diags_.add_error("E221", "brush profile 'right' must be >= 0",
                                             rn->span);
                            ok = false;
                        } else {
                            sample.right = rn->as_number();
                        }
                    }
                } else {
                    diags_.add_error(
                        "E221", "brush profile row requires 'width' or 'left'/'right'", row.span);
                    ok = false;
                }
                var.profile.push_back(std::move(sample));
            }
        } else if (btype == ir::BrushType::Calligraphic) {
            if (const auto* ang = obj.get("nib_angle")) {
                if (auto deg = parse_angle_deg_literal(*ang)) {
                    var.nib_angle_deg = *deg;
                } else {
                    diags_.add_error("E221", "calligraphic 'nib_angle' must be an angle or number",
                                     ang->span);
                    ok = false;
                }
            }
            if (const auto* rnd = obj.get("roundness")) {
                if (!rnd->is_number() || rnd->as_number() < 0.05 || rnd->as_number() > 1.0) {
                    diags_.add_error("E221",
                                     "calligraphic 'roundness' must be a number in [0.05, 1.0]",
                                     rnd->span);
                    ok = false;
                } else {
                    var.roundness = rnd->as_number();
                }
            }
        } else if (btype == ir::BrushType::ArtBrush) {
            const auto* sil = obj.get("silhouette");
            if (!sil || !sil->is_string() || sil->as_string().empty()) {
                diags_.add_error("E221", "art_brush requires non-empty 'silhouette' SVG path d",
                                 sil ? sil->span : obj.span);
                return false;
            }
            std::string perr;
            auto cmds = eval::parse_svg_path_d_checked(sil->as_string(), perr);
            if (!perr.empty() || cmds.empty()) {
                diags_.add_error("E221",
                                 "invalid art_brush 'silhouette' path: " +
                                     (perr.empty() ? "empty path" : perr),
                                 sil->span);
                return false;
            }
            var.silhouette_d = sil->as_string();
        }
        return ok;
    }

    void validate_brush_tags(const std::vector<std::string>& tags,
                             const std::unordered_set<std::string>& allowed_custom,
                             const SourceSpan& span) {
        for (const auto& t : tags) {
            if (!ir::is_canonical_brush_tag(t) && allowed_custom.count(t) == 0) {
                std::string msg = "unknown brush tag '" + t +
                                  "' (use a canonical tag or declare it in 'custom_tags: [";
                msg += t + "]')";
                diags_.add_error("E221", std::move(msg), span);
            }
        }
    }

    std::optional<ir::BrushIR> parse_brush_obj(std::string id, const toon::DocNode& obj,
                                               const ir::ObjectSchema& schema,
                                               const std::unordered_set<std::string>& parent_custom) {
        if (!obj.is_object()) {
            diags_.add_error("E203", "brush entry must be an object", obj.span);
            return std::nullopt;
        }
        ir::validate_object_keys(obj, schema, diags_);

        ir::BrushIR brush;
        brush.id = std::move(id);
        brush.span = obj.span;

        const auto* tn = obj.get("type");
        if (!tn || !tn->is_string()) {
            diags_.add_error("E203", "brush '" + brush.id + "' requires 'type'", obj.span);
            return std::nullopt;
        }
        const std::string& tstr = tn->as_string();
        if (tstr == "width_profile") brush.type = ir::BrushType::WidthProfile;
        else if (tstr == "calligraphic") brush.type = ir::BrushType::Calligraphic;
        else if (tstr == "art_brush") brush.type = ir::BrushType::ArtBrush;
        else {
            diags_.add_error("E221",
                             "unknown brush type '" + tstr +
                                 "' (expected 'width_profile', 'calligraphic', or 'art_brush')",
                             tn->span);
            return std::nullopt;
        }

        const auto* mn = obj.get("medium");
        if (!mn || !mn->is_string()) {
            diags_.add_error("E203", "brush '" + brush.id + "' requires 'medium'", obj.span);
            return std::nullopt;
        }
        if (auto med = ir::parse_brush_medium(mn->as_string())) {
            brush.medium = *med;
        } else {
            diags_.add_error(
                "E221",
                "unknown brush medium '" + mn->as_string() +
                    "' (expected ink, pen, marker, pencil, charcoal, paint, pastel, or geometric)",
                mn->span);
        }

        std::unordered_set<std::string> allowed_custom = parent_custom;
        if (const auto* ct = obj.get("custom_tags")) {
            brush.custom_tags = parse_string_list(*ct, "custom_tags");
            for (const auto& t : brush.custom_tags) allowed_custom.insert(t);
        }
        if (const auto* tg = obj.get("tags")) {
            brush.tags = parse_string_list(*tg, "tags");
            validate_brush_tags(brush.tags, allowed_custom, tg->span);
        }
        if (const auto* rw = obj.get("recommended_width")) {
            brush.recommended_width = parse_recommended_width(*rw);
        }
        if (const auto* desc = obj.get("description"); desc && desc->is_string()) {
            brush.description = desc->as_string();
        }

        ir::BrushVariantIR defaults;
        if (const auto* interp = obj.get("interpolation")) {
            if (auto pi = parse_brush_interpolation(*interp)) defaults.interpolation = *pi;
        }
        if (const auto* bm = obj.get("body_mode")) {
            if (auto pb = parse_art_brush_body_mode(*bm)) defaults.body_mode = *pb;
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
        const bool has_top_geom =
            obj.get("profile") != nullptr || obj.get("silhouette") != nullptr;
        if (variants && has_top_geom) {
            diags_.add_error(
                "E221",
                "brush '" + brush.id +
                    "' cannot mix top-level 'profile'/'silhouette' with 'variants'",
                variants->span);
            return std::nullopt;
        }
        if (variants) {
            if (!variants->is_array() || variants->as_array().empty()) {
                diags_.add_error("E221",
                                 "brush '" + brush.id + "' 'variants' must be a non-empty list",
                                 variants->span);
                return std::nullopt;
            }
            for (const auto& vnode : variants->as_array()) {
                if (!vnode.is_object()) {
                    diags_.add_error("E221", "brush variant must be an object", vnode.span);
                    continue;
                }
                ir::validate_object_keys(vnode, ir::brush_variant_schema(), diags_);
                ir::BrushVariantIR var = defaults;
                if (parse_brush_variant_fields(vnode, brush.type, var)) {
                    brush.variants.push_back(std::move(var));
                }
            }
        } else {
            ir::BrushVariantIR single = defaults;
            if (parse_brush_variant_fields(obj, brush.type, single)) {
                brush.variants.push_back(std::move(single));
            }
        }

        return brush;
    }

    void load_brushes(const fs::path& dir, ir::ProjectIR& project) {
        std::unordered_map<std::string, SourceSpan> seen;
        auto check_dup = [&](const std::string& id, const SourceSpan& span) -> bool {
            if (auto it = seen.find(id); it != seen.end()) {
                diags_.add_error("E202", "duplicate brush id '" + id + "'", span,
                                 {DiagnosticNote{"first defined here", it->second}});
                return false;
            }
            seen.emplace(id, span);
            return true;
        };

        for (const auto& file : collect_toon_files(dir, true)) {
            auto doc_res = toon::parse_file(file);
            diags_.append(doc_res.take_diagnostics());
            if (!doc_res.has_value()) continue;

            const auto& root = doc_res.value();
            std::error_code ec;
            fs::path rel = fs::relative(file, dir, ec);
            if (ec || rel.empty()) rel = file.filename();
            rel.replace_extension("");
            const std::string stem = rel.generic_string();

            const auto* kind = root.get("kind");
            if (!kind || !kind->is_string()) {
                diags_.add_error(
                    "E203",
                    "brush file must declare 'kind: brush', 'brush_collection', or 'brush_group'",
                    root.span);
                continue;
            }

            if (kind->as_string() == "brush") {
                if (auto b = parse_brush_obj(stem, root, ir::brush_schema(), {})) {
                    if (check_dup(b->id, b->span)) {
                        project.brushes.push_back(std::move(*b));
                    }
                }
            } else if (kind->as_string() == "brush_collection") {
                ir::validate_object_keys(root, ir::brush_collection_schema(), diags_);
                std::unordered_set<std::string> shared_custom;
                if (const auto* ct = root.get("custom_tags")) {
                    for (const auto& t : parse_string_list(*ct, "custom_tags")) {
                        shared_custom.insert(t);
                    }
                }
                const auto* brushes = root.get("brushes");
                if (!brushes || !brushes->is_object()) {
                    diags_.add_error("E203", "brush_collection requires object 'brushes'",
                                     brushes ? brushes->span : root.span);
                    continue;
                }
                for (const auto& f : brushes->as_object()) {
                    if (auto b = parse_brush_obj(stem + "." + f.key, f.value,
                                                 ir::brush_entry_schema(), shared_custom)) {
                        if (check_dup(b->id, b->span)) {
                            project.brushes.push_back(std::move(*b));
                        }
                    }
                }
            } else if (kind->as_string() == "brush_group") {
                ir::validate_object_keys(root, ir::brush_group_schema(), diags_);
                ir::BrushGroupIR grp;
                grp.id = stem;
                grp.span = root.span;

                const auto* members = root.get("brushes");
                if (!members) {
                    diags_.add_error("E203", "brush_group '" + stem + "' requires 'brushes'",
                                     root.span);
                    continue;
                }
                grp.brushes = parse_string_list(*members, "brushes");
                if (grp.brushes.empty()) {
                    diags_.add_error("E221",
                                     "brush_group '" + stem + "' 'brushes' list cannot be empty",
                                     members->span);
                    continue;
                }
                if (const auto* mn = root.get("medium"); mn && mn->is_string()) {
                    if (auto med = ir::parse_brush_medium(mn->as_string())) {
                        grp.medium = *med;
                    } else {
                        diags_.add_error("E221", "unknown brush medium '" + mn->as_string() + "'",
                                         mn->span);
                    }
                }
                std::unordered_set<std::string> allowed_custom;
                if (const auto* ct = root.get("custom_tags")) {
                    grp.custom_tags = parse_string_list(*ct, "custom_tags");
                    for (const auto& t : grp.custom_tags) allowed_custom.insert(t);
                }
                if (const auto* tg = root.get("tags")) {
                    grp.tags = parse_string_list(*tg, "tags");
                    validate_brush_tags(grp.tags, allowed_custom, tg->span);
                }
                if (const auto* rw = root.get("recommended_width")) {
                    grp.recommended_width = parse_recommended_width(*rw);
                }
                if (const auto* desc = root.get("description"); desc && desc->is_string()) {
                    grp.description = desc->as_string();
                }
                if (check_dup(grp.id, grp.span)) {
                    project.brush_groups.push_back(std::move(grp));
                }
            } else {
                diags_.add_error("E203", "unknown brush file kind '" + kind->as_string() + "'",
                                 kind->span);
            }
        }
    }

    std::optional<ir::FontDeclIR> parse_font_entry(std::string id, const toon::DocNode& obj,
                                                   const ir::ObjectSchema& schema) {
        ir::FontDeclIR font;
        font.id = std::move(id);
        font.span = obj.span;
        ir::validate_object_keys(obj, schema, diags_);

        const auto* src = obj.get("source");
        if (!src || !src->is_string()) {
            diags_.add_error("E203", "font entry requires 'source' ('file' or 'system')", obj.span);
            return std::nullopt;
        }
        if (src->as_string() == "file") {
            font.source = ir::FontSource::File;
            const auto* p = obj.get("path");
            if (!p || !p->is_string()) {
                diags_.add_error("E203", "file font requires 'path'", obj.span);
                return std::nullopt;
            }
            font.path = p->as_string();
        } else if (src->as_string() == "system") {
            font.source = ir::FontSource::System;
            const auto* fam = obj.get("family");
            if (!fam || !fam->is_string()) {
                diags_.add_error("E203", "system font requires 'family'", obj.span);
                return std::nullopt;
            }
            font.family = fam->as_string();
        } else {
            diags_.add_error("E203", "unknown font source '" + src->as_string() + "'", src->span);
            return std::nullopt;
        }

        if (const auto* w = obj.get("weight"); w && w->is_int() && w->as_int() > 0) {
            font.weight = static_cast<uint32_t>(w->as_int());
        }
        if (const auto* it = obj.get("italic"); it && it->is_bool()) {
            font.italic = it->as_bool();
        }
        return font;
    }

    void load_fonts(const fs::path& dir, ir::ProjectIR& project) {
        std::unordered_map<std::string, SourceSpan> seen;
        auto register_font = [&](ir::FontDeclIR font) {
            if (auto it = seen.find(font.id); it != seen.end()) {
                diags_.add_error("E202", "duplicate font id '" + font.id + "'", font.span,
                                 {DiagnosticNote{"first defined here", it->second}});
                return;
            }
            seen.emplace(font.id, font.span);
            project.fonts.push_back(std::move(font));
        };

        for (const auto& file : collect_toon_files(dir, false)) {
            auto doc_res = toon::parse_file(file);
            diags_.append(doc_res.take_diagnostics());
            if (!doc_res.has_value()) {
                continue;
            }
            const auto& root = doc_res.value();
            const std::string stem = file.stem().string();
            const auto* kind = root.get("kind");
            if (!kind || !kind->is_string()) {
                diags_.add_error("E203", "font file must declare 'kind: font' or 'font_collection'",
                                 root.span);
                continue;
            }

            if (kind->as_string() == "font") {
                if (auto f = parse_font_entry(stem, root, ir::font_file_schema())) {
                    register_font(std::move(*f));
                }
            } else if (kind->as_string() == "font_collection") {
                ir::validate_object_keys(root, ir::font_collection_schema(), diags_);
                const auto* fonts = root.get("fonts");
                if (!fonts || !fonts->is_array()) {
                    diags_.add_error("E203", "font_collection requires tabular/array 'fonts'",
                                     root.span);
                    continue;
                }
                for (const auto& row : fonts->as_array()) {
                    const auto* fid = row.get("id");
                    if (!fid || !fid->is_string()) {
                        diags_.add_error("E203", "font_collection row requires 'id'", row.span);
                        continue;
                    }
                    if (auto f = parse_font_entry(stem + "." + fid->as_string(), row,
                                                  ir::font_row_schema())) {
                        register_font(std::move(*f));
                    }
                }
            } else {
                diags_.add_error("E203", "unknown font file kind '" + kind->as_string() + "'",
                                 kind->span);
            }
        }
    }

    std::vector<ir::AnchorDeclIR> parse_anchors(const toon::DocNode& anchors_node) {
        std::vector<ir::AnchorDeclIR> out;
        if (!anchors_node.is_object()) {
            diags_.add_error("E214", "'anchors' must be an object mapping name -> [x, y]",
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
                diags_.add_error(
                    "E214",
                    "anchor '" + f.key + "' must be a 2-element coordinate array [x, y] or $var",
                    f.value.span);
                continue;
            }
            const auto& arr = f.value.as_array();
            out.push_back(ir::AnchorDeclIR{
                f.key,
                parse_length_prop(arr[0]),
                parse_length_prop(arr[1]),
                f.key_span,
            });
        }
        return out;
    }

    std::optional<ir::AnchorLinkIR> parse_anchor_link(const toon::DocNode& link_node,
                                                      ir::AnchorMode mode) {
        if (!link_node.is_object()) {
            diags_.add_error("E214", "anchor constraint ('pin'/'attach') must be an object",
                             link_node.span);
            return std::nullopt;
        }
        ir::validate_object_keys(link_node, ir::anchor_link_schema(), diags_);
        ir::AnchorLinkIR link;
        link.mode = mode;
        link.span = link_node.span;
        link.self_anchor = (mode == ir::AnchorMode::Pin) ? "top-left" : "origin";

        if (const auto* self = link_node.get("self"); self && self->is_string()) {
            link.self_anchor = self->as_string();
        }

        const auto* target = link_node.get("target");
        if (!target || !target->is_string()) {
            diags_.add_error("E214", "anchor constraint requires 'target: <node_id>.<anchor>'",
                             link_node.span);
            return std::nullopt;
        }

        const std::string& tstr = target->as_string();
        const size_t dot = tstr.rfind('.');
        bool bad_segments = (dot == std::string::npos || dot == 0 || dot + 1 >= tstr.size());
        if (!bad_segments) {
            if (tstr.front() == '.' || tstr.find("..") != std::string::npos) {
                bad_segments = true;
            }
        }
        if (bad_segments) {
            diags_.add_error("E214",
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
                diags_.add_error("E214",
                                 "anchor 'offset' must be a 2-element array [dx, dy] or $point_var",
                                 offset->span);
            } else {
                link.offset_x = parse_length_prop(offset->as_array()[0]);
                link.offset_y = parse_length_prop(offset->as_array()[1]);
            }
        }

        return link;
    }

    std::vector<ir::ParamBindingIR> parse_with_bindings(const toon::DocNode& with_node) {
        std::vector<ir::ParamBindingIR> out;
        if (!with_node.is_object()) {
            diags_.add_error("E203", "'with' must be a key-value object", with_node.span);
            return out;
        }
        for (const auto& f : with_node.as_object()) {
            out.push_back(ir::ParamBindingIR{
                f.key,
                ir::RawExpr{node_to_raw_text(f.value), f.value.span},
                f.key_span,
            });
        }
        return out;
    }

    std::vector<ir::SlotBindingIR> parse_slot_bindings(
        const toon::DocNode& slots_node, std::unordered_map<std::string, SourceSpan>& seen_ids) {
        std::vector<ir::SlotBindingIR> out;
        if (!slots_node.is_object()) {
            diags_.add_error("E203", "'slots' must be an object mapping slot name -> node list",
                             slots_node.span);
            return out;
        }
        for (const auto& f : slots_node.as_object()) {
            if (!f.value.is_array()) {
                diags_.add_error("E203", "slot '" + f.key + "' must contain a list of nodes",
                                 f.value.span);
                continue;
            }
            ir::SlotBindingIR binding;
            binding.name = f.key;
            binding.span = f.key_span;
            binding.nodes = parse_node_list(f.value, seen_ids);
            out.push_back(std::move(binding));
        }
        return out;
    }

    std::optional<ir::PathDataIR> parse_path_data(const toon::DocNode& node) {
        const auto* d_field = node.get("d");
        const auto* cmds_field = node.get("commands");
        const auto* pts_field = node.get("points");
        const auto* segs_field = node.get("segments");
        const auto* curve_field = node.get("curve");
        const auto* closed_field = node.get("closed");

        const int mode_count = (d_field ? 1 : 0) + (cmds_field ? 1 : 0) + (pts_field ? 1 : 0) +
                               (segs_field ? 1 : 0);
        if (mode_count > 1) {
            diags_.add_error(
                "E212",
                "path node cannot mix geometry modes ('d', 'commands', 'points', 'segments' are "
                "mutually exclusive)",
                node.span);
            return std::nullopt;
        }
        if (mode_count == 0) {
            diags_.add_error("E212",
                             "path node requires one of 'd', 'commands', 'points', or 'segments'",
                             node.span);
            return std::nullopt;
        }

        if (curve_field && !pts_field) {
            diags_.add_error("E212", "path 'curve' is only valid with 'points'", curve_field->span);
        }
        if (closed_field && !pts_field && !segs_field) {
            diags_.add_error("E212", "path 'closed' is only valid with 'points' or 'segments'",
                             closed_field->span);
        }

        bool closed = false;
        if (closed_field) {
            if (closed_field->is_bool()) {
                closed = closed_field->as_bool();
            } else {
                diags_.add_error("E212", "path 'closed' must be a boolean", closed_field->span);
            }
        }

        if (d_field) {
            if (!d_field->is_string()) {
                diags_.add_error("E212", "path 'd' must be a string", d_field->span);
                return std::nullopt;
            }
            return ir::PathDataIR{parse_string_prop(*d_field), d_field->span};
        }

        if (cmds_field) {
            if (!cmds_field->is_array()) {
                diags_.add_error("E212", "path 'commands' must be a tabular array",
                                 cmds_field->span);
                return std::nullopt;
            }

            std::vector<ir::PathCommandIR> cmds;
            cmds.reserve(cmds_field->as_array().size());
            for (const auto& row : cmds_field->as_array()) {
                ir::validate_object_keys(row, ir::path_command_row_schema(), diags_);
                const auto* op_node = row.get("op");
                if (!op_node || !op_node->is_string() || op_node->as_string().size() != 1) {
                    diags_.add_error("E212", "path command row requires single-character 'op'",
                                     row.span);
                    continue;
                }
                ir::PathCommandIR cmd;
                cmd.op = op_node->as_string()[0];
                cmd.span = row.span;
                if (const auto* v = row.get("x1")) cmd.x1 = parse_number_prop(*v);
                if (const auto* v = row.get("y1")) cmd.y1 = parse_number_prop(*v);
                if (const auto* v = row.get("x2")) cmd.x2 = parse_number_prop(*v);
                if (const auto* v = row.get("y2")) cmd.y2 = parse_number_prop(*v);
                if (const auto* v = row.get("x")) cmd.x = parse_number_prop(*v);
                if (const auto* v = row.get("y")) cmd.y = parse_number_prop(*v);
                cmds.push_back(std::move(cmd));
            }
            return ir::PathDataIR{std::move(cmds), cmds_field->span};
        }

        if (pts_field) {
            if (!pts_field->is_array()) {
                diags_.add_error("E212", "path 'points' must be a table or list of points",
                                 pts_field->span);
                return std::nullopt;
            }
            ir::PathPointsIR ppts;
            ppts.closed = closed;
            ppts.span = pts_field->span;
            if (curve_field) {
                if (!curve_field->is_string()) {
                    diags_.add_error("E212", "path 'curve' must be 'smooth' or 'polyline'",
                                     curve_field->span);
                } else if (curve_field->as_string() == "smooth") {
                    ppts.curve = ir::PathCurveMode::Smooth;
                } else if (curve_field->as_string() == "polyline") {
                    ppts.curve = ir::PathCurveMode::Polyline;
                } else {
                    diags_.add_error("E212",
                                     "unknown path curve mode '" + curve_field->as_string() +
                                         "' (expected 'smooth' or 'polyline')",
                                     curve_field->span);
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
                    ir::validate_object_keys(row, ir::path_point_row_schema(), diags_);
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
                            diags_.add_error("E212",
                                             "path point 'point' must be a $point_var reference",
                                             pref->span);
                        } else {
                            pt.point_ref = ir::RawExpr{pref->as_string(), pref->span};
                        }
                    } else if (xn && !xn->is_null() && yn && !yn->is_null()) {
                        pt.x = parse_length_prop(*xn);
                        pt.y = parse_length_prop(*yn);
                    } else {
                        diags_.add_error("E212",
                                         "path point row requires 'x' and 'y' (or 'point: $var')",
                                         row.span);
                        continue;
                    }
                    if (const auto* v = row.get("in_x"); v && !v->is_null()) {
                        pt.in_x = parse_length_prop(*v);
                    }
                    if (const auto* v = row.get("in_y"); v && !v->is_null()) {
                        pt.in_y = parse_length_prop(*v);
                    }
                    if (const auto* v = row.get("out_x"); v && !v->is_null()) {
                        pt.out_x = parse_length_prop(*v);
                    }
                    if (const auto* v = row.get("out_y"); v && !v->is_null()) {
                        pt.out_y = parse_length_prop(*v);
                    }
                } else {
                    diags_.add_error("E212",
                                     "path point entry must be a row object, [x, y], or $point_var",
                                     row.span);
                    continue;
                }
                if (!seen_pids.insert(pt.id).second) {
                    diags_.add_error("E212", "duplicate path point id '" + pt.id + "'", pt.span);
                }
                ppts.points.push_back(std::move(pt));
            }
            if (ppts.points.size() < 2) {
                diags_.add_error("E212", "path 'points' requires at least 2 points",
                                 pts_field->span);
                return std::nullopt;
            }
            return ir::PathDataIR{std::move(ppts), pts_field->span};
        }

        // segments:
        if (!segs_field->is_array() || segs_field->as_array().empty()) {
            diags_.add_error("E212", "path 'segments' must be a non-empty list of segment objects",
                             segs_field->span);
            return std::nullopt;
        }
        ir::PathSegmentsIR psegs;
        psegs.closed = closed;
        psegs.span = segs_field->span;
        for (const auto& item : segs_field->as_array()) {
            if (!item.is_object()) {
                diags_.add_error("E212", "path segment entry must be an object", item.span);
                continue;
            }
            ir::validate_object_keys(item, ir::path_segment_schema(), diags_);
            const auto* ref = item.get("ref");
            if (!ref || !ref->is_string()) {
                diags_.add_error("E212", "path segment requires string field 'ref'", item.span);
                continue;
            }
            ir::PathSegmentIR seg;
            seg.ref = parse_string_prop(*ref);
            seg.span = item.span;
            if (const auto* rev = item.get("reverse")) {
                seg.reverse = parse_bool_prop(*rev);
            }
            if (const auto* rng = item.get("range")) {
                if (!rng->is_array() || rng->as_array().size() != 2) {
                    diags_.add_error("E212", "path segment 'range' must be [start, end]", rng->span);
                } else {
                    seg.range_start = parse_length_prop(rng->as_array()[0]);
                    seg.range_end = parse_length_prop(rng->as_array()[1]);
                }
            }
            psegs.segments.push_back(std::move(seg));
        }
        if (psegs.segments.empty()) {
            return std::nullopt;
        }
        return ir::PathDataIR{std::move(psegs), segs_field->span};
    }

    std::vector<ir::NodeIR> parse_node_list(const toon::DocNode& list_node,
                                            std::unordered_map<std::string, SourceSpan>& seen_ids) {
        std::vector<ir::NodeIR> out;
        if (!list_node.is_array()) {
            diags_.add_error("E203", "expected a list of nodes", list_node.span);
            return out;
        }
        for (const auto& item : list_node.as_array()) {
            if (auto parsed = parse_node(item, seen_ids)) {
                out.push_back(std::move(*parsed));
            }
        }
        return out;
    }

    std::optional<ir::NodeIR> parse_node(const toon::DocNode& obj,
                                         std::unordered_map<std::string, SourceSpan>& seen_ids) {
        if (!obj.is_object()) {
            diags_.add_error("E203", "node entry must be an object", obj.span);
            return std::nullopt;
        }

        ir::NodeIR node;
        node.span = obj.span;

        if (const auto* id_field = obj.find_field("id")) {
            node.id = node_to_raw_text(id_field->value);
            if (!node.id.empty()) {
                if (auto it = seen_ids.find(node.id); it != seen_ids.end()) {
                    diags_.add_error("E216", "duplicate node id '" + node.id + "'",
                                     id_field->value.span,
                                     {DiagnosticNote{"first defined here", it->second}});
                } else {
                    seen_ids.emplace(node.id, id_field->value.span);
                }
            }
        }

        // Common transform / style fields.
        if (const auto* v = obj.get("x")) node.x = parse_length_prop(*v);
        if (const auto* v = obj.get("y")) node.y = parse_length_prop(*v);
        if (const auto* v = obj.get("origin")) node.origin = parse_origin(*v);
        if (const auto* v = obj.get("rotate")) node.rotate = parse_angle_prop(*v);
        if (const auto* v = obj.get("scale")) node.scale = parse_number_prop(*v);
        if (const auto* v = obj.get("scale_x")) node.scale_x = parse_number_prop(*v);
        if (const auto* v = obj.get("scale_y")) node.scale_y = parse_number_prop(*v);
        if (const auto* v = obj.get("opacity")) node.opacity = parse_number_prop(*v);
        if (const auto* v = obj.get("visible")) node.visible = parse_bool_prop(*v);
        if (const auto* v = obj.get("style"); v && v->is_string()) node.style_ref = v->as_string();
        if (const auto* effs = obj.get("effects")) {
            node.effects = parse_effects_list(*effs);
        }
        if (const auto* defs = obj.get("deform")) {
            node.deforms = parse_deforms_list(*defs);
        }
        if (const auto* bl = obj.get("blend")) {
            node.blend = parse_blend_mode(*bl);
        }
        if (const auto* m = obj.get("mask")) {
            if (!m->is_object()) {
                diags_.add_error("E221", "'mask' must be an object with 'node' and optional 'method'",
                                 m->span);
            } else {
                ir::validate_object_keys(*m, ir::mask_schema(), diags_);
                const auto* mnode = m->get("node");
                if (!mnode || !mnode->is_object()) {
                    diags_.add_error("E221", "'mask' requires object field 'node'", m->span);
                } else if (auto parsed_mask_node = parse_node(*mnode, seen_ids)) {
                    ir::MaskIR mir;
                    mir.method = parse_mask_method(m->get("method"));
                    mir.node = std::make_shared<ir::NodeIR>(std::move(*parsed_mask_node));
                    mir.span = m->span;
                    node.mask = std::move(mir);
                }
            }
        }
        if (const auto* v = obj.get("anchors")) {
            node.anchors = parse_anchors(*v);
        }

        const auto* pin = obj.get("pin");
        const auto* attach = obj.get("attach");
        if (pin && attach) {
            diags_.add_error("E213", "node cannot specify both 'pin' and 'attach'", obj.span);
        } else if (pin) {
            node.anchor_link = parse_anchor_link(*pin, ir::AnchorMode::Pin);
        } else if (attach) {
            node.anchor_link = parse_anchor_link(*attach, ir::AnchorMode::Attach);
        }

        const auto* type_node = obj.get("type");
        if (!type_node || !type_node->is_string()) {
            diags_.add_error("E210", "node requires string field 'type'", obj.span);
            return std::nullopt;
        }
        const std::string& type = type_node->as_string();
        if (const ir::ObjectSchema* nschema = ir::node_schema(type)) {
            ir::validate_object_keys(obj, *nschema, diags_);
        }

        if (const auto* clip = obj.get("clip")) {
            if (clip->is_bool()) {
                if (type != "group") {
                    diags_.add_error(
                        "E221",
                        "'clip: true/false' is only supported on 'group' nodes (use 'clip: { "
                        "type: ... }' for shape clipping)",
                        clip->span);
                }
            } else if (clip->is_object()) {
                if (auto parsed_clip = parse_node(*clip, seen_ids)) {
                    const bool is_shape =
                        std::holds_alternative<ir::RectIR>(parsed_clip->payload) ||
                        std::holds_alternative<ir::CircleIR>(parsed_clip->payload) ||
                        std::holds_alternative<ir::EllipseIR>(parsed_clip->payload) ||
                        std::holds_alternative<ir::PolygonIR>(parsed_clip->payload) ||
                        std::holds_alternative<ir::PathIR>(parsed_clip->payload);
                    if (!is_shape) {
                        diags_.add_error(
                            "E221",
                            "'clip' node must be a vector shape (rect, circle, ellipse, polygon, "
                            "or path)",
                            clip->span);
                    } else {
                        node.clip_node = std::make_shared<ir::NodeIR>(std::move(*parsed_clip));
                    }
                }
            } else if (clip->is_string()) {
                std::string_view sv = clip->as_string();
                while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t')) {
                    sv.remove_prefix(1);
                }
                while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t')) {
                    sv.remove_suffix(1);
                }
                if (sv.find('$') == std::string_view::npos && !sv.starts_with('#')) {
                    diags_.add_error("E221",
                                     "'clip' string must be a live '#node_id' reference",
                                     clip->span);
                } else {
                    node.clip_ref = parse_string_prop(*clip);
                }
            } else {
                diags_.add_error(
                    "E221",
                    "'clip' must be a boolean (on group), a shape node object, or a live "
                    "'#node_id' reference",
                    clip->span);
            }
        }

        if (type == "rect") {
            const auto* w = obj.get("width");
            const auto* h = obj.get("height");
            if (!w || !h) {
                diags_.add_error("E211", "rect node requires 'width' and 'height'", obj.span);
                return std::nullopt;
            }
            ir::RectIR r;
            r.width = parse_length_prop(*w);
            r.height = parse_length_prop(*h);
            if (const auto* rx = obj.get("rx")) r.rx = parse_length_prop(*rx);
            if (const auto* ry = obj.get("ry")) r.ry = parse_length_prop(*ry);
            if (const auto* fill = obj.get("fill")) r.fill = parse_paint_prop(*fill, true);
            if (const auto* stroke = obj.get("stroke")) r.stroke = parse_stroke(*stroke);
            node.payload = std::move(r);
        } else if (type == "circle") {
            const auto* r = obj.get("r");
            if (!r) {
                diags_.add_error("E211", "circle node requires 'r'", obj.span);
                return std::nullopt;
            }
            ir::CircleIR c;
            c.r = parse_length_prop(*r);
            if (const auto* fill = obj.get("fill")) c.fill = parse_paint_prop(*fill, true);
            if (const auto* stroke = obj.get("stroke")) c.stroke = parse_stroke(*stroke);
            node.payload = std::move(c);
        } else if (type == "ellipse") {
            const auto* rx = obj.get("rx");
            const auto* ry = obj.get("ry");
            if (!rx || !ry) {
                diags_.add_error("E211", "ellipse node requires 'rx' and 'ry'", obj.span);
                return std::nullopt;
            }
            ir::EllipseIR e;
            e.rx = parse_length_prop(*rx);
            e.ry = parse_length_prop(*ry);
            if (const auto* fill = obj.get("fill")) e.fill = parse_paint_prop(*fill, true);
            if (const auto* stroke = obj.get("stroke")) e.stroke = parse_stroke(*stroke);
            node.payload = std::move(e);
        } else if (type == "line") {
            const auto* x1 = obj.get("x1");
            const auto* y1 = obj.get("y1");
            const auto* x2 = obj.get("x2");
            const auto* y2 = obj.get("y2");
            if (!x1 || !y1 || !x2 || !y2) {
                diags_.add_error("E211", "line node requires 'x1', 'y1', 'x2', and 'y2'", obj.span);
                return std::nullopt;
            }
            ir::LineIR l;
            l.x1 = parse_length_prop(*x1);
            l.y1 = parse_length_prop(*y1);
            l.x2 = parse_length_prop(*x2);
            l.y2 = parse_length_prop(*y2);
            if (const auto* stroke = obj.get("stroke")) l.stroke = parse_stroke(*stroke);
            node.payload = std::move(l);
        } else if (type == "polygon") {
            const auto* pts = obj.get("points");
            if (!pts || !pts->is_array()) {
                diags_.add_error("E211", "polygon node requires 'points' array", obj.span);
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
                                                       parse_length_prop(pt.as_array()[1]),
                                                       pt.span});
                } else if (pt.is_object() && pt.get("x") && pt.get("y")) {
                    ir::validate_object_keys(pt, ir::point_object_schema(), diags_);
                    p.points.push_back(ir::PointExprIR{parse_length_prop(*pt.get("x")),
                                                       parse_length_prop(*pt.get("y")), pt.span});
                } else {
                    diags_.add_error("E211", "polygon point must be [x, y], {x, y}, or $point_var",
                                     pt.span);
                }
            }
            if (const auto* fill = obj.get("fill")) p.fill = parse_paint_prop(*fill, true);
            if (const auto* stroke = obj.get("stroke")) p.stroke = parse_stroke(*stroke);
            node.payload = std::move(p);
        } else if (type == "path") {
            auto pdata = parse_path_data(obj);
            if (!pdata.has_value()) {
                return std::nullopt;
            }
            ir::PathIR p;
            p.path = std::move(*pdata);
            if (const auto* fr = obj.get("fill_rule")) p.fill_rule = parse_fill_rule(*fr);
            if (const auto* fill = obj.get("fill")) p.fill = parse_paint_prop(*fill, true);
            if (const auto* stroke = obj.get("stroke")) p.stroke = parse_stroke(*stroke);
            node.payload = std::move(p);
        } else if (type == "text") {
            const auto* content = obj.get("content");
            if (!content) {
                diags_.add_error("E211", "text node requires 'content'", obj.span);
                return std::nullopt;
            }
            ir::TextIR t;
            t.content = parse_string_prop(*content);
            if (const auto* font = obj.get("font"); font && font->is_string()) {
                t.font = font->as_string();
            }
            if (const auto* size = obj.get("size")) t.size = parse_length_prop(*size);
            if (const auto* fill = obj.get("fill")) t.fill = parse_paint_prop(*fill, true);
            if (const auto* stroke = obj.get("stroke")) t.stroke = parse_stroke(*stroke);
            if (const auto* ta = obj.get("text_align")) t.text_align = parse_text_align(*ta);
            if (const auto* mw = obj.get("max_width")) t.max_width = parse_length_prop(*mw);
            if (const auto* mh = obj.get("max_height")) t.max_height = parse_length_prop(*mh);
            if (const auto* wr = obj.get("wrap")) t.wrap = parse_text_wrap(*wr);
            if (const auto* lh = obj.get("line_height")) t.line_height = parse_number_prop(*lh);
            if (const auto* ls = obj.get("letter_spacing")) {
                t.letter_spacing = parse_number_prop(*ls);
            }
            if (const auto* it = obj.get("italic")) t.italic = parse_italic_prop(*it);
            if (const auto* pth = obj.get("path")) t.path = parse_string_prop(*pth);
            if (const auto* so = obj.get("start_offset")) t.start_offset = parse_length_prop(*so);
            if (const auto* sd = obj.get("side")) t.side = parse_text_path_side(*sd);
            if (const auto* po = obj.get("path_overflow")) {
                t.path_overflow = parse_text_path_overflow(*po);
            }
            if (const auto* tb = obj.get("text_baseline")) {
                t.text_baseline = parse_text_baseline(*tb);
            }
            if (const auto* bo = obj.get("baseline_offset")) {
                t.baseline_offset = parse_length_prop(*bo);
            }
            if (const auto* tbx = obj.get("text_box")) {
                t.text_box = parse_text_box(*tbx);
            }
            node.payload = std::move(t);
        } else if (type == "image") {
            const auto* src = obj.get("src");
            if (!src) {
                diags_.add_error("E211", "image node requires 'src'", obj.span);
                return std::nullopt;
            }
            ir::ImageIR img;
            img.src = parse_string_prop(*src);
            if (const auto* w = obj.get("width")) img.width = parse_length_prop(*w);
            if (const auto* h = obj.get("height")) img.height = parse_length_prop(*h);
            img.fit = parse_image_fit(obj.get("fit"), ir::ImageFit::Contain);
            if (const auto* al = obj.get("align")) parse_image_align(*al, img.align_x, img.align_y);
            img.filter = parse_image_filter(obj.get("filter"));
            node.payload = std::move(img);
        } else if (type == "group") {
            ir::GroupIR g;
            if (const auto* w = obj.get("width")) g.width = parse_length_prop(*w);
            if (const auto* h = obj.get("height")) g.height = parse_length_prop(*h);
            if (const auto* rx = obj.get("rx")) g.rx = parse_length_prop(*rx);
            if (const auto* ry = obj.get("ry")) g.ry = parse_length_prop(*ry);
            if (const auto* clip = obj.get("clip"); clip && clip->is_bool()) {
                g.clip = clip->as_bool();
            }
            if (const auto* children = obj.get("nodes")) {
                g.children = parse_node_list(*children, seen_ids);
            }
            node.payload = std::move(g);
        } else if (type == "use") {
            const auto* ref = obj.get("ref");
            if (!ref || !ref->is_string()) {
                diags_.add_error("E211", "use node requires string field 'ref'", obj.span);
                return std::nullopt;
            }
            ir::UseIR u;
            u.ref = ref->as_string();
            u.ref_span = ref->span;
            if (const auto* with = obj.get("with")) u.with = parse_with_bindings(*with);
            if (const auto* slots = obj.get("slots")) u.slots = parse_slot_bindings(*slots, seen_ids);
            node.payload = std::move(u);
        } else if (type == "slot") {
            const auto* name = obj.get("name");
            if (!name || !name->is_string()) {
                diags_.add_error("E211", "slot node requires string field 'name'", obj.span);
                return std::nullopt;
            }
            ir::SlotIR s;
            s.name = name->as_string();
            if (const auto* fb = obj.get("nodes")) {
                s.fallback = parse_node_list(*fb, seen_ids);
            }
            node.payload = std::move(s);
        } else if (type == "pattern") {
            ir::PatternIR pat;
            pat.span = obj.span;
            const auto* mode_node = obj.get("mode");
            if (!mode_node || !mode_node->is_string()) {
                diags_.add_error(
                    "E222",
                    "pattern node requires 'mode' ('linear', 'polar', 'grid', 'path', or 'items')",
                    obj.span);
                return std::nullopt;
            }
            const std::string& m = mode_node->as_string();
            if (m == "linear") pat.mode = ir::PatternMode::Linear;
            else if (m == "polar") pat.mode = ir::PatternMode::Polar;
            else if (m == "grid") pat.mode = ir::PatternMode::Grid;
            else if (m == "path") pat.mode = ir::PatternMode::Path;
            else if (m == "items") pat.mode = ir::PatternMode::Items;
            else {
                diags_.add_error("E222",
                                 "unknown pattern mode '" + m +
                                     "' (expected 'linear', 'polar', 'grid', 'path', or 'items')",
                                 mode_node->span);
                return std::nullopt;
            }

            if (const auto* cnt = obj.get("count")) pat.count = parse_number_prop(*cnt);
            if (const auto* st = obj.get("step")) {
                if (pat.mode == ir::PatternMode::Path) {
                    if (st->is_array()) {
                        diags_.add_error(
                            "E222",
                            "path pattern 'step' must be a scalar Length, not [dx, dy]",
                            st->span);
                    } else {
                        pat.path_step = parse_length_prop(*st);
                    }
                } else {
                    parse_vec2_length(*st, "step", pat.step_x, pat.step_y);
                }
            }
            if (const auto* offs = obj.get("offsets")) {
                if (!offs->is_array() || offs->as_array().empty()) {
                    diags_.add_error("E222",
                                     "pattern 'offsets' must be a non-empty array of lengths",
                                     offs->span);
                } else {
                    pat.offsets.reserve(offs->as_array().size());
                    for (const auto& el : offs->as_array()) {
                        pat.offsets.push_back(parse_length_prop(el));
                    }
                }
            }
            if (const auto* se = obj.get("spacing_ease")) {
                if (!se->is_string()) {
                    diags_.add_error(
                        "E222",
                        "pattern 'spacing_ease' must be an easing string (linear, ease-in, "
                        "ease-out, ease-in-out, step, or cubic(x1,y1,x2,y2))",
                        se->span);
                } else if (auto parsed_ease = parse_easing_spec(se->as_string())) {
                    pat.spacing_ease = *parsed_ease;
                } else {
                    diags_.add_error(
                        "E222",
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
            if (const auto* so = obj.get("start_offset")) {
                pat.start_offset = parse_length_prop(*so);
            }
            if (const auto* eo = obj.get("end_offset")) pat.end_offset = parse_length_prop(*eo);
            if (const auto* jx = obj.get("jitter_x")) pat.jitter_x = parse_length_prop(*jx);
            if (const auto* jy = obj.get("jitter_y")) pat.jitter_y = parse_length_prop(*jy);
            if (const auto* jr = obj.get("jitter_rotate")) {
                pat.jitter_rotate = parse_angle_prop(*jr);
            }
            if (const auto* js = obj.get("jitter_scale")) pat.jitter_scale = parse_number_prop(*js);
            if (const auto* sd = obj.get("seed")) pat.seed = parse_number_prop(*sd);
            if (const auto* ar = obj.get("align_rotation")) {
                if (ar->is_bool()) {
                    pat.align_rotation = ar->as_bool();
                } else {
                    diags_.add_error("E222", "pattern 'align_rotation' must be a boolean",
                                     ar->span);
                }
            }
            if (const auto* ao = obj.get("align_origin")) {
                if (ao->is_bool()) {
                    pat.align_origin = ao->as_bool();
                } else {
                    diags_.add_error("E222", "pattern 'align_origin' must be a boolean", ao->span);
                }
            }
            if (const auto* anc = obj.get("anchor")) {
                if (!anc->is_string() || anc->as_string().empty()) {
                    diags_.add_error("E222", "pattern 'anchor' must be a non-empty anchor name",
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
                        diags_.add_error("E222",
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
                diags_.add_error(
                    "E222",
                    "pattern cannot specify both 'align_origin: true' and 'anchor'; use one",
                    pat.anchor_span);
            }

            if (const auto* items = obj.get("items")) {
                if (!items->is_array()) {
                    diags_.add_error("E222", "pattern 'items' must be a table/array", items->span);
                } else {
                    for (const auto& row : items->as_array()) {
                        if (!row.is_object()) {
                            diags_.add_error("E222", "pattern item row must be an object",
                                             row.span);
                            continue;
                        }
                        ir::PatternItemRowIR prow;
                        prow.span = row.span;
                        for (const auto& f : row.as_object()) {
                            prow.columns.push_back(ir::ParamBindingIR{
                                f.key,
                                ir::RawExpr{node_to_raw_text(f.value), f.value.span},
                                f.key_span,
                            });
                        }
                        pat.items.push_back(std::move(prow));
                    }
                }
            }

            if (const auto* skip = obj.get("skip")) {
                if (!skip->is_array()) {
                    diags_.add_error("E222", "pattern 'skip' must be an array of indices",
                                     skip->span);
                } else {
                    for (const auto& el : skip->as_array()) {
                        if (!el.is_int() || el.as_int() < 0) {
                            diags_.add_error("E222", "pattern 'skip' entries must be integers >= 0",
                                             el.span);
                        } else {
                            pat.skip.push_back(static_cast<size_t>(el.as_int()));
                        }
                    }
                }
            }

            if (const auto* ovs = obj.get("overrides")) {
                if (!ovs->is_object()) {
                    diags_.add_error("E222", "pattern 'overrides' must be an object keyed by index",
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
                            diags_.add_error("E222",
                                             "pattern override key '" + f.key +
                                                 "' must be a non-negative integer index",
                                             f.key_span);
                            continue;
                        }
                        if (!f.value.is_object()) {
                            diags_.add_error("E222", "pattern override entry must be an object",
                                             f.value.span);
                            continue;
                        }
                        ir::validate_object_keys(f.value, ir::pattern_override_schema(), diags_);
                        ir::PatternOverrideIR ov;
                        ov.index = idx_val;
                        ov.span = f.value.span;
                        if (const auto* v = f.value.get("x")) ov.x = parse_length_prop(*v);
                        if (const auto* v = f.value.get("y")) ov.y = parse_length_prop(*v);
                        if (const auto* v = f.value.get("origin")) ov.origin = parse_origin(*v);
                        if (const auto* v = f.value.get("rotate")) ov.rotate = parse_angle_prop(*v);
                        if (const auto* v = f.value.get("scale")) ov.scale = parse_number_prop(*v);
                        if (const auto* v = f.value.get("scale_x")) {
                            ov.scale_x = parse_number_prop(*v);
                        }
                        if (const auto* v = f.value.get("scale_y")) {
                            ov.scale_y = parse_number_prop(*v);
                        }
                        if (const auto* v = f.value.get("opacity")) {
                            ov.opacity = parse_number_prop(*v);
                        }
                        if (const auto* v = f.value.get("visible")) ov.visible = parse_bool_prop(*v);
                        if (const auto* v = f.value.get("fill")) {
                            ov.fill = parse_paint_prop(*v, true);
                        }
                        if (const auto* v = f.value.get("ref")) {
                            if (!v->is_string() || v->as_string().empty()) {
                                diags_.add_error(
                                    "E222",
                                    "pattern override 'ref' must be a non-empty component ref",
                                    v->span);
                            } else {
                                ov.ref = v->as_string();
                                ov.ref_span = v->span;
                            }
                        }
                        if (const auto* v = f.value.get("with")) ov.with = parse_with_bindings(*v);
                        pat.overrides.push_back(std::move(ov));
                    }
                }
            }

            // Mode-specific required & conflict checks.
            const bool has_count_key = (obj.get("count") != nullptr);
            const bool has_step_key = (obj.get("step") != nullptr);
            const bool has_offsets_key = (obj.get("offsets") != nullptr);
            const bool has_items_key = (obj.get("items") != nullptr);
            if (pat.mode == ir::PatternMode::Linear && (!pat.count || !pat.step_x)) {
                diags_.add_error("E222", "linear pattern requires 'count' and 'step'", obj.span);
            } else if (pat.mode == ir::PatternMode::Polar) {
                if (!pat.radius) {
                    diags_.add_error("E222", "polar pattern requires 'radius'", obj.span);
                }
                if (has_count_key && has_items_key) {
                    diags_.add_error(
                        "E222",
                        "polar pattern cannot specify both 'count' and 'items'; use one",
                        obj.span);
                } else if (!has_count_key && !has_items_key) {
                    diags_.add_error("E222",
                                     "polar pattern requires either 'count' or 'items'",
                                     obj.span);
                } else if (has_items_key && pat.items.empty()) {
                    diags_.add_error("E222", "polar pattern 'items' must be non-empty",
                                     obj.get("items")->span);
                }
            } else if (pat.mode == ir::PatternMode::Grid &&
                       (!pat.rows || !pat.cols || !pat.step_x)) {
                diags_.add_error("E222", "grid pattern requires 'rows', 'cols', and 'step'",
                                 obj.span);
            } else if (pat.mode == ir::PatternMode::Path) {
                if (!pat.path) {
                    diags_.add_error("E222", "path pattern requires 'path'", obj.span);
                }
                const int placement_modes = (has_count_key ? 1 : 0) + (has_step_key ? 1 : 0) +
                                            (has_offsets_key ? 1 : 0);
                if (placement_modes != 1) {
                    diags_.add_error(
                        "E222",
                        "path pattern requires exactly one of 'count', 'step', or 'offsets'",
                        obj.span);
                }
                if (has_offsets_key) {
                    if (const auto* f = obj.get("start_offset")) {
                        diags_.add_error(
                            "E222",
                            "path pattern 'start_offset' cannot be combined with 'offsets'",
                            f->span);
                    }
                    if (const auto* f = obj.get("end_offset")) {
                        diags_.add_error(
                            "E222",
                            "path pattern 'end_offset' cannot be combined with 'offsets'",
                            f->span);
                    }
                    if (const auto* f = obj.get("spacing_ease")) {
                        diags_.add_error(
                            "E222",
                            "path pattern 'spacing_ease' cannot be combined with 'offsets'",
                            f->span);
                    }
                }
            } else if (pat.mode == ir::PatternMode::Items) {
                if (pat.items.empty()) {
                    diags_.add_error("E222", "items pattern requires a non-empty 'items' table",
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
                            diags_.add_error(
                                "E222",
                                "items+path row " + std::to_string(ri) +
                                    " cannot specify both 't' and 'offset' columns",
                                pat.items[ri].span);
                        } else if (!has_t && !has_off) {
                            diags_.add_error(
                                "E222",
                                "items+path row " + std::to_string(ri) +
                                    " requires either a 't' or 'offset' column",
                                pat.items[ri].span);
                        }
                    }
                }
            }

            // Reject mode-incompatible pattern fields instead of silently ignoring them.
            auto check_mode_field = [&](std::string_view field_name, bool allowed) {
                if (allowed) return;
                if (const auto* f = obj.get(field_name)) {
                    diags_.add_error("E222",
                                     "field '" + std::string(field_name) +
                                         "' is not valid for '" + m + "' pattern",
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
                             pat.mode == ir::PatternMode::Polar ||
                                 pat.mode == ir::PatternMode::Path ||
                                 (pat.mode == ir::PatternMode::Items && pat.path.has_value()));
            check_mode_field("items", pat.mode == ir::PatternMode::Items ||
                                          pat.mode == ir::PatternMode::Polar);

            const auto* proto = obj.get("node");
            if (!proto || !proto->is_object()) {
                diags_.add_error("E211", "pattern node requires prototype object 'node'", obj.span);
                return std::nullopt;
            }
            std::unordered_map<std::string, SourceSpan> proto_seen_ids;
            if (auto parsed_proto = parse_node(*proto, proto_seen_ids)) {
                pat.template_node = std::make_shared<ir::NodeIR>(std::move(*parsed_proto));
            } else {
                return std::nullopt;
            }
            for (const auto& ov : pat.overrides) {
                if (ov.ref.has_value() &&
                    !std::holds_alternative<ir::UseIR>(pat.template_node->payload)) {
                    diags_.add_error(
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
                diags_.add_error("E222", "polymesh requires a non-empty 'vertices' table",
                                 verts ? verts->span : obj.span);
                return std::nullopt;
            }
            if (!faces || !faces->is_array() || faces->as_array().empty()) {
                diags_.add_error("E222", "polymesh requires a non-empty 'faces' table",
                                 faces ? faces->span : obj.span);
                return std::nullopt;
            }

            std::unordered_map<std::string, SourceSpan> seen_verts;
            for (const auto& vrow : verts->as_array()) {
                ir::validate_object_keys(vrow, ir::polymesh_vertex_row_schema(), diags_);
                const auto* vid = vrow.get("id");
                const auto* vx = vrow.get("x");
                const auto* vy = vrow.get("y");
                if (!vid || !vx || !vy) {
                    diags_.add_error("E222", "polymesh vertex row requires 'id', 'x', and 'y'",
                                     vrow.span);
                    continue;
                }
                const std::string id_str = node_to_raw_text(*vid);
                if (auto it = seen_verts.find(id_str); it != seen_verts.end()) {
                    diags_.add_error("E222", "duplicate polymesh vertex id '" + id_str + "'",
                                     vid->span, {DiagnosticNote{"first defined here", it->second}});
                    continue;
                }
                seen_verts.emplace(id_str, vid->span);
                pm.vertices.push_back(ir::PolyMeshVertexIR{
                    id_str, parse_length_prop(*vx), parse_length_prop(*vy), vrow.span});
            }

            for (const auto& frow : faces->as_array()) {
                ir::validate_object_keys(frow, ir::polymesh_face_row_schema(), diags_);
                const auto* fverts = frow.get("vertices");
                if (!fverts || !fverts->is_string()) {
                    diags_.add_error("E222", "polymesh face row requires 'vertices' string",
                                     frow.span);
                    continue;
                }
                ir::PolyMeshFaceIR face;
                face.span = frow.span;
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
                            diags_.add_error("E222", std::move(msg), fverts->span);
                        }
                        face.vertex_ids.push_back(std::move(vname));
                    }
                }
                if (face.vertex_ids.size() < 3) {
                    diags_.add_error("E222", "polymesh face requires at least 3 vertices",
                                     fverts->span);
                    continue;
                }
                if (const auto* fid = frow.get("id"); fid && fid->is_string()) {
                    face.id = fid->as_string();
                }
                if (const auto* fl = frow.get("fill"); fl && !fl->is_null()) {
                    face.fill = parse_paint_prop(*fl, true);
                }
                if (const auto* st = frow.get("style"); st && st->is_string()) {
                    face.style_ref = st->as_string();
                }
                if (const auto* op = frow.get("opacity"); op && !op->is_null()) {
                    face.opacity = parse_number_prop(*op);
                }

                const auto* nested_st = frow.get("stroke");
                if (nested_st && nested_st->is_null()) nested_st = nullptr;
                bool has_flat_st = false;
                ir::StrokeIR flat_st = parse_flat_stroke_fields(frow, has_flat_st);
                if (nested_st && has_flat_st) {
                    diags_.add_error(
                        "E203",
                        "cannot mix nested 'stroke' object with flat 'stroke.*' fields on polymesh face",
                        frow.span);
                } else if (nested_st) {
                    face.stroke = parse_stroke(*nested_st);
                } else if (has_flat_st) {
                    face.stroke = std::move(flat_st);
                }
                pm.faces.push_back(std::move(face));
            }
            node.payload = std::move(pm);
        } else {
            diags_.add_error("E210", "unknown node type '" + type + "'", type_node->span);
            return std::nullopt;
        }

        return node;
    }

    std::optional<ir::TimelineIR> parse_timeline(const toon::DocNode& tl_node) {
        if (!tl_node.is_object()) {
            diags_.add_error("E217", "'timeline' must be an object", tl_node.span);
            return std::nullopt;
        }
        ir::validate_object_keys(tl_node, ir::timeline_schema(), diags_);

        ir::TimelineIR tl;
        tl.span = tl_node.span;

        const auto* dur = tl_node.get("duration");
        if (!dur) {
            diags_.add_error("E217", "'timeline' requires 'duration' (e.g. 2.5s)", tl_node.span);
            return std::nullopt;
        }
        const auto dur_sec = parse_time_seconds(node_to_raw_text(*dur));
        if (!dur_sec.has_value() || *dur_sec <= 0.0) {
            diags_.add_error("E217", "timeline 'duration' must be a positive time value (e.g. 2.0s)",
                             dur->span);
            return std::nullopt;
        }
        tl.duration_sec = *dur_sec;

        if (const auto* lp = tl_node.get("loop")) {
            if (lp->is_bool()) {
                tl.loop = lp->as_bool();
            } else {
                diags_.add_error("E217", "timeline 'loop' must be a boolean", lp->span);
            }
        }

        if (const auto* tracks = tl_node.get("tracks")) {
            if (!tracks->is_array()) {
                diags_.add_error("E217", "timeline 'tracks' must be a list", tracks->span);
                return tl;
            }
            std::unordered_map<std::string, SourceSpan> seen_targets;
            for (const auto& tnode : tracks->as_array()) {
                if (!tnode.is_object()) {
                    diags_.add_error("E217", "timeline track entry must be an object", tnode.span);
                    continue;
                }
                ir::validate_object_keys(tnode, ir::track_schema(), diags_);
                const auto* target = tnode.get("target");
                if (!target || !target->is_string()) {
                    diags_.add_error("E217", "timeline track requires 'target: <node_id>.<prop>'",
                                     tnode.span);
                    continue;
                }
                const std::string& tstr = target->as_string();
                size_t split_dot = std::string::npos;
                for (size_t pos = tstr.find('.'); pos != std::string::npos;
                     pos = tstr.find('.', pos + 1)) {
                    if (pos == 0 || pos + 1 >= tstr.size()) continue;
                    if (is_animatable_property(std::string_view(tstr).substr(pos + 1))) {
                        split_dot = pos;
                        break;
                    }
                }
                if (split_dot == std::string::npos) {
                    const size_t first_dot = tstr.find('.');
                    if (first_dot == std::string::npos || first_dot == 0 ||
                        first_dot + 1 >= tstr.size()) {
                        diags_.add_error(
                            "E217",
                            "invalid track target '" + tstr +
                                "' (expected '<node_id>.<property>')",
                            target->span);
                    } else {
                        diags_.add_error("E217",
                                         "unsupported animated property '" +
                                             tstr.substr(first_dot + 1) + "'",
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
                    diags_.add_error("E217", "duplicate timeline track target '" + target_key + "'",
                                     target->span,
                                     {DiagnosticNote{"first defined here", it->second}});
                    continue;
                }
                seen_targets.emplace(target_key, target->span);

                const auto* kfs = tnode.get("keyframes");
                if (!kfs || !kfs->is_array() || kfs->as_array().empty()) {
                    diags_.add_error("E217", "timeline track requires non-empty 'keyframes'",
                                     tnode.span);
                    continue;
                }

                double prev_t = -1.0;
                for (const auto& row : kfs->as_array()) {
                    ir::validate_object_keys(row, ir::keyframe_schema(), diags_);
                    const auto* kt = row.get("time");
                    const auto* kv = row.get("value");
                    if (!kt || !kv) {
                        diags_.add_error("E217", "keyframe row requires 'time' and 'value'",
                                         row.span);
                        continue;
                    }
                    const auto tsec = parse_time_seconds(node_to_raw_text(*kt));
                    if (!tsec.has_value() || *tsec < 0.0) {
                        diags_.add_error("E217", "invalid keyframe time '" + node_to_raw_text(*kt) + "'",
                                         kt->span);
                        continue;
                    }
                    if (*tsec < prev_t) {
                        diags_.add_error("E217", "keyframe times must be monotonically non-decreasing",
                                         kt->span);
                        continue;
                    }
                    prev_t = *tsec;

                    ir::EasingIR ease;
                    if (const auto* ke = row.get("ease")) {
                        auto parsed_ease = parse_easing_spec(node_to_raw_text(*ke));
                        if (!parsed_ease.has_value()) {
                            diags_.add_error(
                                "E217", "invalid easing '" + node_to_raw_text(*ke) + "'", ke->span);
                            continue;
                        }
                        ease = *parsed_ease;
                    }

                    track.keyframes.push_back(ir::KeyframeIR{
                        *tsec,
                        ir::RawExpr{node_to_raw_text(*kv), kv->span},
                        ease,
                        row.span,
                    });
                }

                if (!track.keyframes.empty()) {
                    tl.tracks.push_back(std::move(track));
                }
            }
        }

        return tl;
    }

    void load_graphics(const fs::path& art_dir, ir::ProjectIR& project) {
        std::unordered_map<std::string, SourceSpan> seen_graphics;
        for (const auto& file : collect_toon_files(art_dir, true)) {
            auto doc_res = toon::parse_file(file);
            diags_.append(doc_res.take_diagnostics());
            if (!doc_res.has_value()) {
                continue;
            }
            const auto& root = doc_res.value();

            std::error_code ec;
            fs::path rel = fs::relative(file, art_dir, ec);
            rel.replace_extension("");
            const std::string canonical_id = rel.generic_string();

            if (auto it = seen_graphics.find(canonical_id); it != seen_graphics.end()) {
                diags_.add_error("E202", "duplicate graphic id '" + canonical_id + "'", root.span,
                                 {DiagnosticNote{"first defined here", it->second}});
                continue;
            }
            seen_graphics.emplace(canonical_id, root.span);

            ir::GraphicIR graphic;
            graphic.canonical_id = canonical_id;
            graphic.source_file = file.string();
            graphic.span = root.span;

            const auto* kind = root.get("kind");
            if (!kind || !kind->is_string()) {
                diags_.add_error("E203", "graphic file requires 'kind' (scene/template/component)",
                                 root.span);
                continue;
            }
            if (kind->as_string() == "scene") {
                graphic.kind = ir::GraphicKind::Scene;
            } else if (kind->as_string() == "template") {
                graphic.kind = ir::GraphicKind::Template;
            } else if (kind->as_string() == "component") {
                graphic.kind = ir::GraphicKind::Component;
            } else {
                diags_.add_error("E203", "unknown graphic kind '" + kind->as_string() + "'",
                                 kind->span);
                continue;
            }
            ir::validate_object_keys(root, ir::graphic_schema(graphic.kind), diags_);

            if (const auto* params = root.get("params")) {
                if (!params->is_object()) {
                    diags_.add_error("E215", "'params' must be an object", params->span);
                } else {
                    for (const auto& f : params->as_object()) {
                        ir::validate_object_keys(f.value, ir::param_decl_schema(), diags_);
                        const auto* type_field = f.value.get("type");
                        if (!type_field || !type_field->is_string()) {
                            diags_.add_error("E215",
                                             "parameter '" + f.key + "' requires 'type' field",
                                             f.key_span);
                            continue;
                        }
                        auto ptype = parse_param_type(type_field->as_string());
                        if (!ptype.has_value()) {
                            diags_.add_error("E215",
                                             "unknown parameter type '" + type_field->as_string() +
                                                 "'",
                                             type_field->span);
                            continue;
                        }
                        ir::ParamDeclIR decl;
                        decl.name = f.key;
                        decl.type = *ptype;
                        decl.span = f.key_span;
                        if (const auto* def = f.value.get("default")) {
                            decl.default_value = ir::RawExpr{node_to_raw_text(*def), def->span};
                        }
                        graphic.params.push_back(std::move(decl));
                    }
                }
            }

            if (const auto* vars = root.get("vars")) {
                if (!vars->is_object()) {
                    diags_.add_error("E203", "'vars' must be an object", vars->span);
                } else {
                    for (const auto& f : vars->as_object()) {
                        if (f.value.is_array()) {
                            if (f.value.as_array().size() != 2) {
                                diags_.add_error(
                                    "E203",
                                    "point var '" + f.key + "' must be a 2-element array [x, y]",
                                    f.value.span);
                                continue;
                            }
                            const auto& arr = f.value.as_array();
                            graphic.vars.push_back(ir::VarDeclIR{
                                f.key,
                                ir::PointExprIR{parse_length_prop(arr[0]),
                                                parse_length_prop(arr[1]), f.value.span},
                                f.key_span,
                            });
                        } else if (f.value.is_string() || f.value.is_int() ||
                                   f.value.is_number() || f.value.is_bool()) {
                            graphic.vars.push_back(ir::VarDeclIR{
                                f.key,
                                ir::RawExpr{node_to_raw_text(f.value), f.value.span},
                                f.key_span,
                                f.value.was_quoted,
                            });
                        } else {
                            diags_.add_error(
                                "E203",
                                "var '" + f.key +
                                    "' must be a scalar expression or 2-element point [x, y]",
                                f.value.span);
                        }
                    }
                }
            }

            if (const auto* ab = root.get("artboard")) {
                ir::validate_object_keys(*ab, ir::artboard_schema(), diags_);
                const auto* w = ab->get("width");
                const auto* h = ab->get("height");
                if (!w || !h) {
                    diags_.add_error("E203", "'artboard' requires 'width' and 'height'", ab->span);
                } else {
                    ir::ArtboardIR a;
                    a.width = parse_length_prop(*w);
                    a.height = parse_length_prop(*h);
                    if (const auto* bg = ab->get("background")) {
                        a.background = parse_paint_prop(*bg, true);
                    }
                    if (const auto* cl = ab->get("clip")) {
                        if (cl->is_bool()) {
                            a.clip = cl->as_bool();
                        } else {
                            diags_.add_error("E203", "artboard 'clip' must be a boolean", cl->span);
                        }
                    }
                    a.span = ab->span;
                    graphic.artboard = std::move(a);
                }
            }

            if (const auto* b = root.get("bounds")) {
                if (b->is_string()) {
                    if (b->as_string() == "auto") {
                        if (graphic.kind == ir::GraphicKind::Component) {
                            graphic.bounds = ir::BoundsIR{true, {}, {}, b->span};
                        } else {
                            diags_.add_error(
                                "E203", "'bounds: auto' is only supported on 'kind: component'",
                                b->span);
                        }
                    } else {
                        diags_.add_error(
                            "E203", "'bounds' must be '{ width, height }' or 'auto' (on components)",
                            b->span);
                    }
                } else if (b->is_object()) {
                    ir::validate_object_keys(*b, ir::bounds_schema(), diags_);
                    const auto* w = b->get("width");
                    const auto* h = b->get("height");
                    if (!w || !h) {
                        diags_.add_error("E203", "'bounds' requires 'width' and 'height'", b->span);
                    } else {
                        graphic.bounds = ir::BoundsIR{false, parse_length_prop(*w),
                                                      parse_length_prop(*h), b->span};
                    }
                } else {
                    diags_.add_error(
                        "E203", "'bounds' must be '{ width, height }' or 'auto' (on components)",
                        b->span);
                }
            }

            if (const auto* anchors = root.get("anchors")) {
                graphic.anchors = parse_anchors(*anchors);
            }

            std::unordered_map<std::string, SourceSpan> seen_node_ids;

            if (const auto* use = root.get("use")) {
                if (!use->is_string()) {
                    diags_.add_error("E203", "top-level 'use' must be a reference string",
                                     use->span);
                } else {
                    graphic.use_ref = use->as_string();
                    graphic.use_span = use->span;
                }
            }
            if (const auto* with = root.get("with")) {
                graphic.with = parse_with_bindings(*with);
            }
            if (const auto* slots = root.get("slots")) {
                graphic.slots = parse_slot_bindings(*slots, seen_node_ids);
            }
            if (const auto* nodes = root.get("nodes")) {
                graphic.nodes = parse_node_list(*nodes, seen_node_ids);
            }
            if (const auto* tl = root.get("timeline")) {
                graphic.timeline = parse_timeline(*tl);
            }

            project.graphics.push_back(std::move(graphic));
        }
    }

    fs::path root_dir_;
    Diagnostics diags_;
};

} // namespace

Result<ir::ProjectIR> load_project(const fs::path& project_dir) {
    ProjectLoader loader(project_dir);
    return loader.load();
}

} // namespace codlustrator::loader
