#include "cli/app.h"
#include "cli/cli_registry.h"
#include "common/diagnostics.h"
#include "schema/registry.h"
#include "toon/parser.h"

#include <doctest.h>
#include <filesystem>
#include <fstream>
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

} // namespace

TEST_CASE("Anti-drift: Generated Markdown blocks match live SchemaRegistry and CliRegistry byte-for-byte") {
    const std::string schema_md = schema::format_schema_markdown_reference();
    const std::string anim_md = schema::format_animatable_markdown_reference();
    const std::string cli_md = cli::format_cli_markdown_reference();

    check_generated_block(repo_root() / "skills" / "codlustrator" / "SKILL.md", "CLI_REFERENCE",
                          cli_md);
    check_generated_block(repo_root() / "skills" / "codlustrator" / "SKILL.md",
                          "ANIMATABLE_REFERENCE", anim_md);
    check_generated_block(repo_root() / "skills" / "codlustrator" / "SKILL.md", "SCHEMA_REFERENCE",
                          schema_md);
    check_generated_block(repo_root() / "docs" / "language.md", "ANIMATABLE_REFERENCE", anim_md);
    check_generated_block(repo_root() / "docs" / "language.md", "SCHEMA_REFERENCE", schema_md);
    check_generated_block(repo_root() / "core" / "docs" / "animation.md", "ANIMATABLE_REFERENCE",
                          anim_md);
    check_generated_block(repo_root() / "cli" / "docs" / "cli.md", "CLI_REFERENCE", cli_md);
}

TEST_CASE("Anti-drift: SchemaRegistry coverage in SKILL.md and live `codlustrator schema` (including sub-schemas)") {
    const std::string skill_md =
        read_file_text(repo_root() / "skills" / "codlustrator" / "SKILL.md");

    for (std::string_view k : schema::all_entity_kinds()) {
        CHECK_MESSAGE(skill_md.find(k) != std::string::npos,
                      "missing entity kind in SKILL.md: " << k);
    }
    for (std::string_view nt : schema::all_node_types()) {
        CHECK_MESSAGE(skill_md.find(nt) != std::string::npos,
                      "missing node type in SKILL.md: " << nt);
        const auto schema = schema::node_schema(nt);
        REQUIRE(schema.has_value());
        for (const auto& f : schema->fields) {
            CHECK_MESSAGE(skill_md.find(f.name) != std::string::npos,
                          "missing field '" << f.name << "' of node '" << nt << "' in SKILL.md");
        }
    }
    for (std::string_view gt : schema::all_gradient_types()) {
        CHECK_MESSAGE(skill_md.find(gt) != std::string::npos,
                      "missing gradient type in SKILL.md: " << gt);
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
        const std::string_view topic = entry.first;
        const schema::ObjectSchema& s = entry.second;
        REQUIRE(invoke_cli({"schema", std::string(topic)}, out, err) == 0);
        validate_schema_fields_in_output(topic, s, out);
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
            CHECK_MESSAGE(rc == 0,
                          "registered flag '" << flag.long_name << "' failed on '" << cmd.name
                                              << "': err=" << probe_err);
        }
    }

    // AGENTS.template.md stays aligned with project layout & agent workflow
    CHECK(agents_md.find("assets/") != std::string::npos);
    CHECK(agents_md.find("codlustrator schema") != std::string::npos);
    CHECK(agents_md.find("codlustrator check") != std::string::npos);
    CHECK(agents_md.find("codlustrator inspect") != std::string::npos);
    CHECK(agents_md.find("codlustrator render") != std::string::npos);
    CHECK(agents_md.find("--storyboard") != std::string::npos);
}

TEST_CASE("Anti-drift: Every ```toon fenced block in docs parses cleanly and validates against SchemaRegistry") {
    const std::vector<std::filesystem::path> doc_files = {
        repo_root() / "skills" / "codlustrator" / "SKILL.md",
        repo_root() / "docs" / "language.md",
        repo_root() / "core" / "docs" / "animation.md",
        repo_root() / "core" / "docs" / "ir.md",
        repo_root() / "core" / "docs" / "evaluator.md",
        repo_root() / "core" / "docs" / "renderer.md",
    };

    for (const auto& p : doc_files) {
        const std::string text = read_file_text(p);
        const auto blocks = extract_toon_fences(text);
        for (const auto& block : blocks) {
            const size_t line_no = block.first;
            const std::string& src = block.second;
            auto parsed = toon::parse_string(src, p.filename().string() + ":" +
                                                      std::to_string(line_no));
            INFO("Doc block at " << p.string() << ":" << line_no << "\n"
                                 << parsed.diagnostics().format_all());
            REQUIRE(parsed.ok());

            const auto& root = parsed.value();
            if (!root.is_object()) continue;

            Diagnostics schema_diags;
            if (const auto* kind = root.get("kind"); kind && kind->is_string()) {
                const std::string& k = kind->as_string();
                if (k == "palette") schema::validate_object_keys(root, schema::palette_schema(), schema_diags);
                else if (k == "style") schema::validate_object_keys(root, schema::style_schema(), schema_diags);
                else if (k == "style_collection")
                    schema::validate_object_keys(root, schema::style_collection_schema(), schema_diags);
                else if (k == "brush")
                    schema::validate_object_keys(root, schema::brush_schema(), schema_diags);
                else if (k == "brush_collection")
                    schema::validate_object_keys(root, schema::brush_collection_schema(), schema_diags);
                else if (k == "brush_group")
                    schema::validate_object_keys(root, schema::brush_group_schema(), schema_diags);
                else if (k == "font") schema::validate_object_keys(root, schema::font_file_schema(), schema_diags);
                else if (k == "font_collection")
                    schema::validate_object_keys(root, schema::font_collection_schema(), schema_diags);
                else if (k == "scene")
                    schema::validate_object_keys(root, schema::graphic_schema(ir::GraphicKind::Scene),
                                                 schema_diags);
                else if (k == "template")
                    schema::validate_object_keys(root, schema::graphic_schema(ir::GraphicKind::Template),
                                                 schema_diags);
                else if (k == "component")
                    schema::validate_object_keys(root, schema::graphic_schema(ir::GraphicKind::Component),
                                                 schema_diags);
            } else if (root.get("name") && (root.get("entries") || root.get("paths"))) {
                schema::validate_object_keys(root, schema::manifest_schema(), schema_diags);
                if (const auto* paths = root.get("paths")) {
                    schema::validate_object_keys(*paths, schema::manifest_paths_schema(), schema_diags);
                }
                if (const auto* defs = root.get("defaults")) {
                    schema::validate_object_keys(*defs, schema::manifest_defaults_schema(), schema_diags);
                }
            } else if (const auto* tl = root.get("timeline"); tl && tl->is_object()) {
                schema::validate_object_keys(*tl, schema::timeline_schema(), schema_diags);
                if (const auto* tracks = tl->get("tracks"); tracks && tracks->is_array()) {
                    for (const auto& tr : tracks->as_array()) {
                        schema::validate_object_keys(tr, schema::track_schema(), schema_diags);
                        if (const auto* kfs = tr.get("keyframes"); kfs && kfs->is_array()) {
                            for (const auto& kf : kfs->as_array()) {
                                schema::validate_object_keys(kf, schema::keyframe_schema(), schema_diags);
                            }
                        }
                    }
                }
            }
            INFO("Schema validation at " << p.string() << ":" << line_no << "\n"
                                         << schema_diags.format_all());
            CHECK_FALSE(schema_diags.has_errors());
        }
    }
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
