#include "eval/evaluator.h"
#include "loader/project_loader.h"

#include <cmath>
#include <doctest.h>
#include <filesystem>
#include <fstream>

using namespace codelustrator;

namespace {

std::filesystem::path fixtures_dir() {
    return std::filesystem::path(CODELUSTRATOR_FIXTURES_DIR);
}

struct TempProject {
    std::filesystem::path path;

    explicit TempProject(const std::string& name) {
        path = std::filesystem::temp_directory_path() / ("codelustrator_eval_" + name);
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
        std::filesystem::create_directories(path);
    }

    ~TempProject() {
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

TEST_CASE("Evaluator evaluates Flyer fixture with DPI conversion, palette swap, slots, and anchors") {
    auto loaded = loader::load_project(fixtures_dir() / "flyer");
    INFO(loaded.diagnostics().format_all());
    REQUIRE(loaded.ok());

    // 1. Default evaluation (96 DPI, neon-night palette)
    auto eval_res = eval::evaluate_project(loaded.value());
    INFO(eval_res.diagnostics().format_all());
    REQUIRE(eval_res.ok());

    const eval::EvaluatedScene& scene = eval_res.value();
    CHECK(scene.dpi == doctest::Approx(96.0));
    CHECK(scene.artboard_w == doctest::Approx(148.0 * 96.0 / 25.4));
    CHECK(scene.artboard_h == doctest::Approx(210.0 * 96.0 / 25.4));
    CHECK(scene.active_palette_id == "neon-night");
    REQUIRE(scene.background.has_value());
    CHECK(scene.background->r == 0x0f);
    CHECK(scene.background->g == 0x10);
    CHECK(scene.background->b == 0x21);

    // Verify hero_card bounds (8%..92% W, 8%..52% H)
    const auto* hero = scene.find_by_id("hero_card");
    REQUIRE(hero != nullptr);
    CHECK(hero->world_bounds.x == doctest::Approx(scene.artboard_w * 0.08));
    CHECK(hero->world_bounds.y == doctest::Approx(scene.artboard_h * 0.08));
    CHECK(hero->world_bounds.w == doctest::Approx(scene.artboard_w * 0.84));
    CHECK(hero->world_bounds.h == doctest::Approx(scene.artboard_h * 0.44));

    // Verify headline text interpolation and centering on hero_card.title_anchor
    const auto* headline = scene.find_by_id("headline");
    REQUIRE(headline != nullptr);
    const auto* htext = std::get_if<eval::EvaluatedText>(&headline->payload);
    REQUIRE(htext != nullptr);
    CHECK(htext->content == "CODELUSTRATOR LIVE");
    CHECK(std::filesystem::exists(htext->font_path));
    const double expected_title_cx = hero->world_bounds.x + hero->world_bounds.w * 0.5;
    const double expected_title_cy = hero->world_bounds.y + hero->world_bounds.h * 0.42;
    CHECK(headline->world_bounds.x + headline->world_bounds.w * 0.5 ==
          doctest::Approx(expected_title_cx));
    CHECK(headline->world_bounds.y + headline->world_bounds.h * 0.5 ==
          doctest::Approx(expected_title_cy));

    // Verify injected slot node `featured_badge` exists and was evaluated inside `badge_slot`.
    const auto* badge = scene.find_by_id("featured_badge");
    REQUIRE(badge != nullptr);

    // 2. Palette swap + 300 DPI + CLI title override
    eval::EvalOptions opts;
    opts.dpi_override = 300.0;
    opts.palette_override = "@palettes/warm-paper";
    opts.param_overrides.emplace_back("title", "PRINT SUMMIT");

    auto print_res = eval::evaluate_project(loaded.value(), opts);
    INFO(print_res.diagnostics().format_all());
    REQUIRE(print_res.ok());
    CHECK(print_res.value().artboard_w == doctest::Approx(148.0 * 300.0 / 25.4));
    CHECK(print_res.value().active_palette_id == "warm-paper");
    CHECK(print_res.value().background->r == 0xfa);
    CHECK(print_res.value().background->g == 0xf5);
    CHECK(print_res.value().background->b == 0xeb);
    const auto* print_hl = print_res.value().find_by_id("headline");
    REQUIRE(print_hl != nullptr);
    CHECK(std::get<eval::EvaluatedText>(print_hl->payload).content == "PRINT SUMMIT");
}

TEST_CASE("Evaluator distinguishes rigid attach (inherits rotation) vs pin (position-only)") {
    TempProject tmp("attach_vs_pin");
    tmp.write_file("project.toon", "name: rig-test\nentries:\n  default: @art/rig\n");
    tmp.write_file("art/rig.toon", R"(kind: scene
artboard:
  width: 400px
  height: 400px
nodes:
  - id: upper_arm
    type: rect
    x: 100px
    y: 100px
    width: 100px
    height: 20px
    rotate: 90deg
    anchors:
      elbow: [100px, 0px]

  - id: forearm
    type: rect
    width: 80px
    height: 20px
    attach:
      self: origin
      target: upper_arm.elbow

  - id: label_box
    type: rect
    width: 40px
    height: 10px
    pin:
      self: top-left
      target: upper_arm.elbow
)");

    auto loaded = loader::load_project(tmp.path);
    REQUIRE(loaded.ok());
    auto res = eval::evaluate_project(loaded.value());
    INFO(res.diagnostics().format_all());
    REQUIRE(res.ok());

    // upper_arm rotated 90deg clockwise around (100, 100):
    // local (100, 0) maps to world (100, 200).
    const auto* forearm = res.value().find_by_id("forearm");
    REQUIRE(forearm != nullptr);
    // Rigid attach inherits 90deg rotation: forearm's local (80, 0) maps to world (100, 280)!
    const eval::Vec2 forearm_tip = forearm->world_transform.transform_point(eval::Vec2{80.0, 0.0});
    CHECK(forearm_tip.x == doctest::Approx(100.0).epsilon(1e-6));
    CHECK(forearm_tip.y == doctest::Approx(280.0).epsilon(1e-6));

    // Pin moves label_box to (100, 200) WITHOUT inheriting 90deg rotation!
    const auto* label = res.value().find_by_id("label_box");
    REQUIRE(label != nullptr);
    CHECK(label->world_bounds.x == doctest::Approx(100.0).epsilon(1e-6));
    CHECK(label->world_bounds.y == doctest::Approx(200.0).epsilon(1e-6));
    CHECK(label->world_bounds.w == doctest::Approx(40.0).epsilon(1e-6));
    CHECK(label->world_bounds.h == doctest::Approx(10.0).epsilon(1e-6));
}

TEST_CASE("Evaluator resolves cross-project local dependency @flyerlib/components/star-badge") {
    TempProject tmp("cross_pkg");
    const std::string lib_path = (fixtures_dir() / "flyer-lib").string();
    tmp.write_file("project.toon", "name: consumer\ndeps:\n  flyerlib: \"" + lib_path +
                                       "\"\nentries:\n  default: @art/main\n");
    tmp.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 200px
  height: 200px
nodes:
  - id: star
    type: use
    ref: @flyerlib/components/star-badge
    with:
      color: "#00ff88"
)");

    auto loaded = loader::load_project(tmp.path);
    INFO(loaded.diagnostics().format_all());
    REQUIRE(loaded.ok());
    auto res = eval::evaluate_project(loaded.value());
    INFO(res.diagnostics().format_all());
    REQUIRE(res.ok());

    const auto* diamond = res.value().find_by_id("diamond");
    REQUIRE(diamond != nullptr);
    const auto* path = std::get_if<eval::EvaluatedPath>(&diamond->payload);
    REQUIRE(path != nullptr);
    CHECK(path->commands.size() == 5);
    REQUIRE(path->fill.has_value());
    CHECK(path->fill->r == 0x00);
    CHECK(path->fill->g == 0xff);
    CHECK(path->fill->b == 0x88);
}

TEST_CASE("Evaluator rejects % on root artboard, anchor cycles, and missing required params") {
    SUBCASE("percentage on root artboard -> E305") {
        TempProject tmp("pct_artboard");
        tmp.write_file("project.toon", "name: bad-ab\nentries:\n  default: @art/main\n");
        tmp.write_file("art/main.toon", "kind: scene\nartboard:\n  width: 100%\n  height: 200px\n");
        auto loaded = loader::load_project(tmp.path);
        REQUIRE(loaded.ok());
        auto res = eval::evaluate_project(loaded.value());
        CHECK_FALSE(res.ok());
        CHECK(res.diagnostics().items()[0].code == "E305");
    }

    SUBCASE("anchor cycle a -> b -> a -> E404") {
        TempProject tmp("anchor_cycle");
        tmp.write_file("project.toon", "name: cyc\nentries:\n  default: @art/main\n");
        tmp.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 200px
  height: 200px
nodes:
  - id: a
    type: rect
    width: 20px
    height: 20px
    pin:
      target: b.center
  - id: b
    type: rect
    width: 20px
    height: 20px
    pin:
      target: a.center
)");
        auto loaded = loader::load_project(tmp.path);
        REQUIRE(loaded.ok());
        auto res = eval::evaluate_project(loaded.value());
        CHECK_FALSE(res.ok());
        bool found_e404 = false;
        for (const auto& d : res.diagnostics().items()) {
            if (d.code == "E404") found_e404 = true;
        }
        CHECK(found_e404);
    }

    SUBCASE("missing required parameter -> E401") {
        TempProject tmp("missing_param");
        tmp.write_file("project.toon", "name: mp\nentries:\n  default: @art/main\n");
        tmp.write_file("art/main.toon", R"(kind: scene
params:
  required_title:
    type: String
artboard:
  width: 100px
  height: 100px
)");
        auto loaded = loader::load_project(tmp.path);
        REQUIRE(loaded.ok());
        auto res = eval::evaluate_project(loaded.value());
        CHECK_FALSE(res.ok());
        CHECK(res.diagnostics().items()[0].code == "E401");
    }
}
