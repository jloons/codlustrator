#include "cli/app.h"
#include "cli/cli_registry.h"
#include "common/diagnostics.h"
#include "expr/evaluator.h"
#include "ir/brush_catalog.h"
#include "loader/project_loader.h"
#include "schema/enums.h"
#include "schema/registry.h"
#include "toon/parser.h"

#include <doctest.h>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

using namespace codlustrator;

namespace {

std::filesystem::path repo_root() {
    return std::filesystem::path(CODLUSTRATOR_REPO_ROOT);
}

std::string read_file_text(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::in | std::ios::binary);
    REQUIRE_MESSAGE(f.is_open(), "failed to open file: " << p.string());
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

int invoke_cli(const std::vector<std::string>& args, std::string& out_str, std::string& err_str) {
    std::vector<const char*> argv;
    argv.reserve(args.size() + 1);
    argv.push_back("codlustrator");
    for (const auto& a : args) argv.push_back(a.c_str());
    std::ostringstream out;
    std::ostringstream err;
    const int rc = cli::run(static_cast<int>(argv.size()), argv.data(), out, err);
    out_str = out.str();
    err_str = err.str();
    return rc;
}

std::string trim_newlines(std::string s) {
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
    while (!s.empty() && (s.front() == '\n' || s.front() == '\r')) s.erase(s.begin());
    return s;
}

void check_generated_block(const std::filesystem::path& file_path, const std::string& tag,
                           const std::string& expected_markdown) {
    const std::string text = read_file_text(file_path);
    const std::string begin = "<!-- BEGIN GENERATED: " + tag + " -->";
    const std::string end = "<!-- END GENERATED: " + tag + " -->";
    const size_t bpos = text.find(begin);
    REQUIRE_MESSAGE(bpos != std::string::npos,
                    "missing marker '" << begin << "' in " << file_path.string());
    const size_t content_start = bpos + begin.size();
    const size_t epos = text.find(end, content_start);
    REQUIRE_MESSAGE(epos != std::string::npos,
                    "missing marker '" << end << "' in " << file_path.string());

    const std::string actual = trim_newlines(text.substr(content_start, epos - content_start));
    const std::string expected = trim_newlines(expected_markdown);
    CHECK_MESSAGE(actual == expected,
                  "stale generated block '" << tag << "' in " << file_path.string()
                                            << " — run 'scons && python3 scripts/sync_docs.py'");
}

std::string dummy_value_for_flag(std::string_view long_name) {
    if (long_name == "--project") return ".";
    if (long_name == "--param") return "k=v";
    if (long_name == "--palette") return "@palettes/default";
    if (long_name == "--dpi") return "96";
    if (long_name == "--time") return "0.5s";
    if (long_name == "--out") return "out.png";
    if (long_name == "--fps") return "15";
    if (long_name == "--frames-dir") return "frames";
    if (long_name == "--storyboard") return "2x2";
    if (long_name == "--scale") return "1.0";
    if (long_name == "--debug-grid") return "50";
    if (long_name == "--format") return "toon";
    if (long_name == "--depth") return "1";
    if (long_name == "--filter") return "*";
    if (long_name == "--node") return "card";
    if (long_name == "--tag") return "manga";
    if (long_name == "--medium") return "ink";
    return "val";
}

std::vector<std::pair<size_t, std::string>> extract_toon_fences(const std::string& md) {
    std::vector<std::pair<size_t, std::string>> blocks;
    std::istringstream iss(md);
    std::string line;
    size_t line_no = 0;
    bool in_toon = false;
    size_t start_line = 0;
    std::string cur;

    while (std::getline(iss, line)) {
        ++line_no;
        if (!in_toon) {
            if (line == "```toon" || line == "```toon\r") {
                in_toon = true;
                start_line = line_no + 1;
                cur.clear();
            }
        } else {
            if (line == "```" || line == "```\r") {
                in_toon = false;
                blocks.emplace_back(start_line, cur);
            } else {
                cur += line;
                cur.push_back('\n');
            }
        }
    }
    return blocks;
}

void validate_schema_fields_in_output(std::string_view topic, const schema::ObjectSchema& schema,
                                      const std::string& output) {
    for (const auto& f : schema.fields) {
        CHECK_MESSAGE(output.find(f.name) != std::string::npos,
                      "field '" << f.name << "' of '" << schema.context_name
                                << "' missing from `codlustrator schema " << topic << "`");
    }
}

bool schema_has_field(const schema::ObjectSchema& s, std::string_view name) {
    for (const auto& f : s.fields) {
        if (f.name == name) return true;
    }
    return false;
}

std::string indent_lines(const std::string& src, std::string_view prefix) {
    std::istringstream iss(src);
    std::string line;
    std::string out;
    while (std::getline(iss, line)) {
        if (!line.empty()) out += prefix;
        out += line;
        out.push_back('\n');
    }
    return out;
}

struct TempDir {
    std::filesystem::path path;

    explicit TempDir(const std::string& tag) {
        path = std::filesystem::temp_directory_path() / ("codlustrator_sync_" + tag);
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
        std::filesystem::create_directories(path);
    }

    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }

    void write_file(const std::string& rel, const std::string& content) const {
        const auto full = path / rel;
        std::filesystem::create_directories(full.parent_path());
        std::ofstream f(full, std::ios::binary | std::ios::trunc);
        REQUIRE(f.is_open());
        f << content;
    }
};

void validate_toon_fence_deeply(const std::string& label, const std::string& src, size_t idx) {
    auto parsed = toon::parse_string(src, label);
    INFO("Doc block at " << label << "\n" << parsed.diagnostics().format_all());
    REQUIRE(parsed.ok());

    const auto& root = parsed.value();
    const std::string minimal_manifest =
        "name: doc-check\n"
        "version: 0.1.0\n"
        "entries:\n"
        "  default: @art/doc_block\n";

    TempDir tmp("fence_" + std::to_string(idx));

    if (root.is_object()) {
        if (const auto* kind = root.get("kind"); kind && kind->is_string()) {
            const std::string& k = kind->as_string();
            tmp.write_file("project.toon", minimal_manifest);
            if (k == "palette") tmp.write_file("palettes/doc_block.toon", src);
            else if (k == "style" || k == "style_collection")
                tmp.write_file("styles/doc_block.toon", src);
            else if (k == "brush" || k == "brush_collection" || k == "brush_group")
                tmp.write_file("brushes/doc_block.toon", src);
            else if (k == "font" || k == "font_collection")
                tmp.write_file("fonts/doc_block.toon", src);
            else if (k == "scene" || k == "template" || k == "component")
                tmp.write_file("art/doc_block.toon", src);
            else
                FAIL("unknown kind '" << k << "' in doc block at " << label);
        } else if (root.get("name") && (root.get("entries") || root.get("paths"))) {
            tmp.write_file("project.toon", src);
        } else if (const auto* tl = root.get("timeline"); tl && tl->is_object()) {
            tmp.write_file("project.toon", minimal_manifest);
            tmp.write_file("art/doc_block.toon",
                           "kind: scene\nartboard: { width: 400px, height: 400px }\n" + src);
        } else {
            return;
        }
    } else if (root.is_array()) {
        tmp.write_file("project.toon", minimal_manifest);
        tmp.write_file("art/doc_block.toon",
                       "kind: scene\nartboard: { width: 400px, height: 400px }\nnodes:\n" +
                           indent_lines(src, "  "));
    } else {
        return;
    }

    auto loaded = loader::load_project(tmp.path);
    INFO("Deep load_project() validation failed at " << label << "\n"
                                                     << loaded.diagnostics().format_all());
    CHECK(loaded.ok());
}

} // namespace

TEST_CASE("Anti-drift: Generated Markdown blocks match live SchemaRegistry and CliRegistry byte-for-byte") {
    const std::string schema_md = schema::format_schema_markdown_reference();
    const std::string subschema_md = schema::format_subschema_markdown_reference();
    const std::string anim_md = schema::format_animatable_markdown_reference();
    const std::string cli_md = cli::format_cli_markdown_reference();

    check_generated_block(repo_root() / "skills" / "codlustrator" / "SKILL.md", "CLI_REFERENCE",
                          cli_md);
    check_generated_block(repo_root() / "skills" / "codlustrator" / "SKILL.md",
                          "ANIMATABLE_REFERENCE", anim_md);
    check_generated_block(repo_root() / "skills" / "codlustrator" / "SKILL.md", "SCHEMA_REFERENCE",
                          schema_md);
    check_generated_block(repo_root() / "skills" / "codlustrator" / "SKILL.md",
                          "SUBSCHEMA_REFERENCE", subschema_md);
    check_generated_block(repo_root() / "docs" / "language.md", "ANIMATABLE_REFERENCE", anim_md);
    check_generated_block(repo_root() / "docs" / "language.md", "SCHEMA_REFERENCE", schema_md);
    check_generated_block(repo_root() / "docs" / "language.md", "SUBSCHEMA_REFERENCE", subschema_md);
    check_generated_block(repo_root() / "core" / "docs" / "animation.md", "ANIMATABLE_REFERENCE",
                          anim_md);
    check_generated_block(repo_root() / "cli" / "docs" / "cli.md", "CLI_REFERENCE", cli_md);

    std::string sub_out, sub_err;
    REQUIRE(invoke_cli({"schema", "markdown-subschemas"}, sub_out, sub_err) == 0);
    CHECK(trim_newlines(sub_out) == trim_newlines(subschema_md));

    // Every enumerator from every EnumSpec in core/schema/enums.h must appear in generated docs.
    const std::string combined = schema_md + "\n" + subschema_md;
    auto check_enum_values = [&](std::string_view spec_name,
                                 const std::vector<std::string_view>& names) {
        for (std::string_view v : names) {
            CHECK_MESSAGE(combined.find("`" + std::string(v) + "`") != std::string::npos,
                          "enum value '" << v << "' from " << spec_name
                                         << " missing from generated schema/subschema reference");
        }
    };
    check_enum_values("kGraphicKindSpec", schema::kGraphicKindSpec.all_names());
    check_enum_values("kParamTypeSpec", schema::kParamTypeSpec.all_names());
    check_enum_values("kBlendModeSpec", schema::kBlendModeSpec.all_names());
    check_enum_values("kMaskMethodSpec", schema::kMaskMethodSpec.all_names());
    check_enum_values("kBlurDirectionSpec", schema::kBlurDirectionSpec.all_names());
    check_enum_values("kGrainBlendSpec", schema::kGrainBlendSpec.all_names());
    check_enum_values("kGradientSpreadSpec", schema::kGradientSpreadSpec.all_names());
    check_enum_values("kMeshInterpolationSpec", schema::kMeshInterpolationSpec.all_names());
    check_enum_values("kImageFitSpec", schema::kImageFitSpec.all_names());
    check_enum_values("kImageFilterSpec", schema::kImageFilterSpec.all_names());
    check_enum_values("kHalftoneShapeSpec", schema::kHalftoneShapeSpec.all_names());
    check_enum_values("kHalftoneFadeModeSpec", schema::kHalftoneFadeModeSpec.all_names());
    check_enum_values("kFillRuleSpec", schema::kFillRuleSpec.all_names());
    check_enum_values("kTextAlignSpec", schema::kTextAlignSpec.all_names());
    check_enum_values("kTextWrapModeSpec", schema::kTextWrapModeSpec.all_names());
    check_enum_values("kTextPathSideSpec", schema::kTextPathSideSpec.all_names());
    check_enum_values("kTextPathOverflowSpec", schema::kTextPathOverflowSpec.all_names());
    check_enum_values("kTextBaselineSpec", schema::kTextBaselineSpec.all_names());
    check_enum_values("kTextBoxModeSpec", schema::kTextBoxModeSpec.all_names());
    check_enum_values("kStrokeOrderSpec", schema::kStrokeOrderSpec.all_names());
    check_enum_values("kStrokeAlignSpec", schema::kStrokeAlignSpec.all_names());
    check_enum_values("kBrushTypeSpec", schema::kBrushTypeSpec.all_names());
    check_enum_values("kBrushMediumSpec", schema::kBrushMediumSpec.all_names());
    check_enum_values("kBrushInterpolationSpec", schema::kBrushInterpolationSpec.all_names());
    check_enum_values("kArtBrushBodyModeSpec", schema::kArtBrushBodyModeSpec.all_names());
    check_enum_values("kPathCurveModeSpec", schema::kPathCurveModeSpec.all_names());
    check_enum_values("kPatternModeSpec", schema::kPatternModeSpec.all_names());
    check_enum_values("kDeformAnchorSpec", schema::kDeformAnchorSpec.all_names());
    check_enum_values("kDeformAxisSpec", schema::kDeformAxisSpec.all_names());
    check_enum_values("kDeformAxisXYSpec", schema::kDeformAxisXYSpec.all_names());
    check_enum_values("kDeformFadeSpec", schema::kDeformFadeSpec.all_names());
    check_enum_values("kDeformInterpolationSpec", schema::kDeformInterpolationSpec.all_names());
    check_enum_values("kFontSourceSpec", schema::kFontSourceSpec.all_names());
}

TEST_CASE("Anti-drift: SchemaRegistry coverage in SKILL.md and live `codlustrator schema` (including sub-schemas)") {
    const std::string skill_md =
        read_file_text(repo_root() / "skills" / "codlustrator" / "SKILL.md");

    for (std::string_view k : schema::all_entity_kinds()) {
        CHECK_MESSAGE(skill_md.find(k) != std::string::npos,
                      "missing entity kind in SKILL.md: " << k);
    }
    for (std::string_view pt : schema::all_param_types()) {
        CHECK_MESSAGE(skill_md.find(pt) != std::string::npos,
                      "missing ParamType in SKILL.md: " << pt);
    }
    for (std::string_view nt : schema::all_node_types()) {
        CHECK_MESSAGE(skill_md.find(nt) != std::string::npos,
                      "missing node type in SKILL.md: " << nt);
        const auto s = schema::node_schema(nt);
        REQUIRE(s.has_value());
        for (const auto& f : s->fields) {
            CHECK_MESSAGE(skill_md.find(f.name) != std::string::npos,
                          "missing field '" << f.name << "' of node '" << nt << "' in SKILL.md");
        }
    }
    for (std::string_view gt : schema::all_gradient_types()) {
        CHECK_MESSAGE(skill_md.find(gt) != std::string::npos,
                      "missing gradient type in SKILL.md: " << gt);
    }
    for (std::string_view pft : schema::all_procedural_fill_types()) {
        CHECK_MESSAGE(skill_md.find(pft) != std::string::npos,
                      "missing procedural fill type in SKILL.md: " << pft);
    }
    for (std::string_view et : schema::all_effect_types()) {
        CHECK_MESSAGE(skill_md.find(et) != std::string::npos,
                      "missing effect type in SKILL.md: " << et);
    }
    for (std::string_view dt : schema::all_deform_types()) {
        CHECK_MESSAGE(skill_md.find(dt) != std::string::npos,
                      "missing deform type in SKILL.md: " << dt);
    }
    for (std::string_view mm : schema::all_mask_methods()) {
        CHECK_MESSAGE(skill_md.find(mm) != std::string::npos,
                      "missing mask method in SKILL.md: " << mm);
    }
    for (std::string_view bm : schema::all_blend_modes()) {
        CHECK_MESSAGE(skill_md.find(bm) != std::string::npos,
                      "missing blend mode in SKILL.md: " << bm);
    }
    for (std::string_view m : ir::all_brush_mediums()) {
        CHECK_MESSAGE(skill_md.find(m) != std::string::npos,
                      "missing brush medium in SKILL.md: " << m);
    }
    for (std::string_view t : ir::all_brush_tags()) {
        CHECK_MESSAGE(skill_md.find(t) != std::string::npos,
                      "missing brush tag in SKILL.md: " << t);
    }
    for (const auto& b : ir::std_brushes()) {
        CHECK_MESSAGE(skill_md.find(b.id) != std::string::npos,
                      "missing std brush in SKILL.md: " << b.id);
    }
    for (std::string_view fn : schema::all_expression_functions()) {
        CHECK_MESSAGE(skill_md.find(fn) != std::string::npos,
                      "missing expression function in SKILL.md: " << fn);
    }

    // Live `codlustrator schema` and every registered topic succeed
    std::string out, err;
    REQUIRE(invoke_cli({"schema"}, out, err) == 0);
    CHECK(!out.empty());
    for (std::string_view topic : schema::all_schema_topics()) {
        REQUIRE_MESSAGE(invoke_cli({"schema", std::string(topic)}, out, err) == 0,
                        "schema topic failed: " << topic << " err=" << err);
        CHECK(!out.empty());
    }

    // Composite schema topics expose all parent and child table/object schemas
    const std::vector<std::pair<std::string_view, schema::ObjectSchema>> topic_schemas = {
        {"project", schema::manifest_schema()},
        {"project", schema::manifest_paths_schema()},
        {"project", schema::manifest_defaults_schema()},
        {"palette", schema::palette_schema()},
        {"palette", schema::palette_row_schema()},
        {"style", schema::style_schema()},
        {"style", schema::style_collection_schema()},
        {"style", schema::style_entry_schema()},
        {"style", schema::style_row_schema()},
        {"style", schema::stroke_schema()},
        {"stroke", schema::stroke_schema()},
        {"brush", schema::brush_schema()},
        {"brush", schema::brush_collection_schema()},
        {"brush", schema::brush_entry_schema()},
        {"brush", schema::brush_variant_schema()},
        {"brush", schema::brush_profile_row_schema()},
        {"brush", schema::brush_group_schema()},
        {"font", schema::font_file_schema()},
        {"font", schema::font_collection_schema()},
        {"font", schema::font_row_schema()},
        {"scene", schema::graphic_schema(ir::GraphicKind::Scene)},
        {"scene", schema::param_decl_schema()},
        {"scene", schema::artboard_schema()},
        {"template", schema::graphic_schema(ir::GraphicKind::Template)},
        {"component", schema::graphic_schema(ir::GraphicKind::Component)},
        {"component", schema::bounds_schema()},
        {"pin", schema::anchor_link_schema()},
        {"polygon", schema::point_object_schema()},
        {"path", schema::path_command_row_schema()},
        {"path", schema::path_point_row_schema()},
        {"path", schema::path_segment_schema()},
        {"deform", schema::sway_deform_schema()},
        {"deform", schema::wave_deform_schema()},
        {"deform", schema::bend_deform_schema()},
        {"deform", schema::bulge_deform_schema()},
        {"deform", schema::taper_deform_schema()},
        {"deform", schema::twist_deform_schema()},
        {"deform", schema::skew_deform_schema()},
        {"deform", schema::roughen_deform_schema()},
        {"deform", schema::lattice_deform_schema()},
        {"deform", schema::lattice_point_row_schema()},
        {"deform", schema::pins_deform_schema()},
        {"deform", schema::pin_row_schema()},
        {"deform", schema::spine_deform_schema()},
        {"pattern", schema::pattern_override_schema()},
        {"polymesh", schema::polymesh_vertex_row_schema()},
        {"polymesh", schema::polymesh_face_row_schema()},
        {"timeline", schema::timeline_schema()},
        {"timeline", schema::track_schema()},
        {"timeline", schema::keyframe_schema()},
        {"gradients", schema::linear_gradient_schema()},
        {"gradients", schema::radial_gradient_schema()},
        {"gradients", schema::conic_gradient_schema()},
        {"gradients", schema::gradient_stop_row_schema()},
        {"gradients", schema::freeform_gradient_schema()},
        {"gradients", schema::freeform_point_row_schema()},
        {"gradients", schema::mesh_gradient_schema()},
        {"gradients", schema::mesh_point_row_schema()},
        {"image_fill", schema::image_fill_schema()},
        {"halftone", schema::halftone_fill_schema()},
        {"hatch", schema::hatch_fill_schema()},
        {"mask", schema::mask_schema()},
        {"effects", schema::drop_shadow_effect_schema()},
        {"effects", schema::inner_shadow_effect_schema()},
        {"effects", schema::outer_glow_effect_schema()},
        {"effects", schema::inner_glow_effect_schema()},
        {"effects", schema::blur_effect_schema()},
        {"effects", schema::grain_effect_schema()},
        {"grain", schema::grain_effect_schema()},
    };
    for (const auto& entry : topic_schemas) {
        REQUIRE(invoke_cli({"schema", std::string(entry.first)}, out, err) == 0);
        validate_schema_fields_in_output(entry.first, entry.second, out);
    }
}

TEST_CASE("Anti-drift: Structural parity across codecs, animatables, enums, expr, and init scaffold") {
    // 1. Flat stroke.* parity across style, style_entry, style_row, and polymesh_face_row
    const auto style_s = schema::style_schema();
    const auto style_entry_s = schema::style_entry_schema();
    const auto style_row_s = schema::style_row_schema();
    const auto face_s = schema::polymesh_face_row_schema();
    for (const auto& f : style_s.fields) {
        if (!f.name.starts_with("stroke.")) continue;
        CHECK_MESSAGE(schema_has_field(style_entry_s, f.name),
                      "flat stroke field missing from style_entry: " << f.name);
        CHECK_MESSAGE(schema_has_field(style_row_s, f.name),
                      "flat stroke field missing from style_row: " << f.name);
        CHECK_MESSAGE(schema_has_field(face_s, f.name),
                      "flat stroke field missing from polymesh_face_row: " << f.name);
    }

    // 2. artboard.background exposes Paint (supports solid, gradients, image, halftone, hatch)
    bool found_bg = false;
    for (const auto& f : schema::artboard_schema().fields) {
        if (f.name == "background") {
            found_bg = true;
            CHECK(f.type_desc == "Paint");
        }
    }
    CHECK(found_bg);

    // 3. Bidirectional animatable parity across codecs, validators, and ANIMATABLE_REFERENCE
    const std::string anim_md = schema::format_animatable_markdown_reference();
    bool saw_use = false;
    for (const auto& entry : schema::all_animatable_pairs()) {
        const std::string_view ntype = entry.first;
        const std::string_view prop = entry.second;
        if (ntype == "use") saw_use = true;
        CHECK_MESSAGE(schema::is_animatable_on_node(ntype, prop),
                      "pair not animatable: " << ntype << "." << prop);
        CHECK_MESSAGE(schema::is_known_animatable_property(prop),
                      "pair property unknown: " << prop);
        CHECK_MESSAGE(anim_md.find(prop) != std::string::npos,
                      "animatable property missing from ANIMATABLE_REFERENCE: " << prop);
    }
    CHECK(saw_use);

    for (std::string_view nt : schema::all_node_types()) {
        const auto ns = schema::node_schema(nt);
        REQUIRE(ns.has_value());
        for (const auto& f : ns->fields) {
            if (!f.animatable) continue;
            CHECK_MESSAGE(schema::is_animatable_on_node(nt, f.name),
                          "field marked animatable in codec but rejected on " << nt << ": "
                                                                              << f.name);
            CHECK_MESSAGE(anim_md.find(f.name) != std::string::npos,
                          "animatable node field missing from ANIMATABLE_REFERENCE: " << f.name);
        }
    }
    for (const auto& f : schema::stroke_schema().fields) {
        if (!f.animatable) continue;
        const std::string key = "stroke." + std::string(f.name);
        CHECK_MESSAGE(schema::is_known_animatable_property(key),
                      "stroke animatable field unknown: " << key);
        CHECK_MESSAGE(anim_md.find(key) != std::string::npos,
                      "stroke animatable field missing from ANIMATABLE_REFERENCE: " << key);
    }
    for (const auto& f : schema::polymesh_vertex_row_schema().fields) {
        if (f.name == "x" || f.name == "y") {
            CHECK(f.animatable);
            CHECK(schema::parse_polymesh_track_prop("vertices.v0." + std::string(f.name))
                      .has_value());
        }
    }
    for (const auto& f : schema::gradient_stop_row_schema().fields) {
        if (f.name == "offset" || f.name == "color") {
            CHECK(f.animatable);
            CHECK(schema::parse_gradient_track_prop("fill.stops[0]." + std::string(f.name))
                      .has_value());
        }
    }
    for (const auto& f : schema::path_point_row_schema().fields) {
        if (!f.animatable) continue;
        CHECK(schema::parse_path_point_track_prop("points.p0." + std::string(f.name)).has_value());
    }
    for (const auto& s :
         {schema::sway_deform_schema(), schema::wave_deform_schema(), schema::bend_deform_schema(),
          schema::bulge_deform_schema(), schema::taper_deform_schema(),
          schema::twist_deform_schema(), schema::skew_deform_schema(),
          schema::roughen_deform_schema()}) {
        for (const auto& f : s.fields) {
            if (!f.animatable) continue;
            CHECK(schema::parse_deform_track_prop("deform[0]." + std::string(f.name)).has_value());
            CHECK(anim_md.find("deform[i]." + std::string(f.name)) != std::string::npos);
        }
    }
    for (const auto& s : {schema::drop_shadow_effect_schema(), schema::inner_shadow_effect_schema(),
                          schema::outer_glow_effect_schema(), schema::inner_glow_effect_schema(),
                          schema::blur_effect_schema(), schema::grain_effect_schema()}) {
        for (const auto& f : s.fields) {
            if (!f.animatable) continue;
            CHECK(schema::parse_effect_track_prop("effects[0]." + std::string(f.name)).has_value());
            CHECK(anim_md.find("effects[i]." + std::string(f.name)) != std::string::npos);
        }
    }

    // 4. expr & brush enum parity
    const auto expr_fns = expr::all_expression_functions();
    const auto schema_fns = schema::all_expression_functions();
    REQUIRE(expr_fns.size() == schema_fns.size());
    for (size_t i = 0; i < expr_fns.size(); ++i) {
        CHECK(expr_fns[i] == schema_fns[i]);
    }
    const auto med_enum = schema::kBrushMediumSpec.all_names();
    const auto med_cat = ir::all_brush_mediums();
    REQUIRE(med_enum.size() == med_cat.size());
    for (size_t i = 0; i < med_enum.size(); ++i) {
        CHECK(med_enum[i] == med_cat[i]);
    }

    // 5. `codlustrator init` scaffold parity with manifest_paths_schema()
    TempDir tmp("init_parity");
    std::string out, err;
    REQUIRE(invoke_cli({"init", tmp.path.string()}, out, err) == 0);
    auto manifest = toon::parse_file(tmp.path / "project.toon");
    REQUIRE(manifest.ok());
    const auto* paths = manifest.value().get("paths");
    REQUIRE(paths != nullptr);
    for (const auto& f : schema::manifest_paths_schema().fields) {
        const auto* pv = paths->get(f.name);
        CHECK_MESSAGE((pv != nullptr && pv->is_string()),
                      "init project.toon missing paths." << f.name);
        if (pv && pv->is_string() && f.name != "renders") {
            CHECK_MESSAGE(std::filesystem::is_directory(tmp.path / pv->as_string()),
                          "init did not create directory for paths." << f.name << ": "
                                                                     << pv->as_string());
        }
    }
}

TEST_CASE("Anti-drift: Bidirectional CliRegistry parity across app.cpp, --help, and all docs") {
    const std::string skill_md =
        read_file_text(repo_root() / "skills" / "codlustrator" / "SKILL.md");
    const std::string agents_md =
        read_file_text(repo_root() / "skills" / "codlustrator" / "AGENTS.template.md");
    const std::string cli_doc = read_file_text(repo_root() / "cli" / "docs" / "cli.md");
    const std::string readme_md = read_file_text(repo_root() / "README.md");
    const std::string arch_md = read_file_text(repo_root() / "docs" / "architecture.md");
    const std::string gemini_md = read_file_text(repo_root() / "GEMINI.md");

    std::string global_help, err;
    REQUIRE(invoke_cli({"--help"}, global_help, err) == 0);

    for (const auto& cmd : cli::all_commands()) {
        CHECK_MESSAGE(global_help.find(cmd.name) != std::string::npos,
                      "command missing from --help: " << cmd.name);
        CHECK_MESSAGE(skill_md.find(cmd.name) != std::string::npos,
                      "command missing from SKILL.md: " << cmd.name);
        CHECK_MESSAGE(cli_doc.find(cmd.name) != std::string::npos,
                      "command missing from cli/docs/cli.md: " << cmd.name);
        CHECK_MESSAGE(readme_md.find(cmd.name) != std::string::npos,
                      "command missing from README.md: " << cmd.name);
        CHECK_MESSAGE(arch_md.find(cmd.name) != std::string::npos,
                      "command missing from docs/architecture.md: " << cmd.name);
        CHECK_MESSAGE(gemini_md.find(cmd.name) != std::string::npos,
                      "command missing from GEMINI.md: " << cmd.name);

        std::string cmd_help;
        REQUIRE(invoke_cli({std::string(cmd.name), "--help"}, cmd_help, err) == 0);

        // Unregistered flag must be rejected by CliRegistry gate (exit 2).
        std::string bad_out, bad_err;
        CHECK_MESSAGE(invoke_cli({std::string(cmd.name), "--unregistered-flag-xyz"}, bad_out,
                                 bad_err) == 2,
                      "command '" << cmd.name << "' did not reject unregistered flag");
        CHECK(bad_err.find("unknown option") != std::string::npos);

        // Every registered flag must be documented AND accepted by cli/app.cpp.
        for (const auto& flag : cmd.flags) {
            CHECK_MESSAGE(cmd_help.find(flag.long_name) != std::string::npos,
                          "flag '" << flag.long_name << "' missing from '" << cmd.name
                                   << " --help'");
            CHECK_MESSAGE(skill_md.find(flag.long_name) != std::string::npos,
                          "flag '" << flag.long_name << "' missing from SKILL.md");
            CHECK_MESSAGE(cli_doc.find(flag.long_name) != std::string::npos,
                          "flag '" << flag.long_name << "' missing from cli/docs/cli.md");

            std::vector<std::string> probe = {std::string(cmd.name), std::string(flag.long_name)};
            if (!flag.value_desc.empty()) {
                probe.push_back(dummy_value_for_flag(flag.long_name));
            }
            probe.push_back("--help");
            std::string probe_out, probe_err;
            const int rc = invoke_cli(probe, probe_out, probe_err);
            CHECK_MESSAGE(rc == 0, "registered flag '" << flag.long_name << "' failed on '"
                                                       << cmd.name << "': err=" << probe_err);
        }
    }

    // AGENTS.template.md stays aligned with project layout & agent workflow
    CHECK(agents_md.find("assets/") != std::string::npos);
    CHECK(agents_md.find("brushes/") != std::string::npos);
    CHECK(agents_md.find("codlustrator schema") != std::string::npos);
    CHECK(agents_md.find("codlustrator check") != std::string::npos);
    CHECK(agents_md.find("codlustrator inspect") != std::string::npos);
    CHECK(agents_md.find("codlustrator render") != std::string::npos);
    CHECK(agents_md.find("--storyboard") != std::string::npos);
}

TEST_CASE("Anti-drift: Every ```toon fenced block in docs and live schema outputs passes load_project()") {
    const std::vector<std::filesystem::path> doc_files = {
        repo_root() / "skills" / "codlustrator" / "SKILL.md",
        repo_root() / "docs" / "language.md",
        repo_root() / "core" / "docs" / "animation.md",
        repo_root() / "core" / "docs" / "ir.md",
        repo_root() / "core" / "docs" / "evaluator.md",
        repo_root() / "core" / "docs" / "renderer.md",
    };

    size_t fence_idx = 0;
    for (const auto& p : doc_files) {
        const std::string text = read_file_text(p);
        for (const auto& block : extract_toon_fences(text)) {
            validate_toon_fence_deeply(p.filename().string() + ":" + std::to_string(block.first),
                                       block.second, fence_idx++);
        }
    }

    // Also validate every ```toon example emitted by live `codlustrator schema <topic>`
    for (std::string_view topic : schema::all_schema_topics()) {
        std::string out, err;
        REQUIRE(invoke_cli({"schema", std::string(topic)}, out, err) == 0);
        for (const auto& block : extract_toon_fences(out)) {
            validate_toon_fence_deeply("schema/" + std::string(topic) + ":" +
                                           std::to_string(block.first),
                                       block.second, fence_idx++);
        }
    }
    CHECK(fence_idx >= 7);
}

TEST_CASE("Schema CLI suggests singular/closest topics and emits semantic Notes") {
    std::string out, err;
    const int rc = invoke_cli({"schema", "fonts"}, out, err);
    CHECK(rc == 2);
    CHECK(err.find("did you mean 'font'?") != std::string::npos);

    out.clear();
    err.clear();
    CHECK(invoke_cli({"schema", "circle"}, out, err) == 0);
    CHECK(out.find("Top-left") != std::string::npos);

    out.clear();
    err.clear();
    CHECK(invoke_cli({"schema", "text"}, out, err) == 0);
    CHECK(out.find("NOT additive") != std::string::npos);

    out.clear();
    err.clear();
    CHECK(invoke_cli({"schema", "polymesh"}, out, err) == 0);
    CHECK(out.find("Space-separated vertex IDs") != std::string::npos);
    CHECK(out.find("top left right") != std::string::npos);

    out.clear();
    err.clear();
    CHECK(invoke_cli({"schema", "pattern"}, out, err) == 0);
    CHECK(out.find("Mode: `linear`") != std::string::npos);
    CHECK(out.find("Mode: `polar`") != std::string::npos);
    CHECK(out.find("Mode: `grid`") != std::string::npos);
    CHECK(out.find("Mode: `path`") != std::string::npos);
    CHECK(out.find("Mode: `items`") != std::string::npos);
    CHECK(out.find("Loop Variables") != std::string::npos);
    CHECK(out.find("`$step_x`") != std::string::npos);
    CHECK(out.find("`$item.<col>`") != std::string::npos);
}
