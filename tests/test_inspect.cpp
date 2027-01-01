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

TEST_CASE("Stage 17: inspect --depth, --filter, --summary, and path_sample details (TOON & JSON)") {
    const std::filesystem::path tmp_dir =
        std::filesystem::temp_directory_path() / "codlustrator_inspect_stage17_test";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    std::filesystem::create_directories(tmp_dir / "art");

    auto write_f = [&](const std::filesystem::path& rel, const std::string& content) {
        std::ofstream out(tmp_dir / rel, std::ios::out | std::ios::binary);
        out << content;
    };
    write_f("project.toon", "name: s17-inspect\nentries:\n  default: @art/main\n");
    write_f("art/badge.toon", R"(kind: component
bounds:
  width: 40px
  height: 20px
anchors:
  tip: [40px, 10px]
nodes:
  - id: bg
    type: rect
    width: 40px
    height: 20px
    fill: #224488
  - id: dot
    type: circle
    r: 4px
    fill: #ffffff
)");
    write_f("art/main.toon", R"(kind: scene
artboard:
  width: 400px
  height: 300px
nodes:
  - id: hero
    type: group
    nodes:
      - id: left_eye
        type: circle
        x: 40px
        y: 50px
        r: 10px
        fill: #ffaa00
      - id: badge_inst
        type: use
        ref: @art/badge
        x: 80px
        y: 40px
  - id: dots
    type: pattern
    mode: path
    count: 5
    path: "M 10 20 L 210 20"
    node:
      type: circle
      r: 3px
      fill: #00ccff
  - id: gem
    type: polymesh
    vertices[4]{id,x,y}:
      t,100px,100px
      l,70px,150px
      r,130px,150px
      b,100px,200px
    faces[2]{vertices,fill}:
      "t l r",#ff4488
      "l b r",#8822ff
)");

    auto loaded = loader::load_project(tmp_dir);
    REQUIRE(loaded.ok());
    auto ev = eval::evaluate_project(loaded.value());
    REQUIRE(ev.ok());
    const auto& scene = ev.value();

    // 1. --depth 1: only top-level nodes (hero, dots, gem)
    {
        inspect::InspectOptions opts;
        opts.max_depth = 1;
        const std::string toon = inspect::inspect_scene(scene, opts);
        auto reparsed = toon::parse_string(toon, "<depth1>");
        REQUIRE(reparsed.ok());
        const auto& arr = reparsed.value().get("nodes")->as_array();
        CHECK(arr.size() == 3);
        CHECK(arr[0].get("id")->as_string() == "hero");
        CHECK(arr[1].get("id")->as_string() == "dots");
        CHECK(arr[2].get("id")->as_string() == "gem");
    }

    // 2. --filter glob "*.eye*" matches hero.left_eye
    {
        inspect::InspectOptions opts;
        opts.filter = "*eye*";
        const std::string toon = inspect::inspect_scene(scene, opts);
        auto reparsed = toon::parse_string(toon, "<filter-glob>");
        REQUIRE(reparsed.ok());
        const auto& arr = reparsed.value().get("nodes")->as_array();
        REQUIRE(arr.size() == 1);
        CHECK(arr[0].get("id")->as_string() == "hero.left_eye");
    }

    // 3. --filter prefix "hero.badge_inst" matches subtree
    {
        inspect::InspectOptions opts;
        opts.filter = "hero.badge_inst";
        opts.include_anchors = true;
        const std::string toon = inspect::inspect_scene(scene, opts);
        auto reparsed = toon::parse_string(toon, "<filter-prefix>");
        REQUIRE(reparsed.ok());
        const auto& arr = reparsed.value().get("nodes")->as_array();
        CHECK(arr.size() == 3); // badge_inst, badge_inst.bg, badge_inst.dot
        const auto& anchors = reparsed.value().get("anchors")->as_array();
        REQUIRE(anchors.size() == 1);
        CHECK(anchors[0].get("node")->as_string() == "hero.badge_inst");
    }

    // 4. --summary collapses pattern (5), polymesh (2), and use (2) into parent rows with children count
    {
        inspect::InspectOptions opts;
        opts.summary = true;
        const std::string toon = inspect::inspect_scene(scene, opts);
        INFO(toon);
        auto reparsed = toon::parse_string(toon, "<summary>");
        REQUIRE(reparsed.ok());
        const auto& arr = reparsed.value().get("nodes")->as_array();
        // hero, hero.left_eye, hero.badge_inst (collapsed), dots (collapsed), gem (collapsed)
        REQUIRE(arr.size() == 5);
        CHECK(arr[2].get("id")->as_string() == "hero.badge_inst");
        CHECK(arr[2].get("type")->as_string() == "use");
        CHECK(arr[2].get("children")->as_int() == 2);
        CHECK(arr[3].get("id")->as_string() == "dots");
        CHECK(arr[3].get("children")->as_int() == 5);
        CHECK(arr[4].get("id")->as_string() == "gem");
        CHECK(arr[4].get("children")->as_int() == 2);

        opts.format = inspect::InspectFormat::Json;
        const std::string json = inspect::inspect_scene(scene, opts);
        CHECK(json.find("\"children\": 5") != std::string::npos);
        CHECK(json.find("\"children\": 2") != std::string::npos);
    }

    // 5. --details on path pattern children includes sample_x/sample_y/tangent_deg (TOON & JSON)
    {
        inspect::InspectOptions opts;
        opts.filter = "dots.*";
        opts.include_details = true;
        const std::string toon = inspect::inspect_scene(scene, opts);
        INFO(toon);
        auto reparsed = toon::parse_string(toon, "<path-details>");
        REQUIRE(reparsed.ok());
        const auto& arr = reparsed.value().get("nodes")->as_array();
        REQUIRE(arr.size() == 5);
        CHECK(arr[2].get("sample_x")->as_number() == doctest::Approx(110.0));
        CHECK(arr[2].get("sample_y")->as_number() == doctest::Approx(20.0));
        CHECK(arr[2].get("tangent_deg")->as_number() == doctest::Approx(0.0));

        opts.format = inspect::InspectFormat::Json;
        const std::string json = inspect::inspect_scene(scene, opts);
        CHECK(json.find("\"path_sample\"") != std::string::npos);
        CHECK(json.find("\"tangent_deg\": 0") != std::string::npos);
    }

    std::filesystem::remove_all(tmp_dir, ec);
}

TEST_CASE("Stage 17: artboard.clip and animation-aware check_project_bounds") {
    const std::filesystem::path tmp_dir =
        std::filesystem::temp_directory_path() / "codlustrator_anim_bounds_stage17";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    std::filesystem::create_directories(tmp_dir / "art");

    auto write_f = [&](const std::filesystem::path& rel, const std::string& content) {
        std::ofstream out(tmp_dir / rel, std::ios::out | std::ios::binary);
        out << content;
    };

    // 1. Animated scene: 'slider' starts off-screen at t=0 and slides into view; 'static_oob' stays OOB
    write_f("project.toon", "name: anim-bounds\nentries:\n  default: @art/main\n");
    write_f("art/main.toon", R"(kind: scene
artboard:
  width: 200px
  height: 100px
nodes:
  - id: slider
    type: rect
    x: -80px
    y: 20px
    width: 60px
    height: 40px
    fill: #33aaff
  - id: static_oob
    type: rect
    x: 180px
    y: 20px
    width: 60px
    height: 40px
    fill: #ff3355
timeline:
  duration: 1s
  tracks:
    - target: slider.x
      keyframes[2]{time,value,ease}:
        0s,-80px,linear
        1s,60px,linear
)");

    auto loaded = loader::load_project(tmp_dir);
    REQUIRE(loaded.ok());
    eval::EvalOptions eopts;
    auto ev = eval::evaluate_project(loaded.value(), eopts);
    REQUIRE(ev.ok());

    Diagnostics diags;
    inspect::check_project_bounds(loaded.value(), eopts, ev.value(), diags, /*strict=*/true);
    const std::string msg = diags.format_all();
    // 'slider' animates into view -> N410 note, NOT E410
    CHECK(msg.find("N410") != std::string::npos);
    CHECK(msg.find("slider") != std::string::npos);
    // 'static_oob' never enters view -> E410 error under strict
    CHECK(diags.has_errors());
    CHECK(msg.find("E410") != std::string::npos);
    CHECK(msg.find("static_oob") != std::string::npos);

    // 2. artboard.clip: true suppresses W410/E410 completely
    write_f("art/main.toon", R"(kind: scene
artboard:
  width: 200px
  height: 100px
  clip: true
nodes:
  - id: bleed_bg
    type: rect
    x: -20px
    y: -20px
    width: 240px
    height: 140px
    fill: #112233
)");
    auto loaded2 = loader::load_project(tmp_dir);
    REQUIRE(loaded2.ok());
    auto ev2 = eval::evaluate_project(loaded2.value(), eopts);
    REQUIRE(ev2.ok());

    Diagnostics diags2;
    inspect::check_project_bounds(loaded2.value(), eopts, ev2.value(), diags2, /*strict=*/true);
    CHECK(diags2.empty());

    std::filesystem::remove_all(tmp_dir, ec);
}

TEST_CASE("Stage 16: check_project_bounds reports W412/E412 text max_height overflow even with artboard.clip") {
    const std::filesystem::path tmp_dir =
        std::filesystem::temp_directory_path() / "codlustrator_stage16_w412";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    std::filesystem::create_directories(tmp_dir / "art");

    auto write_f = [&](const std::filesystem::path& rel, const std::string& content) {
        std::ofstream out(tmp_dir / rel, std::ios::out | std::ios::binary);
        out << content;
    };

    write_f("project.toon", "name: w412\nentries:\n  default: @art/main\n");
    write_f("art/main.toon", R"(kind: scene
artboard:
  width: 300px
  height: 200px
  clip: true
nodes:
  - id: tall_copy
    type: text
    content: "Line one\nLine two\nLine three\nLine four"
    size: 20px
    max_width: 200px
    max_height: 40px
    wrap: word
  - id: hidden_copy
    type: text
    visible: false
    content: "Line one\nLine two\nLine three"
    size: 20px
    max_width: 200px
    max_height: 20px
    wrap: word
)");

    auto loaded = loader::load_project(tmp_dir);
    REQUIRE(loaded.ok());
    eval::EvalOptions eopts;
    auto ev = eval::evaluate_project(loaded.value(), eopts);
    REQUIRE(ev.ok());

    Diagnostics wdiags;
    inspect::check_project_bounds(loaded.value(), eopts, ev.value(), wdiags, /*strict=*/false);
    const std::string wmsg = wdiags.format_all();
    CHECK_FALSE(wdiags.has_errors());
    CHECK(wmsg.find("W412") != std::string::npos);
    CHECK(wmsg.find("tall_copy") != std::string::npos);
    CHECK(wmsg.find("hidden_copy") == std::string::npos);

    Diagnostics ediags;
    inspect::check_scene_bounds(ev.value(), ediags, /*strict=*/true);
    const std::string emsg = ediags.format_all();
    CHECK(ediags.has_errors());
    CHECK(emsg.find("E412") != std::string::npos);
    CHECK(emsg.find("tall_copy") != std::string::npos);

    std::filesystem::remove_all(tmp_dir, ec);
}

TEST_CASE("Stage 22 inspect: line_advance_px, curved path_overflow details, and W311/E311 cmap checks") {
    const std::filesystem::path tmp_dir =
        std::filesystem::temp_directory_path() / "codlustrator_stage22_inspect";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    std::filesystem::create_directories(tmp_dir / "art");
    std::filesystem::create_directories(tmp_dir / "fonts");

    auto write_f = [&](const std::filesystem::path& rel, const std::string& content) {
        std::ofstream out(tmp_dir / rel, std::ios::out | std::ios::binary);
        out << content;
    };

    write_f("project.toon", "name: s22_inspect\nentries:\n  default: @art/main\n");
    write_f("fonts/sans.toon",
            "kind: font\nsource: system\nfamily: DejaVu Sans\nweight: 400\n");
    write_f("art/main.toon", R"(kind: scene
artboard:
  width: 300px
  height: 200px
nodes:
  - id: ok_text
    type: text
    content: "Hello\nWorld"
    font: @fonts/sans
    size: 20px
    line_height: 28px
  - id: arc_clip
    type: text
    content: "WAY TOO LONG FOR THIS TINY SEGMENT"
    font: @fonts/sans
    size: 20px
    path: "M 0 50 L 30 50"
    path_overflow: clip
  - id: emoji_text
    type: text
    content: "Launch 🚀 now"
    font: @fonts/sans
    size: 20px
)");

    auto loaded = loader::load_project(tmp_dir);
    REQUIRE(loaded.ok());
    eval::EvalOptions eopts;
    auto ev = eval::evaluate_project(loaded.value(), eopts);
    REQUIRE(ev.ok());

    // 1. TOON --details round-trip
    inspect::InspectOptions topts;
    topts.format = inspect::InspectFormat::Toon;
    topts.include_details = true;
    const std::string toon_out = inspect::inspect_scene(ev.value(), topts);
    INFO(toon_out);
    auto reparsed = toon::parse_string(toon_out, "<s22-inspect>");
    INFO(reparsed.diagnostics().format_all());
    REQUIRE(reparsed.ok());
    const auto& arr = reparsed.value().get("nodes")->as_array();
    REQUIRE(arr.size() == 3);
    CHECK(arr[0].get("line_advance_px")->as_number() == doctest::Approx(28.0));
    CHECK(arr[1].get("path_length")->as_number() == doctest::Approx(30.0));
    CHECK(arr[1].get("path_overflow")->as_string() == "clip");
    CHECK(arr[1].get("clipped")->as_bool() == true);

    // 2. JSON --details
    inspect::InspectOptions jopts;
    jopts.format = inspect::InspectFormat::Json;
    jopts.include_details = true;
    const std::string json_out = inspect::inspect_scene(ev.value(), jopts);
    CHECK(json_out.find("\"line_advance_px\": 28") != std::string::npos);
    CHECK(json_out.find("\"path_length\": 30") != std::string::npos);
    CHECK(json_out.find("\"path_overflow\": {\"mode\": \"clip\", \"clipped\": true}") !=
          std::string::npos);

    // 3. W311 / E311 missing glyph check (non-BMP U+1F680 absent in DejaVu Sans)
    Diagnostics wdiags;
    inspect::check_scene_glyphs(ev.value(), wdiags, /*strict=*/false);
    const std::string wmsg = wdiags.format_all();
    CHECK_FALSE(wdiags.has_errors());
    CHECK(wmsg.find("W311") != std::string::npos);
    CHECK(wmsg.find("U+1F680") != std::string::npos);
    CHECK(wmsg.find("emoji_text") != std::string::npos);
    CHECK(wmsg.find("@fonts/sans") != std::string::npos);
    CHECK(wmsg.find("ok_text") == std::string::npos);

    Diagnostics ediags;
    inspect::check_scene_glyphs(ev.value(), ediags, /*strict=*/true);
    CHECK(ediags.has_errors());
    CHECK(ediags.format_all().find("E311") != std::string::npos);

    std::filesystem::remove_all(tmp_dir, ec);
}
