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

TEST_CASE("Stage 23: inspect_project_info summarizes entries, artboards, timelines, and params") {
    const std::filesystem::path examples_dir(CODLUSTRATOR_EXAMPLES_DIR);

    SUBCASE("examples/flyer resolves template delegation (TOON & JSON)") {
        auto loaded = loader::load_project(examples_dir / "flyer");
        REQUIRE(loaded.ok());

        inspect::InfoOptions topts;
        topts.format = inspect::InspectFormat::Toon;
        auto tres = inspect::inspect_project_info(loaded.value(), topts);
        INFO(tres.diagnostics().format_all());
        REQUIRE(tres.ok());
        INFO(tres.value());

        auto reparsed = toon::parse_string(tres.value(), "<info-flyer>");
        INFO(reparsed.diagnostics().format_all());
        REQUIRE(reparsed.ok());
        const auto* proj = reparsed.value().get("project");
        REQUIRE(proj != nullptr);
        CHECK(proj->get("name")->as_string() == "event-flyer-mvp");
        CHECK(proj->get("dpi")->as_int() == 96);
        CHECK(proj->get("active_palette")->as_string() == "neon-night");
        REQUIRE(proj->get("palettes")->is_array());
        CHECK(proj->get("palettes")->as_array().size() >= 2);

        const auto* entries = reparsed.value().get("entries");
        REQUIRE(entries != nullptr);
        REQUIRE(entries->as_array().size() == 1);
        const auto& e0 = entries->as_array()[0];
        CHECK(e0.get("name")->as_string() == "default");
        CHECK(e0.get("kind")->as_string() == "scene");
        CHECK(e0.get("artboard")->get("width")->as_number() == doctest::Approx(559.37).epsilon(0.01));
        CHECK(e0.get("artboard")->get("height")->as_number() == doctest::Approx(793.7).epsilon(0.01));
        CHECK(e0.get("node_count")->as_int() == 6);
        REQUIRE(e0.get("params")->as_array().size() == 4);
        CHECK(e0.get("params")->as_array()[0].get("name")->as_string() == "title");
        CHECK(e0.get("params")->as_array()[0].get("required")->as_bool() == false);
        CHECK(e0.get("params")->as_array()[0].get("default")->as_string() == "CODLUSTRATOR LIVE");

        inspect::InfoOptions jopts;
        jopts.format = inspect::InspectFormat::Json;
        auto jres = inspect::inspect_project_info(loaded.value(), jopts);
        REQUIRE(jres.ok());
        CHECK(jres.value().find("\"name\": \"event-flyer-mvp\"") != std::string::npos);
        CHECK(jres.value().find("\"active_palette\": \"neon-night\"") != std::string::npos);
        CHECK(jres.value().find("\"node_count\": 6") != std::string::npos);
        CHECK(jres.value().find("\"default\": \"CODLUSTRATOR LIVE\"") != std::string::npos);
    }

    SUBCASE("examples/rig exposes timeline duration and loop") {
        auto loaded = loader::load_project(examples_dir / "rig");
        REQUIRE(loaded.ok());

        auto tres = inspect::inspect_project_info(loaded.value());
        REQUIRE(tres.ok());
        auto reparsed = toon::parse_string(tres.value(), "<info-rig>");
        REQUIRE(reparsed.ok());
        const auto& e0 = reparsed.value().get("entries")->as_array()[0];
        CHECK(e0.get("timeline")->get("duration")->as_number() == doctest::Approx(2.0));
        CHECK(e0.get("timeline")->get("loop")->as_bool() == true);
        CHECK(e0.get("node_count")->as_int() == 4);
    }

    SUBCASE("multi-entry project, required params, palette override, and error codes") {
        const std::filesystem::path tmp_dir =
            std::filesystem::temp_directory_path() / "codlustrator_stage23_info_test";
        std::error_code ec;
        std::filesystem::remove_all(tmp_dir, ec);
        std::filesystem::create_directories(tmp_dir / "art");
        std::filesystem::create_directories(tmp_dir / "palettes");

        auto write_f = [&](const std::filesystem::path& rel, const std::string& content) {
            std::ofstream out(tmp_dir / rel, std::ios::out | std::ios::binary);
            out << content;
        };
        write_f("project.toon", R"(name: info-multi
version: 1.2.3
defaults:
  dpi: 100
  palette: @palettes/day
entries:
  poster: @art/poster
  tpl: @art/tpl
)");
        write_f("palettes/day.toon", "kind: palette\ncolors[1]{id,value}:\n  bg,#ffffff\n");
        write_f("palettes/night.toon", "kind: palette\ncolors[1]{id,value}:\n  bg,#000000\n");
        write_f("art/tpl.toon", R"(kind: template
params:
  heading:
    type: String
  card_w:
    type: Length
    default: 400px
artboard:
  width: $card_w
  height: 300px
  clip: true
nodes:
  - id: bg
    type: rect
    width: 100%
    height: 100%
    fill: $palette.bg
)");
        write_f("art/poster.toon", R"(kind: scene
use: ./tpl.toon
with:
  heading: "HELLO"
)");

        auto loaded = loader::load_project(tmp_dir);
        REQUIRE(loaded.ok());

        // Single entry selection on template directly shows required unbound param.
        inspect::InfoOptions opts;
        opts.entry = "tpl";
        opts.palette_override = "@palettes/night";
        auto res = inspect::inspect_project_info(loaded.value(), opts);
        INFO(res.diagnostics().format_all());
        REQUIRE(res.ok());
        INFO(res.value());
        auto reparsed = toon::parse_string(res.value(), "<info-tpl>");
        REQUIRE(reparsed.ok());
        CHECK(reparsed.value().get("project")->get("active_palette")->as_string() == "night");
        const auto& entries = reparsed.value().get("entries")->as_array();
        REQUIRE(entries.size() == 1);
        const auto& e0 = entries[0];
        CHECK(e0.get("name")->as_string() == "tpl");
        CHECK(e0.get("kind")->as_string() == "template");
        CHECK(e0.get("artboard")->get("width")->as_number() == doctest::Approx(400.0));
        CHECK(e0.get("artboard")->get("height")->as_number() == doctest::Approx(300.0));
        CHECK(e0.get("artboard")->get("clip")->as_bool() == true);
        const auto& params = e0.get("params")->as_array();
        REQUIRE(params.size() == 2);
        CHECK(params[0].get("name")->as_string() == "heading");
        CHECK(params[0].get("required")->as_bool() == true);
        CHECK(params[0].get("default")->is_null());
        CHECK(params[1].get("name")->as_string() == "card_w");
        CHECK(params[1].get("required")->as_bool() == false);
        CHECK(params[1].get("default")->as_string() == "400px");

        // Invalid palette override -> E210
        inspect::InfoOptions bad_pal;
        bad_pal.palette_override = "@palettes/missing";
        auto r_pal = inspect::inspect_project_info(loaded.value(), bad_pal);
        CHECK_FALSE(r_pal.ok());
        CHECK(r_pal.diagnostics().format_all().find("E210") != std::string::npos);

        // Unknown entry -> E400
        inspect::InfoOptions bad_ent;
        bad_ent.entry = "nope";
        auto r_ent = inspect::inspect_project_info(loaded.value(), bad_ent);
        CHECK_FALSE(r_ent.ok());
        CHECK(r_ent.diagnostics().format_all().find("E400") != std::string::npos);

        std::filesystem::remove_all(tmp_dir, ec);
    }
}

TEST_CASE("Stage 23: check_project_bounds detects in-view animated nodes exiting artboard") {
    const std::filesystem::path tmp_dir =
        std::filesystem::temp_directory_path() / "codlustrator_stage23_exit_bounds";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    std::filesystem::create_directories(tmp_dir / "art");

    auto write_f = [&](const std::filesystem::path& rel, const std::string& content) {
        std::ofstream out(tmp_dir / rel, std::ios::out | std::ios::binary);
        out << content;
    };
    write_f("project.toon", "name: exit-bounds\nentries:\n  default: @art/main\n");

    // 1. Node exits mid-timeline (t=0.5s) and returns at t=1s; tail exits at t=0.75s, 1s.
    write_f("art/main.toon", R"(kind: scene
artboard:
  width: 200px
  height: 100px
nodes:
  - id: bouncer
    type: rect
    x: 60px
    y: 20px
    width: 40px
    height: 40px
    fill: #33aaff
  - id: drifter
    type: rect
    x: 40px
    y: 20px
    width: 40px
    height: 40px
    fill: #ff8800
  - id: anchor_arm
    type: rect
    x: 100px
    y: 30px
    width: 40px
    height: 20px
    fill: #00cc88
    anchors:
      tip: [40px, 10px]
  - id: attached_tip
    type: circle
    r: 10px
    fill: #ff3366
    attach:
      self: center
      target: anchor_arm.tip
timeline:
  duration: 1s
  tracks:
    - target: bouncer.x
      keyframes[3]{time,value,ease}:
        0s,60px,linear
        0.5s,220px,linear
        1s,60px,linear
    - target: drifter.x
      keyframes[2]{time,value,ease}:
        0s,40px,linear
        1s,220px,linear
    - target: anchor_arm.x
      keyframes[3]{time,value,ease}:
        0s,100px,linear
        0.5s,155px,linear
        1s,100px,linear
)");

    {
        auto loaded = loader::load_project(tmp_dir);
        REQUIRE(loaded.ok());
        eval::EvalOptions eopts;
        auto ev = eval::evaluate_project(loaded.value(), eopts);
        REQUIRE(ev.ok());

        // Non-strict emits W410 warnings (no errors).
        Diagnostics wdiags;
        inspect::check_project_bounds(loaded.value(), eopts, ev.value(), wdiags, /*strict=*/false);
        CHECK_FALSE(wdiags.has_errors());
        const std::string wmsg = wdiags.format_all();
        INFO(wmsg);
        CHECK(wmsg.find("W410") != std::string::npos);
        CHECK(wmsg.find("node 'bouncer' exits artboard") != std::string::npos);
        CHECK(wmsg.find("t=0.5s") != std::string::npos);
        CHECK(wmsg.find("node 'drifter' exits artboard") != std::string::npos);
        CHECK(wmsg.find("t=0.75s, 1s") != std::string::npos);
        CHECK(wmsg.find("node 'attached_tip' exits artboard") != std::string::npos);

        // Strict promotes exit warnings to E410 errors.
        Diagnostics ediags;
        inspect::check_project_bounds(loaded.value(), eopts, ev.value(), ediags, /*strict=*/true);
        CHECK(ediags.has_errors());
        const std::string emsg = ediags.format_all();
        CHECK(emsg.find("E410") != std::string::npos);
        CHECK(emsg.find("bouncer") != std::string::npos);
        CHECK(emsg.find("drifter") != std::string::npos);
        CHECK(emsg.find("attached_tip") != std::string::npos);
    }

    // 2. artboard.clip: true suppresses exit-bounds warnings completely.
    write_f("art/main.toon", R"(kind: scene
artboard:
  width: 200px
  height: 100px
  clip: true
nodes:
  - id: bouncer
    type: rect
    x: 60px
    y: 20px
    width: 40px
    height: 40px
    fill: #33aaff
timeline:
  duration: 1s
  tracks:
    - target: bouncer.x
      keyframes[3]{time,value,ease}:
        0s,60px,linear
        0.5s,220px,linear
        1s,60px,linear
)");
    {
        auto loaded = loader::load_project(tmp_dir);
        REQUIRE(loaded.ok());
        eval::EvalOptions eopts;
        auto ev = eval::evaluate_project(loaded.value(), eopts);
        REQUIRE(ev.ok());

        Diagnostics diags;
        inspect::check_project_bounds(loaded.value(), eopts, ev.value(), diags, /*strict=*/true);
        CHECK(diags.empty());
    }

    std::filesystem::remove_all(tmp_dir, ec);
}
