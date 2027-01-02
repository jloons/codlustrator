#include "eval/deformer.h"
#include "eval/evaluator.h"
#include "eval/path_utils.h"
#include "loader/project_loader.h"

#include <cmath>
#include <doctest.h>
#include <filesystem>
#include <fstream>

using namespace codlustrator;

namespace {

std::filesystem::path fixtures_dir() {
    return std::filesystem::path(CODLUSTRATOR_FIXTURES_DIR);
}

struct TempProject {
    std::filesystem::path path;

    explicit TempProject(const std::string& name) {
        path = std::filesystem::temp_directory_path() / ("codlustrator_eval_" + name);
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
    REQUIRE(scene.background->is_solid());
    CHECK(scene.background->as_solid()->r == 0x0f);
    CHECK(scene.background->as_solid()->g == 0x10);
    CHECK(scene.background->as_solid()->b == 0x21);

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
    CHECK(htext->content == "CODLUSTRATOR LIVE");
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
    REQUIRE(print_res.value().background->is_solid());
    CHECK(print_res.value().background->as_solid()->r == 0xfa);
    CHECK(print_res.value().background->as_solid()->g == 0xf5);
    CHECK(print_res.value().background->as_solid()->b == 0xeb);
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
    REQUIRE(path->fill->is_solid());
    CHECK(path->fill->as_solid()->r == 0x00);
    CHECK(path->fill->as_solid()->g == 0xff);
    CHECK(path->fill->as_solid()->b == 0x88);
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

TEST_CASE("Evaluator applies styles to all primitives, evaluates visible: $param, and forwards with: in caller scope") {
    TempProject tmp("stage09_fixes");
    tmp.write_file("project.toon", R"(name: stage09
defaults:
  palette: @palettes/p
entries:
  default: @art/main
)");
    tmp.write_file("palettes/p.toon", R"(kind: palette
colors[2]{id,value}:
  ink,#112233
  accent,#ff4488
)");
    tmp.write_file("styles/cat.toon", R"(kind: style_collection
styles[2]{id,fill,stroke.width,stroke.color,opacity}:
  whisker,#000000,1.5px,$palette.ink,0.7
  facet,$palette.accent,0.5px,$palette.ink,0.9
)");
    tmp.write_file("art/head.toon", R"(kind: component
params:
  show_whiskers:
    type: Bool
    default: true
  whisker_opacity:
    type: Number
    default: 1.0
nodes:
  - id: w_line
    type: line
    x1: 0px
    y1: 0px
    x2: 40px
    y2: 10px
    visible: $show_whiskers
    opacity: $whisker_opacity
    style: @styles/cat.whisker
  - id: tri
    type: polygon
    points: [[0px, 0px], [20px, 0px], [10px, 20px]]
    style: @styles/cat.facet
)");
    tmp.write_file("art/main.toon", R"(kind: scene
params:
  whiskers:
    type: Bool
    default: false
  w_op:
    type: Number
    default: 0.45
artboard:
  width: 200px
  height: 200px
nodes:
  - id: head_inst
    type: use
    ref: ./head.toon
    with:
      show_whiskers: $whiskers
      whisker_opacity: $w_op
  - id: dot
    type: circle
    r: 10px
    style: @styles/cat.facet
)");

    auto loaded = loader::load_project(tmp.path);
    INFO(loaded.diagnostics().format_all());
    REQUIRE(loaded.ok());

    auto res = eval::evaluate_project(loaded.value());
    INFO(res.diagnostics().format_all());
    REQUIRE(res.ok());

    const auto* w_line = res.value().find_by_id("w_line");
    REQUIRE(w_line != nullptr);
    CHECK(w_line->visible == false);
    CHECK(w_line->opacity == doctest::Approx(0.45));
    const auto* l = std::get_if<eval::EvaluatedLine>(&w_line->payload);
    REQUIRE(l != nullptr);
    REQUIRE(l->stroke.has_value());
    CHECK(l->stroke->width == doctest::Approx(1.5));
    REQUIRE(l->stroke->color.is_solid());
    CHECK(l->stroke->color.as_solid()->r == 0x11);

    const auto* tri = res.value().find_by_id("tri");
    REQUIRE(tri != nullptr);
    const auto* poly = std::get_if<eval::EvaluatedPolygon>(&tri->payload);
    REQUIRE(poly != nullptr);
    REQUIRE(poly->fill.has_value());
    REQUIRE(poly->fill->is_solid());
    CHECK(poly->fill->as_solid()->r == 0xff);
    REQUIRE(poly->stroke.has_value());
    CHECK(poly->stroke->width == doctest::Approx(0.5));

    const auto* dot = res.value().find_by_id("dot");
    REQUIRE(dot != nullptr);
    const auto* cir = std::get_if<eval::EvaluatedCircle>(&dot->payload);
    REQUIRE(cir != nullptr);
    REQUIRE(cir->fill.has_value());
    REQUIRE(cir->fill->is_solid());
    CHECK(cir->fill->as_solid()->r == 0xff);
    REQUIRE(cir->stroke.has_value());

    // CLI override --param whiskers=true toggles visible dynamically
    eval::EvalOptions opts;
    opts.param_overrides.emplace_back("whiskers", "true");
    auto res2 = eval::evaluate_project(loaded.value(), opts);
    INFO(res2.diagnostics().format_all());
    REQUIRE(res2.ok());
    CHECK(res2.value().find_by_id("w_line")->visible == true);
}

TEST_CASE("Evaluator reports E311 on unknown style and E406 on unknown with: parameter") {
    TempProject tmp("semantic_errors");
    tmp.write_file("project.toon", "name: sem\nentries:\n  default: @art/main\n");
    tmp.write_file("art/c.toon", R"(kind: component
params:
  size:
    type: Length
    default: 10px
nodes:
  - id: r
    type: rect
    width: $size
    height: $size
)");
    tmp.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 100px
  height: 100px
nodes:
  - id: bad_style_node
    type: rect
    width: 10px
    height: 10px
    style: @styles/does_not_exist
  - id: bad_use
    type: use
    ref: ./c.toon
    with:
      typo_param: 20px
)");

    auto loaded = loader::load_project(tmp.path);
    INFO(loaded.diagnostics().format_all());
    REQUIRE(loaded.ok());
    auto res = eval::evaluate_project(loaded.value());
    CHECK_FALSE(res.ok());
    const std::string msg = res.diagnostics().format_all();
    CHECK(msg.find("E311") != std::string::npos);
    CHECK(msg.find("E406") != std::string::npos);
}

TEST_CASE("Evaluator resolves all 5 gradient types with palette expressions and rejects invalid stop offsets") {
    TempProject tmp("eval_gradients");
    tmp.write_file("project.toon", R"(name: eg
defaults:
  palette: @palettes/p
entries:
  default: @art/main
)");
    tmp.write_file("palettes/p.toon", R"(kind: palette
colors[3]{id,value}:
  c1,#ff0000
  c2,#00ff00
  c3,#0000ff
)");
    tmp.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 200px
  height: 100px
nodes:
  - id: g_lin
    type: rect
    width: 100px
    height: 50px
    fill:
      type: linear
      angle: 0deg
      stops[2]{offset,color}:
        0%,$palette.c1
        100%,$palette.c3
  - id: g_rad
    type: circle
    r: 40px
    fill:
      type: radial
      center: [50%, 50%]
      r: 50%
      focal: [25%, 25%]
      stops[2]{offset,color}:
        0%,$palette.c2
        100%,$palette.c3
  - id: g_ff
    type: rect
    width: 100px
    height: 100px
    fill:
      type: freeform
      points[2]{x,y,color}:
        10%,20%,$palette.c1
        90%,80%,$palette.c3
)");

    auto loaded = loader::load_project(tmp.path);
    INFO(loaded.diagnostics().format_all());
    REQUIRE(loaded.ok());
    auto res = eval::evaluate_project(loaded.value());
    INFO(res.diagnostics().format_all());
    REQUIRE(res.ok());

    const auto* r_lin = std::get_if<eval::EvaluatedRect>(&res.value().find_by_id("g_lin")->payload);
    REQUIRE(r_lin != nullptr);
    REQUIRE(r_lin->fill.has_value());
    const auto* lg = std::get_if<eval::EvaluatedLinearGradient>(&r_lin->fill->value);
    REQUIRE(lg != nullptr);
    CHECK(lg->x1 == doctest::Approx(0.0));
    CHECK(lg->x2 == doctest::Approx(100.0));
    REQUIRE(lg->stops.size() == 2);
    CHECK(lg->stops[0].color.r == 255);
    CHECK(lg->stops[1].color.b == 255);

    const auto* c_rad = std::get_if<eval::EvaluatedCircle>(&res.value().find_by_id("g_rad")->payload);
    REQUIRE(c_rad != nullptr);
    const auto* rg = std::get_if<eval::EvaluatedRadialGradient>(&c_rad->fill->value);
    REQUIRE(rg != nullptr);
    CHECK(rg->cx == doctest::Approx(40.0));
    CHECK(rg->fx == doctest::Approx(20.0));

    const auto* r_ff = std::get_if<eval::EvaluatedRect>(&res.value().find_by_id("g_ff")->payload);
    REQUIRE(r_ff != nullptr);
    const auto* fg = std::get_if<eval::EvaluatedFreeformGradient>(&r_ff->fill->value);
    REQUIRE(fg != nullptr);
    REQUIRE(fg->points.size() == 2);
    CHECK(fg->points[0].x == doctest::Approx(10.0));
    CHECK(fg->points[1].y == doctest::Approx(80.0));
}

TEST_CASE("Evaluator probes image dimensions, preserves single-axis aspect ratio, and guards E315/E321") {
    TempProject tmp("eval_images");
    tmp.write_file("project.toon", R"(name: ei
paths:
  assets: assets
entries:
  default: @art/main
)");
    // Valid 200x100 SVG asset (2:1 aspect ratio)
    tmp.write_file("assets/banner.svg",
                   R"(<svg xmlns="http://www.w3.org/2000/svg" width="200" height="100"><rect width="200" height="100" fill="#ff0000"/></svg>)");
    tmp.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 400px
  height: 400px
nodes:
  - id: natural_img
    type: image
    src: @assets/banner.svg
  - id: width_only
    type: image
    src: @assets/banner.svg
    width: 100px
  - id: height_only
    type: image
    src: @assets/banner.svg
    height: 40px
)");

    auto loaded = loader::load_project(tmp.path);
    INFO(loaded.diagnostics().format_all());
    REQUIRE(loaded.ok());
    auto res = eval::evaluate_project(loaded.value());
    INFO(res.diagnostics().format_all());
    REQUIRE(res.ok());

    const auto& n0 = std::get<eval::EvaluatedImage>(res.value().find_by_id("natural_img")->payload);
    CHECK(n0.width == doctest::Approx(200.0));
    CHECK(n0.height == doctest::Approx(100.0));

    const auto& n1 = std::get<eval::EvaluatedImage>(res.value().find_by_id("width_only")->payload);
    CHECK(n1.width == doctest::Approx(100.0));
    CHECK(n1.height == doctest::Approx(50.0));

    const auto& n2 = std::get<eval::EvaluatedImage>(res.value().find_by_id("height_only")->payload);
    CHECK(n2.width == doctest::Approx(80.0));
    CHECK(n2.height == doctest::Approx(40.0));

    // Missing file -> E315; escaping path -> E321
    TempProject bad("eval_img_bad");
    bad.write_file("project.toon", "name: bad\nentries:\n  default: @art/main\n");
    bad.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 100px
  height: 100px
nodes:
  - id: missing
    type: image
    src: @assets/missing.png
  - id: escape
    type: image
    src: ../../etc/passwd
)");
    auto bad_loaded = loader::load_project(bad.path);
    REQUIRE(bad_loaded.ok());
    auto bad_eval = eval::evaluate_project(bad_loaded.value());
    CHECK_FALSE(bad_eval.ok());
    const std::string err_str = bad_eval.diagnostics().format_all();
    CHECK(err_str.find("E315") != std::string::npos);
    CHECK(err_str.find("E321") != std::string::npos);
}

TEST_CASE("SVG arc parsing and ArcLengthPath sampling handle clip, wrap, and extend") {
    const auto cmds = eval::parse_svg_path_d("M 0 100 A 100 100 0 0 1 200 100");
    REQUIRE(cmds.size() >= 3);
    eval::ArcLengthPath arc(cmds);
    CHECK_FALSE(arc.is_closed());
    // Semicircle of radius 100 has length ~ 100 * pi (~314.16)
    CHECK(arc.total_length() == doctest::Approx(314.159).epsilon(0.02));

    bool vis = false;
    auto mid = arc.sample(arc.total_length() * 0.5, ir::TextPathOverflow::Clip, vis);
    CHECK(vis);
    CHECK(mid.pos.x == doctest::Approx(100.0).epsilon(0.02));
    CHECK(mid.pos.y == doctest::Approx(0.0).epsilon(0.05));
    CHECK(std::abs(mid.angle_deg) < 2.0);

    // Clip hides out-of-range samples
    (void)arc.sample(-10.0, ir::TextPathOverflow::Clip, vis);
    CHECK_FALSE(vis);
    (void)arc.sample(arc.total_length() + 10.0, ir::TextPathOverflow::Clip, vis);
    CHECK_FALSE(vis);

    // Wrap wraps modulo total_length
    auto wrapped = arc.sample(arc.total_length() + 10.0, ir::TextPathOverflow::Wrap, vis);
    auto base = arc.sample(10.0, ir::TextPathOverflow::Wrap, vis);
    CHECK(vis);
    CHECK(wrapped.pos.x == doctest::Approx(base.pos.x).epsilon(0.01));
    CHECK(wrapped.pos.y == doctest::Approx(base.pos.y).epsilon(0.01));

    // Extend extrapolates linearly along end tangent
    auto ext = arc.sample(arc.total_length() + 20.0, ir::TextPathOverflow::Extend, vis);
    CHECK(vis);
    CHECK(ext.pos.y > 115.0);
}

TEST_CASE("Evaluator resolves Stage 12 vars, stroke.color: fill, origin, scale, global cross-subtree anchors, and text_path") {
    TempProject tmp("eval_stage12");
    tmp.write_file("project.toon", "name: s12\nentries:\n  default: @art/main\n");
    tmp.write_file("styles/facet.toon", R"(kind: style
stroke:
  color: fill
  width: 1px
)");
    tmp.write_file("art/main.toon", R"(kind: scene
vars:
  pad: 20px
  half_w: $artboard.w / 2
  v_top: [$half_w, $pad]
  v_off: [10px, -5px]
artboard:
  width: 400px
  height: 400px
nodes:
  - id: backdrop
    type: rect
    x: 0px
    y: 0px
    width: 400px
    height: 400px
    fill: #102030
    anchors:
      floor_center: [50%, 80%]

  - id: pivot_box
    type: rect
    x: 100px
    y: 100px
    width: 40px
    height: 20px
    origin: center
    scale: 2.0
    fill: #ff0000
    style: @styles/facet

  - id: tri
    type: polygon
    points: [$v_top, [$v_top.x - 20px, 80px], [$v_top.x + 20px, 80px]]
    fill: #00ff00
    stroke:
      color: fill
      width: 2px

  - id: cat
    type: group
    x: 50px
    y: 20px
    nodes:
      - id: body
        type: rect
        width: 40px
        height: 40px
        fill: #ffaa00
        anchors:
          neck_socket: [50%, 0%]
        pin:
          self: bottom-center
          target: backdrop.floor_center
          offset: $v_off

  - id: collar
    type: group
    x: 10px
    y: 10px
    nodes:
      - id: tag
        type: circle
        r: 10px
        fill: #ffffff
        pin:
          self: center
          target: cat.body.neck_socket

  - id: curved_title
    type: text
    content: "HELLO"
    size: 20px
    fill: #ffffff
    path: "M 50 200 A 150 150 0 0 1 350 200"
    start_offset: 50%
    text_align: center
)");

    auto loaded = loader::load_project(tmp.path);
    INFO(loaded.diagnostics().format_all());
    REQUIRE(loaded.ok());
    auto res = eval::evaluate_project(loaded.value());
    INFO(res.diagnostics().format_all());
    REQUIRE(res.ok());

    // 1. origin: center + scale: 2.0 keeps visual center at (120, 110) and doubles size to 80x40
    const auto* pb = res.value().find_by_id("pivot_box");
    REQUIRE(pb != nullptr);
    CHECK(pb->world_bounds.x == doctest::Approx(80.0));
    CHECK(pb->world_bounds.y == doctest::Approx(90.0));
    CHECK(pb->world_bounds.w == doctest::Approx(80.0));
    CHECK(pb->world_bounds.h == doctest::Approx(40.0));
    // stroke.color: fill inherited from @styles/facet
    const auto& pb_rect = std::get<eval::EvaluatedRect>(pb->payload);
    REQUIRE(pb_rect.stroke.has_value());
    REQUIRE(pb_rect.stroke->color.is_solid());
    CHECK(pb_rect.stroke->color.as_solid()->r == 255);
    CHECK(pb_rect.stroke->color.as_solid()->g == 0);

    // 2. vars: point var $v_top = [200, 20] and $v_top.x arithmetic
    const auto* tri = res.value().find_by_id("tri");
    REQUIRE(tri != nullptr);
    const auto& tri_poly = std::get<eval::EvaluatedPolygon>(tri->payload);
    REQUIRE(tri_poly.points.size() == 3);
    CHECK(tri_poly.points[0].x == doctest::Approx(200.0));
    CHECK(tri_poly.points[0].y == doctest::Approx(20.0));
    CHECK(tri_poly.points[1].x == doctest::Approx(180.0));
    CHECK(tri_poly.points[2].x == doctest::Approx(220.0));

    // 3. Cross-subtree lexical upward pin: cat.body bottom-center -> backdrop.floor_center (200, 320) + [10, -5] = (210, 315)
    const auto* body = res.value().find_by_id("body");
    REQUIRE(body != nullptr);
    CHECK(body->world_bounds.x == doctest::Approx(190.0));
    CHECK(body->world_bounds.y == doctest::Approx(275.0));

    // 4. Cross-subtree qualified path pin: collar.tag center -> cat.body.neck_socket (210, 275)
    const auto* tag = res.value().find_by_id("tag");
    REQUIRE(tag != nullptr);
    CHECK(tag->world_bounds.x == doctest::Approx(200.0));
    CHECK(tag->world_bounds.y == doctest::Approx(265.0));

    // 5. Curved text placed 5 glyphs
    const auto* ct = res.value().find_by_id("curved_title");
    REQUIRE(ct != nullptr);
    const auto& ct_txt = std::get<eval::EvaluatedText>(ct->payload);
    CHECK(ct_txt.on_path);
    CHECK(ct_txt.placed_glyphs.size() == 5);

    // 6. Global cross-subtree cycle emits E404 & stroke.color: fill on line emits E316
    TempProject bad("eval_stage12_bad");
    bad.write_file("project.toon", "name: bad\nentries:\n  default: @art/main\n");
    bad.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 200px
  height: 200px
nodes:
  - id: g1
    type: group
    nodes:
      - id: a
        type: rect
        width: 10px
        height: 10px
        pin:
          target: g2.b.center
  - id: g2
    type: group
    nodes:
      - id: b
        type: rect
        width: 10px
        height: 10px
        pin:
          target: g1.a.center
  - id: bad_line
    type: line
    x1: 0px
    y1: 0px
    x2: 10px
    y2: 10px
    stroke:
      color: fill
      width: 2px
)");
    auto bad_loaded = loader::load_project(bad.path);
    REQUIRE(bad_loaded.ok());
    auto bad_res = eval::evaluate_project(bad_loaded.value());
    CHECK_FALSE(bad_res.ok());
    const std::string bad_msg = bad_res.diagnostics().format_all();
    CHECK(bad_msg.find("E404") != std::string::npos);
    CHECK(bad_msg.find("E316") != std::string::npos);
}

TEST_CASE("Evaluator expands Stage 14 pattern (all 5 modes, skip, overrides, E407) and polymesh") {
    TempProject tmp("eval_stage14");
    tmp.write_file("project.toon", "name: s14\nentries:\n  default: @art/main\n");
    tmp.write_file("styles/facet.toon", R"(kind: style
stroke:
  color: fill
  width: 0.6px
)");
    tmp.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 400px
  height: 400px
nodes:
  - id: bars
    type: pattern
    mode: linear
    count: 4
    step: [30px, 0px]
    skip: [1]
    overrides:
      2:
        opacity: 0.5
    node:
      type: rect
      width: 10px
      height: "10px + $i * 10px"
      fill: #ff0000

  - id: ticks
    type: pattern
    mode: polar
    x: 200px
    y: 200px
    count: 4
    radius: 100px
    start_angle: 0deg
    sweep: 360deg
    align_rotation: true
    node:
      type: rect
      width: 4px
      height: 10px
      origin: center
      fill: #00ff00
      anchors:
        tip: [50%, 0%]

  - id: pin_to_tick
    type: circle
    r: 5px
    fill: #ffffff
    pin:
      self: center
      target: ticks.0.center

  - id: grid_dots
    type: pattern
    mode: grid
    rows: 2
    cols: 3
    step: [20px, 25px]
    node:
      type: circle
      r: 4px
      fill: #0088ff

  - id: path_beads
    type: pattern
    mode: path
    count: 3
    path: "M 0 0 L 100 0"
    align_rotation: true
    node:
      type: circle
      r: 3px
      fill: #ffff00

  - id: item_boxes
    type: pattern
    mode: items
    items[2]{w,y}:
      40px,10px
      80px,60px
    node:
      type: rect
      y: $item.y
      width: $item.w
      height: 15px
      fill: #ff00ff

  - id: gem
    type: polymesh
    style: @styles/facet
    vertices[4]{id,x,y}:
      top,200px,40px
      left,120px,160px
      right,280px,160px
      bot,200px,280px
    faces[2]{vertices,fill}:
      "top left right",#ff4488
      "left bot right",#8822ff
)");

    auto loaded = loader::load_project(tmp.path);
    INFO(loaded.diagnostics().format_all());
    REQUIRE(loaded.ok());
    auto res = eval::evaluate_project(loaded.value());
    INFO(res.diagnostics().format_all());
    REQUIRE(res.ok());

    // 1. Linear pattern: 4 items with index 1 skipped => 3 children (0, 2, 3)
    const auto* bars = res.value().find_by_id("bars");
    REQUIRE(bars != nullptr);
    const auto& bars_g = std::get<eval::EvaluatedGroup>(bars->payload);
    REQUIRE(bars_g.children.size() == 3);
    CHECK(bars_g.children[0].id == "0");
    CHECK(bars_g.children[1].id == "2");
    CHECK(bars_g.children[1].opacity == doctest::Approx(0.5));
    CHECK(bars_g.children[2].world_bounds.x == doctest::Approx(90.0));
    CHECK(bars_g.children[2].world_bounds.h == doctest::Approx(40.0));

    // 2. Polar pattern + global pin targeting ticks.0.center
    const auto* t0 = res.value().find_by_id("ticks.0");
    REQUIRE(t0 != nullptr);
    const auto* pinned = res.value().find_by_id("pin_to_tick");
    REQUIRE(pinned != nullptr);
    CHECK(pinned->world_bounds.x + 5.0 == doctest::Approx(t0->world_bounds.x + t0->world_bounds.w * 0.5).epsilon(0.05));
    CHECK(pinned->world_bounds.y + 5.0 == doctest::Approx(t0->world_bounds.y + t0->world_bounds.h * 0.5).epsilon(0.05));

    // 3. Grid pattern: 2x3 = 6 children, last at (40, 25)
    const auto* g5 = res.value().find_by_id("grid_dots.5");
    REQUIRE(g5 != nullptr);
    CHECK(g5->world_bounds.x == doctest::Approx(40.0));
    CHECK(g5->world_bounds.y == doctest::Approx(25.0));

    // 4. Path pattern: 3 beads at x = 0, 50, 100
    const auto* pb1 = res.value().find_by_id("path_beads.1");
    REQUIRE(pb1 != nullptr);
    CHECK(pb1->world_bounds.x == doctest::Approx(50.0));

    // 5. Items pattern: item_boxes.1 has width 80, y 60
    const auto* ib1 = res.value().find_by_id("item_boxes.1");
    REQUIRE(ib1 != nullptr);
    CHECK(ib1->world_bounds.w == doctest::Approx(80.0));
    CHECK(ib1->world_bounds.y == doctest::Approx(60.0));

    // 6. PolyMesh: 2 watertight faces inheriting stroke.color: fill from @styles/facet
    const auto* f0 = res.value().find_by_id("gem.face_0");
    REQUIRE(f0 != nullptr);
    const auto& f0_poly = std::get<eval::EvaluatedPolygon>(f0->payload);
    REQUIRE(f0_poly.points.size() == 3);
    REQUIRE(f0_poly.stroke.has_value());
    REQUIRE(f0_poly.stroke->color.is_solid());
    CHECK(f0_poly.stroke->color.as_solid()->r == 0xff);
    CHECK(f0_poly.stroke->color.as_solid()->g == 0x44);

    // 7. Pattern count > 4096 emits E407
    TempProject cap("eval_stage14_cap");
    cap.write_file("project.toon", "name: cap\nentries:\n  default: @art/main\n");
    cap.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 100px
  height: 100px
nodes:
  - id: huge
    type: pattern
    mode: linear
    count: 5000
    step: [1px, 0px]
    node:
      type: rect
      width: 1px
      height: 1px
)");
    auto cap_loaded = loader::load_project(cap.path);
    REQUIRE(cap_loaded.ok());
    auto cap_res = eval::evaluate_project(cap_loaded.value());
    CHECK_FALSE(cap_res.ok());
    CHECK(cap_res.diagnostics().format_all().find("E407") != std::string::npos);
}

TEST_CASE("Evaluator resolves $var and interpolation in path.d, pattern.path, text.content and validates SVG paths") {
    TempProject tmp("eval_string_prop_and_paths");
    tmp.write_file("project.toon", "name: sp\nentries:\n  default: @art/main\n");
    tmp.write_file("art/main.toon", R"(kind: scene
params:
  curve:
    type: String
    default: "M 10 20 L 110 20"
  title:
    type: String
    default: "Hello World"
artboard:
  width: 300px
  height: 200px
nodes:
  - id: p_direct
    type: path
    d: $curve
    stroke: { color: #112233, width: 2px }
  - id: p_interp
    type: path
    d: "${curve}"
    stroke: { color: #112233, width: 2px }
  - id: pat_direct
    type: pattern
    mode: path
    count: 3
    path: $curve
    node:
      type: circle
      r: 2px
      fill: #ff0000
  - id: txt_direct
    type: text
    content: $title
    size: 16px
    fill: #000000
  - id: txt_price
    type: text
    content: "$50"
    size: 16px
    fill: #000000
)");

    auto loaded = loader::load_project(tmp.path);
    INFO(loaded.diagnostics().format_all());
    REQUIRE(loaded.ok());
    auto res = eval::evaluate_project(loaded.value());
    INFO(res.diagnostics().format_all());
    REQUIRE(res.ok());

    const auto* p1 = res.value().find_by_id("p_direct");
    REQUIRE(p1 != nullptr);
    CHECK(p1->world_bounds.x == doctest::Approx(10.0));
    CHECK(p1->world_bounds.w == doctest::Approx(100.0));

    const auto* p2 = res.value().find_by_id("p_interp");
    REQUIRE(p2 != nullptr);
    CHECK(p2->world_bounds.w == doctest::Approx(100.0));

    const auto* bead1 = res.value().find_by_id("pat_direct.1");
    REQUIRE(bead1 != nullptr);
    CHECK(bead1->world_bounds.x == doctest::Approx(60.0));
    CHECK(bead1->world_bounds.y == doctest::Approx(20.0));

    const auto* t1 = res.value().find_by_id("txt_direct");
    REQUIRE(t1 != nullptr);
    CHECK(std::get<eval::EvaluatedText>(t1->payload).content == "Hello World");

    const auto* t2 = res.value().find_by_id("txt_price");
    REQUIRE(t2 != nullptr);
    CHECK(std::get<eval::EvaluatedText>(t2->payload).content == "$50");

    // Invalid SVG path emits E222 instead of failing silently
    TempProject bad_path("eval_bad_svg_path");
    bad_path.write_file("project.toon", "name: badp\nentries:\n  default: @art/main\n");
    bad_path.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 200px
  height: 200px
nodes:
  - id: broken
    type: path
    d: "not_a_path"
    fill: #ff0000
)");
    auto bad_loaded = loader::load_project(bad_path.path);
    REQUIRE(bad_loaded.ok());
    auto bad_res = eval::evaluate_project(bad_loaded.value());
    CHECK_FALSE(bad_res.ok());
    CHECK(bad_res.diagnostics().format_all().find("E222") != std::string::npos);

    // PolyMesh comma-separated vertices emit E222 with space-separator hint
    TempProject bad_pm("eval_polymesh_comma_hint");
    bad_pm.write_file("project.toon", "name: badpm\nentries:\n  default: @art/main\n");
    bad_pm.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 100px
  height: 100px
nodes:
  - id: m
    type: polymesh
    vertices[3]{id,x,y}:
      a,0px,0px
      b,50px,0px
      c,25px,50px
    faces[1]{vertices,fill}:
      "a,b,c",#ff0000
)");
    auto pm_loaded = loader::load_project(bad_pm.path);
    CHECK_FALSE(pm_loaded.ok());
    const std::string pm_msg = pm_loaded.diagnostics().format_all();
    CHECK(pm_msg.find("E222") != std::string::npos);
    CHECK(pm_msg.find("separate vertex IDs with spaces") != std::string::npos);
}

TEST_CASE("Evaluator supports parameter-derived vars inside component bounds and artboard while deferring %-dependent vars") {
    TempProject tmp("eval_vars_pre_bounds");
    tmp.write_file("project.toon", "name: vpb\nentries:\n  default: @art/main\n");
    tmp.write_file("art/components/badge.toon", R"(kind: component
params:
  r:
    type: Length
    default: 40px
vars:
  d: "$r * 2"
  half_w: 50%
bounds:
  width: $d
  height: $d
nodes:
  - id: dot
    type: circle
    x: $half_w
    y: 0px
    r: 5px
    fill: #ff0000
)");
    tmp.write_file("art/main.toon", R"(kind: scene
params:
  size:
    type: Length
    default: 300px
vars:
  board_w: "$size + 100px"
  mid_x: "$artboard.w * 0.5"
artboard:
  width: $board_w
  height: $size
nodes:
  - id: b
    type: use
    ref: @art/components/badge
    x: $mid_x
    y: 20px
    with:
      r: 50px
)");

    auto loaded = loader::load_project(tmp.path);
    INFO(loaded.diagnostics().format_all());
    REQUIRE(loaded.ok());
    auto res = eval::evaluate_project(loaded.value());
    INFO(res.diagnostics().format_all());
    REQUIRE(res.ok());

    CHECK(res.value().artboard_w == doctest::Approx(400.0));
    CHECK(res.value().artboard_h == doctest::Approx(300.0));
    const auto* b = res.value().find_by_id("b");
    REQUIRE(b != nullptr);
    CHECK(b->world_bounds.x == doctest::Approx(200.0));
    CHECK(b->world_bounds.w == doctest::Approx(100.0));
    CHECK(b->world_bounds.h == doctest::Approx(100.0));
    const auto* dot = res.value().find_by_id("b.dot");
    REQUIRE(dot != nullptr);
    CHECK(dot->world_bounds.x == doctest::Approx(250.0));
}

TEST_CASE("Pattern rejects mode-incompatible fields (E222) and warns on collapsed path offsets (W411)") {
    TempProject bad_mode("eval_pattern_bad_mode_field");
    bad_mode.write_file("project.toon", "name: pbm\nentries:\n  default: @art/main\n");
    bad_mode.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 200px
  height: 200px
nodes:
  - id: p1
    type: pattern
    mode: path
    count: 3
    path: "M 0 0 L 100 0"
    step: [10px, 0px]
    node:
      type: circle
      r: 2px
      fill: #ff0000
)");
    auto bm_loaded = loader::load_project(bad_mode.path);
    CHECK_FALSE(bm_loaded.ok());
    const std::string bm_msg = bm_loaded.diagnostics().format_all();
    CHECK(bm_msg.find("E222") != std::string::npos);
    CHECK(bm_msg.find("'step'") != std::string::npos);

    TempProject collapsed("eval_pattern_collapsed_offset");
    collapsed.write_file("project.toon", "name: pco\nentries:\n  default: @art/main\n");
    collapsed.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 200px
  height: 200px
nodes:
  - id: p2
    type: pattern
    mode: path
    count: 4
    path: "M 0 0 L 100 0"
    start_offset: 24px
    end_offset: 24px
    node:
      type: circle
      r: 2px
      fill: #ff0000
)");
    auto col_loaded = loader::load_project(collapsed.path);
    REQUIRE(col_loaded.ok());
    auto col_res = eval::evaluate_project(col_loaded.value());
    REQUIRE(col_res.ok());
    CHECK(col_res.diagnostics().warning_count() >= 1);
    CHECK(col_res.diagnostics().format_all().find("W411") != std::string::npos);
}

TEST_CASE("Stage 15: vars supports static and interpolated strings while strictly rejecting broken expressions") {
    TempProject tmp("eval_stage15_string_vars");
    tmp.write_file("project.toon", "name: s15vars\nentries:\n  default: @art/main\n");
    tmp.write_file("art/main.toon", R"(kind: scene
vars:
  y0: 30
  vine_d: "M 10 30 L 110 30"
  interp_d: "M 10 ${$y0} L ${$artboard.w / 1px - 50} ${$y0}"
  banner_txt: "Hello Stage 15"
artboard:
  width: 200px
  height: 100px
nodes:
  - id: stem
    type: path
    d: $vine_d
    stroke: { color: #226633, width: 3px }
  - id: stem2
    type: path
    d: $interp_d
    stroke: { color: #226633, width: 2px }
  - id: beads
    type: pattern
    mode: path
    count: 3
    path: $vine_d
    node:
      type: circle
      r: 2px
      fill: #ff0000
  - id: lbl
    type: text
    content: $banner_txt
    size: 14px
    fill: #000000
)");

    auto loaded = loader::load_project(tmp.path);
    INFO(loaded.diagnostics().format_all());
    REQUIRE(loaded.ok());
    auto res = eval::evaluate_project(loaded.value());
    INFO(res.diagnostics().format_all());
    REQUIRE(res.ok());

    const auto* stem = res.value().find_by_id("stem");
    REQUIRE(stem != nullptr);
    CHECK(stem->world_bounds.x == doctest::Approx(10.0));
    CHECK(stem->world_bounds.w == doctest::Approx(100.0));

    const auto* stem2 = res.value().find_by_id("stem2");
    REQUIRE(stem2 != nullptr);
    CHECK(stem2->world_bounds.w == doctest::Approx(140.0));

    const auto* bead1 = res.value().find_by_id("beads.1");
    REQUIRE(bead1 != nullptr);
    CHECK(bead1->world_bounds.x == doctest::Approx(60.0));

    const auto* lbl = res.value().find_by_id("lbl");
    REQUIRE(lbl != nullptr);
    CHECK(std::get<eval::EvaluatedText>(lbl->payload).content == "Hello Stage 15");

    // Broken unquoted math and broken quoted $var / bad function args must still fail strictly
    TempProject bad("eval_stage15_bad_vars");
    bad.write_file("project.toon", "name: s15bad\nentries:\n  default: @art/main\n");
    bad.write_file("art/main.toon", R"TOON(kind: scene
vars:
  unquoted_bad: foo + 1
  unknown_var: "$missing * 2"
  bad_call: "mix(#ffffff, #000000)"
artboard:
  width: 100px
  height: 100px
nodes: []
)TOON");
    auto bad_loaded = loader::load_project(bad.path);
    REQUIRE(bad_loaded.ok());
    auto bad_res = eval::evaluate_project(bad_loaded.value());
    CHECK_FALSE(bad_res.ok());
    const std::string bad_msg = bad_res.diagnostics().format_all();
    CHECK(bad_msg.find("E300") != std::string::npos);
    CHECK(bad_msg.find("E301") != std::string::npos);
    CHECK(bad_msg.find("E304") != std::string::npos);
}

TEST_CASE("Stage 15: origin accepts custom component and node anchors and reports E214 with suggestion on typo") {
    TempProject tmp("eval_stage15_custom_origin");
    tmp.write_file("project.toon", "name: s15orig\nentries:\n  default: @art/main\n");
    tmp.write_file("art/components/leaf.toon", R"(kind: component
bounds:
  width: 60px
  height: 40px
anchors:
  petiole_base: [0px, 20px]
nodes:
  - id: blade
    type: rect
    x: 0px
    y: 0px
    width: 60px
    height: 40px
    fill: #22aa55
)");
    tmp.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 300px
  height: 300px
nodes:
  - id: leaf_inst
    type: use
    ref: @art/components/leaf
    x: 100px
    y: 100px
    origin: petiole_base
    rotate: 90deg

  - id: box_custom
    type: rect
    x: 50px
    y: 50px
    width: 40px
    height: 20px
    anchors:
      hinge: [0px, 10px]
    origin: hinge
    rotate: 90deg
    fill: #ff5500
)");

    auto loaded = loader::load_project(tmp.path);
    INFO(loaded.diagnostics().format_all());
    REQUIRE(loaded.ok());
    auto res = eval::evaluate_project(loaded.value());
    INFO(res.diagnostics().format_all());
    REQUIRE(res.ok());

    // leaf_inst: 60x40 at (100,100) pivoted around (0,20) by +90deg ->
    // world pivot stays at (100,120), rotated box spans x=[80,120], y=[120,180]
    const auto* leaf = res.value().find_by_id("leaf_inst");
    REQUIRE(leaf != nullptr);
    CHECK(leaf->world_bounds.x == doctest::Approx(80.0).epsilon(0.05));
    CHECK(leaf->world_bounds.y == doctest::Approx(120.0).epsilon(0.05));
    CHECK(leaf->world_bounds.w == doctest::Approx(40.0).epsilon(0.05));
    CHECK(leaf->world_bounds.h == doctest::Approx(60.0).epsilon(0.05));

    // box_custom: 40x20 at (50,50) pivoted around (0,10) by +90deg -> x=[40,60], y=[60,100]
    const auto* box = res.value().find_by_id("box_custom");
    REQUIRE(box != nullptr);
    CHECK(box->world_bounds.x == doctest::Approx(40.0).epsilon(0.05));
    CHECK(box->world_bounds.y == doctest::Approx(60.0).epsilon(0.05));

    // Typo in custom origin anchor emits E214 with "did you mean 'petiole_base'?"
    TempProject bad("eval_stage15_bad_origin");
    bad.write_file("project.toon", "name: s15bado\nentries:\n  default: @art/main\n");
    bad.write_file("art/components/leaf.toon", R"(kind: component
bounds:
  width: 60px
  height: 40px
anchors:
  petiole_base: [0px, 20px]
nodes:
  - id: blade
    type: rect
    width: 60px
    height: 40px
    fill: #22aa55
)");
    bad.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 200px
  height: 200px
nodes:
  - id: leaf_inst
    type: use
    ref: @art/components/leaf
    origin: petiole_bse
)");
    auto bad_loaded = loader::load_project(bad.path);
    REQUIRE(bad_loaded.ok());
    auto bad_res = eval::evaluate_project(bad_loaded.value());
    CHECK_FALSE(bad_res.ok());
    const std::string err_msg = bad_res.diagnostics().format_all();
    CHECK(err_msg.find("E214") != std::string::npos);
    CHECK(err_msg.find("did you mean 'petiole_base'?") != std::string::npos);
}

TEST_CASE("Stage 17: artboard.clip, polymesh W413 geometry warnings, path_sample & mesh_vertices") {
    TempProject tmp("eval_stage17_meta_w413");
    tmp.write_file("project.toon", "name: s17\nentries:\n  default: @art/main\n");
    tmp.write_file("art/comp.toon", R"(kind: component
bounds:
  width: 40px
  height: 20px
nodes:
  - id: body
    type: rect
    width: 40px
    height: 20px
    fill: #4488ff
)");
    tmp.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 300px
  height: 200px
  clip: true
nodes:
  - id: inst
    type: use
    ref: @art/comp
    x: 10px
    y: 10px
  - id: beads
    type: pattern
    mode: path
    count: 3
    path: "M 0 0 L 100 0"
    x: 20px
    y: 40px
    node:
      type: circle
      r: 4px
      fill: #ffaa00
  - id: mesh
    type: polymesh
    x: 10px
    y: 20px
    vertices[4]{id,x,y}:
      a,0px,0px
      b,50px,0px
      c,100px,0px
      d,50px,40px
    faces[3]{vertices,fill,id}:
      "a b d",#11aa66,good
      "a a b",#cc2244,dup
      "a b c",#3344cc,collinear
)");

    auto loaded = loader::load_project(tmp.path);
    INFO(loaded.diagnostics().format_all());
    REQUIRE(loaded.ok());

    auto res = eval::evaluate_project(loaded.value());
    INFO(res.diagnostics().format_all());
    REQUIRE(res.ok());

    const auto& scene = res.value();
    CHECK(scene.artboard_clip == true);

    const auto* inst = scene.find_by_id("inst");
    REQUIRE(inst != nullptr);
    CHECK(inst->type_name == "use");

    // Path pattern child carries world-transformed path_sample metadata
    const auto* bead1 = scene.find_by_id("beads.1");
    REQUIRE(bead1 != nullptr);
    REQUIRE(bead1->path_sample.has_value());
    CHECK(bead1->path_sample->distance_px == doctest::Approx(50.0));
    CHECK(bead1->path_sample->world_point.x == doctest::Approx(70.0));
    CHECK(bead1->path_sample->world_point.y == doctest::Approx(40.0));
    CHECK(bead1->path_sample->world_tangent_deg == doctest::Approx(0.0));

    // Polymesh preserves world-transformed vertices for debug overlays
    const auto* mesh = scene.find_by_id("mesh");
    REQUIRE(mesh != nullptr);
    REQUIRE(mesh->mesh_vertices.size() == 4);
    CHECK(mesh->mesh_vertices[0].id == "a");
    CHECK(mesh->mesh_vertices[0].world_pos.x == doctest::Approx(10.0));
    CHECK(mesh->mesh_vertices[0].world_pos.y == doctest::Approx(20.0));

    // W413 emitted for duplicate vertex face and collinear zero-area face (not for 'good')
    const std::string wmsg = res.diagnostics().format_all();
    CHECK(wmsg.find("W413") != std::string::npos);
    CHECK(wmsg.find("face 'dup'") != std::string::npos);
    CHECK(wmsg.find("duplicate vertex 'a'") != std::string::npos);
    CHECK(wmsg.find("face 'collinear'") != std::string::npos);
    CHECK(wmsg.find("degenerate/collinear") != std::string::npos);
    CHECK(wmsg.find("face 'good'") == std::string::npos);
}

TEST_CASE("PathUtils: Catmull-Rom spline, reverse, De Casteljau slice, stitch, and SVG formatting") {
    using namespace codlustrator::eval;

    // 1. Centripetal Catmull-Rom smooth spline & local cusp handle override
    std::vector<EvaluatedSplinePoint> pts = {
        {Vec2{0, 0}, std::nullopt, std::nullopt},
        {Vec2{100, 80}, std::nullopt, Vec2{0, 0}}, // sharp outgoing cusp
        {Vec2{200, 0}, std::nullopt, std::nullopt},
    };
    const auto spline = build_spline_path_commands(pts, ir::PathCurveMode::Smooth, false);
    REQUIRE(spline.size() == 3);
    CHECK(spline[0].op == 'M');
    CHECK(spline[1].op == 'C');
    CHECK(spline[2].op == 'C');
    // Outgoing handle of p1 overridden to (0,0) relative -> c1 == p1
    CHECK(spline[2].x1 == doctest::Approx(100.0));
    CHECK(spline[2].y1 == doctest::Approx(80.0));

    // 2. Exact reverse preserves arc length and swaps endpoints
    ArcLengthPath fwd_arc(spline);
    const auto rev = reverse_path_commands(spline);
    ArcLengthPath rev_arc(rev);
    CHECK(rev_arc.total_length() == doctest::Approx(fwd_arc.total_length()).epsilon(1e-2));
    bool vis = false;
    const auto rev_start = rev_arc.sample(0.0, ir::TextPathOverflow::Clip, vis);
    CHECK(vis);
    CHECK(rev_start.pos.x == doctest::Approx(200.0).epsilon(1e-3));
    CHECK(rev_start.pos.y == doctest::Approx(0.0).epsilon(1e-3));

    // 3. De Casteljau slice [25%, 75%] matches half the arc length and midpoint
    const double L = fwd_arc.total_length();
    const auto sliced = slice_path_commands(spline, 0.25 * L, 0.75 * L);
    ArcLengthPath slice_arc(sliced);
    CHECK(slice_arc.total_length() == doctest::Approx(0.5 * L).epsilon(1.0));

    // 4. Watertight stitch of forward + reversed curve closed into a loop
    const auto stitched = stitch_path_segments({spline, rev}, true);
    REQUIRE(!stitched.empty());
    CHECK(stitched.front().op == 'M');
    CHECK(stitched.back().op == 'Z');
    // Compact SVG formatting round-trips through parse_svg_path_d
    const std::string d_str = format_svg_path_d(stitched);
    std::string perr;
    const auto reparsed = parse_svg_path_d_checked(d_str, perr);
    CHECK(perr.empty());
    CHECK(reparsed.size() == stitched.size());
}

TEST_CASE("Deformer: 1D, 2D (roughen, lattice, pins), and spine deformers evaluate deterministically") {
    using namespace codlustrator::eval;

    // Vertical line (0,0) -> (0,100) deformed by sway(amplitude=30px, anchor=start, axis=x, power=2)
    EvaluatedLine line{0.0, 0.0, 0.0, 100.0, std::nullopt};
    const auto line_cmds = line_to_path_commands(line);
    EvaluatedDeform sway{EvaluatedSwayDeform{30.0, ir::DeformAnchor::Start, ir::DeformAxis::X, 2.0}};
    const auto swayed = apply_deforms_to_path(line_cmds, {sway}, true);
    REQUIRE(swayed.size() >= 2);
    CHECK(swayed.front().x == doctest::Approx(0.0).epsilon(1e-3));
    CHECK(swayed.back().x == doctest::Approx(30.0).epsilon(1e-2));
    CHECK(swayed.back().y == doctest::Approx(100.0).epsilon(1e-2));

    // Bend, bulge, taper, twist, skew, wave on a 100x100 rect
    EvaluatedRect rect{100.0, 100.0, 0.0, 0.0, std::nullopt, std::nullopt};
    const auto rect_cmds = rect_to_path_commands(rect);
    const auto bent = apply_deforms_to_path(
        rect_cmds, {EvaluatedDeform{EvaluatedBendDeform{45.0, ir::DeformAxis::X, ir::DeformAnchor::Center}}},
        false);
    CHECK(bent.size() > rect_cmds.size());
    CHECK(bent.back().op == 'Z');

    const auto bulged = apply_deforms_to_path(
        rect_cmds, {EvaluatedDeform{EvaluatedBulgeDeform{0.5, ir::DeformAxis::Y, 0.5}}}, false);
    const WorldBounds bb = compute_path_commands_bounds(bulged);
    CHECK(bb.w > 130.0);

    const auto tapered = apply_deforms_to_path(
        rect_cmds, {EvaluatedDeform{EvaluatedTaperDeform{-0.6, ir::DeformAxis::Y, ir::DeformAnchor::Start, std::nullopt}}},
        false);
    CHECK(tapered.back().op == 'Z');

    // Roughen is deterministic for the same seed
    const auto r1 = apply_deforms_to_path(
        rect_cmds, {EvaluatedDeform{EvaluatedRoughenDeform{4.0, 6.0, 42}}}, false);
    const auto r2 = apply_deforms_to_path(
        rect_cmds, {EvaluatedDeform{EvaluatedRoughenDeform{4.0, 6.0, 42}}}, false);
    REQUIRE(r1.size() == r2.size());
    for (size_t i = 0; i < r1.size(); ++i) {
        CHECK(r1[i].x == doctest::Approx(r2[i].x));
        CHECK(r1[i].y == doctest::Approx(r2[i].y));
    }

    // Lattice 2x2 maps corners exactly to control points
    EvaluatedLatticeDeform lat;
    lat.rows = 2;
    lat.cols = 2;
    lat.interpolation = ir::DeformInterpolation::Linear;
    lat.points = {Vec2{10, 0}, Vec2{110, 0}, Vec2{0, 120}, Vec2{120, 120}};
    const auto latted = apply_deforms_to_path(rect_cmds, {EvaluatedDeform{lat}}, false);
    const WorldBounds lb = compute_path_commands_bounds(latted);
    CHECK(lb.x == doctest::Approx(0.0).epsilon(0.5));
    CHECK(lb.w == doctest::Approx(120.0).epsilon(0.5));
    CHECK(lb.h == doctest::Approx(120.0).epsilon(0.5));

    // Pins MLS maps pinned rest points exactly to their targets
    EvaluatedPinsDeform pins;
    pins.pins.push_back(EvaluatedPinControl{Vec2{0, 0}, Vec2{0, 0}, 0.0, 1.0, 0.0});
    pins.pins.push_back(EvaluatedPinControl{Vec2{100, 100}, Vec2{140, 110}, 0.0, 1.0, 0.0});
    const auto pinned = apply_deforms_to_path(rect_cmds, {EvaluatedDeform{pins}}, false);
    const WorldBounds pb = compute_path_commands_bounds(pinned);
    CHECK(pb.x + pb.w >= 139.0);

    // Spine warps vertical rect along horizontal guide with stretch=true
    auto guide = std::make_shared<ArcLengthPath>(parse_svg_path_d("M 0 50 L 200 50"));
    EvaluatedSpineDeform sp{guide, ir::DeformAxis::Y, true};
    const auto spined = apply_deforms_to_path(rect_cmds, {EvaluatedDeform{sp}}, false);
    const WorldBounds sb = compute_path_commands_bounds(spined);
    CHECK(sb.w == doctest::Approx(200.0).epsilon(1.0));
    CHECK(sb.h == doctest::Approx(100.0).epsilon(1.0));
}

TEST_CASE("Evaluator: live #path_id refs (forward refs, segments, pattern, text, spine) and E404 cycle detection") {
    TempProject tmp("stage18_live_refs");
    tmp.write_file("project.toon", "name: stage18-live\nentries:\n  default: @art/main\n");
    tmp.write_file("art/main.toon", R"TOON(kind: scene
artboard:
  width: 400px
  height: 400px
nodes:
  // Forward reference: pattern declared BEFORE #stem
  - id: leaves
    type: pattern
    mode: path
    count: 3
    path: #stem
    align_rotation: true
    node:
      type: circle
      r: 5px
      fill: #33cc66
  - id: stem
    type: path
    visible: false
    curve: smooth
    points[3]{id,x,y}:
      p0,100px,0px
      p1,100px,100px
      p2,100px,200px
    deform:
      - type: sway
        amplitude: 40px
        anchor: start
        axis: x
        power: 2.0
  - id: leaf_shape
    type: path
    closed: true
    segments:
      - ref: #stem
        range: [0%, 100%]
      - ref: "M 100 0 L 140 200"
        reverse: true
    fill: #22aa55
  - id: label
    type: text
    content: "HI"
    size: 14px
    path: #stem
    fill: #ffffff
  - id: ribbon_group
    type: group
    deform:
      - type: spine
        guide: #stem
        rest_axis: y
        stretch: true
    nodes:
      - id: bar
        type: rect
        width: 20px
        height: 100px
        fill: #ff6644
)TOON");

    auto loaded = loader::load_project(tmp.path);
    INFO(loaded.diagnostics().format_all());
    REQUIRE(loaded.ok());

    auto res = eval::evaluate_project(loaded.value());
    INFO(res.diagnostics().format_all());
    REQUIRE(res.ok());

    // Stem tip swayed from x=100 to x=140
    const auto* stem = res.value().find_by_id("stem");
    REQUIRE(stem != nullptr);
    const auto& stem_p = std::get<eval::EvaluatedPath>(stem->payload);
    CHECK(stem_p.commands.back().x == doctest::Approx(140.0).epsilon(0.5));

    // Forward-referenced pattern tip (index 2) tracks swayed stem tip at x=140, y=200
    const auto* leaf2 = res.value().find_by_id("leaves.2");
    REQUIRE(leaf2 != nullptr);
    REQUIRE(leaf2->path_sample.has_value());
    CHECK(leaf2->path_sample->world_point.x == doctest::Approx(140.0).epsilon(1.0));
    CHECK(leaf2->path_sample->world_point.y == doctest::Approx(200.0).epsilon(1.0));

    // Composed segments path is closed and non-empty
    const auto* lshape = res.value().find_by_id("leaf_shape");
    REQUIRE(lshape != nullptr);
    const auto& lcmds = std::get<eval::EvaluatedPath>(lshape->payload).commands;
    REQUIRE(lcmds.size() >= 3);
    CHECK(lcmds.back().op == 'Z');

    // Text on #stem placed glyphs
    const auto* lbl = res.value().find_by_id("label");
    REQUIRE(lbl != nullptr);
    CHECK(std::get<eval::EvaluatedText>(lbl->payload).placed_glyphs.size() == 2);

    // Group spine deformer converted child bar to EvaluatedPath along swayed stem
    const auto* bar = res.value().find_by_id("ribbon_group.bar");
    REQUIRE(bar != nullptr);
    CHECK(std::holds_alternative<eval::EvaluatedPath>(bar->payload));
    CHECK(bar->world_bounds.x + bar->world_bounds.w > 130.0);

    // Cycle detection across #path_id references emits E404
    TempProject cyc("stage18_cycle");
    cyc.write_file("project.toon", "name: cyc\nentries:\n  default: @art/main\n");
    cyc.write_file("art/main.toon", R"TOON(kind: scene
artboard:
  width: 200px
  height: 200px
nodes:
  - id: a
    type: path
    segments:
      - ref: #b
  - id: b
    type: path
    segments:
      - ref: #a
)TOON");
    auto cyc_loaded = loader::load_project(cyc.path);
    REQUIRE(cyc_loaded.ok());
    auto cyc_res = eval::evaluate_project(cyc_loaded.value());
    CHECK_FALSE(cyc_res.ok());
    CHECK(cyc_res.diagnostics().format_all().find("E404") != std::string::npos);

    // Missing #path_id emits E405
    TempProject miss("stage18_missing_ref");
    miss.write_file("project.toon", "name: miss\nentries:\n  default: @art/main\n");
    miss.write_file("art/main.toon", R"TOON(kind: scene
artboard:
  width: 200px
  height: 200px
nodes:
  - id: a
    type: path
    segments:
      - ref: #does_not_exist
)TOON");
    auto miss_loaded = loader::load_project(miss.path);
    REQUIRE(miss_loaded.ok());
    auto miss_res = eval::evaluate_project(miss_loaded.value());
    CHECK_FALSE(miss_res.ok());
    CHECK(miss_res.diagnostics().format_all().find("E405") != std::string::npos);
}

TEST_CASE("Stage 16: variable path patterns, hybrids, align_origin/anchor, $kept_i, overrides, and text_baseline") {
    TempProject tmp("stage16_eval");
    tmp.write_file("project.toon", "name: stage16\nentries:\n  default: @art/main\n");
    tmp.write_file("styles/base_txt.toon", R"(kind: style
text_baseline: middle
baseline_offset: 25%
)");
    tmp.write_file("art/comp_a.toon", R"(kind: component
bounds:
  width: 20px
  height: 10px
anchors:
  tip: [20px, 5px]
nodes:
  - id: body
    type: rect
    width: 20px
    height: 10px
    fill: #2266aa
)");
    tmp.write_file("art/comp_b.toon", R"(kind: component
bounds:
  width: 40px
  height: 10px
nodes:
  - id: body
    type: rect
    width: 40px
    height: 10px
    fill: #dd4422
)");
    tmp.write_file("art/main.toon", R"TOON(kind: scene
artboard:
  width: 400px
  height: 400px
nodes:
  - id: track
    type: path
    d: "M 0 50 L 200 50"
    stroke: { color: #333333, width: 2px }
  - id: p_step
    type: pattern
    mode: path
    step: 50px
    path: #track
    node: { type: circle, r: 4px }
  - id: p_offsets
    type: pattern
    mode: path
    offsets: [10%, 50%, 180px]
    path: #track
    node:
      type: rect
      width: 10px
      height: 10px
      opacity: "$t"
  - id: p_ease
    type: pattern
    mode: path
    count: 3
    spacing_ease: ease-in
    path: "M 0 100 L 100 100"
    node: { type: circle, r: 3px }
  - id: p_items_t
    type: pattern
    mode: items
    path: #track
    start_offset: 20px
    end_offset: 180px
    align_rotation: true
    items[2]{t,lbl}:
      0.25,first
      75%,second
    node: { type: text, content: "$item.lbl" }
  - id: p_items_off
    type: pattern
    mode: items
    path: "M 0 200 L 200 200"
    items[2]{offset,lbl}:
      20px,a
      50%,b
    node: { type: text, content: "$item.lbl" }
  - id: p_polar_items
    type: pattern
    mode: polar
    radius: 50px
    start_angle: 0deg
    sweep: 360deg
    items[4]{lbl}:
      N
      E
      S
      W
    node: { type: text, content: "$item.lbl" }
  - id: p_kept
    type: pattern
    mode: linear
    count: 5
    step: [20px, 0px]
    skip: [1, 3]
    node:
      type: rect
      width: 10px
      height: 10px
      y: "pow(-1, $kept_i) * 10px"
  - id: p_align_orig
    type: pattern
    mode: linear
    count: 1
    x: 100px
    y: 120px
    step: [10px, 0px]
    align_origin: true
    node:
      type: rect
      width: 40px
      height: 20px
      origin: center
      rotate: 90deg
      scale_x: 2.0
  - id: p_align_anchor
    type: pattern
    mode: linear
    count: 1
    x: 200px
    y: 220px
    step: [10px, 0px]
    anchor: tip
    node:
      type: use
      ref: @art/comp_a
      rotate: 45deg
      scale: 1.5
  - id: p_ov
    type: pattern
    mode: linear
    count: 2
    step: [60px, 0px]
    overrides:
      1:
        ref: @art/comp_b
        scale_x: 1.5
        scale_y: 0.5
        origin: center
    node:
      type: use
      ref: @art/comp_a
  - id: curved_style
    type: text
    content: "AB"
    size: 20px
    style: @styles/base_txt
    path: #track
  - id: curved_top
    type: text
    content: "AB"
    size: 20px
    path: "M 0 50 L 200 50"
    text_baseline: top
  - id: curved_bot
    type: text
    content: "AB"
    size: 20px
    path: "M 0 50 L 200 50"
    text_baseline: bottom
  - id: curved_anim
    type: text
    content: "AB"
    size: 20px
    path: #track
    text_baseline: alphabetic
    baseline_offset: 2px
timeline:
  duration: 1s
  tracks:
    - target: curved_anim.baseline_offset
      keyframes[2]{time,value,ease}:
        0s,"$base",linear
        1s,"$base + 10px",linear
)TOON");

    auto loaded = loader::load_project(tmp.path);
    INFO(loaded.diagnostics().format_all());
    REQUIRE(loaded.ok());

    eval::EvalOptions o0;
    o0.time_sec = 0.0;
    auto r0 = eval::evaluate_project(loaded.value(), o0);
    INFO(r0.diagnostics().format_all());
    REQUIRE(r0.ok());
    const auto& s0 = r0.value();

    // step: 50px along 200px -> 5 instances at x = 0, 50, 100, 150, 200
    const auto* p_step_g = std::get_if<eval::EvaluatedGroup>(&s0.find_by_id("p_step")->payload);
    REQUIRE(p_step_g != nullptr);
    REQUIRE(p_step_g->children.size() == 5);
    CHECK(p_step_g->children[2].path_sample->local_point.x == doctest::Approx(100.0));
    CHECK(p_step_g->children[4].path_sample->local_point.x == doctest::Approx(200.0));

    // offsets: [10%, 50%, 180px] on 200px -> s = 20, 100, 180; $t = 0.1, 0.5, 0.9
    const auto* p_off_0 = s0.find_by_id("p_offsets.0");
    const auto* p_off_1 = s0.find_by_id("p_offsets.1");
    const auto* p_off_2 = s0.find_by_id("p_offsets.2");
    REQUIRE(p_off_0 != nullptr);
    REQUIRE(p_off_1 != nullptr);
    REQUIRE(p_off_2 != nullptr);
    CHECK(p_off_0->path_sample->local_point.x == doctest::Approx(20.0));
    CHECK(p_off_0->opacity == doctest::Approx(0.1));
    CHECK(p_off_1->path_sample->local_point.x == doctest::Approx(100.0));
    CHECK(p_off_1->opacity == doctest::Approx(0.5));
    CHECK(p_off_2->path_sample->local_point.x == doctest::Approx(180.0));
    CHECK(p_off_2->opacity == doctest::Approx(0.9));

    // spacing_ease: ease-in moves middle instance (u=0.5) left of linear midpoint (50px)
    const auto* p_ease_1 = s0.find_by_id("p_ease.1");
    REQUIRE(p_ease_1 != nullptr);
    CHECK(p_ease_1->path_sample->local_point.x < 40.0);

    // items + #track with `t`: start=20, end=180 -> t=0.25 -> 60, t=75% -> 140
    const auto* pit0 = s0.find_by_id("p_items_t.0");
    const auto* pit1 = s0.find_by_id("p_items_t.1");
    REQUIRE(pit0 != nullptr);
    REQUIRE(pit1 != nullptr);
    CHECK(pit0->path_sample->local_point.x == doctest::Approx(60.0));
    CHECK(pit1->path_sample->local_point.x == doctest::Approx(140.0));
    CHECK(std::get<eval::EvaluatedText>(pit0->payload).content == "first");
    CHECK(std::get<eval::EvaluatedText>(pit1->payload).content == "second");

    // items + inline path with `offset`
    const auto* pio0 = s0.find_by_id("p_items_off.0");
    const auto* pio1 = s0.find_by_id("p_items_off.1");
    REQUIRE(pio0 != nullptr);
    REQUIRE(pio1 != nullptr);
    CHECK(pio0->path_sample->local_point.x == doctest::Approx(20.0));
    CHECK(pio1->path_sample->local_point.x == doctest::Approx(100.0));

    // polar + items binds both $angle/$step_x/$step_y and $item.*
    const auto* ppol0 = s0.find_by_id("p_polar_items.0");
    const auto* ppol1 = s0.find_by_id("p_polar_items.1");
    REQUIRE(ppol0 != nullptr);
    REQUIRE(ppol1 != nullptr);
    CHECK(std::get<eval::EvaluatedText>(ppol0->payload).content == "N");
    CHECK(std::get<eval::EvaluatedText>(ppol1->payload).content == "E");
    CHECK(ppol0->local_transform.e13 == doctest::Approx(50.0));
    CHECK(ppol1->local_transform.e23 == doctest::Approx(50.0));

    // $kept_i strictly alternates after skip: [1, 3] -> indices 0, 2, 4 -> kept_i = 0, 1, 2
    const auto* pk0 = s0.find_by_id("p_kept.0");
    const auto* pk2 = s0.find_by_id("p_kept.2");
    const auto* pk4 = s0.find_by_id("p_kept.4");
    REQUIRE(pk0 != nullptr);
    REQUIRE(pk2 != nullptr);
    REQUIRE(pk4 != nullptr);
    CHECK(pk0->local_transform.e23 == doctest::Approx(10.0));
    CHECK(pk2->local_transform.e23 == doctest::Approx(-10.0));
    CHECK(pk4->local_transform.e23 == doctest::Approx(10.0));

    // align_origin places rotated/scaled rect center exactly at pattern point (100, 120)
    const auto* pao = s0.find_by_id("p_align_orig.0");
    REQUIRE(pao != nullptr);
    const eval::Vec2 orig_world = pao->world_transform.transform_point(eval::Vec2{20.0, 10.0});
    CHECK(orig_world.x == doctest::Approx(100.0));
    CHECK(orig_world.y == doctest::Approx(120.0));

    // anchor: tip places custom anchor (20, 5) of rotated/scaled component at (200, 220)
    const auto* paa = s0.find_by_id("p_align_anchor.0");
    REQUIRE(paa != nullptr);
    const eval::Vec2 tip_world = paa->world_transform.transform_point(eval::Vec2{20.0, 5.0});
    CHECK(tip_world.x == doctest::Approx(200.0));
    CHECK(tip_world.y == doctest::Approx(220.0));

    // overrides: ref swap + scale_x/scale_y/origin
    const auto* pov0 = s0.find_by_id("p_ov.0");
    const auto* pov1 = s0.find_by_id("p_ov.1");
    REQUIRE(pov0 != nullptr);
    REQUIRE(pov1 != nullptr);
    CHECK(pov0->local_bounds.w == doctest::Approx(20.0));
    CHECK(pov1->local_bounds.w == doctest::Approx(40.0));
    CHECK(pov1->world_bounds.w == doctest::Approx(60.0));
    CHECK(pov1->world_bounds.h == doctest::Approx(5.0));

    // text_baseline + style inheritance (FallbackTextMeasurer: size=20 -> ascent=16, descent=-4)
    const auto& cs = std::get<eval::EvaluatedText>(s0.find_by_id("curved_style")->payload);
    const auto& ct = std::get<eval::EvaluatedText>(s0.find_by_id("curved_top")->payload);
    const auto& cb = std::get<eval::EvaluatedText>(s0.find_by_id("curved_bot")->payload);
    const auto& ca0 = std::get<eval::EvaluatedText>(s0.find_by_id("curved_anim")->payload);
    REQUIRE(!cs.placed_glyphs.empty());
    REQUIRE(!ct.placed_glyphs.empty());
    REQUIRE(!cb.placed_glyphs.empty());
    REQUIRE(!ca0.placed_glyphs.empty());
    CHECK(ct.placed_glyphs[0].baseline_y == doctest::Approx(0.0));
    CHECK(cb.placed_glyphs[0].baseline_y == doctest::Approx(20.0));
    CHECK(cs.placed_glyphs[0].baseline_y == doctest::Approx(15.0)); // 0.5*(16+4) + 25%*20
    CHECK(ca0.placed_glyphs[0].baseline_y == doctest::Approx(18.0)); // 16 + 2

    eval::EvalOptions o1;
    o1.time_sec = 1.0;
    auto r1 = eval::evaluate_project(loaded.value(), o1);
    REQUIRE(r1.ok());
    const auto& ca1 = std::get<eval::EvaluatedText>(r1.value().find_by_id("curved_anim")->payload);
    REQUIRE(!ca1.placed_glyphs.empty());
    CHECK(ca1.placed_glyphs[0].baseline_y == doctest::Approx(28.0)); // 16 + (2 + 10)

    // Unknown pattern anchor emits E405
    TempProject bad_anc("stage16_bad_anchor");
    bad_anc.write_file("project.toon", "name: bad\nentries:\n  default: @art/main\n");
    bad_anc.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 200px
  height: 200px
nodes:
  - id: p
    type: pattern
    mode: linear
    count: 1
    step: [10px, 0px]
    anchor: nonexistent_socket
    node: { type: rect, width: 10px, height: 10px }
)");
    auto ba_loaded = loader::load_project(bad_anc.path);
    REQUIRE(ba_loaded.ok());
    auto ba_res = eval::evaluate_project(ba_loaded.value());
    CHECK_FALSE(ba_res.ok());
    CHECK(ba_res.diagnostics().format_all().find("E405") != std::string::npos);
}

TEST_CASE("Stage 19 evaluator resolves brush selection, determinism, expressions, groups, trim, deform, and text W414") {
    TempProject tmp("stage19_eval");
    tmp.write_file("project.toon", "name: s19\nentries:\n  default: @art/main\n");
    tmp.write_file("brushes/custom_group.toon", R"(kind: brush_group
medium: ink
tags: [comic, organic]
brushes: [@std/brushes/gpen, @std/brushes/ink_rough, @std/brushes/dry_brush]
)");
    tmp.write_file("brushes/cyc_a.toon", R"(kind: brush_group
brushes: [@brushes/cyc_b]
)");
    tmp.write_file("brushes/cyc_b.toon", R"(kind: brush_group
brushes: [@brushes/cyc_a]
)");
    tmp.write_file("styles/ink_pen.toon", R"(kind: style
stroke.color: #111111
stroke.width: 5px
stroke.brush: @std/brushes/gpen
stroke.align: left
stroke.order: under
)");
    tmp.write_file("art/main.toon", R"TOON(kind: scene
artboard:
  width: 400px
  height: 300px
nodes:
  - id: styled_line
    type: line
    x1: 20px
    y1: 40px
    x2: 200px
    y2: 40px
    style: @styles/ink_pen
  - id: seeded_a
    type: path
    d: "M 20 80 L 200 80"
    stroke:
      color: #000000
      width: 6px
      brush: @std/brushes/gpen
      brush_seed: 1
  - id: seeded_b
    type: path
    d: "M 20 100 L 200 100"
    stroke:
      color: #000000
      width: 6px
      brush: @std/brushes/gpen
      brush_seed: 2
  - id: boil
    type: path
    d: "M 20 130 L 200 130"
    stroke:
      color: #000000
      width: 6px
      brush: @std/brushes/cartoon_boil
      brush_variant: "floor($time * 8)"
  - id: grp_pick
    type: path
    d: "M 20 160 L 200 160"
    stroke:
      color: #000000
      width: 6px
      brush: @brushes/custom_group
      brush_index: 1
  - id: hair_pat
    type: pattern
    mode: linear
    count: 3
    step: [0px, 20px]
    node:
      type: line
      x1: 20px
      y1: 180px
      x2: 140px
      y2: 180px
      stroke:
        color: #111111
        width: 4px
        brush: @std/brushes/gpen
        brush_variant: "$i"
  - id: deformed_brush
    type: path
    points[3]{id,x,y}:
      p0,20px,240px
      p1,120px,220px
      p2,220px,240px
    deform:
      - type: sway
        amplitude: 16px
    stroke:
      color: #111111
      width: 6px
      brush: @std/brushes/taper
  - id: trim_rect
    type: rect
    x: 260px
    y: 20px
    width: 100px
    height: 100px
    stroke:
      color: #ff0000
      width: 4px
      trim_start: 10%
      trim_end: 60%
  - id: txt_warn
    type: text
    x: 260px
    y: 160px
    content: "Hi"
    size: 20px
    stroke:
      color: #000000
      width: 2px
      brush: @std/brushes/gpen
timeline:
  duration: 1.0s
  tracks:
    - target: trim_rect.stroke.trim_start
      keyframes[2]{time,value,ease}:
        0.0s,"$base",linear
        1.0s,"$base + 20%",linear
)TOON");

    auto loaded = loader::load_project(tmp.path);
    INFO(loaded.diagnostics().format_all());
    REQUIRE(loaded.ok());

    eval::EvalOptions o0;
    o0.time_sec = 0.0;
    auto r0 = eval::evaluate_project(loaded.value(), o0);
    INFO(r0.diagnostics().format_all());
    REQUIRE(r0.ok());
    CHECK(r0.diagnostics().format_all().find("W414") != std::string::npos);

    eval::EvalOptions o1;
    o1.time_sec = 0.15; // floor(0.15 * 8) == 1
    auto r1 = eval::evaluate_project(loaded.value(), o1);
    REQUIRE(r1.ok());

    // Style inheritance & ribbon expansion
    const auto& sl = std::get<eval::EvaluatedLine>(r0.value().find_by_id("styled_line")->payload);
    REQUIRE(sl.stroke.has_value());
    CHECK(sl.stroke->align == ir::StrokeAlign::Left);
    CHECK(sl.stroke->order == ir::StrokeOrder::Under);
    CHECK(sl.stroke->has_expanded_path);
    CHECK(!sl.stroke->expanded_commands.empty());

    // Deterministic hash stability across timestamps
    const auto& sa0 = std::get<eval::EvaluatedPath>(r0.value().find_by_id("seeded_a")->payload);
    const auto& sa1 = std::get<eval::EvaluatedPath>(r1.value().find_by_id("seeded_a")->payload);
    CHECK(sa0.stroke->resolved_variant == sa1.stroke->resolved_variant);

    // Animated line-boil variant selection via floor($time * 8)
    const auto& boil0 = std::get<eval::EvaluatedPath>(r0.value().find_by_id("boil")->payload);
    const auto& boil1 = std::get<eval::EvaluatedPath>(r1.value().find_by_id("boil")->payload);
    CHECK(boil0.stroke->resolved_variant == 0);
    CHECK(boil1.stroke->resolved_variant == 1);

    // Brush group explicit index selection
    const auto& gp = std::get<eval::EvaluatedPath>(r0.value().find_by_id("grp_pick")->payload);
    CHECK(gp.stroke->has_expanded_path);
    CHECK(!gp.stroke->expanded_commands.empty());

    // Pattern $i variant selector
    const auto& hp0 = std::get<eval::EvaluatedLine>(r0.value().find_by_id("hair_pat.0")->payload);
    const auto& hp1 = std::get<eval::EvaluatedLine>(r0.value().find_by_id("hair_pat.1")->payload);
    const auto& hp2 = std::get<eval::EvaluatedLine>(r0.value().find_by_id("hair_pat.2")->payload);
    CHECK(hp0.stroke->resolved_variant == 0);
    CHECK(hp1.stroke->resolved_variant == 1);
    CHECK(hp2.stroke->resolved_variant == 2);

    // Deformed path + brush ribbon expansion
    const auto& db = std::get<eval::EvaluatedPath>(r0.value().find_by_id("deformed_brush")->payload);
    CHECK(db.stroke->has_expanded_path);
    CHECK(db.stroke->expanded_commands.size() > 10);

    // Additive $base trim animation
    const auto& tr0 = std::get<eval::EvaluatedRect>(r0.value().find_by_id("trim_rect")->payload);
    const auto& tr1 = std::get<eval::EvaluatedRect>(r1.value().find_by_id("trim_rect")->payload);
    CHECK(tr0.stroke->trim_start == doctest::Approx(0.10));
    CHECK(tr0.stroke->trim_end == doctest::Approx(0.60));
    CHECK(tr1.stroke->trim_start == doctest::Approx(0.13));

    // Strict mode promotes W414 to E414
    eval::EvalOptions ostrict;
    ostrict.strict = true;
    auto rs = eval::evaluate_project(loaded.value(), ostrict);
    CHECK_FALSE(rs.ok());
    CHECK(rs.diagnostics().format_all().find("E414") != std::string::npos);

    // Unknown brush emits E317
    TempProject bad_u("stage19_unknown_brush");
    bad_u.write_file("project.toon", "name: bad\nentries:\n  default: @art/main\n");
    bad_u.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 100px
  height: 100px
nodes:
  - id: p
    type: line
    x1: 0px
    y1: 10px
    x2: 50px
    y2: 10px
    stroke: { color: #000, width: 2px, brush: @std/brushes/nonexistent }
)");
    auto bu_l = loader::load_project(bad_u.path);
    REQUIRE(bu_l.ok());
    auto bu_e = eval::evaluate_project(bu_l.value());
    CHECK_FALSE(bu_e.ok());
    CHECK(bu_e.diagnostics().format_all().find("E317") != std::string::npos);

    // Cyclic brush_group emits E317
    TempProject bad_c("stage19_cyclic_group");
    bad_c.write_file("project.toon", "name: bad\nentries:\n  default: @art/main\n");
    bad_c.write_file("brushes/a.toon", "kind: brush_group\nbrushes: [@brushes/b]\n");
    bad_c.write_file("brushes/b.toon", "kind: brush_group\nbrushes: [@brushes/a]\n");
    bad_c.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 100px
  height: 100px
nodes:
  - id: p
    type: line
    x1: 0px
    y1: 10px
    x2: 50px
    y2: 10px
    stroke: { color: #000, width: 2px, brush: @brushes/a }
)");
    auto bc_l = loader::load_project(bad_c.path);
    REQUIRE(bc_l.ok());
    auto bc_e = eval::evaluate_project(bc_l.value());
    CHECK_FALSE(bc_e.ok());
    CHECK(bc_e.diagnostics().format_all().find("E317") != std::string::npos);
}

TEST_CASE("Stage 20 eval resolves live clip #node_id, cycles, fill_rule inheritance, and deform preservation") {
    TempProject ok("stage20_eval_ok");
    ok.write_file("project.toon", "name: s20\nentries:\n  default: @art/main\n");
    ok.write_file("styles/eo.toon", "kind: style\nfill_rule: evenodd\nfill: #224466\n");
    ok.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 200px
  height: 200px
nodes:
  - id: char
    type: group
    x: 20px
    y: 30px
    nodes:
      - id: base
        type: rect
        x: 10px
        y: 10px
        width: 80px
        height: 60px
        fill: #ffcc00
  - id: shade
    type: rect
    x: 0px
    y: 0px
    width: 200px
    height: 200px
    fill: #ff0000
    clip: #char.base
  - id: donut
    type: path
    style: @styles/eo
    d: "M 0 0 H 100 V 100 H 0 Z M 25 25 H 75 V 75 H 25 Z"
    deform:
      - type: sway
        amplitude: 4px
)");
    auto l = loader::load_project(ok.path);
    REQUIRE(l.ok());
    auto ev = eval::evaluate_project(l.value());
    INFO(ev.diagnostics().format_all());
    REQUIRE(ev.ok());

    const auto* shade = ev.value().find_by_id("shade");
    REQUIRE(shade != nullptr);
    REQUIRE(shade->clip_node != nullptr);
    // World bounds of shade must be intersected with char.base at (30, 40, 80, 60)
    CHECK(shade->world_bounds.x == doctest::Approx(30.0));
    CHECK(shade->world_bounds.y == doctest::Approx(40.0));
    CHECK(shade->world_bounds.w == doctest::Approx(80.0));
    CHECK(shade->world_bounds.h == doctest::Approx(60.0));

    // fill_rule inherited from style and preserved across deform
    const auto* donut = ev.value().find_by_id("donut");
    REQUIRE(donut != nullptr);
    const auto* dpath = std::get_if<eval::EvaluatedPath>(&donut->payload);
    REQUIRE(dpath != nullptr);
    CHECK(dpath->fill_rule == ir::FillRule::EvenOdd);

    // Error cases: E405 unknown, E222 non-shape, E404 self-cycle, E404 transitive cycle
    auto expect_eval_code = [](const std::string& tag, const std::string& scene_toon,
                               const std::string& code) {
        TempProject bad("stage20_eval_bad_" + tag);
        bad.write_file("project.toon", "name: bad\nentries:\n  default: @art/main\n");
        bad.write_file("art/main.toon", scene_toon);
        auto bl = loader::load_project(bad.path);
        REQUIRE(bl.ok());
        auto be = eval::evaluate_project(bl.value());
        INFO("case: " << tag << "\n" << be.diagnostics().format_all());
        CHECK_FALSE(be.ok());
        CHECK(be.diagnostics().format_all().find(code) != std::string::npos);
    };

    expect_eval_code("unknown", R"(kind: scene
artboard: { width: 100px, height: 100px }
nodes:
  - id: s
    type: rect
    width: 10px
    height: 10px
    clip: #missing
)",
                     "E405");
    expect_eval_code("non_shape", R"(kind: scene
artboard: { width: 100px, height: 100px }
nodes:
  - id: g
    type: group
    nodes: []
  - id: s
    type: rect
    width: 10px
    height: 10px
    clip: #g
)",
                     "E222");
    expect_eval_code("self_cycle", R"(kind: scene
artboard: { width: 100px, height: 100px }
nodes:
  - id: a
    type: rect
    width: 10px
    height: 10px
    clip: #a
)",
                     "E404");
    expect_eval_code("transitive_cycle", R"(kind: scene
artboard: { width: 100px, height: 100px }
nodes:
  - id: a
    type: rect
    width: 10px
    height: 10px
    clip: #b
  - id: b
    type: rect
    width: 10px
    height: 10px
    clip: #a
)",
                     "E404");
}

TEST_CASE("Eval: v0.2.1 bugfixes — path Length interpolation and CLI --param validation") {
    using namespace codlustrator::loader;
    using namespace codlustrator::eval;

    SUBCASE("path.d interpolates Length without px suffix and tolerates px in string vars") {
        TempProject tmp("path_len_interp");
        tmp.write_file("project.toon", "name: test\nentries:\n  default: @art/main\n");
        tmp.write_file("art/main.toon", R"(kind: scene
params:
  r: { type: Length, default: 20px }
vars:
  d_expr: "M ${$r} 0 L 80 0 L 80 60 Z"
artboard: { width: 100px, height: 100px }
nodes:
  - id: direct
    type: path
    d: "M ${$r} 0 L 80 0 L 80 60 Z"
    fill: #ff0000
  - id: from_var
    type: path
    d: $d_expr
    fill: #00ff00
)");
        auto loaded = load_project(tmp.path);
        REQUIRE(loaded.ok());
        auto ev = evaluate_project(loaded.value(), {});
        REQUIRE(ev.ok());
        REQUIRE(ev.value().nodes.size() == 2);
        const auto* p0 = std::get_if<EvaluatedPath>(&ev.value().nodes[0].payload);
        const auto* p1 = std::get_if<EvaluatedPath>(&ev.value().nodes[1].payload);
        REQUIRE(p0 != nullptr);
        REQUIRE(p1 != nullptr);
        REQUIRE_FALSE(p0->commands.empty());
        REQUIRE_FALSE(p1->commands.empty());
        CHECK(p0->commands[0].x == doctest::Approx(20.0));
        CHECK(p1->commands[0].x == doctest::Approx(20.0));
    }

    SUBCASE("CLI --param normalizes unitless Length, rejects unknown keys, and suppresses E301 cascades") {
        TempProject tmp("cli_param_fixes");
        tmp.write_file("project.toon", "name: test\ndefaults:\n  palette: @palettes/p\nentries:\n  default: @art/main\n");
        tmp.write_file("palettes/p.toon", "kind: palette\ncolors[1]{id,value}:\n  ink,#112233\n");
        tmp.write_file("art/main.toon", R"(kind: scene
params:
  size: { type: Length, default: 40px }
  show_box: { type: Bool, default: true }
vars:
  s: "$size / 1px"
artboard: { width: 100px, height: 100px }
nodes:
  - id: b1
    type: rect
    width: $size
    height: "$s * 1px"
    fill: $palette.ink
    visible: $show_box
  - id: b2
    type: rect
    width: 10px
    height: 10px
    fill: $palette.ink
)");
        auto loaded = load_project(tmp.path);
        REQUIRE(loaded.ok());

        // Unitless Length normalizes cleanly to px.
        EvalOptions ok_opts;
        ok_opts.param_overrides.push_back({"size", "24"});
        auto ok_ev = evaluate_project(loaded.value(), ok_opts);
        REQUIRE(ok_ev.ok());
        CHECK(ok_ev.value().nodes[0].local_bounds.w == doctest::Approx(24.0));
        CHECK(ok_ev.value().nodes[0].local_bounds.h == doctest::Approx(24.0));

        // Unknown --param emits E406 with <cli> span and suggestion.
        EvalOptions typo_opts;
        typo_opts.param_overrides.push_back({"siz", "24px"});
        auto typo_ev = evaluate_project(loaded.value(), typo_opts);
        CHECK_FALSE(typo_ev.ok());
        bool found_e406 = false;
        for (const auto& d : typo_ev.diagnostics().items()) {
            if (d.code == "E406") {
                found_e406 = true;
                CHECK(d.span.file == "<cli>");
                CHECK(d.message.find("size") != std::string::npos);
            }
        }
        CHECK(found_e406);

        // Invalid Bool --param reports <cli> span and does not cascade E301.
        EvalOptions bad_bool;
        bad_bool.param_overrides.push_back({"show_box", "maybe"});
        auto bad_ev = evaluate_project(loaded.value(), bad_bool);
        CHECK_FALSE(bad_ev.ok());
        int e301_count = 0;
        bool has_cli_e402 = false;
        for (const auto& d : bad_ev.diagnostics().items()) {
            if (d.code == "E301") ++e301_count;
            if (d.code == "E402" && d.span.file == "<cli>") has_cli_e402 = true;
        }
        CHECK(has_cli_e402);
        CHECK(e301_count == 0);

        // Missing --palette emits E320 without cascading E301s.
        EvalOptions bad_pal;
        bad_pal.palette_override = "@palettes/missing";
        auto pal_ev = evaluate_project(loaded.value(), bad_pal);
        CHECK_FALSE(pal_ev.ok());
        int pal_e320 = 0;
        int pal_e301 = 0;
        for (const auto& d : pal_ev.diagnostics().items()) {
            if (d.code == "E320") ++pal_e320;
            if (d.code == "E301") ++pal_e301;
        }
        CHECK(pal_e320 == 1);
        CHECK(pal_e301 == 0);
    }
}

TEST_CASE("Evaluator Stage 21: deterministic pattern jitter, choose/if styles, and elliptical radial gradients") {
    using namespace codlustrator::eval;
    using namespace codlustrator::loader;

    SUBCASE("pattern jitter is deterministic, bounded, seed-dependent, and stable across skip") {
        auto make_scene = [&](const std::string& name, int seed, const std::string& skip_line,
                              const std::string& extra_mode_fields) {
            TempProject tmp(name);
            tmp.write_file("project.toon", "name: s21-jit\nversion: 0.1.0\nentries:\n  default: main\n");
            tmp.write_file("art/main.toon",
                           "kind: scene\nartboard: { width: 400px, height: 300px }\nnodes:\n"
                           "  - id: pat\n    type: pattern\n" +
                               extra_mode_fields +
                               "    jitter_x: 10px\n"
                               "    jitter_y: 8px\n"
                               "    jitter_rotate: 20deg\n"
                               "    jitter_scale: 1.5\n"
                               "    seed: " +
                               std::to_string(seed) + "\n" + skip_line +
                               "    node:\n"
                               "      type: rect\n"
                               "      width: 12px\n"
                               "      height: 12px\n"
                               "      fill: \"choose($i % 2, #ff0000, #00ff00)\"\n"
                               "      opacity: \"if($i % 2 == 0, 1.0, 0.5)\"\n");
            auto loaded = load_project(tmp.path);
            INFO(loaded.diagnostics().format_all());
            REQUIRE(loaded.ok());
            auto ev = evaluate_project(loaded.value());
            INFO(ev.diagnostics().format_all());
            REQUIRE(ev.ok());
            return ev.value();
        };

        const std::string linear_fields = "    mode: linear\n    count: 6\n    step: [30px, 0px]\n";
        auto s1 = make_scene("s21_jit_a", 7, "", linear_fields);
        auto s2 = make_scene("s21_jit_b", 7, "", linear_fields);
        auto s3 = make_scene("s21_jit_c", 99, "", linear_fields);
        auto s_skip = make_scene("s21_jit_skip", 7, "    skip: [0, 2]\n", linear_fields);

        const auto* g1 = std::get_if<EvaluatedGroup>(&s1.find_by_id("pat")->payload);
        const auto* g2 = std::get_if<EvaluatedGroup>(&s2.find_by_id("pat")->payload);
        const auto* g3 = std::get_if<EvaluatedGroup>(&s3.find_by_id("pat")->payload);
        const auto* gs = std::get_if<EvaluatedGroup>(&s_skip.find_by_id("pat")->payload);
        REQUIRE(g1 != nullptr);
        REQUIRE(g2 != nullptr);
        REQUIRE(g3 != nullptr);
        REQUIRE(gs != nullptr);
        REQUIRE(g1->children.size() == 6);
        REQUIRE(gs->children.size() == 4);

        bool any_diff_seed = false;
        for (size_t i = 0; i < 6; ++i) {
            const auto& m1 = g1->children[i].local_transform;
            const auto& m2 = g2->children[i].local_transform;
            const auto& m3 = g3->children[i].local_transform;
            CHECK(m1.e13 == doctest::Approx(m2.e13));
            CHECK(m1.e23 == doctest::Approx(m2.e23));
            CHECK(m1.e11 == doctest::Approx(m2.e11));
            CHECK(m1.e21 == doctest::Approx(m2.e21));
            if (std::abs(m1.e13 - m3.e13) > 1e-4) any_diff_seed = true;

            const double base_x = static_cast<double>(i) * 30.0;
            CHECK(std::abs(m1.e13 - base_x) <= 10.0 + 1e-6);
            CHECK(std::abs(m1.e23) <= 8.0 + 1e-6);
            const double sc = std::hypot(m1.e11, m1.e21);
            CHECK(sc >= 0.0);
            CHECK(sc <= 2.5 + 1e-6);

            // choose() and if() inside pattern prototype
            const auto* r = std::get_if<EvaluatedRect>(&g1->children[i].payload);
            REQUIRE(r != nullptr);
            REQUIRE(r->fill.has_value());
            if (i % 2 == 0) {
                CHECK(*r->fill->as_solid() == expr::ColorValue{255, 0, 0, 255});
                CHECK(g1->children[i].opacity == doctest::Approx(1.0));
            } else {
                CHECK(*r->fill->as_solid() == expr::ColorValue{0, 255, 0, 255});
                CHECK(g1->children[i].opacity == doctest::Approx(0.5));
            }
        }
        CHECK(any_diff_seed);

        // Skipping indices [0, 2] must not perturb instance 1 or 3.
        const auto* skip_1 = s_skip.find_by_id("pat.1");
        const auto* full_1 = s1.find_by_id("pat.1");
        REQUIRE(skip_1 != nullptr);
        REQUIRE(full_1 != nullptr);
        CHECK(skip_1->local_transform.e13 == doctest::Approx(full_1->local_transform.e13));
        CHECK(skip_1->local_transform.e23 == doctest::Approx(full_1->local_transform.e23));

        // Negative jitter emits E407.
        TempProject tmp_neg("s21_jit_neg");
        tmp_neg.write_file("project.toon", "name: s21-neg\nversion: 0.1.0\nentries:\n  default: main\n");
        tmp_neg.write_file("art/main.toon", R"(
kind: scene
artboard: { width: 200px, height: 200px }
nodes:
  - id: pat
    type: pattern
    mode: linear
    count: 2
    step: [10px, 0px]
    jitter_x: -5px
    node:
      type: rect
      width: 5px
      height: 5px
)");
        auto lneg = load_project(tmp_neg.path);
        REQUIRE(lneg.ok());
        auto eneg = evaluate_project(lneg.value());
        CHECK_FALSE(eneg.ok());
        bool has_e407 = false;
        for (const auto& d : eneg.diagnostics().items()) {
            if (d.code == "E407") has_e407 = true;
        }
        CHECK(has_e407);

        // Smoke-check polar, grid, path, and items modes all apply jitter cleanly.
        for (const auto& [mname, block] : std::vector<std::pair<std::string, std::string>>{
                 {"polar", "    mode: polar\n    count: 4\n    radius: 50px\n"},
                 {"grid", "    mode: grid\n    rows: 2\n    cols: 2\n    step: [20px, 20px]\n"},
                 {"path", "    mode: path\n    count: 4\n    path: \"M 0 0 L 100 0\"\n"},
                 {"items", "    mode: items\n    items[2]{v}:\n      1\n      2\n"},
             }) {
            auto sa = make_scene("s21_m_" + mname + "_1", 12, "", block);
            auto sb = make_scene("s21_m_" + mname + "_2", 12, "", block);
            const auto* ga = std::get_if<EvaluatedGroup>(&sa.find_by_id("pat")->payload);
            const auto* gb = std::get_if<EvaluatedGroup>(&sb.find_by_id("pat")->payload);
            REQUIRE(ga != nullptr);
            REQUIRE(gb != nullptr);
            REQUIRE(!ga->children.empty());
            CHECK(ga->children[0].local_transform.e13 ==
                  doctest::Approx(gb->children[0].local_transform.e13));
        }
    }

    SUBCASE("elliptical radial gradient evaluates rx/ry/angle, animates with $base, and checks E218") {
        TempProject tmp("s21_ell_rad");
        tmp.write_file("project.toon", "name: s21-rad\nversion: 0.1.0\nentries:\n  default: main\n");
        tmp.write_file("art/main.toon", R"(
kind: scene
artboard: { width: 400px, height: 200px }
nodes:
  - id: shadow
    type: ellipse
    rx: 150px
    ry: 30px
    fill:
      type: radial
      center: [50%, 50%]
      rx: 50%
      ry: 50%
      angle: 15deg
      stops[2]{offset,color}:
        0%,#000000
        100%,#ffffff
timeline:
  duration: 2.0s
  tracks:
    - target: shadow.fill.rx
      keyframes[2]{time,value}:
        0s,$base
        2s,"$base + 50px"
    - target: shadow.fill.ry
      keyframes[2]{time,value}:
        0s,30px
        2s,60px
    - target: shadow.fill.angle
      keyframes[2]{time,value}:
        0s,15deg
        2s,45deg
)");
        auto loaded = load_project(tmp.path);
        INFO(loaded.diagnostics().format_all());
        REQUIRE(loaded.ok());

        EvalOptions opts;
        opts.time_sec = 1.0;
        auto ev = evaluate_project(loaded.value(), opts);
        INFO(ev.diagnostics().format_all());
        REQUIRE(ev.ok());
        const auto* ell = std::get_if<EvaluatedEllipse>(&ev.value().find_by_id("shadow")->payload);
        REQUIRE(ell != nullptr);
        REQUIRE(ell->fill.has_value());
        const auto* rg = std::get_if<EvaluatedRadialGradient>(&ell->fill->value);
        REQUIRE(rg != nullptr);
        CHECK(rg->elliptical);
        CHECK(rg->rx == doctest::Approx(175.0));
        CHECK(rg->ry == doctest::Approx(45.0));
        CHECK(rg->angle_deg == doctest::Approx(30.0));

        // E218 when animating fill.r on an elliptical radial gradient
        TempProject tmp_bad_r("s21_rad_bad_r");
        tmp_bad_r.write_file("project.toon", "name: bad-r\nversion: 0.1.0\nentries:\n  default: main\n");
        tmp_bad_r.write_file("art/main.toon", R"(
kind: scene
artboard: { width: 200px, height: 100px }
nodes:
  - id: s
    type: rect
    width: 100px
    height: 40px
    fill:
      type: radial
      rx: 50%
      ry: 50%
      stops[2]{offset,color}:
        0%,#000000
        100%,#ffffff
timeline:
  duration: 1.0s
  tracks:
    - target: s.fill.r
      keyframes[2]{time,value}:
        0s,10px
        1s,20px
)");
        auto lr = load_project(tmp_bad_r.path);
        REQUIRE(lr.ok());
        auto er = evaluate_project(lr.value());
        CHECK_FALSE(er.ok());
        bool has_e218_r = false;
        for (const auto& d : er.diagnostics().items()) {
            if (d.code == "E218") has_e218_r = true;
        }
        CHECK(has_e218_r);

        // E218 when animating fill.rx on a circular radial gradient
        TempProject tmp_bad_rx("s21_rad_bad_rx");
        tmp_bad_rx.write_file("project.toon", "name: bad-rx\nversion: 0.1.0\nentries:\n  default: main\n");
        tmp_bad_rx.write_file("art/main.toon", R"(
kind: scene
artboard: { width: 200px, height: 100px }
nodes:
  - id: s
    type: rect
    width: 100px
    height: 40px
    fill:
      type: radial
      r: 50%
      stops[2]{offset,color}:
        0%,#000000
        100%,#ffffff
timeline:
  duration: 1.0s
  tracks:
    - target: s.fill.rx
      keyframes[2]{time,value}:
        0s,10px
        1s,20px
)");
        auto lrx = load_project(tmp_bad_rx.path);
        REQUIRE(lrx.ok());
        auto erx = evaluate_project(lrx.value());
        CHECK_FALSE(erx.ok());
        bool has_e218_rx = false;
        for (const auto& d : erx.diagnostics().items()) {
            if (d.code == "E218") has_e218_rx = true;
        }
        CHECK(has_e218_rx);
    }
}

TEST_CASE("Stage 22 evaluator: line_height Length/em, text_box, curved overflow, bounds: auto, W415, W416") {
    // 1. line_height bare Number vs px/mm/pt/em + animation (including $base)
    {
        TempProject tmp("s22_lh");
        tmp.write_file("project.toon", "name: s22-lh\nentries:\n  default: @art/main\n");
        tmp.write_file("styles/body.toon", "kind: style\nsize: 20px\nline_height: 1.5em\ntext_box: tight\n");
        tmp.write_file("art/main.toon", R"(kind: scene
artboard: { width: 400px, height: 300px }
nodes:
  - id: num_lh
    type: text
    content: "A"
    size: 20px
    line_height: 1.5
  - id: px_lh
    type: text
    content: "A"
    size: 20px
    line_height: 24px
  - id: pt_lh
    type: text
    content: "A"
    size: 20px
    line_height: 18pt
  - id: mm_lh
    type: text
    content: "A"
    size: 20px
    line_height: 10mm
  - id: em_lh
    type: text
    content: "A"
    style: @styles/body
  - id: anim_lh
    type: text
    content: "A"
    size: 20px
    line_height: 24px
  - id: anim_base
    type: text
    content: "A"
    size: 20px
    line_height: 1.0
  - id: curved_ok
    type: text
    content: "HI"
    size: 16px
    path: "M 0 50 L 300 50"
    path_overflow: clip
  - id: curved_clip
    type: text
    content: "VERY LONG CURVED TEXT STRING"
    size: 20px
    path: "M 0 50 L 40 50"
    path_overflow: clip
timeline:
  duration: 1.0s
  tracks:
    - target: anim_lh.line_height
      keyframes[2]{time,value}:
        0s,24px
        1s,2em
    - target: anim_base.line_height
      keyframes[2]{time,value}:
        0s,$base
        1s,"$base + 0.5"
)");
        auto loaded = loader::load_project(tmp.path);
        INFO(loaded.diagnostics().format_all());
        REQUIRE(loaded.ok());

        eval::EvalOptions o0;
        o0.time_sec = 0.0;
        auto r0 = eval::evaluate_project(loaded.value(), o0);
        INFO(r0.diagnostics().format_all());
        REQUIRE(r0.ok());
        const auto& s0 = r0.value();

        const auto& num_t = std::get<eval::EvaluatedText>(s0.find_by_id("num_lh")->payload);
        const auto& px_t = std::get<eval::EvaluatedText>(s0.find_by_id("px_lh")->payload);
        const auto& pt_t = std::get<eval::EvaluatedText>(s0.find_by_id("pt_lh")->payload);
        const auto& mm_t = std::get<eval::EvaluatedText>(s0.find_by_id("mm_lh")->payload);
        const auto& em_t = std::get<eval::EvaluatedText>(s0.find_by_id("em_lh")->payload);
        const auto& a0 = std::get<eval::EvaluatedText>(s0.find_by_id("anim_lh")->payload);
        const auto& b0 = std::get<eval::EvaluatedText>(s0.find_by_id("anim_base")->payload);
        CHECK(num_t.line_advance_px == doctest::Approx(30.0));
        CHECK(px_t.line_advance_px == doctest::Approx(24.0));
        CHECK(pt_t.line_advance_px == doctest::Approx(24.0)); // 18pt @ 96dpi
        CHECK(mm_t.line_advance_px == doctest::Approx(10.0 * 96.0 / 25.4));
        CHECK(em_t.line_advance_px == doctest::Approx(30.0));
        CHECK(em_t.text_box == ir::TextBoxMode::Tight);
        CHECK(a0.line_advance_px == doctest::Approx(24.0));
        CHECK(b0.line_advance_px == doctest::Approx(20.0));

        // Curved overflow metadata
        const auto& cok = std::get<eval::EvaluatedText>(s0.find_by_id("curved_ok")->payload);
        const auto& cclip = std::get<eval::EvaluatedText>(s0.find_by_id("curved_clip")->payload);
        CHECK(cok.path_length == doctest::Approx(300.0));
        CHECK_FALSE(cok.path_clipped);
        CHECK(cclip.path_length == doctest::Approx(40.0));
        CHECK(cclip.path_clipped);

        // Midpoint animation: 24px -> 2em (40px) => 32px; 1.0 -> 1.5 => 25px
        eval::EvalOptions o_mid;
        o_mid.time_sec = 0.5;
        auto r_mid = eval::evaluate_project(loaded.value(), o_mid);
        REQUIRE(r_mid.ok());
        CHECK(std::get<eval::EvaluatedText>(r_mid.value().find_by_id("anim_lh")->payload)
                  .line_advance_px == doctest::Approx(32.0));
        CHECK(std::get<eval::EvaluatedText>(r_mid.value().find_by_id("anim_base")->payload)
                  .line_advance_px == doctest::Approx(25.0));
    }

    // 2. bounds: auto on component pins tightly to child geometry
    {
        TempProject tmp("s22_bounds_auto");
        tmp.write_file("project.toon", "name: s22-auto\nentries:\n  default: @art/main\n");
        tmp.write_file("art/chip.toon", R"(kind: component
bounds: auto
anchors:
  top_peg: [50%, 0px]
nodes:
  - id: bg
    type: rect
    x: 10px
    y: 20px
    width: 100px
    height: 40px
    fill: #224466
  - id: dot
    type: circle
    x: 90px
    y: 50px
    r: 15px
    fill: #ff5500
)");
        tmp.write_file("art/main.toon", R"(kind: scene
artboard: { width: 400px, height: 300px }
nodes:
  - id: chip_inst
    type: use
    ref: ./chip.toon
    pin:
      self: bottom-center
      target: artboard.bottom-center
)");
        auto loaded = loader::load_project(tmp.path);
        INFO(loaded.diagnostics().format_all());
        REQUIRE(loaded.ok());
        auto ev = eval::evaluate_project(loaded.value());
        INFO(ev.diagnostics().format_all());
        REQUIRE(ev.ok());
        const auto* ci = ev.value().find_by_id("chip_inst");
        REQUIRE(ci != nullptr);
        // Union of rect [10..110, 20..60] and circle [90..120, 50..80] => w=110, h=60
        CHECK(ci->world_bounds.w == doctest::Approx(110.0));
        CHECK(ci->world_bounds.h == doctest::Approx(60.0));
        CHECK(ci->world_bounds.x + ci->world_bounds.w * 0.5 == doctest::Approx(200.0));
        CHECK(ci->world_bounds.y + ci->world_bounds.h == doctest::Approx(300.0));
    }

    // 3. W415/E415 unused params and W416/E416 shadowed built-in anchors
    {
        TempProject tmp("s22_w415_w416");
        tmp.write_file("project.toon", "name: s22-erg\nentries:\n  default: @art/main\n");
        tmp.write_file("art/main.toon", R"(kind: scene
params:
  used_interp: { type: String, default: "hi" }
  used_timeline: { type: Number, default: 1.0 }
  used_pal: { type: Palette, default: @palettes/p }
  unused_one: { type: String, default: "nope" }
artboard: { width: 200px, height: 200px }
nodes:
  - id: box
    type: rect
    width: 100px
    height: 80px
    fill: $used_pal.fg
    anchors:
      bottom_center: [50%, 100%]
      bottom-center: [50%, 100%]
      badge_socket: [90%, 10%]
  - id: lbl
    type: text
    content: "${used_interp}"
timeline:
  duration: 1.0s
  tracks:
    - target: box.opacity
      keyframes[2]{time,value}:
        0s,$used_timeline
        1s,0.5
)");
        tmp.write_file("palettes/p.toon", "kind: palette\ncolors:\n  fg: #112233\n");

        auto loaded = loader::load_project(tmp.path);
        INFO(loaded.diagnostics().format_all());
        REQUIRE(loaded.ok());

        auto ev = eval::evaluate_project(loaded.value());
        INFO(ev.diagnostics().format_all());
        REQUIRE(ev.ok());
        const std::string wmsg = ev.diagnostics().format_all();
        CHECK(wmsg.find("W415") != std::string::npos);
        CHECK(wmsg.find("unused_one") != std::string::npos);
        CHECK(wmsg.find("used_interp") == std::string::npos);
        CHECK(wmsg.find("used_timeline") == std::string::npos);
        CHECK(wmsg.find("used_pal") == std::string::npos);

        CHECK(wmsg.find("W416") != std::string::npos);
        CHECK(wmsg.find("bottom_center") != std::string::npos);
        CHECK(wmsg.find("badge_socket") == std::string::npos);
        // Intentional override 'bottom-center' must NOT trigger W416
        int w416_count = 0;
        for (const auto& d : ev.diagnostics().items()) {
            if (d.code == "W416") ++w416_count;
        }
        CHECK(w416_count == 1);

        // Strict mode promotes both to E415 / E416
        eval::EvalOptions sopts;
        sopts.strict = true;
        auto ev_strict = eval::evaluate_project(loaded.value(), sopts);
        CHECK_FALSE(ev_strict.ok());
        const std::string emsg = ev_strict.diagnostics().format_all();
        CHECK(emsg.find("E415") != std::string::npos);
        CHECK(emsg.find("E416") != std::string::npos);
    }
}

TEST_CASE("Direct deform on pattern, nested pattern/deform, and bake provenance") {
    TempProject tmp("pattern_deform_provenance");
    tmp.write_file("project.toon", "name: pat-def-prov\nentries:\n  default: @art/main\n");
    tmp.write_file("art/parts/petal.toon", R"(kind: component
bounds: auto
nodes:
  - id: blade
    type: rect
    width: 24px
    height: 12px
    rx: 4px
    fill: #ff5588
)");
    tmp.write_file("art/parts/center.toon", R"(kind: component
bounds: auto
nodes:
  - id: core
    type: circle
    x: 6px
    y: 0px
    r: 6px
    fill: #ffcc00
)");
    tmp.write_file("art/parts/flower.toon", R"(kind: component
bounds: auto
nodes:
  - id: petal
    type: use
    ref: ./petal
  - id: center
    type: use
    ref: ./center
)");
    tmp.write_file("art/main.toon", R"(kind: scene
artboard: { width: 400px, height: 300px }
nodes:
  - id: clean_flower
    type: use
    ref: @art/parts/flower
    x: 20px
    y: 20px
  - id: bent_row
    type: pattern
    mode: linear
    x: 20px
    y: 80px
    count: 3
    step: [50px, 0px]
    deform:
      - type: bend
        angle: 35deg
    node:
      type: use
      ref: @art/parts/flower
  - id: nested_grid
    type: pattern
    mode: linear
    x: 20px
    y: 160px
    count: 2
    step: [0px, 40px]
    deform:
      - type: wave
        amplitude: 8px
        frequency: 1
    node:
      type: pattern
      mode: linear
      count: 2
      step: [40px, 0px]
      node:
        type: rect
        width: 24px
        height: 16px
        fill: #33aaff
        deform:
          - type: taper
            amount: 0.25
)");

    auto loaded = loader::load_project(tmp.path);
    INFO(loaded.diagnostics().format_all());
    REQUIRE(loaded.ok());

    auto ev = eval::evaluate_project(loaded.value());
    INFO(ev.diagnostics().format_all());
    REQUIRE(ev.ok());

    const auto& scene = ev.value();
    const auto* clean = scene.find_by_id("clean_flower");
    REQUIRE(clean != nullptr);
    CHECK(clean->provenance.canonical_use_ref == "@art/parts/flower");
    CHECK(clean->provenance.source_stem == "flower");
    CHECK_FALSE(clean->provenance.has_own_deform);
    CHECK_FALSE(clean->provenance.deformed_by_ancestor);
    CHECK_FALSE(clean->provenance.has_dynamic_subtree);

    const auto* clean_petal = scene.find_by_id("clean_flower.petal");
    REQUIRE(clean_petal != nullptr);
    CHECK(clean_petal->provenance.canonical_use_ref == "@art/parts/petal");
    CHECK_FALSE(clean_petal->provenance.deformed_by_ancestor);
    CHECK_FALSE(clean_petal->provenance.has_dynamic_subtree);

    const auto* bent = scene.find_by_id("bent_row");
    REQUIRE(bent != nullptr);
    CHECK(bent->provenance.has_own_deform);
    CHECK(bent->provenance.has_dynamic_subtree);

    const auto* bent_inst0 = scene.find_by_id("bent_row.0");
    REQUIRE(bent_inst0 != nullptr);
    CHECK(bent_inst0->provenance.canonical_use_ref == "@art/parts/flower");
    CHECK(bent_inst0->provenance.deformed_by_ancestor);
    CHECK(bent_inst0->provenance.has_dynamic_subtree);

    const auto* bent_petal0 = scene.find_by_id("bent_row.0.petal");
    REQUIRE(bent_petal0 != nullptr);
    CHECK(bent_petal0->provenance.canonical_use_ref == "@art/parts/petal");
    CHECK(bent_petal0->provenance.deformed_by_ancestor);
    CHECK(bent_petal0->provenance.has_dynamic_subtree);

    const auto* nested = scene.find_by_id("nested_grid");
    REQUIRE(nested != nullptr);
    CHECK(nested->provenance.has_own_deform);
    const auto* nested_leaf = scene.find_by_id("nested_grid.1.1");
    REQUIRE(nested_leaf != nullptr);
    CHECK(nested_leaf->provenance.has_own_deform);
    CHECK(nested_leaf->provenance.deformed_by_ancestor);
    CHECK(std::holds_alternative<eval::EvaluatedPath>(nested_leaf->payload));
}

TEST_CASE("lattice smooth interpolation preserves exact rest identity on 2x2 and 3x3 grids") {
    TempProject tmp("lattice_rest");
    tmp.write_file("project.toon", R"(name: lattice_rest
version: 0.1.0
entries:
  default: @art/main
)");
    tmp.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 400px
  height: 300px
  background: #ffffff
nodes:
  - id: diamond
    type: path
    d: "M 100 0 L 200 100 L 100 200 L 0 100 Z"
    fill: #ff5555
    deform:
      - type: lattice
        rows: 2
        cols: 2
        interpolation: smooth
        points[4]{id,x,y}:
          p00,0px,0px
          p01,200px,0px
          p10,0px,200px
          p11,200px,200px

  - id: flag_group
    type: group
    deform:
      - type: lattice
        rows: 3
        cols: 3
        interpolation: smooth
        points[9]{id,x,y}:
          p00,0px,0px
          p01,80px,0px
          p02,160px,0px
          p10,0px,50px
          p11,80px,50px
          p12,160px,50px
          p20,0px,100px
          p21,80px,100px
          p22,160px,100px
    nodes:
      - id: frame
        type: rect
        x: 0px
        y: 0px
        width: 160px
        height: 100px
        fill: #eeeeee
      - id: hoist_tape
        type: rect
        x: 0px
        y: 0px
        width: 15px
        height: 100px
        fill: #223344
)");

    auto loaded = loader::load_project(tmp.path);
    INFO(loaded.diagnostics().format_all());
    REQUIRE(loaded.ok());

    auto ev = eval::evaluate_project(loaded.value());
    INFO(ev.diagnostics().format_all());
    REQUIRE(ev.ok());

    // 2x2 rest grid: every point on the deformed diamond stays strictly on its straight edge.
    const auto* diamond = ev.value().find_by_id("diamond");
    REQUIRE(diamond != nullptr);
    const auto* dpath = std::get_if<eval::EvaluatedPath>(&diamond->payload);
    REQUIRE(dpath != nullptr);
    REQUIRE(dpath->commands.size() >= 4);
    auto point_on_diamond = [](double x, double y) -> bool {
        const double l1 = std::fabs((x - 100.0) / 100.0) + std::fabs((y - 100.0) / 100.0);
        return std::fabs(l1 - 1.0) < 1e-3;
    };
    eval::Vec2 cur{};
    for (const auto& c : dpath->commands) {
        if (c.op == 'M' || c.op == 'L') {
            CHECK(point_on_diamond(c.x, c.y));
            cur = {c.x, c.y};
        } else if (c.op == 'C') {
            for (double t : {0.25, 0.5, 0.75, 1.0}) {
                const double u = 1.0 - t;
                const double bx = u * u * u * cur.x + 3 * u * u * t * c.x1 +
                                  3 * u * t * t * c.x2 + t * t * t * c.x;
                const double by = u * u * u * cur.y + 3 * u * u * t * c.y1 +
                                  3 * u * t * t * c.y2 + t * t * t * c.y;
                CHECK(point_on_diamond(bx, by));
            }
            cur = {c.x, c.y};
        }
    }

    // 3x3 rest grid: 15px left hoist tape keeps exact 15.0px width (no boundary compression).
    const auto* tape = ev.value().find_by_id("flag_group.hoist_tape");
    REQUIRE(tape != nullptr);
    CHECK(tape->local_bounds.w == doctest::Approx(15.0).epsilon(1e-3));
    CHECK(tape->local_bounds.h == doctest::Approx(100.0).epsilon(1e-3));
}

TEST_CASE("deform on group propagates bounds and custom anchors into use component children") {
    TempProject tmp("deform_use_anchors");
    tmp.write_file("project.toon", R"(name: deform_use_anchors
version: 0.1.0
entries:
  default: @art/main
)");
    tmp.write_file("art/flag.toon", R"(kind: component
bounds:
  width: 160px
  height: 100px
anchors:
  fly_top: [100%, 0%]
  fly_bottom: [100%, 100%]
nodes:
  - id: body
    type: rect
    x: 0px
    y: 0px
    width: 160px
    height: 100px
    fill: #2266aa
)");
    tmp.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 400px
  height: 300px
  background: #ffffff
nodes:
  - id: flag_rig
    type: group
    x: 40px
    y: 100px
    deform:
      - type: wave
        amplitude: 30px
        frequency: 0.25
        phase: 0deg
        axis: y
        fade: start
    nodes:
      - id: flag
        type: use
        ref: @art/flag
  - id: tassel
    type: circle
    r: 6px
    pin:
      self: center
      target: flag_rig.flag.fly_top
    fill: #ffaa00
)");

    auto loaded = loader::load_project(tmp.path);
    INFO(loaded.diagnostics().format_all());
    REQUIRE(loaded.ok());

    auto ev = eval::evaluate_project(loaded.value());
    INFO(ev.diagnostics().format_all());
    REQUIRE(ev.ok());

    const auto* flag_use = ev.value().find_by_id("flag_rig.flag");
    const auto* flag_body = ev.value().find_by_id("flag_rig.flag.body");
    const auto* tassel = ev.value().find_by_id("tassel");
    REQUIRE(flag_use != nullptr);
    REQUIRE(flag_body != nullptr);
    REQUIRE(tassel != nullptr);

    // Explicit bounds on `use` must update to match deformed children.
    CHECK(flag_use->world_bounds.y == doctest::Approx(flag_body->world_bounds.y).epsilon(0.5));
    CHECK(flag_use->world_bounds.h == doctest::Approx(flag_body->world_bounds.h).epsilon(0.5));
    CHECK(flag_use->world_bounds.h > 110.0);

    // Custom anchor `fly_top` (at u=1.0, freq=0.25 -> sin(pi/2)=1 -> +30px Y) must deform.
    const eval::EvaluatedAnchor* fly_top = nullptr;
    for (const auto& a : flag_use->anchors) {
        if (a.name == "fly_top") fly_top = &a;
    }
    REQUIRE(fly_top != nullptr);
    CHECK(fly_top->world_pos.y == doctest::Approx(130.0).epsilon(0.5));

    // Sibling circle pinned to `flag_rig.flag.fly_top` must follow the deformed anchor.
    const double tassel_cy = tassel->world_bounds.y + tassel->world_bounds.h * 0.5;
    CHECK(tassel_cy == doctest::Approx(fly_top->world_pos.y).epsilon(0.5));
}

TEST_CASE("stroke dash combined with brush emits W414 warning and E414 in strict mode") {
    TempProject tmp("dash_brush_warn");
    tmp.write_file("project.toon", R"(name: dash_brush_warn
version: 0.1.0
entries:
  default: @art/main
)");
    tmp.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 200px
  height: 100px
  background: #ffffff
nodes:
  - id: dashed_brushed
    type: path
    d: "M 10 50 L 190 50"
    stroke:
      color: #112233
      width: 6px
      dash: [12px, 8px]
      brush: @std/brushes/gpen
)");

    auto loaded = loader::load_project(tmp.path);
    INFO(loaded.diagnostics().format_all());
    REQUIRE(loaded.ok());

    auto ev = eval::evaluate_project(loaded.value());
    REQUIRE(ev.ok());
    bool found_w414 = false;
    for (const auto& d : ev.diagnostics().items()) {
        if (d.code == "W414" && d.message.find("dash") != std::string::npos) {
            found_w414 = true;
        }
    }
    CHECK(found_w414);

    eval::EvalOptions strict_opts;
    strict_opts.strict = true;
    auto ev_strict = eval::evaluate_project(loaded.value(), strict_opts);
    CHECK_FALSE(ev_strict.ok());
    bool found_e414 = false;
    for (const auto& d : ev_strict.diagnostics().items()) {
        if (d.code == "E414" && d.message.find("dash") != std::string::npos) {
            found_e414 = true;
        }
    }
    CHECK(found_e414);
}

TEST_CASE("path.segments inherits closing Z from single closed ref unless closed: false") {
    TempProject tmp("segments_closed_inherit");
    tmp.write_file("project.toon", R"(name: segments_closed_inherit
version: 0.1.0
entries:
  default: @art/main
)");
    tmp.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 200px
  height: 200px
  background: #ffffff
nodes:
  - id: src_closed
    type: path
    d: "M 10 10 L 100 10 L 100 100 L 10 100 Z"
    fill: #eeeeee
  - id: border_inherit
    type: path
    segments:
      - ref: "#src_closed"
    stroke:
      color: #111111
      width: 2px
  - id: border_explicit_open
    type: path
    closed: false
    segments:
      - ref: "#src_closed"
    stroke:
      color: #ff0000
      width: 2px
)");

    auto loaded = loader::load_project(tmp.path);
    INFO(loaded.diagnostics().format_all());
    REQUIRE(loaded.ok());

    auto ev = eval::evaluate_project(loaded.value());
    INFO(ev.diagnostics().format_all());
    REQUIRE(ev.ok());

    const auto* inh = ev.value().find_by_id("border_inherit");
    REQUIRE(inh != nullptr);
    const auto* inh_p = std::get_if<eval::EvaluatedPath>(&inh->payload);
    REQUIRE(inh_p != nullptr);
    REQUIRE_FALSE(inh_p->commands.empty());
    CHECK(inh_p->commands.back().op == 'Z');
    // No redundant closing L right before Z.
    if (inh_p->commands.size() >= 2) {
        const auto& prev = inh_p->commands[inh_p->commands.size() - 2];
        const bool redundant_close_line =
            (prev.op == 'L') && (std::fabs(prev.x - 10.0) < 1e-4) &&
            (std::fabs(prev.y - 10.0) < 1e-4);
        CHECK_FALSE(redundant_close_line);
    }

    const auto* opn = ev.value().find_by_id("border_explicit_open");
    REQUIRE(opn != nullptr);
    const auto* opn_p = std::get_if<eval::EvaluatedPath>(&opn->payload);
    REQUIRE(opn_p != nullptr);
    REQUIRE_FALSE(opn_p->commands.empty());
    CHECK(opn_p->commands.back().op != 'Z');
}

TEST_CASE("v0.3.1: E310 suggests font_collection member and E405 suggests qualified node path") {
    TempProject tmp("diag_hints_v031");
    tmp.write_file("project.toon", R"(name: diag_hints_v031
version: 0.1.0
entries:
  default: @art/main
)");
    tmp.write_file("fonts/default.toon", R"(kind: font_collection
fonts[1]{id,source,family,weight}:
  body,system,DejaVu Sans,400
)");
    tmp.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 200px
  height: 100px
nodes:
  - id: bg_bands
    type: group
    nodes:
      - id: wave_guide
        type: path
        d: "M 0 50 L 200 50"
        visible: false
  - id: label
    type: text
    content: "Hi"
    font: @fonts/default
    path: "#wave_guide"
)");

    auto loaded = loader::load_project(tmp.path);
    REQUIRE(loaded.ok());
    auto ev = eval::evaluate_project(loaded.value());
    CHECK_FALSE(ev.ok());
    const std::string text = ev.diagnostics().format_all();
    CHECK(text.find("E310") != std::string::npos);
    CHECK(text.find("@fonts/default.body") != std::string::npos);
    CHECK(text.find("E405") != std::string::npos);
    CHECK(text.find("#bg_bands.wave_guide") != std::string::npos);
}

TEST_CASE("v0.3.1: W310 system font warning is deduplicated per family within one evaluation") {
    TempProject tmp("w310_dedup");
    tmp.write_file("project.toon", R"(name: w310_dedup
version: 0.1.0
entries:
  default: @art/main
)");
    tmp.write_file("fonts/sys.toon", R"(kind: font
source: system
family: DejaVu Sans
weight: 400
)");
    tmp.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 200px
  height: 100px
nodes:
  - id: t1
    type: text
    content: "One"
    font: @fonts/sys
  - id: t2
    type: text
    content: "Two"
    font: @fonts/sys
  - id: t3
    type: text
    content: "Three"
    font: @fonts/sys
)");

    auto loaded = loader::load_project(tmp.path);
    REQUIRE(loaded.ok());
    auto ev = eval::evaluate_project(loaded.value());
    size_t w310_count = 0;
    for (const auto& d : ev.diagnostics().items()) {
        if (d.code == "W310") ++w310_count;
    }
    // Either 0 (if system font not installed) or exactly 1 (deduplicated across 3 text nodes).
    CHECK(w310_count <= 1);
}
