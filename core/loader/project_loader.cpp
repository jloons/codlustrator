#include "loader/project_loader.h"

#include "schema/codecs.h"
#include "schema/enums.h"
#include "schema/registry.h"
#include "toon/parser.h"

#include <algorithm>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace codlustrator::loader {

namespace fs = std::filesystem;

namespace {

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

        project.manifest = schema::parse_manifest(manifest_doc.value(), diags_);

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
    void load_palettes(const fs::path& dir, ir::ProjectIR& project) {
        std::unordered_map<std::string, SourceSpan> seen;
        for (const auto& file : collect_toon_files(dir, false)) {
            auto doc_res = toon::parse_file(file);
            diags_.append(doc_res.take_diagnostics());
            if (!doc_res.has_value()) continue;

            const auto& root = doc_res.value();
            const std::string stem = file.stem().string();
            const auto* kind = root.get("kind");
            if (!kind || !kind->is_string() || kind->as_string() != "palette") {
                diags_.add_error("E203", "palette file must declare 'kind: palette'", root.span);
                continue;
            }
            schema::validate_object_keys(root, schema::palette_schema(), diags_);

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
                    schema::validate_object_keys(row, schema::palette_row_schema(), diags_);
                    const auto* cid = row.get("id");
                    const auto* cval = row.get("value");
                    if (!cid || !cval) {
                        diags_.add_error("E203", "palette color row requires 'id' and 'value'",
                                         row.span);
                        continue;
                    }
                    pal.colors.push_back(ir::PaletteColorIR{
                        cid->as_string(), schema::parse_color_prop(*cval), row.span});
                }
            } else if (colors->is_object()) {
                for (const auto& f : colors->as_object()) {
                    pal.colors.push_back(ir::PaletteColorIR{
                        f.key, schema::parse_color_prop(f.value), f.key_span});
                }
            } else {
                diags_.add_error("E203", "'colors' in palette must be a table/array or object",
                                 colors->span);
            }
            project.palettes.push_back(std::move(pal));
        }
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
            if (!doc_res.has_value()) continue;

            const auto& root = doc_res.value();
            const std::string stem = file.stem().string();
            const auto* kind = root.get("kind");
            if (!kind || !kind->is_string()) {
                diags_.add_error("E203",
                                 "style file must declare 'kind: style' or 'style_collection'",
                                 root.span);
                continue;
            }
            if (kind->as_string() == "style") {
                register_style(schema::parse_style_obj(stem, root, schema::style_codec(), diags_));
            } else if (kind->as_string() == "style_collection") {
                schema::validate_object_keys(root, schema::style_collection_schema(), diags_);
                const auto* styles = root.get("styles");
                if (!styles) {
                    diags_.add_error("E203", "style_collection requires 'styles'", root.span);
                    continue;
                }
                if (styles->is_object()) {
                    for (const auto& f : styles->as_object()) {
                        register_style(schema::parse_style_obj(
                            stem + "." + f.key, f.value, schema::style_entry_codec(), diags_));
                    }
                } else if (styles->is_array()) {
                    for (const auto& row : styles->as_array()) {
                        const auto* sid = row.get("id");
                        if (!sid || !sid->is_string()) {
                            diags_.add_error("E203", "style_collection row requires 'id'",
                                             row.span);
                            continue;
                        }
                        register_style(schema::parse_style_obj(stem + "." + sid->as_string(), row,
                                                               schema::style_row_codec(), diags_));
                    }
                }
            } else {
                diags_.add_error("E203", "unknown style file kind '" + kind->as_string() + "'",
                                 kind->span);
            }
        }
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
                if (auto b = schema::parse_brush_obj(stem, root, schema::brush_codec(), {},
                                                     diags_)) {
                    if (check_dup(b->id, b->span)) project.brushes.push_back(std::move(*b));
                }
            } else if (kind->as_string() == "brush_collection") {
                schema::validate_object_keys(root, schema::brush_collection_schema(), diags_);
                std::unordered_set<std::string> shared_custom;
                if (const auto* ct = root.get("custom_tags")) {
                    for (const auto& t : schema::parse_string_list(*ct, "custom_tags", diags_)) {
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
                    if (auto b = schema::parse_brush_obj(stem + "." + f.key, f.value,
                                                         schema::brush_entry_codec(), shared_custom,
                                                         diags_)) {
                        if (check_dup(b->id, b->span)) project.brushes.push_back(std::move(*b));
                    }
                }
            } else if (kind->as_string() == "brush_group") {
                schema::validate_object_keys(root, schema::brush_group_schema(), diags_);
                ir::BrushGroupIR grp;
                grp.id = stem;
                grp.span = root.span;
                const auto* members = root.get("brushes");
                if (!members) {
                    diags_.add_error("E203", "brush_group '" + stem + "' requires 'brushes'",
                                     root.span);
                    continue;
                }
                grp.brushes = schema::parse_string_list(*members, "brushes", diags_);
                if (grp.brushes.empty()) {
                    diags_.add_error("E221",
                                     "brush_group '" + stem + "' 'brushes' list cannot be empty",
                                     members->span);
                    continue;
                }
                if (const auto* mn = root.get("medium")) {
                    if (auto med = schema::kBrushMediumSpec.decode(*mn, diags_, "E221",
                                                                   "brush medium")) {
                        grp.medium = *med;
                    }
                }
                std::unordered_set<std::string> allowed_custom;
                if (const auto* ct = root.get("custom_tags")) {
                    grp.custom_tags = schema::parse_string_list(*ct, "custom_tags", diags_);
                    for (const auto& t : grp.custom_tags) allowed_custom.insert(t);
                }
                if (const auto* tg = root.get("tags")) {
                    grp.tags = schema::parse_string_list(*tg, "tags", diags_);
                    schema::validate_brush_tags(grp.tags, allowed_custom, tg->span, diags_);
                }
                if (const auto* rw = root.get("recommended_width")) {
                    grp.recommended_width = schema::parse_recommended_width(*rw, diags_);
                }
                if (const auto* desc = root.get("description"); desc && desc->is_string()) {
                    grp.description = desc->as_string();
                }
                if (check_dup(grp.id, grp.span)) project.brush_groups.push_back(std::move(grp));
            } else {
                diags_.add_error("E203", "unknown brush file kind '" + kind->as_string() + "'",
                                 kind->span);
            }
        }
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
            if (!doc_res.has_value()) continue;

            const auto& root = doc_res.value();
            const std::string stem = file.stem().string();
            const auto* kind = root.get("kind");
            if (!kind || !kind->is_string()) {
                diags_.add_error("E203",
                                 "font file must declare 'kind: font' or 'font_collection'",
                                 root.span);
                continue;
            }
            if (kind->as_string() == "font") {
                if (auto f = schema::parse_font_entry(stem, root, schema::font_file_codec(),
                                                      diags_)) {
                    register_font(std::move(*f));
                }
            } else if (kind->as_string() == "font_collection") {
                schema::validate_object_keys(root, schema::font_collection_schema(), diags_);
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
                    if (auto f = schema::parse_font_entry(stem + "." + fid->as_string(), row,
                                                          schema::font_row_codec(), diags_)) {
                        register_font(std::move(*f));
                    }
                }
            } else {
                diags_.add_error("E203", "unknown font file kind '" + kind->as_string() + "'",
                                 kind->span);
            }
        }
    }

    void load_graphics(const fs::path& art_dir, ir::ProjectIR& project) {
        std::unordered_map<std::string, SourceSpan> seen_graphics;
        for (const auto& file : collect_toon_files(art_dir, true)) {
            auto doc_res = toon::parse_file(file);
            diags_.append(doc_res.take_diagnostics());
            if (!doc_res.has_value()) continue;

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
            if (auto gk = schema::kGraphicKindSpec.decode(*kind, diags_, "E203", "graphic kind")) {
                graphic.kind = *gk;
            } else {
                continue;
            }
            schema::validate_object_keys(root, schema::graphic_schema(graphic.kind), diags_);

            if (const auto* params = root.get("params")) {
                if (!params->is_object()) {
                    diags_.add_error("E215", "'params' must be an object", params->span);
                } else {
                    for (const auto& f : params->as_object()) {
                        schema::validate_object_keys(f.value, schema::param_decl_schema(), diags_);
                        const auto* type_field = f.value.get("type");
                        if (!type_field || !type_field->is_string()) {
                            diags_.add_error("E215",
                                             "parameter '" + f.key + "' requires 'type' field",
                                             f.key_span);
                            continue;
                        }
                        auto ptype = schema::kParamTypeSpec.decode(*type_field, diags_, "E215",
                                                                   "parameter type");
                        if (!ptype.has_value()) continue;
                        ir::ParamDeclIR decl;
                        decl.name = f.key;
                        decl.type = *ptype;
                        decl.span = f.key_span;
                        if (const auto* def = f.value.get("default")) {
                            decl.default_value =
                                ir::RawExpr{schema::node_to_raw_text(*def), def->span};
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
                                diags_.add_error("E203",
                                                 "point var '" + f.key +
                                                     "' must be a 2-element array [x, y]",
                                                 f.value.span);
                                continue;
                            }
                            const auto& arr = f.value.as_array();
                            graphic.vars.push_back(ir::VarDeclIR{
                                f.key,
                                ir::PointExprIR{schema::parse_length_prop(arr[0]),
                                                schema::parse_length_prop(arr[1]), f.value.span},
                                f.key_span,
                            });
                        } else if (f.value.is_string() || f.value.is_int() ||
                                   f.value.is_number() || f.value.is_bool()) {
                            graphic.vars.push_back(ir::VarDeclIR{
                                f.key,
                                ir::RawExpr{schema::node_to_raw_text(f.value), f.value.span},
                                f.key_span,
                                f.value.was_quoted,
                            });
                        } else {
                            diags_.add_error("E203",
                                             "var '" + f.key +
                                                 "' must be a scalar expression or 2-element "
                                                 "point [x, y]",
                                             f.value.span);
                        }
                    }
                }
            }

            if (const auto* ab = root.get("artboard")) {
                if (!ab->get("width") || !ab->get("height")) {
                    schema::validate_object_keys(*ab, schema::artboard_schema(), diags_);
                    diags_.add_error("E203", "'artboard' requires 'width' and 'height'", ab->span);
                } else {
                    ir::ArtboardIR a;
                    a.span = ab->span;
                    schema::DecodeContext ctx;
                    schema::artboard_codec().decode(*ab, a, ctx, diags_);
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
                        diags_.add_error("E203",
                                         "'bounds' must be '{ width, height }' or 'auto' (on "
                                         "components)",
                                         b->span);
                    }
                } else if (b->is_object()) {
                    if (!b->get("width") || !b->get("height")) {
                        schema::validate_object_keys(*b, schema::bounds_schema(), diags_);
                        diags_.add_error("E203", "'bounds' requires 'width' and 'height'", b->span);
                    } else {
                        ir::BoundsIR bi;
                        bi.span = b->span;
                        schema::DecodeContext ctx;
                        schema::bounds_codec().decode(*b, bi, ctx, diags_);
                        graphic.bounds = std::move(bi);
                    }
                } else {
                    diags_.add_error(
                        "E203", "'bounds' must be '{ width, height }' or 'auto' (on components)",
                        b->span);
                }
            }

            if (const auto* anchors = root.get("anchors")) {
                graphic.anchors = schema::parse_anchors(*anchors, diags_);
            }

            std::unordered_map<std::string, SourceSpan> seen_node_ids;
            schema::DecodeContext node_ctx;
            node_ctx.seen_ids = &seen_node_ids;
            node_ctx.current_graphic_kind = graphic.kind;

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
                graphic.with = schema::parse_with_bindings(*with, diags_);
            }
            if (const auto* slots = root.get("slots")) {
                graphic.slots = schema::parse_slot_bindings(*slots, node_ctx, diags_);
            }
            if (const auto* nodes = root.get("nodes")) {
                graphic.nodes = schema::parse_node_list(*nodes, node_ctx, diags_);
            }
            if (const auto* tl = root.get("timeline")) {
                graphic.timeline = schema::parse_timeline(*tl, diags_);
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
