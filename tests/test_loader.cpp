#include "loader/project_loader.h"

#include <doctest.h>
#include <filesystem>
#include <fstream>

using namespace codlustrator;

namespace {

std::filesystem::path fixtures_dir() {
    return std::filesystem::path(CODLUSTRATOR_FIXTURES_DIR);
}

struct TempDir {
    std::filesystem::path path;

    explicit TempDir(const std::string& name) {
        path = std::filesystem::temp_directory_path() / ("codlustrator_test_" + name);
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

TEST_CASE("ProjectLoader enforces strict E220 schema validation with actionable hints") {
    TempDir tmp("strict_e220");
    tmp.write_file("project.toon", "name: strict-demo\nunknown_root: 123\n");
    tmp.write_file("styles/bad_style.toon", R"(kind: style
styles[1]{id,opacity}:
  a,0.5
)");
    tmp.write_file("art/comp.toon", R"(kind: component
width: 100px
height: 100px
nodes:
  - id: g
    type: group
    children:
      - id: c
        type: circle
        r: 10px
)");
    tmp.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 200px
  height: 200px
nodes:
  - id: dot
    type: circle
    cx: 50px
    cy: 50px
    r: 10px
  - id: lbl
    type: text
    content: "Hi"
    align: center
)");

    auto res = loader::load_project(tmp.path);
    CHECK_FALSE(res.ok());
    const std::string formatted = res.diagnostics().format_all();
    CHECK(formatted.find("E220") != std::string::npos);
    CHECK(formatted.find("unknown_root") != std::string::npos);
    CHECK(formatted.find("did you mean 'kind: style_collection'?") != std::string::npos);
    CHECK(formatted.find("use 'bounds: { width: ..., height: ... }'") != std::string::npos);
    CHECK(formatted.find("did you mean 'nodes'?") != std::string::npos);
    CHECK(formatted.find("use 'x' or 'pin'") != std::string::npos);
    CHECK(formatted.find("unknown property 'align' on text node") != std::string::npos);
}

TEST_CASE("ProjectLoader supports tabular dotted stroke.* columns in style_collection") {
    TempDir tmp("tabular_stroke_style");
    tmp.write_file("project.toon", "name: style-tbl\n");
    tmp.write_file("styles/cat.toon", R"(kind: style_collection
styles[2]{id,stroke.width,stroke.color,stroke.cap,opacity}:
  whisker,1.5px,#334455,round,0.7
  outline,2px,#112233,butt,1.0
)");

    auto res = loader::load_project(tmp.path);
    INFO(res.diagnostics().format_all());
    REQUIRE(res.ok());

    const auto* w = res.value().find_style("cat.whisker");
    REQUIRE(w != nullptr);
    REQUIRE(w->stroke.has_value());
    REQUIRE(w->stroke->width.has_value());
    REQUIRE(w->stroke->color.has_value());
    CHECK(w->stroke->cap == "round");
    REQUIRE(w->opacity.has_value());

    // Mixing nested stroke: and flat stroke.* must fail with E203.
    TempDir bad("mixed_stroke_style");
    bad.write_file("project.toon", "name: bad-style\n");
    bad.write_file("styles/bad.toon", R"(kind: style
stroke: { color: #111111, width: 1px }
stroke.width: 2px
)");
    auto bad_res = loader::load_project(bad.path);
    CHECK_FALSE(bad_res.ok());
    CHECK(bad_res.diagnostics().format_all().find("E203") != std::string::npos);
}

TEST_CASE("ProjectLoader parses linear, radial, conic, freeform, and mesh gradients and rejects invalid E221 schemas") {
    TempDir tmp("valid_gradients");
    tmp.write_file("project.toon", "name: grad-demo\n");
    tmp.write_file("styles/grad_style.toon", R"(kind: style
fill:
  type: linear
  angle: 135deg
  spread: reflect
  stops[3]{offset,color}:
    0%,#ff0000
    50%,#00ff00
    100%,#0000ff
)");
    tmp.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 400px
  height: 300px
  background:
    type: linear
    from: [0%, 0%]
    to: [100%, 100%]
    stops[2]{offset,color}:
      0%,#101426
      100%,#1d2440
nodes:
  - id: r_rad
    type: rect
    width: 100px
    height: 100px
    fill:
      type: radial
      center: [50%, 50%]
      r: 60%
      focal: [35%, 35%]
      fr: 5px
      spread: pad
      stops[2]{offset,color}:
        0%,#ffffff
        100%,#000000
    stroke:
      width: 3px
      color:
        type: conic
        center: [50%, 50%]
        angle: 45deg
        stops[2]{offset,color}:
          0%,#ff0088
          100%,#00ddff
  - id: r_ff
    type: circle
    r: 50px
    fill:
      type: freeform
      power: 2.5
      background: #101010
      points[3]{x,y,color,weight,radius}:
        20%,20%,#ff0000,1.0,40px
        80%,30%,#00ff00,1.2,40px
        50%,85%,#0000ff,0.9,40px
  - id: r_mesh
    type: rect
    width: 120px
    height: 120px
    fill:
      type: mesh
      rows: 2
      cols: 2
      interpolation: smooth
      points[4]{x,y,color}:
        0%,0%,#ff0000
        100%,0%,#00ff00
        0%,100%,#0000ff
        100%,100%,#ffff00
)");

    auto res = loader::load_project(tmp.path);
    INFO(res.diagnostics().format_all());
    REQUIRE(res.ok());

    const auto* st = res.value().find_style("grad_style");
    REQUIRE(st != nullptr);
    REQUIRE(st->fill.has_value());
    REQUIRE(std::holds_alternative<ir::LinearGradientIR>(st->fill->value));

    const auto* g = res.value().find_graphic("main");
    REQUIRE(g != nullptr);
    REQUIRE(g->artboard.has_value());
    REQUIRE(g->artboard->background.has_value());
    CHECK(std::holds_alternative<ir::LinearGradientIR>(g->artboard->background->value));
    REQUIRE(g->nodes.size() == 3);
    CHECK(std::holds_alternative<ir::RadialGradientIR>(
        std::get<ir::RectIR>(g->nodes[0].payload).fill->value));
    CHECK(std::holds_alternative<ir::ConicGradientIR>(
        std::get<ir::RectIR>(g->nodes[0].payload).stroke->color->value));
    CHECK(std::holds_alternative<ir::FreeformGradientIR>(
        std::get<ir::CircleIR>(g->nodes[1].payload).fill->value));
    CHECK(std::holds_alternative<ir::MeshGradientIR>(
        std::get<ir::RectIR>(g->nodes[2].payload).fill->value));

    // Invalid gradient schemas must emit E221 / E220.
    TempDir bad("invalid_gradients");
    bad.write_file("project.toon", "name: bad-grad\n");
    bad.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 100px
  height: 100px
nodes:
  - id: n1
    type: rect
    width: 50px
    height: 50px
    fill:
      type: linear
      angle: 45deg
      from: [0%, 0%]
      to: [100%, 100%]
      stops[1]{offset,color}:
        0%,#ff0000
  - id: n2
    type: rect
    width: 50px
    height: 50px
    fill:
      type: mesh
      rows: 2
      cols: 2
      points[3]{x,y,color}:
        0%,0%,#ff0000
        100%,0%,#00ff00
        0%,100%,#0000ff
    stroke:
      width: 2px
      color:
        type: freeform
        points[2]{x,y,color}:
          0%,0%,#ff0000
          100%,100%,#0000ff
)");
    auto bad_res = loader::load_project(bad.path);
    CHECK_FALSE(bad_res.ok());
    const std::string msg = bad_res.diagnostics().format_all();
    CHECK(msg.find("E221") != std::string::npos);
    CHECK(msg.find("cannot specify both 'angle' and 'from'/'to'") != std::string::npos);
    CHECK(msg.find("at least 2 stops") != std::string::npos);
    CHECK(msg.find("rows * cols (4)") != std::string::npos);
    CHECK(msg.find("freeform gradient is not supported on 'stroke.color'") != std::string::npos);
}

TEST_CASE("ProjectLoader parses Stage 11 image fills, clipping, masking, dashed strokes, blend, and effects") {
    TempDir tmp("stage11_loader");
    tmp.write_file("project.toon", R"(name: s11
paths:
  assets: media
)");
    tmp.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 400px
  height: 400px
nodes:
  - id: hero
    type: image
    src: @assets/photo.jpg
    width: 300px
    fit: cover
    align: [50%, 25%]
    filter: nearest
  - id: avatar
    type: circle
    r: 60px
    blend: screen
    fill:
      type: image
      src: @assets/face.png
      fit: cover
      align: top-center
      offset: [4px, -2px]
      scale: 1.2
      rotate: 5deg
      filter: bilinear
    stroke:
      color: #ffffff
      width: 3px
      dash: [8px, 4px]
      dash_offset: 2px
    effects:
      - type: inner_glow
        color: #38e8ff
        blur: 10px
        opacity: 0.5
      - type: outer_glow
        color: self
        blur: 14px
        opacity: 0.8
      - type: drop_shadow
        color: #000000
        offset: [0px, 8px]
        blur: 12px
        opacity: 0.4
      - type: inner_shadow
        color: #000000
        angle: 90deg
        distance: 4px
        blur: 6px
        opacity: 0.3
      - type: blur
        sigma: 2px
        direction: horizontal
  - id: card_grp
    type: group
    width: 200px
    height: 150px
    rx: 16px
    clip: true
    mask:
      method: inv-alpha
      node:
        id: hole
        type: circle
        r: 20px
        fill: #ffffff
    nodes:
      - id: inner
        type: rect
        width: 300px
        height: 200px
        fill: #ff0088
        clip:
          id: custom_clip
          type: circle
          r: 40px
)");

    auto res = loader::load_project(tmp.path);
    INFO(res.diagnostics().format_all());
    REQUIRE(res.ok());
    CHECK(res.value().manifest.paths.assets == "media");

    const auto* g = res.value().find_graphic("main");
    REQUIRE(g != nullptr);
    REQUIRE(g->nodes.size() == 3);

    const auto& img = std::get<ir::ImageIR>(g->nodes[0].payload);
    CHECK(img.fit == ir::ImageFit::Cover);
    CHECK(img.filter == ir::ImageFilter::Nearest);
    REQUIRE(img.align_x.has_value());

    const auto& cir = std::get<ir::CircleIR>(g->nodes[1].payload);
    REQUIRE(cir.fill.has_value());
    REQUIRE(std::holds_alternative<ir::ImageFillIR>(cir.fill->value));
    REQUIRE(cir.stroke.has_value());
    CHECK(cir.stroke->dash.size() == 2);
    REQUIRE(cir.stroke->dash_offset.has_value());
    CHECK(g->nodes[1].blend == ir::BlendMode::Screen);
    CHECK(g->nodes[1].effects.size() == 5);

    const auto& grp = std::get<ir::GroupIR>(g->nodes[2].payload);
    CHECK(grp.clip == true);
    REQUIRE(grp.rx.has_value());
    REQUIRE(g->nodes[2].mask.has_value());
    CHECK(g->nodes[2].mask->method == ir::MaskMethod::InvAlpha);
    REQUIRE(grp.children.size() == 1);
    REQUIRE(grp.children[0].clip_node != nullptr);
    CHECK(grp.children[0].clip_node->id == "custom_clip");
}

TEST_CASE("ProjectLoader parses Stage 12 typography, text_path, origin, scale, vars, qualified anchors, and stroke.color: fill") {
    TempDir tmp("stage12_loader");
    tmp.write_file("project.toon", "name: s12\n");
    tmp.write_file("styles/typo.toon", R"(kind: style
font: @fonts/main
size: 24px
text_align: center
wrap: word
line_height: 1.3
letter_spacing: 1.1
italic: true
stroke:
  color: fill
  width: 1px
)");
    tmp.write_file("art/main.toon", R"(kind: scene
vars:
  margin: 40px
  v_top: [200px, 50px]
  v_shift: [10px, -5px]
artboard:
  width: 400px
  height: 400px
nodes:
  - id: title
    type: text
    content: "CURVED TITLE"
    style: @styles/typo
    max_width: 300px
    max_height: 120px
    italic: 0.25
    path: "M 40 200 A 160 160 0 0 1 360 200"
    start_offset: 50%
    side: right
    path_overflow: extend
  - id: ring
    type: ellipse
    rx: 20px
    ry: 10px
    origin: center
    scale: 2.5
    fill: #ff8800
    stroke:
      color: fill
      width: 2px
  - id: tri
    type: polygon
    points: [$v_top, [100px, 200px], [300px, 200px]]
    anchors:
      tip: $v_top
    pin:
      self: center
      target: cat.body.neck_socket
      offset: $v_shift
)");

    auto res = loader::load_project(tmp.path);
    INFO(res.diagnostics().format_all());
    REQUIRE(res.ok());

    const auto* st = res.value().find_style("typo");
    REQUIRE(st != nullptr);
    REQUIRE(st->text_align.has_value());
    CHECK(*st->text_align == ir::TextAlign::Center);
    REQUIRE(st->wrap.has_value());
    CHECK(*st->wrap == ir::TextWrapMode::Word);
    REQUIRE(st->stroke.has_value());
    CHECK(st->stroke->color_from_fill);

    const auto* g = res.value().find_graphic("main");
    REQUIRE(g != nullptr);
    REQUIRE(g->vars.size() == 3);
    CHECK(std::holds_alternative<ir::RawExpr>(g->vars[0].value));
    CHECK(std::holds_alternative<ir::PointExprIR>(g->vars[1].value));

    REQUIRE(g->nodes.size() == 3);
    const auto& txt = std::get<ir::TextIR>(g->nodes[0].payload);
    CHECK(txt.path.has_value());
    CHECK(txt.side == ir::TextPathSide::Right);
    CHECK(txt.path_overflow == ir::TextPathOverflow::Extend);

    REQUIRE(g->nodes[1].origin.has_value());
    CHECK(g->nodes[1].origin->keyword == "center");
    CHECK(g->nodes[1].scale.has_value());

    const auto& poly = std::get<ir::PolygonIR>(g->nodes[2].payload);
    REQUIRE(poly.points.size() == 3);
    CHECK(poly.points[0].point_ref.has_value());
    REQUIRE(g->nodes[2].anchor_link.has_value());
    CHECK(g->nodes[2].anchor_link->target_node_id == "cat.body");
    CHECK(g->nodes[2].anchor_link->target_anchor == "neck_socket");
    CHECK(g->nodes[2].anchor_link->offset_point_ref.has_value());
}

TEST_CASE("ProjectLoader parses Stage 14 pattern, polymesh, and qualified timeline tracks, rejecting E222") {
    TempDir tmp("stage14_loader");
    tmp.write_file("project.toon", "name: s14\n");
    tmp.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 400px
  height: 400px
nodes:
  - id: ticks
    type: pattern
    mode: polar
    count: 12
    radius: 140px
    start_angle: -90deg
    sweep: 360deg
    align_rotation: true
    skip: [3, 9]
    overrides:
      0:
        scale: 1.5
        fill: #ff0000
    node:
      type: rect
      width: 4px
      height: 18px
      origin: center
      fill: #ffffff

  - id: cards
    type: pattern
    mode: items
    items[2]{label,y}:
      "One",40px
      "Two",120px
    node:
      type: rect
      y: $item.y
      width: 100px
      height: 40px

  - id: gem
    type: polymesh
    vertices[4]{id,x,y}:
      top,200px,40px
      left,120px,160px
      right,280px,160px
      bot,200px,280px
    faces[2]{vertices,fill}:
      "top left right",#ff4488
      "left bot right",#8822ff

timeline:
  duration: 1.0s
  tracks:
    - target: ticks.radius
      keyframes[2]{time,value,ease}:
        0.0s,100px,linear
        1.0s,160px,linear
    - target: ticks.2.opacity
      keyframes[2]{time,value,ease}:
        0.0s,0.2,linear
        1.0s,1.0,linear
    - target: gem.vertices.top.y
      keyframes[2]{time,value,ease}:
        0.0s,40px,linear
        1.0s,80px,linear
)");

    auto res = loader::load_project(tmp.path);
    INFO(res.diagnostics().format_all());
    REQUIRE(res.ok());
    const auto* g = res.value().find_graphic("main");
    REQUIRE(g != nullptr);
    REQUIRE(g->nodes.size() == 3);
    const auto& pat = std::get<ir::PatternIR>(g->nodes[0].payload);
    CHECK(pat.mode == ir::PatternMode::Polar);
    CHECK(pat.align_rotation);
    CHECK(pat.skip.size() == 2);
    CHECK(pat.overrides.size() == 1);

    const auto& pm = std::get<ir::PolyMeshIR>(g->nodes[2].payload);
    CHECK(pm.vertices.size() == 4);
    CHECK(pm.faces.size() == 2);

    REQUIRE(g->timeline.has_value());
    REQUIRE(g->timeline->tracks.size() == 3);
    CHECK(g->timeline->tracks[0].target_node_id == "ticks");
    CHECK(g->timeline->tracks[0].property_name == "radius");
    CHECK(g->timeline->tracks[1].target_node_id == "ticks.2");
    CHECK(g->timeline->tracks[1].property_name == "opacity");
    CHECK(g->timeline->tracks[2].target_node_id == "gem");
    CHECK(g->timeline->tracks[2].property_name == "vertices.top.y");

    // Invalid polymesh: duplicate vertex, unknown vertex in face, <3 vertices -> E222
    TempDir bad("stage14_loader_bad");
    bad.write_file("project.toon", "name: bad14\n");
    bad.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 200px
  height: 200px
nodes:
  - id: bad_mesh
    type: polymesh
    vertices[3]{id,x,y}:
      a,0px,0px
      a,10px,0px
      b,0px,10px
    faces[2]{vertices,fill}:
      "a b ghost",#ff0000
      "a b",#00ff00
)");
    auto bad_res = loader::load_project(bad.path);
    CHECK_FALSE(bad_res.ok());
    const std::string msg = bad_res.diagnostics().format_all();
    CHECK(msg.find("E222") != std::string::npos);
    CHECK(msg.find("duplicate polymesh vertex id") != std::string::npos);
    CHECK(msg.find("unknown vertex 'ghost'") != std::string::npos);
    CHECK(msg.find("at least 3 vertices") != std::string::npos);

    // Legacy clip_path rejected with E220 + hint; mixed nested/flat stroke on polymesh face -> E203
    TempDir bad_clip("legacy_clip_and_mixed_stroke");
    bad_clip.write_file("project.toon", "name: badclip\n");
    bad_clip.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 100px
  height: 100px
nodes:
  - id: r
    type: rect
    width: 50px
    height: 50px
    clip_path: "M 0 0 L 10 0 L 10 10 Z"
  - id: m
    type: polymesh
    vertices[3]{id,x,y}:
      a,0px,0px
      b,10px,0px
      c,0px,10px
    faces[1]{vertices,stroke,stroke.width}:
      "a b c",{ color: #ffffff },2px
)");
    auto bad_clip_res = loader::load_project(bad_clip.path);
    CHECK_FALSE(bad_clip_res.ok());
    const std::string cmsg = bad_clip_res.diagnostics().format_all();
    CHECK(cmsg.find("E220") != std::string::npos);
    CHECK(cmsg.find("use 'clip: { type: path, d: ... }' or 'clip: #node_id' instead") !=
          std::string::npos);
    CHECK(cmsg.find("E203") != std::string::npos);
}

TEST_CASE("Loader: parses path points, segments, deformers, and validates conflicts") {
    TempDir tmp("stage18_loader");
    tmp.write_file("project.toon", "name: stage18-loader\n");
    tmp.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 400px
  height: 400px
nodes:
  - id: spline_stem
    type: path
    curve: smooth
    closed: false
    points[3]{id,x,y,in_x,in_y,out_x,out_y}:
      p0,100px,40px,,,,
      p1,140px,180px,-10px,-20px,10px,20px
      p2,100px,340px,,,,
    deform:
      - type: sway
        amplitude: 20px
        anchor: start
        axis: x
        power: 2.0
      - type: wave
        amplitude: 6px
        frequency: 2
        phase: 45deg
        fade: start
        axis: normal
  - id: leaf_half
    type: path
    closed: true
    segments:
      - ref: #spline_stem
        range: [10%, 90%]
      - ref: #spline_stem
        reverse: true
        range: [10%, 90%]
    fill: #44aa66
  - id: cape
    type: rect
    width: 100px
    height: 200px
    fill: #cc3344
    deform:
      - type: bend
        angle: 30deg
        axis: y
        anchor: start
      - type: bulge
        amount: 0.3
        axis: y
        center: 0.5
      - type: taper
        amount: -0.4
        axis: y
        anchor: start
      - type: twist
        angle: 15deg
        axis: y
        anchor: center
      - type: skew
        angle: 10deg
        axis: x
        anchor: start
      - type: roughen
        amount: 2px
        detail: 5
        seed: 7
      - type: lattice
        rows: 2
        cols: 2
        interpolation: smooth
        points[4]{id,x,y}:
          tl,0px,0px
          tr,100px,0px
          bl,10px,200px
          br,90px,200px
      - type: pins
        pins[2]{id,rest_x,rest_y,x,y,radius,weight,rotate}:
          top,50px,0px,50px,0px,80px,1.0,0deg
          bot,50px,200px,80px,190px,80px,1.0,15deg
      - type: spine
        guide: #spline_stem
        rest_axis: y
        stretch: true
timeline:
  duration: 2s
  tracks:
    - target: spline_stem.points.p1.x
      keyframes[2]{time,value}:
        0s,140px
        2s,180px
    - target: spline_stem.deform[0].amplitude
      keyframes[2]{time,value}:
        0s,10px
        2s,30px
    - target: cape.deform[6].points.br.x
      keyframes[2]{time,value}:
        0s,90px
        2s,120px
    - target: cape.deform[7].pins.bot.rotate
      keyframes[2]{time,value}:
        0s,0deg
        2s,25deg
)");

    auto res = loader::load_project(tmp.path);
    INFO(res.diagnostics().format_all());
    REQUIRE(res.ok());
    const auto* g = res.value().find_graphic("main");
    REQUIRE(g != nullptr);
    REQUIRE(g->nodes.size() == 3);
    CHECK(std::get<ir::PathIR>(g->nodes[0].payload).path.is_points());
    CHECK(g->nodes[0].deforms.size() == 2);
    CHECK(std::get<ir::PathIR>(g->nodes[1].payload).path.is_segments());
    CHECK(g->nodes[2].deforms.size() == 9);
    REQUIRE(g->timeline.has_value());
    CHECK(g->timeline->tracks.size() == 4);

    // Invalid path mode mixing and invalid deformer schemas must fail cleanly.
    TempDir bad("stage18_loader_bad");
    bad.write_file("project.toon", "name: stage18-bad\n");
    bad.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 200px
  height: 200px
nodes:
  - id: mixed
    type: path
    d: "M 0 0 L 10 10"
    points[2]{id,x,y}:
      a,0px,0px
      b,10px,10px
  - id: bad_def
    type: rect
    width: 40px
    height: 40px
    deform:
      - type: unknown_warp
      - type: lattice
        rows: 2
        cols: 2
        points[3]{id,x,y}:
          a,0px,0px
          b,10px,0px
          c,0px,10px
)");
    auto bad_res = loader::load_project(bad.path);
    CHECK_FALSE(bad_res.ok());
    const std::string bmsg = bad_res.diagnostics().format_all();
    CHECK(bmsg.find("E212") != std::string::npos);
    CHECK(bmsg.find("E221") != std::string::npos);
}

TEST_CASE("Stage 16: loader parses and strictly validates pattern enhancements and text baseline") {
    TempDir tmp("stage16_loader_ok");
    tmp.write_file("project.toon", "name: stage16-ok\n");
    tmp.write_file("styles/curved.toon", R"(kind: style
text_baseline: middle
baseline_offset: 25%
)");
    tmp.write_file("art/main.toon", R"TOON(kind: scene
artboard:
  width: 400px
  height: 400px
nodes:
  - id: p_step
    type: pattern
    mode: path
    step: 25px
    spacing_ease: ease-in-out
    path: "M 0 0 L 100 0"
    align_origin: true
    node: { type: circle, r: 4px }
  - id: p_off
    type: pattern
    mode: path
    offsets: [10%, 40%, 85%]
    path: "M 0 0 L 100 0"
    anchor: center
    node: { type: rect, width: 10px, height: 10px }
  - id: p_ip_t
    type: pattern
    mode: items
    path: "M 0 0 L 100 0"
    align_rotation: true
    start_offset: 10%
    end_offset: 90%
    items[2]{t,label}:
      0.2,a
      80%,b
    node: { type: text, content: "$item.label" }
  - id: p_ip_off
    type: pattern
    mode: items
    path: "M 0 0 L 100 0"
    items[2]{offset,label}:
      15px,x
      75%,y
    node: { type: text, content: "$item.label" }
  - id: p_polar_items
    type: pattern
    mode: polar
    radius: 60px
    items[3]{num}:
      12
      4
      8
    node: { type: text, content: "$item.num" }
  - id: p_ov
    type: pattern
    mode: linear
    count: 2
    step: [20px, 0px]
    overrides:
      1:
        origin: center
        scale_x: 1.5
        scale_y: 0.5
        ref: @art/alt
    node: { type: use, ref: @art/base }
  - id: txt
    type: text
    content: "Hi"
    style: @styles/curved
    path: "M 0 100 L 200 100"
    text_baseline: top
    baseline_offset: -4px
)TOON");

    auto res = loader::load_project(tmp.path);
    INFO(res.diagnostics().format_all());
    REQUIRE(res.ok());
    const auto* st = res.value().find_style("curved");
    REQUIRE(st != nullptr);
    REQUIRE(st->text_baseline.has_value());
    CHECK(*st->text_baseline == ir::TextBaseline::Middle);
    CHECK(st->baseline_offset.has_value());

    const auto* g = res.value().find_graphic("main");
    REQUIRE(g != nullptr);
    REQUIRE(g->nodes.size() == 7);
    const auto& p_step = std::get<ir::PatternIR>(g->nodes[0].payload);
    CHECK(p_step.path_step.has_value());
    CHECK(p_step.spacing_ease.has_value());
    CHECK(p_step.align_origin);
    const auto& p_off = std::get<ir::PatternIR>(g->nodes[1].payload);
    CHECK(p_off.offsets.size() == 3);
    REQUIRE(p_off.anchor.has_value());
    CHECK(*p_off.anchor == "center");
    const auto& p_ov = std::get<ir::PatternIR>(g->nodes[5].payload);
    REQUIRE(p_ov.overrides.size() == 1);
    CHECK(p_ov.overrides[0].origin.has_value());
    CHECK(p_ov.overrides[0].scale_x.has_value());
    CHECK(p_ov.overrides[0].scale_y.has_value());
    REQUIRE(p_ov.overrides[0].ref.has_value());
    CHECK(*p_ov.overrides[0].ref == "@art/alt");
    const auto& tnode = std::get<ir::TextIR>(g->nodes[6].payload);
    REQUIRE(tnode.text_baseline.has_value());
    CHECK(*tnode.text_baseline == ir::TextBaseline::Top);
    CHECK(tnode.baseline_offset.has_value());

    // Strict E222 conflict checks
    auto expect_e222 = [&](const std::string& tag, const std::string& node_yaml) {
        TempDir bad("stage16_bad_" + tag);
        bad.write_file("project.toon", "name: bad\n");
        bad.write_file("art/main.toon",
                       "kind: scene\nartboard:\n  width: 200px\n  height: 200px\nnodes:\n" +
                           node_yaml);
        auto bres = loader::load_project(bad.path);
        INFO("case: " << tag << "\n" << bres.diagnostics().format_all());
        CHECK_FALSE(bres.ok());
        CHECK(bres.diagnostics().format_all().find("E222") != std::string::npos);
    };

    expect_e222("path_count_and_step",
                "  - type: pattern\n    mode: path\n    count: 3\n    step: 10px\n    path: \"M 0 0 L 100 0\"\n    node: { type: circle, r: 2px }\n");
    expect_e222("path_count_and_offsets",
                "  - type: pattern\n    mode: path\n    count: 3\n    offsets: [10%, 50%]\n    path: \"M 0 0 L 100 0\"\n    node: { type: circle, r: 2px }\n");
    expect_e222("path_offsets_and_ease",
                "  - type: pattern\n    mode: path\n    offsets: [10%, 50%]\n    spacing_ease: ease-in\n    path: \"M 0 0 L 100 0\"\n    node: { type: circle, r: 2px }\n");
    expect_e222("path_offsets_and_start_offset",
                "  - type: pattern\n    mode: path\n    offsets: [10%, 50%]\n    start_offset: 5px\n    path: \"M 0 0 L 100 0\"\n    node: { type: circle, r: 2px }\n");
    expect_e222("path_step_vec2",
                "  - type: pattern\n    mode: path\n    step: [10px, 20px]\n    path: \"M 0 0 L 100 0\"\n    node: { type: circle, r: 2px }\n");
    expect_e222("path_missing_placement",
                "  - type: pattern\n    mode: path\n    path: \"M 0 0 L 100 0\"\n    node: { type: circle, r: 2px }\n");
    expect_e222("path_empty_offsets",
                "  - type: pattern\n    mode: path\n    offsets: []\n    path: \"M 0 0 L 100 0\"\n    node: { type: circle, r: 2px }\n");
    expect_e222("path_bad_ease",
                "  - type: pattern\n    mode: path\n    count: 3\n    spacing_ease: bounce\n    path: \"M 0 0 L 100 0\"\n    node: { type: circle, r: 2px }\n");
    expect_e222("items_path_missing_col",
                "  - type: pattern\n    mode: items\n    path: \"M 0 0 L 100 0\"\n    items[1]{label}:\n      a\n    node: { type: circle, r: 2px }\n");
    expect_e222("items_path_both_cols",
                "  - type: pattern\n    mode: items\n    path: \"M 0 0 L 100 0\"\n    items[1]{t,offset}:\n      0.5,10px\n    node: { type: circle, r: 2px }\n");
    expect_e222("items_align_rot_without_path",
                "  - type: pattern\n    mode: items\n    align_rotation: true\n    items[1]{label}:\n      a\n    node: { type: circle, r: 2px }\n");
    expect_e222("polar_count_and_items",
                "  - type: pattern\n    mode: polar\n    count: 3\n    radius: 40px\n    items[1]{label}:\n      a\n    node: { type: circle, r: 2px }\n");
    expect_e222("align_origin_and_anchor",
                "  - type: pattern\n    mode: linear\n    count: 2\n    step: [10px, 0px]\n    align_origin: true\n    anchor: center\n    node: { type: circle, r: 2px }\n");
    expect_e222("invalid_anchor_name",
                "  - type: pattern\n    mode: linear\n    count: 2\n    step: [10px, 0px]\n    anchor: \"bad name!\"\n    node: { type: circle, r: 2px }\n");
    expect_e222("override_ref_on_rect",
                "  - type: pattern\n    mode: linear\n    count: 2\n    step: [10px, 0px]\n    overrides:\n      0:\n        ref: @art/alt\n    node: { type: rect, width: 10px, height: 10px }\n");
    expect_e222("bad_text_baseline",
                "  - type: text\n    content: \"x\"\n    text_baseline: hanging\n");
}

TEST_CASE("Stage 19 loader parses extended stroke fields, brushes/, collections, and brush_group") {
    TempDir tmp("stage19_brushes_ok");
    tmp.write_file("project.toon", R"TOON(
name: stage19_loader
paths:
  brushes: brushes
)TOON");
    tmp.write_file("styles/ink.toon", R"TOON(
kind: style
stroke.color: #111111
stroke.width: 3px
stroke.miter_limit: 2.5
stroke.order: under
stroke.align: outside
stroke.trim_start: 10%
stroke.trim_end: 90%
stroke.brush: @std/brushes/gpen
stroke.brush_seed: 42
stroke.brush_variant: "floor($time * 8)"
stroke.brush_index: "$i % 2"
)TOON");
    tmp.write_file("brushes/ink/hero_pen.toon", R"TOON(
kind: brush
type: width_profile
medium: pen
custom_tags: [studio-ink]
tags: [manga, tapered, studio-ink]
recommended_width: [1.5, 6.0]
description: Custom hero G-pen
variants:
  - interpolation: smooth
    profile[3]{t,width}:
      0,0.1
      0.5,1.0
      1,0.05
  - profile[3]{t,left,right}:
      0,0.05,0.05
      0.5,0.6,0.4
      1,0.05,0.05
)TOON");
    tmp.write_file("brushes/pack.toon", R"TOON(
kind: brush_collection
custom_tags: [pack-special]
brushes:
  nib:
    type: calligraphic
    medium: ink
    tags: [calligraphy, pack-special]
    nib_angle: 40deg
    roundness: 0.25
  dry:
    type: art_brush
    medium: charcoal
    tags: [sketch, textured]
    body_mode: repeat
    cap_start: 0.1
    cap_end: 0.1
    grain_scale: 0.9
    silhouette: "M 0 0 L 0.2 0.9 L 0.8 0.9 L 1 0 L 0.8 -0.9 L 0.2 -0.9 Z"
)TOON");
    tmp.write_file("brushes/mix.toon", R"TOON(
kind: brush_group
medium: ink
tags: [comic, textured]
recommended_width: [2, 10]
brushes: [@std/brushes/ink_rough, @brushes/ink/hero_pen]
)TOON");
    tmp.write_file("art/main.toon", R"TOON(
kind: scene
artboard:
  width: 200px
  height: 200px
nodes:
  - id: s1
    type: rect
    width: 100px
    height: 60px
    stroke:
      color: #000000
      width: 4px
      miter_limit: 3
      order: under
      align: inside
      trim_start: 5%
      trim_end: 95%
      brush: @brushes/ink/hero_pen
      brush_seed: 7
      brush_variant: "$i % 2"
      brush_index: 0
)TOON");

    auto res = loader::load_project(tmp.path);
    INFO(res.diagnostics().format_all());
    REQUIRE(res.ok());

    const auto& p = res.value();
    const auto* st = p.find_style("ink");
    REQUIRE(st != nullptr);
    REQUIRE(st->stroke.has_value());
    CHECK(st->stroke->order == ir::StrokeOrder::Under);
    CHECK(st->stroke->align == ir::StrokeAlign::Outside);
    CHECK(st->stroke->miter_limit.has_value());
    CHECK(st->stroke->trim_start.has_value());
    CHECK(st->stroke->trim_end.has_value());
    CHECK(st->stroke->brush.has_value());

    const auto* hero = p.find_brush("ink/hero_pen");
    REQUIRE(hero != nullptr);
    CHECK(hero->type == ir::BrushType::WidthProfile);
    CHECK(hero->medium == ir::BrushMedium::Pen);
    CHECK(hero->variants.size() == 2);
    REQUIRE(hero->recommended_width.has_value());
    CHECK(hero->recommended_width->first == doctest::Approx(1.5));
    CHECK(hero->recommended_width->second == doctest::Approx(6.0));

    const auto* nib = p.find_brush("pack.nib");
    REQUIRE(nib != nullptr);
    CHECK(nib->type == ir::BrushType::Calligraphic);
    CHECK(nib->variants.size() == 1);
    CHECK(nib->variants[0].nib_angle_deg == doctest::Approx(40.0));

    const auto* dry = p.find_brush("pack.dry");
    REQUIRE(dry != nullptr);
    CHECK(dry->type == ir::BrushType::ArtBrush);
    CHECK(dry->variants[0].body_mode == ir::ArtBrushBodyMode::Repeat);

    const auto* mix = p.find_brush_group("mix");
    REQUIRE(mix != nullptr);
    CHECK(mix->brushes.size() == 2);
}

TEST_CASE("Stage 19 loader rejects invalid brush mediums, tags, duplicates, and geometry") {
    auto expect_code = [](const std::string& tag, const std::string& brush_toon,
                          const std::string& code) {
        TempDir bad("stage19_bad_" + tag);
        bad.write_file("project.toon", "name: bad\n");
        bad.write_file("brushes/b.toon", brush_toon);
        auto res = loader::load_project(bad.path);
        INFO("case: " << tag << "\n" << res.diagnostics().format_all());
        CHECK_FALSE(res.ok());
        CHECK(res.diagnostics().format_all().find(code) != std::string::npos);
    };

    expect_code("bad_medium",
                "kind: brush\ntype: calligraphic\nmedium: crayon\n", "E221");
    expect_code("bad_tag",
                "kind: brush\ntype: calligraphic\nmedium: ink\ntags: [unknown_tag]\n", "E221");
    expect_code("bad_roundness",
                "kind: brush\ntype: calligraphic\nmedium: ink\nroundness: 0.01\n", "E221");
    expect_code("bad_silhouette",
                "kind: brush\ntype: art_brush\nmedium: ink\nsilhouette: \"Q 1 2\"\n", "E221");
    expect_code("bad_caps",
                "kind: brush\ntype: art_brush\nmedium: ink\ncap_start: 0.6\ncap_end: 0.5\nsilhouette: \"M 0 0 L 1 0 L 1 1 Z\"\n",
                "E221");
    expect_code("empty_group",
                "kind: brush_group\nbrushes: []\n", "E221");
}

TEST_CASE("Stage 20 loader parses clip_ref, fill_rule, halftone, hatch, and grain") {
    TempDir tmp("stage20_loader_ok");
    tmp.write_file("project.toon", "name: s20\nentries:\n  default: @art/main\n");
    tmp.write_file("styles/hole.toon", "kind: style\nfill_rule: evenodd\nfill: #112233\n");
    tmp.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 200px
  height: 200px
nodes:
  - id: base
    type: path
    style: @styles/hole
    fill_rule: evenodd
    d: "M 10 10 H 190 V 190 H 10 Z M 50 50 H 150 V 150 H 50 Z"
  - id: shade
    type: group
    clip: #base
    effects:
      - type: grain
        amount: 0.25
        scale: 2.0
        monochrome: false
        blend: soft-light
        seed: 7
    nodes:
      - id: dots
        type: rect
        width: 200px
        height: 200px
        fill:
          type: halftone
          color: #000000
          background: #ffffff
          spacing: 8px
          angle: 45deg
          shape: diamond
          radius_from: 50%
          radius_to: 10%
          fade: radial
          center: [50%, 50%]
          fade_r: 80px
      - id: lines
        type: rect
        width: 200px
        height: 200px
        fill:
          type: hatch
          color: #222222
          spacing: 6px
          line_width: 1.5px
          angle: 45deg
          cross_angle: -45deg
          jitter: 0.8
          seed: 3
)");
    auto res = loader::load_project(tmp.path);
    INFO(res.diagnostics().format_all());
    REQUIRE(res.ok());
    const auto& p = res.value();
    REQUIRE(p.styles.size() == 1);
    REQUIRE(p.styles[0].fill_rule.has_value());
    CHECK(*p.styles[0].fill_rule == ir::FillRule::EvenOdd);

    REQUIRE(p.graphics.size() == 1);
    const auto& nodes = p.graphics[0].nodes;
    REQUIRE(nodes.size() == 2);
    const auto* path = std::get_if<ir::PathIR>(&nodes[0].payload);
    REQUIRE(path != nullptr);
    REQUIRE(path->fill_rule.has_value());
    CHECK(*path->fill_rule == ir::FillRule::EvenOdd);

    REQUIRE(nodes[1].clip_ref.has_value());
    CHECK(nodes[1].clip_ref->is_literal());
    CHECK(*nodes[1].clip_ref->as_literal() == "#base");
    REQUIRE(nodes[1].effects.size() == 1);
    const auto* gr = std::get_if<ir::GrainEffectIR>(&nodes[1].effects[0].value);
    REQUIRE(gr != nullptr);
    CHECK(gr->blend == ir::GrainBlend::SoftLight);

    const auto* grp = std::get_if<ir::GroupIR>(&nodes[1].payload);
    REQUIRE(grp != nullptr);
    REQUIRE(grp->children.size() == 2);
    const auto* r0 = std::get_if<ir::RectIR>(&grp->children[0].payload);
    REQUIRE(r0 != nullptr);
    REQUIRE(r0->fill.has_value());
    const auto* hf = std::get_if<ir::HalftoneFillIR>(&r0->fill->value);
    REQUIRE(hf != nullptr);
    CHECK(hf->shape == ir::HalftoneShape::Diamond);
    CHECK(hf->fade == ir::HalftoneFadeMode::Radial);

    const auto* r1 = std::get_if<ir::RectIR>(&grp->children[1].payload);
    REQUIRE(r1 != nullptr);
    REQUIRE(r1->fill.has_value());
    const auto* ht = std::get_if<ir::HatchFillIR>(&r1->fill->value);
    REQUIRE(ht != nullptr);
    CHECK(ht->cross_angle.has_value());
}

TEST_CASE("Stage 20 loader validates errors on clip_ref, fill_rule, halftone, hatch, and grain") {
    auto expect_err = [](const std::string& tag, const std::string& scene_toon,
                         const std::string& code) {
        TempDir bad("stage20_bad_" + tag);
        bad.write_file("project.toon", "name: bad\nentries:\n  default: @art/main\n");
        bad.write_file("art/main.toon", scene_toon);
        auto res = loader::load_project(bad.path);
        INFO("case: " << tag << "\n" << res.diagnostics().format_all());
        CHECK_FALSE(res.ok());
        CHECK(res.diagnostics().format_all().find(code) != std::string::npos);
    };

    expect_err("bad_clip_str", R"(kind: scene
artboard: { width: 100px, height: 100px }
nodes:
  - type: rect
    width: 10px
    height: 10px
    clip: missing_hash
)",
               "E221");
    expect_err("bad_fill_rule", R"(kind: scene
artboard: { width: 100px, height: 100px }
nodes:
  - type: path
    d: "M 0 0 L 10 10 Z"
    fill_rule: winding
)",
               "E222");
    expect_err("halftone_stroke", R"(kind: scene
artboard: { width: 100px, height: 100px }
nodes:
  - type: rect
    width: 20px
    height: 20px
    stroke: { width: 2px, color: { type: halftone, color: #000 } }
)",
               "E221");
    expect_err("halftone_mix_radius", R"(kind: scene
artboard: { width: 100px, height: 100px }
nodes:
  - type: rect
    width: 20px
    height: 20px
    fill: { type: halftone, color: #000, radius: 2px, radius_from: 4px, radius_to: 1px }
)",
               "E221");
    expect_err("halftone_mix_fade", R"(kind: scene
artboard: { width: 100px, height: 100px }
nodes:
  - type: rect
    width: 20px
    height: 20px
    fill: { type: halftone, color: #000, radius_from: 4px, radius_to: 1px, fade_angle: 45deg, center: [50%, 50%] }
)",
               "E221");
    expect_err("hatch_stroke", R"(kind: scene
artboard: { width: 100px, height: 100px }
nodes:
  - type: rect
    width: 20px
    height: 20px
    stroke: { width: 2px, color: { type: hatch, color: #000 } }
)",
               "E221");
    expect_err("bad_grain_blend", R"(kind: scene
artboard: { width: 100px, height: 100px }
nodes:
  - type: rect
    width: 20px
    height: 20px
    fill: #888
    effects:
      - type: grain
        blend: screen
)",
               "E221");
}

TEST_CASE("Loader: style_collection null cells and duplicate timeline tracks") {
    using namespace codlustrator::loader;

    SUBCASE("style_collection skips null optional cells cleanly") {
        TempDir tmp("style_null_cells");
        tmp.write_file("project.toon", "name: test\nentries:\n  default: @art/main\n");
        tmp.write_file("styles/text.toon", R"(kind: style_collection
styles[2]{id,fill,size,stroke,effects}:
  title,#112233,24px,null,null
  body,#334455,14px,null,null
)");
        tmp.write_file("art/main.toon", R"(kind: scene
artboard: { width: 100px, height: 100px }
nodes:
  - type: rect
    width: 20px
    height: 20px
    style: @styles/text.title
)");
        auto loaded = load_project(tmp.path);
        REQUIRE(loaded.ok());
    }

    SUBCASE("timeline rejects duplicate track target with note") {
        TempDir tmp("dup_timeline_track");
        tmp.write_file("project.toon", "name: test\nentries:\n  default: @art/main\n");
        tmp.write_file("art/main.toon", R"(kind: scene
artboard: { width: 100px, height: 100px }
nodes:
  - id: box
    type: rect
    width: 20px
    height: 20px
timeline:
  duration: 2.0s
  tracks:
    - target: box.x
      keyframes[2]{time,value}:
        0s,0px
        2s,50px
    - target: box.x
      keyframes[2]{time,value}:
        0s,10px
        2s,80px
)");
        auto loaded = load_project(tmp.path);
        CHECK_FALSE(loaded.ok());
        bool found_dup = false;
        for (const auto& d : loaded.diagnostics().items()) {
            if (d.code == "E217" && d.message.find("duplicate timeline track target") != std::string::npos) {
                found_dup = true;
                CHECK_FALSE(d.notes.empty());
            }
        }
        CHECK(found_dup);
    }
}

TEST_CASE("Loader Stage 21: pattern jitter fields and elliptical radial gradient validation") {
    using namespace codlustrator::loader;

    SUBCASE("pattern jitter fields parse cleanly") {
        TempDir tmp("s21_pat_jitter");
        tmp.write_file("project.toon", "name: s21-pat\nversion: 0.1.0\n");
        tmp.write_file("art/main.toon", R"(
kind: scene
artboard: { width: 300px, height: 200px }
nodes:
  - id: scatter
    type: pattern
    mode: grid
    rows: 2
    cols: 3
    step: [40px, 40px]
    jitter_x: 6px
    jitter_y: 4px
    jitter_rotate: 12deg
    jitter_scale: 0.25
    seed: 42
    node:
      type: rect
      width: 10px
      height: 10px
      fill: #ff5500
)");
        auto loaded = load_project(tmp.path);
        INFO(loaded.diagnostics().format_all());
        REQUIRE(loaded.ok());
        const auto* pat =
            std::get_if<ir::PatternIR>(&loaded.value().graphics[0].nodes[0].payload);
        REQUIRE(pat != nullptr);
        CHECK(pat->jitter_x.has_value());
        CHECK(pat->jitter_y.has_value());
        CHECK(pat->jitter_rotate.has_value());
        CHECK(pat->jitter_scale.has_value());
        CHECK(pat->seed.has_value());
    }

    SUBCASE("elliptical radial accepts rx+ry+angle and rejects partial or conflicting mixes") {
        auto load_fill = [&](const std::string& name, const std::string& fill_block) {
            TempDir tmp(name);
            tmp.write_file("project.toon", "name: s21-rad\nversion: 0.1.0\n");
            tmp.write_file("art/main.toon",
                           "kind: scene\nartboard: { width: 200px, height: 100px }\nnodes:\n"
                           "  - id: e\n    type: ellipse\n    rx: 80px\n    ry: 30px\n" +
                               fill_block);
            return load_project(tmp.path);
        };

        auto ok_res = load_fill("s21_rad_ok", R"(
    fill:
      type: radial
      center: [50%, 50%]
      rx: 50%
      ry: 50%
      angle: 15deg
      stops[2]{offset,color}:
        0%,#ffffff
        100%,#000000
)");
        INFO(ok_res.diagnostics().format_all());
        CHECK(ok_res.ok());

        auto only_rx = load_fill("s21_rad_rx_only", R"(
    fill:
      type: radial
      rx: 50%
      stops[2]{offset,color}:
        0%,#ffffff
        100%,#000000
)");
        CHECK_FALSE(only_rx.ok());
        bool has_e221_rx = false;
        for (const auto& d : only_rx.diagnostics().items()) {
            if (d.code == "E221") has_e221_rx = true;
        }
        CHECK(has_e221_rx);

        auto only_ry = load_fill("s21_rad_ry_only", R"(
    fill:
      type: radial
      ry: 50%
      stops[2]{offset,color}:
        0%,#ffffff
        100%,#000000
)");
        CHECK_FALSE(only_ry.ok());
        bool has_e221_ry = false;
        for (const auto& d : only_ry.diagnostics().items()) {
            if (d.code == "E221") has_e221_ry = true;
        }
        CHECK(has_e221_ry);

        auto mix_r = load_fill("s21_rad_mix", R"(
    fill:
      type: radial
      r: 50%
      rx: 50%
      ry: 30%
      stops[2]{offset,color}:
        0%,#ffffff
        100%,#000000
)");
        CHECK_FALSE(mix_r.ok());
        bool has_e221_mix = false;
        for (const auto& d : mix_r.diagnostics().items()) {
            if (d.code == "E221") has_e221_mix = true;
        }
        CHECK(has_e221_mix);
    }
}

TEST_CASE("Stage 22 loader: line_height Length/em, text_box, and component bounds: auto") {
    TempDir tmp("s22_loader");
    tmp.write_file("project.toon", "name: s22-loader\nentries:\n  default: @art/main\n");
    tmp.write_file("styles/s.toon", R"(kind: style
line_height: 1.25em
text_box: tight
)");
    tmp.write_file("art/comp.toon", R"(kind: component
bounds: auto
nodes:
  - id: r
    type: rect
    width: 40px
    height: 20px
    fill: #ff0000
)");
    tmp.write_file("art/main.toon", R"(kind: scene
artboard: { width: 200px, height: 200px }
nodes:
  - id: t1
    type: text
    content: "A"
    line_height: 24px
    text_box: ascent
  - id: t2
    type: text
    content: "B"
    line_height: 1.4em
    text_box: cap
  - id: t3
    type: text
    content: "C"
    line_height: 1.2
    text_box: tight
  - id: t4
    type: text
    content: "D"
    line_height: 18pt
)");
    auto ok = loader::load_project(tmp.path);
    INFO(ok.diagnostics().format_all());
    REQUIRE(ok.ok());
    const auto* st = ok.value().find_style("s");
    REQUIRE(st != nullptr);
    REQUIRE(st->text_box.has_value());
    CHECK(*st->text_box == ir::TextBoxMode::Tight);
    const auto* comp = ok.value().find_graphic("comp");
    REQUIRE(comp != nullptr);
    REQUIRE(comp->bounds.has_value());
    CHECK(comp->bounds->is_auto);

    const auto* main_g = ok.value().find_graphic("main");
    REQUIRE(main_g != nullptr);
    REQUIRE(main_g->nodes.size() == 4);
    CHECK(*std::get<ir::TextIR>(main_g->nodes[0].payload).text_box == ir::TextBoxMode::Ascent);
    CHECK(*std::get<ir::TextIR>(main_g->nodes[1].payload).text_box == ir::TextBoxMode::Cap);
    CHECK(*std::get<ir::TextIR>(main_g->nodes[2].payload).text_box == ir::TextBoxMode::Tight);

    // Invalid text_box -> E222
    TempDir bad_tb("s22_bad_tb");
    bad_tb.write_file("project.toon", "name: bad-tb\n");
    bad_tb.write_file("art/main.toon", R"(kind: scene
artboard: { width: 100px, height: 100px }
nodes:
  - type: text
    content: "x"
    text_box: baseline
)");
    auto r_tb = loader::load_project(bad_tb.path);
    CHECK_FALSE(r_tb.ok());
    CHECK(r_tb.diagnostics().format_all().find("E222") != std::string::npos);

    // bounds: auto on scene / template -> E203
    TempDir bad_sc("s22_bad_scene_bounds");
    bad_sc.write_file("project.toon", "name: bad-sc\n");
    bad_sc.write_file("art/main.toon", "kind: scene\nbounds: auto\nnodes: []\n");
    auto r_sc = loader::load_project(bad_sc.path);
    CHECK_FALSE(r_sc.ok());
    CHECK(r_sc.diagnostics().format_all().find("E203") != std::string::npos);

    TempDir bad_tpl("s22_bad_tpl_bounds");
    bad_tpl.write_file("project.toon", "name: bad-tpl\n");
    bad_tpl.write_file("art/main.toon", "kind: template\nbounds: auto\nnodes: []\n");
    auto r_tpl = loader::load_project(bad_tpl.path);
    CHECK_FALSE(r_tpl.ok());
    CHECK(r_tpl.diagnostics().format_all().find("E203") != std::string::npos);
}

TEST_CASE("v0.3.1: brush recommended_width accepts px-suffixed array") {
    TempDir tmp("v031_brush_rw_px");
    tmp.write_file("project.toon", "name: rw-px\nentries:\n  default: @art/main\n");
    tmp.write_file("brushes/ink.toon", R"(kind: brush
type: width_profile
medium: ink
recommended_width: [6px, 24px]
profile[2]{t,width}:
  0.0,1.0
  1.0,1.0
)");
    tmp.write_file("art/main.toon", R"(kind: scene
artboard: { width: 100px, height: 100px }
nodes: []
)");
    auto loaded = loader::load_project(tmp.path);
    INFO(loaded.diagnostics().format_all());
    REQUIRE(loaded.ok());
    REQUIRE(loaded.value().brushes.size() == 1);
    REQUIRE(loaded.value().brushes[0].recommended_width.has_value());
    CHECK(loaded.value().brushes[0].recommended_width->first == doctest::Approx(6.0));
    CHECK(loaded.value().brushes[0].recommended_width->second == doctest::Approx(24.0));
}
