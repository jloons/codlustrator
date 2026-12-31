#include "eval/evaluator.h"
#include "inspect/inspector.h"
#include "loader/project_loader.h"
#include "render/session.h"
#include "toon/parser.h"

#include <doctest.h>
#include <filesystem>

using namespace codelustrator;

namespace {

std::filesystem::path fixtures_dir() {
    return std::filesystem::path(CODELUSTRATOR_FIXTURES_DIR);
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
