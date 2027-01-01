#include "eval/evaluator.h"
#include "inspect/inspector.h"
#include "loader/project_loader.h"
#include "render/session.h"
#include "toon/parser.h"

#include <doctest.h>
#include <filesystem>
#include <fstream>

using namespace codlustrator;

namespace {

std::filesystem::path fixtures_dir() {
    return std::filesystem::path(CODLUSTRATOR_FIXTURES_DIR);
}

} // namespace

TEST_CASE("inspect_scene emits valid TOON round-trip parseable by libs/toon") {
    render::RenderSession session;
    REQUIRE(session.is_ready());

    auto loaded = loader::load_project(fixtures_dir() / "flyer");
    REQUIRE(loaded.ok());

    eval::EvalOptions eval_opts;
    eval_opts.text_measurer = &session.text_measurer();
    auto eval_res = eval::evaluate_project(loaded.value(), eval_opts);
    REQUIRE(eval_res.ok());

    inspect::InspectOptions opts;
    opts.format = inspect::InspectFormat::Toon;
    opts.include_anchors = true;

    const std::string toon_out = inspect::inspect_scene(eval_res.value(), opts);
    INFO(toon_out);

    auto reparsed = toon::parse_string(toon_out, "<inspect>");
    INFO(reparsed.diagnostics().format_all());
    REQUIRE(reparsed.ok());

    const auto& root = reparsed.value();
    REQUIRE(root.get("artboard") != nullptr);
    CHECK(root.get("artboard")->get("dpi")->as_int() == 96);
    CHECK(root.get("artboard")->get("palette")->as_string() == "neon-night");

    const auto* nodes = root.get("nodes");
    REQUIRE(nodes != nullptr);
    REQUIRE(nodes->is_array());
    CHECK(nodes->as_array().size() >= 6);

    bool found_hero = false;
    for (const auto& n : nodes->as_array()) {
        if (n.get("id")->as_string() == "hero_card") {
            found_hero = true;
            CHECK(n.get("type")->as_string() == "rect");
            CHECK(n.get("w")->as_number() > 400.0);
        }
    }
    CHECK(found_hero);

    const auto* anchors = root.get("anchors");
    REQUIRE(anchors != nullptr);
    REQUIRE(anchors->is_array());
    CHECK(anchors->as_array().size() >= 3);
}

TEST_CASE("inspect_scene emits structured JSON output with optional anchors") {
    eval::EvaluatedScene scene;
    scene.artboard_w = 200.0;
    scene.artboard_h = 100.0;
    scene.dpi = 96.0;
    scene.active_palette_id = "demo";

    eval::EvaluatedNode n;
    n.id = "box";
    n.type_name = "rect";
    n.world_bounds = eval::WorldBounds{10.0, 20.0, 50.0, 30.0};
    n.anchors.push_back(eval::EvaluatedAnchor{"pin_top", {25.0, 0.0}, {35.0, 20.0}});
    n.payload = eval::EvaluatedRect{50.0, 30.0, 0.0, 0.0, std::nullopt, std::nullopt};
    scene.nodes.push_back(std::move(n));

    inspect::InspectOptions opts;
    opts.format = inspect::InspectFormat::Json;
    opts.include_anchors = true;

    const std::string json = inspect::inspect_scene(scene, opts);
    CHECK(json.find("\"artboard\"") != std::string::npos);
    CHECK(json.find("\"id\": \"box\"") != std::string::npos);
    CHECK(json.find("\"anchor\": \"pin_top\"") != std::string::npos);
    CHECK(json.find("\"x\": 35") != std::string::npos);
}

TEST_CASE("inspect_scene emits hierarchical qualified IDs, --details, and W410/E410 bounds checks") {
    eval::EvaluatedScene scene;
    scene.artboard_w = 100.0;
    scene.artboard_h = 100.0;
    scene.dpi = 96.0;

    // 1. Nested group with qualified child + anchor + rotation/scale + fill/stroke details
    eval::EvaluatedNode child;
    child.id = "box";
    child.type_name = "rect";
    child.local_transform = eval::Matrix3x3::multiply(
        eval::Matrix3x3::rotate_deg(45.0), eval::Matrix3x3::scale(2.0, 1.5));
    child.world_bounds = eval::WorldBounds{10.0, 10.0, 30.0, 20.0};
    child.anchors.push_back(eval::EvaluatedAnchor{"pin", {15.0, 10.0}, {25.0, 20.0}});
    eval::EvaluatedStroke st;
    st.color = eval::EvaluatedColor{0x38, 0xe8, 0xff, 255};
    st.width = 2.0;
    child.payload = eval::EvaluatedRect{30.0, 20.0, 0.0, 0.0,
                                        eval::EvaluatedColor{0xff, 0x4d, 0x8d, 255}, st};

    eval::EvaluatedNode grp;
    grp.id = "card_when";
    grp.type_name = "group";
    grp.world_bounds = eval::WorldBounds{10.0, 10.0, 30.0, 20.0};
    eval::EvaluatedGroup eg;
    eg.children.push_back(std::move(child));
    grp.payload = std::move(eg);
    scene.nodes.push_back(std::move(grp));

    // 2. Overflowing unclipped node -> triggers W410 / E410
    eval::EvaluatedNode overflow;
    overflow.id = "out_of_bounds";
    overflow.type_name = "rect";
    overflow.world_bounds = eval::WorldBounds{80.0, 80.0, 50.0, 30.0};
    overflow.payload = eval::EvaluatedRect{50.0, 30.0, 0.0, 0.0, std::nullopt, std::nullopt};
    scene.nodes.push_back(std::move(overflow));

    // 3. Clipped group whose child overflows -> must NOT trigger W410 for the child
    eval::EvaluatedNode clipped_child;
    clipped_child.id = "big_inner";
    clipped_child.type_name = "rect";
    clipped_child.world_bounds = eval::WorldBounds{0.0, 0.0, 250.0, 250.0};
    clipped_child.payload = eval::EvaluatedRect{250.0, 250.0, 0.0, 0.0, std::nullopt, std::nullopt};

    eval::EvaluatedNode clip_grp;
    clip_grp.id = "viewport";
    clip_grp.type_name = "group";
    clip_grp.world_bounds = eval::WorldBounds{0.0, 0.0, 100.0, 100.0};
    eval::EvaluatedGroup ceg;
    ceg.clip_to_bounds = true;
    ceg.clip_w = 100.0;
    ceg.clip_h = 100.0;
    ceg.children.push_back(std::move(clipped_child));
    clip_grp.payload = std::move(ceg);
    scene.nodes.push_back(std::move(clip_grp));

    // TOON with --details & --anchors round-trip parseable
    inspect::InspectOptions opts;
    opts.format = inspect::InspectFormat::Toon;
    opts.include_anchors = true;
    opts.include_details = true;
    const std::string toon_out = inspect::inspect_scene(scene, opts);
    INFO(toon_out);
    auto reparsed = toon::parse_string(toon_out, "<inspect-details>");
    INFO(reparsed.diagnostics().format_all());
    REQUIRE(reparsed.ok());

    bool found_qualified = false;
    for (const auto& n : reparsed.value().get("nodes")->as_array()) {
        if (n.get("id")->as_string() == "card_when.box") {
            found_qualified = true;
            CHECK(n.get("rotate")->as_number() == doctest::Approx(45.0));
            CHECK(n.get("scale_x")->as_number() == doctest::Approx(2.0));
            CHECK(n.get("scale_y")->as_number() == doctest::Approx(1.5));
            CHECK(n.get("fill")->as_string() == "#ff4d8d");
            CHECK(n.get("stroke")->as_string() == "2px #38e8ff");
        }
    }
    CHECK(found_qualified);
    CHECK(reparsed.value().get("anchors")->as_array()[0].get("node")->as_string() ==
          "card_when.box");

    // JSON with --details
    opts.format = inspect::InspectFormat::Json;
    const std::string json_out = inspect::inspect_scene(scene, opts);
    CHECK(json_out.find("\"id\": \"card_when.box\"") != std::string::npos);
    CHECK(json_out.find("\"fill\": \"#ff4d8d\"") != std::string::npos);
    CHECK(json_out.find("\"stroke\": \"2px #38e8ff\"") != std::string::npos);

    // Bounds check: W410 on out_of_bounds, NOT on viewport.big_inner
    Diagnostics warn_diags;
    inspect::check_scene_bounds(scene, warn_diags, /*strict=*/false);
    CHECK_FALSE(warn_diags.has_errors());
    const std::string wmsg = warn_diags.format_all();
    CHECK(wmsg.find("W410") != std::string::npos);
    CHECK(wmsg.find("out_of_bounds") != std::string::npos);
    CHECK(wmsg.find("big_inner") == std::string::npos);

    // Strict bounds check -> E410 error
    Diagnostics err_diags;
    inspect::check_scene_bounds(scene, err_diags, /*strict=*/true);
    CHECK(err_diags.has_errors());
    CHECK(err_diags.format_all().find("E410") != std::string::npos);
}

TEST_CASE("Evaluator and Inspector report clipped world_bounds for nodes with structured clip:") {
    const std::filesystem::path tmp_dir =
        std::filesystem::temp_directory_path() / "codlustrator_clip_bounds_test";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    std::filesystem::create_directories(tmp_dir / "art");

    auto write_f = [&](const std::filesystem::path& rel, const std::string& content) {
        std::ofstream out(tmp_dir / rel, std::ios::out | std::ios::binary);
        out << content;
    };
    write_f("project.toon", "name: clip-bounds\nentries:\n  default: @art/main\n");
    write_f("art/main.toon", R"(kind: scene
artboard:
  width: 200px
  height: 200px
nodes:
  - id: hero
    type: rect
    x: -20px
    y: 10px
    width: 260px
    height: 180px
    fill: #336699
    clip:
      type: rect
      x: 40px
      y: 20px
      width: 120px
      height: 100px
)");

    auto loaded = loader::load_project(tmp_dir);
    INFO(loaded.diagnostics().format_all());
    REQUIRE(loaded.ok());
    auto ev = eval::evaluate_project(loaded.value());
    INFO(ev.diagnostics().format_all());
    REQUIRE(ev.ok());

    const auto* hero = ev.value().find_by_id("hero");
    REQUIRE(hero != nullptr);
    // Unclipped box is [-20..240, 10..190]; local clip [40..160, 20..120] -> world [20..140, 30..130]
    CHECK(hero->world_bounds.x == doctest::Approx(20.0));
    CHECK(hero->world_bounds.y == doctest::Approx(30.0));
    CHECK(hero->world_bounds.w == doctest::Approx(120.0));
    CHECK(hero->world_bounds.h == doctest::Approx(100.0));

    // Clipped visible bounds lie completely inside artboard -> zero W410 warnings
    Diagnostics bdiags;
    inspect::check_scene_bounds(ev.value(), bdiags, /*strict=*/true);
    CHECK_FALSE(bdiags.has_errors());
    CHECK(bdiags.empty());

    std::filesystem::remove_all(tmp_dir, ec);
}
