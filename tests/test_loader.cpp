#include "loader/project_loader.h"

#include <doctest.h>
#include <filesystem>
#include <fstream>

using namespace codelustrator;

namespace {

std::filesystem::path fixtures_dir() {
    return std::filesystem::path(CODELUSTRATOR_FIXTURES_DIR);
}

struct TempDir {
    std::filesystem::path path;

    explicit TempDir(const std::string& name) {
        path = std::filesystem::temp_directory_path() / ("codelustrator_test_" + name);
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
        std::filesystem::create_directories(path);
    }

    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }

    void write_file(const std::filesystem::path& rel, const std::string& content) const {
        const auto full = path / rel;
        std::filesystem::create_directories(full.parent_path());
        std::ofstream out(full, std::ios::out | std::ios::binary);
        out << content;
    }
};

} // namespace

TEST_CASE("ProjectLoader loads Stage 02 Flyer fixture into immutable ProjectIR") {
    auto res = loader::load_project(fixtures_dir() / "flyer");
    INFO(res.diagnostics().format_all());
    REQUIRE(res.ok());

    const ir::ProjectIR& project = res.value();
    CHECK(project.manifest.name == "event-flyer-demo");
    CHECK(project.manifest.version == "0.1.0");
    CHECK(project.manifest.paths.art == "art");
    CHECK(project.manifest.defaults.dpi == doctest::Approx(96.0));
    CHECK(project.manifest.defaults.palette == "@palettes/neon-night");

    // Palettes
    REQUIRE(project.palettes.size() == 2);
    const auto* neon = project.find_palette("neon-night");
    REQUIRE(neon != nullptr);
    REQUIRE(neon->colors.size() == 5);
    CHECK(neon->colors[0].id == "bg");
    CHECK(neon->colors[0].value.is_literal());
    CHECK(*neon->colors[0].value.as_literal() == "#0f1021");

    // Styles
    REQUIRE(project.styles.size() == 2);
    const auto* card_style = project.find_style("flyer-styles.card");
    REQUIRE(card_style != nullptr);
    REQUIRE(card_style->stroke.has_value());

    // Fonts
    REQUIRE(project.fonts.size() == 2);
    const auto* display_font = project.find_font("typography.display");
    REQUIRE(display_font != nullptr);
    CHECK(display_font->source == ir::FontSource::System);
    CHECK(display_font->family == "DejaVu Sans");
    CHECK(display_font->weight == 700);

    // Graphics: badge component, event-flyer template, concert-flyer scene
    REQUIRE(project.graphics.size() == 3);

    const auto* badge = project.find_graphic("components/badge");
    REQUIRE(badge != nullptr);
    CHECK(badge->kind == ir::GraphicKind::Component);
    CHECK(badge->params.size() == 4);
    REQUIRE(badge->bounds.has_value());
    REQUIRE(badge->anchors.size() == 1);
    CHECK(badge->anchors[0].name == "mount");
    REQUIRE(badge->nodes.size() == 2);

    const auto* tpl = project.find_graphic("templates/event-flyer");
    REQUIRE(tpl != nullptr);
    CHECK(tpl->kind == ir::GraphicKind::Template);
    REQUIRE(tpl->artboard.has_value());
    CHECK(tpl->artboard->width.as_expr()->text == "148mm");
    REQUIRE(tpl->nodes.size() == 5);

    // Verify attach and pin anchor links on template nodes.
    const auto& badge_slot = tpl->nodes[1];
    CHECK(badge_slot.id == "badge_slot");
    REQUIRE(badge_slot.anchor_link.has_value());
    CHECK(badge_slot.anchor_link->mode == ir::AnchorMode::Attach);
    CHECK(badge_slot.anchor_link->target_node_id == "hero_card");
    CHECK(badge_slot.anchor_link->target_anchor == "badge_socket");

    const auto& footer_slot = tpl->nodes[4];
    REQUIRE(footer_slot.anchor_link.has_value());
    CHECK(footer_slot.anchor_link->mode == ir::AnchorMode::Pin);
    CHECK(footer_slot.anchor_link->target_node_id == "artboard");
    CHECK(footer_slot.anchor_link->target_anchor == "bottom-center");
    REQUIRE(footer_slot.anchor_link->offset_y.has_value());
    CHECK(footer_slot.anchor_link->offset_y->as_expr()->text == "-12mm");

    const auto* concert = project.find_graphic("concert-flyer");
    REQUIRE(concert != nullptr);
    CHECK(concert->kind == ir::GraphicKind::Scene);
    REQUIRE(concert->use_ref.has_value());
    CHECK(*concert->use_ref == "./templates/event-flyer.toon");
    CHECK(concert->with.size() == 3);
    REQUIRE(concert->slots.size() == 2);
}

TEST_CASE("ProjectLoader supports dual path representation (d string and TOON command table)") {
    TempDir tmp("dual_path");
    tmp.write_file("project.toon", "name: path-demo\n");
    tmp.write_file("art/shapes.toon", R"(kind: scene
nodes:
  - id: p_svg
    type: path
    d: "M 0 0 L 100 0 Z"
  - id: p_tbl
    type: path
    commands[3]{op,x1,y1,x2,y2,x,y}:
      M,0,0,0,0,0,0
      L,0,0,0,0,100,0
      Z,0,0,0,0,0,0
)");

    auto res = loader::load_project(tmp.path);
    INFO(res.diagnostics().format_all());
    REQUIRE(res.ok());
    const auto* g = res.value().find_graphic("shapes");
    REQUIRE(g != nullptr);
    REQUIRE(g->nodes.size() == 2);

    const auto* p0 = std::get_if<ir::PathIR>(&g->nodes[0].payload);
    REQUIRE(p0 != nullptr);
    CHECK(p0->path.is_svg_d());

    const auto* p1 = std::get_if<ir::PathIR>(&g->nodes[1].payload);
    REQUIRE(p1 != nullptr);
    CHECK(p1->path.is_command_table());
    CHECK(std::get<std::vector<ir::PathCommandIR>>(p1->path.data).size() == 3);
}

TEST_CASE("ProjectLoader accumulates multiple schema errors across invalid nodes") {
    TempDir tmp("invalid_schema");
    tmp.write_file("project.toon", "name: broken-demo\n");
    tmp.write_file("art/bad.toon", R"(kind: scene
params:
  p1:
    type: UnknownType
nodes:
  - id: dup_node
    type: path
    d: "M 0 0 Z"
    commands[1]{op,x,y}:
      M,0,0
  - id: dup_node
    type: rect
    width: 10px
    height: 10px
    pin:
      target: invalid_target_no_dot
    attach:
      target: other.center
)");

    auto res = loader::load_project(tmp.path);
    CHECK_FALSE(res.ok());

    const auto& items = res.diagnostics().items();
    bool has_e215 = false; // unknown param type
    bool has_e212 = false; // both d and commands
    bool has_e216 = false; // duplicate node id
    bool has_e213 = false; // both pin and attach
    for (const auto& d : items) {
        if (d.code == "E215") has_e215 = true;
        if (d.code == "E212") has_e212 = true;
        if (d.code == "E216") has_e216 = true;
        if (d.code == "E213") has_e213 = true;
    }
    CHECK(has_e215);
    CHECK(has_e212);
    CHECK(has_e216);
    CHECK(has_e213);
}

TEST_CASE("ProjectLoader reports E200 when project.toon is missing") {
    TempDir tmp("missing_manifest");
    auto res = loader::load_project(tmp.path);
    CHECK_FALSE(res.ok());
    REQUIRE(res.diagnostics().error_count() == 1);
    CHECK(res.diagnostics().items()[0].code == "E200");
}
