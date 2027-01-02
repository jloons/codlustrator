#include "bake/baker.h"
#include "eval/evaluator.h"
#include "fonts/font_resolver.h"
#include "loader/project_loader.h"
#include "render/gradient_rasterizer.h"
#include "render/renderer.h"
#include "render/session.h"

#include <array>
#include <cstdint>
#include <doctest.h>
#include <filesystem>
#include <fstream>
#include <tuple>

using namespace codlustrator;

namespace {

std::filesystem::path fixtures_dir() {
    return std::filesystem::path(CODLUSTRATOR_FIXTURES_DIR);
}

struct PixelRgba {
    uint8_t r, g, b, a;
};

PixelRgba sample_pixel(const render::ImageBuffer& img, uint32_t x, uint32_t y) {
    const uint32_t p = img.pixels[static_cast<size_t>(y) * img.width + x];
    return PixelRgba{
        static_cast<uint8_t>(p & 0xFFu),
        static_cast<uint8_t>((p >> 8) & 0xFFu),
        static_cast<uint8_t>((p >> 16) & 0xFFu),
        static_cast<uint8_t>((p >> 24) & 0xFFu),
    };
}

} // namespace

TEST_CASE("RenderSession::text_measurer returns proportional real glyph bounds via ThorVG") {
    render::RenderSession session;
    REQUIRE(session.is_ready());

    fonts::FontResolver resolver;
    auto font = resolver.resolve_system_font("DejaVu Sans", 700, false, {}, false);
    REQUIRE(font.ok());

    const auto& measurer = session.text_measurer();
    const eval::TextBounds small = measurer.measure(font.value().file_path, 16.0, "CODLUSTRATOR");
    const eval::TextBounds large = measurer.measure(font.value().file_path, 42.0, "CODLUSTRATOR");

    CHECK(small.w > 20.0);
    CHECK(small.h > 8.0);
    CHECK(large.w > small.w * 2.0);
    CHECK(large.h > small.h * 2.0);

    // Regression check: ThorVG Text::size() expects points (72/96 px), not raw px.
    // DejaVu Sans 'H' cap height is ~0.729 * em-size, so 100px must stay well below ~97px (96/72 inflation).
    const eval::TextBounds cap_h = measurer.measure(font.value().file_path, 100.0, "H");
    CHECK(cap_h.h > 65.0);
    CHECK(cap_h.h < 82.0);
}

TEST_CASE("render_scene rasterizes primitives, paths, transforms, and opacity accurately") {
    render::RenderSession session;
    REQUIRE(session.is_ready());

    eval::EvaluatedScene scene;
    scene.artboard_w = 100.0;
    scene.artboard_h = 100.0;
    scene.background = eval::EvaluatedColor{10, 20, 30, 255};

    // Red rectangle at (10, 10) size 30x30
    eval::EvaluatedNode rect_node;
    rect_node.id = "r1";
    rect_node.type_name = "rect";
    rect_node.local_transform = eval::Matrix3x3::translate(10.0, 10.0);
    rect_node.world_transform = rect_node.local_transform;
    rect_node.payload = eval::EvaluatedRect{30.0, 30.0, 0.0, 0.0,
                                            eval::EvaluatedColor{255, 0, 0, 255}, std::nullopt};
    scene.nodes.push_back(std::move(rect_node));

    // Green circle at (60, 10) radius 15 (center at 75, 25)
    eval::EvaluatedNode circle_node;
    circle_node.id = "c1";
    circle_node.type_name = "circle";
    circle_node.local_transform = eval::Matrix3x3::translate(60.0, 10.0);
    circle_node.world_transform = circle_node.local_transform;
    circle_node.payload =
        eval::EvaluatedCircle{15.0, eval::EvaluatedColor{0, 255, 0, 255}, std::nullopt};
    scene.nodes.push_back(std::move(circle_node));

    // Blue triangle path at bottom
    eval::EvaluatedNode path_node;
    path_node.id = "p1";
    path_node.type_name = "path";
    path_node.local_transform = eval::Matrix3x3::identity();
    path_node.world_transform = eval::Matrix3x3::identity();
    eval::EvaluatedPath ep;
    ep.commands = {
        {'M', 0, 0, 0, 0, 10, 60},
        {'L', 0, 0, 0, 0, 90, 60},
        {'L', 0, 0, 0, 0, 50, 95},
        {'Z', 0, 0, 0, 0, 10, 60},
    };
    ep.fill = eval::EvaluatedColor{0, 100, 255, 255};
    path_node.payload = std::move(ep);
    scene.nodes.push_back(std::move(path_node));

    auto img_res = render::render_scene(session, scene);
    INFO(img_res.diagnostics().format_all());
    REQUIRE(img_res.ok());

    const auto& img = img_res.value();
    REQUIRE(img.width == 100);
    REQUIRE(img.height == 100);

    // Background corner (2, 2)
    const auto bg = sample_pixel(img, 2, 2);
    CHECK(bg.r == 10);
    CHECK(bg.g == 20);
    CHECK(bg.b == 30);
    CHECK(bg.a == 255);

    // Inside red rect (25, 25)
    const auto red = sample_pixel(img, 25, 25);
    CHECK(red.r == 255);
    CHECK(red.g == 0);
    CHECK(red.b == 0);

    // Inside green circle (75, 25)
    const auto green = sample_pixel(img, 75, 25);
    CHECK(green.r == 0);
    CHECK(green.g == 255);
    CHECK(green.b == 0);

    // Inside blue triangle (50, 75)
    const auto blue = sample_pixel(img, 50, 75);
    CHECK(blue.r == 0);
    CHECK(blue.g == 100);
    CHECK(blue.b == 255);
}

TEST_CASE("Full Flyer fixture renders to valid PNG atomically and reflects palette swaps") {
    render::RenderSession session;
    REQUIRE(session.is_ready());

    auto loaded = loader::load_project(fixtures_dir() / "flyer");
    REQUIRE(loaded.ok());

    // 1. Render default neon-night flyer with real ThorVG text metrics.
    eval::EvalOptions neon_opts;
    neon_opts.text_measurer = &session.text_measurer();
    auto neon_scene = eval::evaluate_project(loaded.value(), neon_opts);
    INFO(neon_scene.diagnostics().format_all());
    REQUIRE(neon_scene.ok());

    auto neon_img = render::render_scene(session, neon_scene.value());
    REQUIRE(neon_img.ok());
    CHECK(neon_img.value().width == 559);
    CHECK(neon_img.value().height == 794);

    // Corner background should be neon-night bg (#0f1021).
    const auto neon_bg = sample_pixel(neon_img.value(), 4, 4);
    CHECK(neon_bg.r == 0x0f);
    CHECK(neon_bg.g == 0x10);
    CHECK(neon_bg.b == 0x21);

    // Save to PNG atomically and verify PNG magic header.
    const std::filesystem::path out_png =
        std::filesystem::temp_directory_path() / "codlustrator_stage05_flyer_neon.png";
    std::error_code ec;
    std::filesystem::remove(out_png, ec);

    auto saved = render::save_image_png(session, neon_img.value(), out_png);
    INFO(saved.diagnostics().format_all());
    REQUIRE(saved.ok());
    REQUIRE(std::filesystem::exists(out_png));
    CHECK(std::filesystem::file_size(out_png) > 1000);

    {
        std::ifstream f(out_png, std::ios::binary);
        std::array<unsigned char, 8> sig{};
        f.read(reinterpret_cast<char*>(sig.data()), 8);
        CHECK(sig[0] == 0x89);
        CHECK(sig[1] == 'P');
        CHECK(sig[2] == 'N');
        CHECK(sig[3] == 'G');
        CHECK(sig[4] == 0x0D);
        CHECK(sig[5] == 0x0A);
        CHECK(sig[6] == 0x1A);
        CHECK(sig[7] == 0x0A);
    }
    std::filesystem::remove(out_png, ec);

    // 2. Render warm-paper theme and confirm visual palette change.
    eval::EvalOptions warm_opts;
    warm_opts.palette_override = "@palettes/warm-paper";
    warm_opts.text_measurer = &session.text_measurer();
    auto warm_scene = eval::evaluate_project(loaded.value(), warm_opts);
    REQUIRE(warm_scene.ok());

    auto warm_img = render::render_scene(session, warm_scene.value());
    REQUIRE(warm_img.ok());
    const auto warm_bg = sample_pixel(warm_img.value(), 4, 4);
    CHECK(warm_bg.r == 0xfa);
    CHECK(warm_bg.g == 0xf5);
    CHECK(warm_bg.b == 0xeb);
}

TEST_CASE("Renderer rasterizes linear, radial, conic, freeform, and mesh gradients accurately") {
    render::RenderSession session;
    REQUIRE(session.is_ready());

    const std::filesystem::path tmp_dir =
        std::filesystem::temp_directory_path() / "codlustrator_stage10_render";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    std::filesystem::create_directories(tmp_dir / "art");

    auto write_f = [&](const std::filesystem::path& rel, const std::string& content) {
        std::filesystem::create_directories((tmp_dir / rel).parent_path());
        std::ofstream out(tmp_dir / rel, std::ios::out | std::ios::binary);
        out << content;
    };

    write_f("project.toon", "name: grad-render\nentries:\n  default: @art/main\n");
    write_f("art/main.toon", R"(kind: scene
artboard:
  width: 300px
  height: 200px
  background: #000000
nodes:
  - id: lin_box
    type: rect
    x: 0px
    y: 0px
    width: 100px
    height: 100px
    fill:
      type: linear
      angle: 0deg
      stops[2]{offset,color}:
        0%,#ff0000
        100%,#0000ff

  - id: rad_box
    type: rect
    x: 100px
    y: 0px
    width: 100px
    height: 100px
    fill:
      type: radial
      center: [50%, 50%]
      r: 50%
      stops[2]{offset,color}:
        0%,#00ff00
        100%,#0000ff

  - id: conic_box
    type: rect
    x: 200px
    y: 0px
    width: 100px
    height: 100px
    fill:
      type: conic
      center: [50%, 50%]
      angle: 0deg
      stops[3]{offset,color}:
        0%,#ff0000
        50%,#00ff00
        100%,#0000ff

  - id: ff_circle
    type: circle
    x: 0px
    y: 100px
    r: 50px
    fill:
      type: freeform
      points[2]{x,y,color}:
        20%,50%,#ff0000
        80%,50%,#0000ff
    stroke:
      color: #ffffff
      width: 4px

  - id: mesh_box
    type: rect
    x: 100px
    y: 100px
    width: 100px
    height: 100px
    rx: 12px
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
    stroke:
      color:
        type: linear
        angle: 0deg
        stops[2]{offset,color}:
          0%,#ff00ff
          100%,#00ffff
      width: 4px
)");

    auto loaded = loader::load_project(tmp_dir);
    INFO(loaded.diagnostics().format_all());
    REQUIRE(loaded.ok());

    auto evaluated = eval::evaluate_project(loaded.value());
    INFO(evaluated.diagnostics().format_all());
    REQUIRE(evaluated.ok());

    auto rendered = render::render_scene(session, evaluated.value());
    INFO(rendered.diagnostics().format_all());
    REQUIRE(rendered.ok());
    const auto& img = rendered.value();
    REQUIRE(img.width == 300);
    REQUIRE(img.height == 200);

    // 1. Linear: left edge red, right edge blue, middle blended
    const auto lin_l = sample_pixel(img, 5, 50);
    const auto lin_m = sample_pixel(img, 50, 50);
    const auto lin_r = sample_pixel(img, 95, 50);
    CHECK(lin_l.r > 220);
    CHECK(lin_l.b < 35);
    CHECK(lin_r.b > 220);
    CHECK(lin_r.r < 35);
    CHECK(lin_m.r > 100);
    CHECK(lin_m.b > 100);

    // 2. Radial: center green, corner blue
    const auto rad_c = sample_pixel(img, 150, 50);
    const auto rad_e = sample_pixel(img, 102, 2);
    CHECK(rad_c.g > 220);
    CHECK(rad_e.b > 220);

    // 3. Conic: 3 o'clock (right of center) near red, 9 o'clock (left of center) near green
    const auto con_r = sample_pixel(img, 285, 52);
    const auto con_l = sample_pixel(img, 215, 50);
    CHECK(con_r.r > 180);
    CHECK(con_l.g > 180);

    // 4. Freeform clipped to circle with white stroke:
    // Corner outside circle (2, 102) remains black background
    const auto ff_out = sample_pixel(img, 2, 102);
    CHECK(ff_out.r == 0);
    CHECK(ff_out.g == 0);
    CHECK(ff_out.b == 0);
    // Left inside circle near red node, right inside circle near blue node
    const auto ff_l = sample_pixel(img, 20, 150);
    const auto ff_r = sample_pixel(img, 80, 150);
    CHECK(ff_l.r > 200);
    CHECK(ff_l.b < 60);
    CHECK(ff_r.b > 200);
    CHECK(ff_r.r < 60);
    // Top stroke pixel (50, 100) is bright white
    const auto ff_stroke = sample_pixel(img, 50, 101);
    CHECK(ff_stroke.r > 200);
    CHECK(ff_stroke.g > 200);
    CHECK(ff_stroke.b > 200);

    // 5. Mesh 2x2 clipped to rounded rect:
    // Top-left inside near red, top-right near green, bottom-left near blue, bottom-right near yellow
    const auto m_tl = sample_pixel(img, 112, 112);
    const auto m_tr = sample_pixel(img, 188, 112);
    const auto m_bl = sample_pixel(img, 112, 188);
    const auto m_br = sample_pixel(img, 188, 188);
    CHECK(m_tl.r > 180);
    CHECK(m_tr.g > 180);
    CHECK(m_bl.b > 180);
    CHECK(m_br.r > 180);
    CHECK(m_br.g > 180);
    // Rounded corner outside clip (101, 101) stays black background
    const auto m_out = sample_pixel(img, 101, 101);
    CHECK(m_out.r < 30);

    // 6. Scale 2.0 renders cleanly without leaks or crashes
    render::RenderOptions opts2;
    opts2.scale = 2.0;
    auto scaled = render::render_scene(session, evaluated.value(), opts2);
    REQUIRE(scaled.ok());
    CHECK(scaled.value().width == 600);
    CHECK(scaled.value().height == 400);

    std::filesystem::remove_all(tmp_dir, ec);
}

TEST_CASE("Renderer supports PNG/JPG/SVG images, shape image fills, dashes, clipping, and masking") {
    render::RenderSession session;
    REQUIRE(session.is_ready());

    const std::filesystem::path tmp_dir =
        std::filesystem::temp_directory_path() / "codlustrator_stage11_render_img";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    std::filesystem::create_directories(tmp_dir / "art");
    std::filesystem::create_directories(tmp_dir / "assets");

    std::filesystem::copy_file(fixtures_dir() / "assets" / "quad.png",
                               tmp_dir / "assets" / "quad.png");
    std::filesystem::copy_file(fixtures_dir() / "assets" / "magenta.jpg",
                               tmp_dir / "assets" / "magenta.jpg");
    std::filesystem::copy_file(fixtures_dir() / "assets" / "box.svg",
                               tmp_dir / "assets" / "box.svg");

    auto write_f = [&](const std::filesystem::path& rel, const std::string& content) {
        std::ofstream out(tmp_dir / rel, std::ios::out | std::ios::binary);
        out << content;
    };

    write_f("project.toon", "name: stage11-img\nentries:\n  default: @art/main\n");
    write_f("art/main.toon", R"(kind: scene
artboard:
  width: 320px
  height: 220px
  background: #000000
nodes:
  - id: png_auto_h
    type: image
    src: @assets/quad.png
    x: 10px
    y: 10px
    width: 80px
    filter: nearest

  - id: jpg_img
    type: image
    src: @assets/magenta.jpg
    x: 100px
    y: 10px
    width: 40px
    height: 40px

  - id: svg_img
    type: image
    src: @assets/box.svg
    x: 150px
    y: 10px
    width: 40px
    height: 40px

  - id: framed_circle
    type: circle
    x: 210px
    y: 10px
    r: 40px
    fill:
      type: image
      src: @assets/quad.png
      fit: cover
      filter: nearest
    stroke:
      color: #ffffff
      width: 4px
      dash: [10px, 10px]

  - id: clipped_grp
    type: group
    x: 10px
    y: 110px
    width: 60px
    height: 60px
    clip: true
    nodes:
      - id: big_red
        type: rect
        x: 0px
        y: 0px
        width: 100px
        height: 100px
        fill: #ff0000

  - id: node_clipped
    type: rect
    x: 90px
    y: 110px
    width: 60px
    height: 60px
    fill: #00ff00
    clip:
      type: circle
      x: 10px
      y: 10px
      r: 20px

  - id: inv_masked
    type: rect
    x: 170px
    y: 110px
    width: 60px
    height: 60px
    fill: #0088ff
    mask:
      method: inv-alpha
      node:
        type: circle
        x: 15px
        y: 15px
        r: 15px
        fill: #ffffff

  - id: blend_base
    type: rect
    x: 250px
    y: 110px
    width: 50px
    height: 50px
    fill: #0000ff

  - id: blend_top
    type: rect
    x: 250px
    y: 110px
    width: 50px
    height: 50px
    fill: #ff0000
    blend: screen
)");

    auto loaded = loader::load_project(tmp_dir);
    INFO(loaded.diagnostics().format_all());
    REQUIRE(loaded.ok());

    eval::EvalOptions opts;
    opts.image_prober = &session.image_prober();
    auto evaluated = eval::evaluate_project(loaded.value(), opts);
    INFO(evaluated.diagnostics().format_all());
    REQUIRE(evaluated.ok());

    auto rendered = render::render_scene(session, evaluated.value());
    INFO(rendered.diagnostics().format_all());
    REQUIRE(rendered.ok());
    const auto& img = rendered.value();

    // 1. PNG auto-height (80x40 at 10,10): 4 quadrants
    const auto q_tl = sample_pixel(img, 20, 20);
    const auto q_tr = sample_pixel(img, 70, 20);
    const auto q_bl = sample_pixel(img, 20, 40);
    const auto q_br = sample_pixel(img, 70, 40);
    CHECK(q_tl.r > 230);
    CHECK(q_tr.g > 230);
    CHECK(q_bl.b > 230);
    CHECK(q_br.r > 230);
    CHECK(q_br.g > 230);
    // Below 80x40 box (y=55) must remain black background
    const auto q_below = sample_pixel(img, 40, 55);
    CHECK(q_below.r == 0);
    CHECK(q_below.g == 0);
    CHECK(q_below.b == 0);

    // 2. JPG magenta at (120, 30)
    const auto jpg_px = sample_pixel(img, 120, 30);
    CHECK(jpg_px.r > 220);
    CHECK(jpg_px.g < 30);
    CHECK(jpg_px.b > 220);

    // 3. SVG cyan at (170, 30)
    const auto svg_px = sample_pixel(img, 170, 30);
    CHECK(svg_px.r < 20);
    CHECK(svg_px.g > 220);
    CHECK(svg_px.b > 220);

    // 4. Framed circle with image fill: corner outside circle stays black, inside shows quadrants
    const auto fc_out = sample_pixel(img, 212, 12);
    CHECK(fc_out.r == 0);
    CHECK(fc_out.g == 0);
    CHECK(fc_out.b == 0);
    const auto fc_tl = sample_pixel(img, 235, 35);
    const auto fc_tr = sample_pixel(img, 265, 35);
    CHECK(fc_tl.r > 200);
    CHECK(fc_tr.g > 200);

    // 5. Clipped group (10..70, 110..170): inside is red, outside (75, 140) is black
    const auto cg_in = sample_pixel(img, 40, 140);
    const auto cg_out = sample_pixel(img, 75, 140);
    CHECK(cg_in.r > 230);
    CHECK(cg_out.r == 0);

    // 6. Node `clip:` circle at (90+10..90+50, 110+10..110+50): center green, corner black
    const auto nc_in = sample_pixel(img, 120, 140);
    const auto nc_out = sample_pixel(img, 93, 113);
    CHECK(nc_in.g > 230);
    CHECK(nc_out.g == 0);

    // 7. Inv-alpha mask punches a hole in center (200, 140), outer corner (175, 115) stays blue
    const auto im_hole = sample_pixel(img, 200, 140);
    const auto im_edge = sample_pixel(img, 175, 115);
    CHECK(im_hole.b < 20);
    CHECK(im_edge.b > 220);

    // 8. Screen blend of red over blue => magenta (#ff00ff)
    const auto bl_px = sample_pixel(img, 275, 135);
    CHECK(bl_px.r > 230);
    CHECK(bl_px.g < 20);
    CHECK(bl_px.b > 230);

    std::filesystem::remove_all(tmp_dir, ec);
}

TEST_CASE("Renderer applies all 5 Stage 11 visual effects with accurate geometry") {
    render::RenderSession session;
    REQUIRE(session.is_ready());

    const std::filesystem::path tmp_dir =
        std::filesystem::temp_directory_path() / "codlustrator_stage11_render_fx";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    std::filesystem::create_directories(tmp_dir / "art");

    auto write_f = [&](const std::filesystem::path& rel, const std::string& content) {
        std::ofstream out(tmp_dir / rel, std::ios::out | std::ios::binary);
        out << content;
    };

    write_f("project.toon", "name: stage11-fx\nentries:\n  default: @art/main\n");
    write_f("art/main.toon", R"(kind: scene
artboard:
  width: 400px
  height: 160px
  background: #000000
nodes:
  - id: ds_box
    type: rect
    x: 20px
    y: 40px
    width: 40px
    height: 40px
    fill: #ffffff
    effects:
      - type: drop_shadow
        color: #ff0000
        opacity: 1.0
        offset: [0px, 14px]
        blur: 4px

  - id: og_box
    type: rect
    x: 100px
    y: 40px
    width: 40px
    height: 40px
    fill: #ffffff
    effects:
      - type: outer_glow
        color: #00ff00
        opacity: 1.0
        blur: 10px

  - id: bl_box
    type: rect
    x: 180px
    y: 40px
    width: 40px
    height: 40px
    fill: #ffffff
    effects:
      - type: blur
        sigma: 6px

  - id: is_box
    type: rect
    x: 260px
    y: 40px
    width: 50px
    height: 50px
    fill: #ffffff
    effects:
      - type: inner_shadow
        color: #000000
        opacity: 1.0
        offset: [0px, 10px]
        blur: 6px

  - id: ig_box
    type: rect
    x: 330px
    y: 40px
    width: 50px
    height: 50px
    fill: #ffffff
    effects:
      - type: inner_glow
        color: #0000ff
        opacity: 1.0
        blur: 10px
)");

    auto loaded = loader::load_project(tmp_dir);
    INFO(loaded.diagnostics().format_all());
    REQUIRE(loaded.ok());

    auto evaluated = eval::evaluate_project(loaded.value());
    INFO(evaluated.diagnostics().format_all());
    REQUIRE(evaluated.ok());

    auto rendered = render::render_scene(session, evaluated.value());
    INFO(rendered.diagnostics().format_all());
    REQUIRE(rendered.ok());
    const auto& img = rendered.value();

    // 1. drop_shadow offset [0, +14]: red shadow appears BELOW (40, 88), NOT above (40, 30)
    const auto ds_below = sample_pixel(img, 40, 88);
    const auto ds_above = sample_pixel(img, 40, 30);
    CHECK(ds_below.r > 120);
    CHECK(ds_below.g < 40);
    CHECK(ds_above.r < 20);

    // 2. outer_glow green: green halo appears on all sides, e.g., above (120, 34) & below (120, 86)
    const auto og_above = sample_pixel(img, 120, 34);
    const auto og_below = sample_pixel(img, 120, 86);
    CHECK(og_above.g > 40);
    CHECK(og_below.g > 40);

    // 3. blur: pixel just outside edge (176, 60) gets partial white bleed
    const auto bl_out = sample_pixel(img, 176, 60);
    CHECK(bl_out.r > 20);
    CHECK(bl_out.r < 240);

    // 4. inner_shadow offset [0, +10]: top interior edge (285, 43) is darker than bottom interior (285, 84)
    const auto is_top = sample_pixel(img, 285, 43);
    const auto is_bot = sample_pixel(img, 285, 84);
    const auto is_out = sample_pixel(img, 285, 34);
    CHECK(is_top.r < 120);
    CHECK(is_bot.r > 200);
    CHECK(is_out.r == 0);

    // 5. inner_glow blue: interior edge (333, 65) has higher blue than red; outside (324, 65) stays black
    const auto ig_edge = sample_pixel(img, 333, 65);
    const auto ig_out = sample_pixel(img, 324, 65);
    CHECK(ig_edge.b > ig_edge.r + 40);
    CHECK(ig_out.b == 0);

    std::filesystem::remove_all(tmp_dir, ec);
}

TEST_CASE("Renderer renders Stage 12 multi-line wrapped text, curved text_path, origin+scale, and cross-subtree anchors") {
    render::RenderSession session;
    REQUIRE(session.is_ready());

    const std::filesystem::path tmp_dir =
        std::filesystem::temp_directory_path() / "codlustrator_stage12_render";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    std::filesystem::create_directories(tmp_dir / "art");
    std::filesystem::create_directories(tmp_dir / "fonts");

    auto write_f = [&](const std::filesystem::path& rel, const std::string& content) {
        std::ofstream out(tmp_dir / rel, std::ios::out | std::ios::binary);
        out << content;
    };

    write_f("project.toon", "name: stage12-render\nentries:\n  default: @art/main\n");
    write_f("fonts/sans.toon", "kind: font\nsource: system\nfamily: DejaVu Sans\nweight: 700\n");
    write_f("art/main.toon", R"(kind: scene
vars:
  box_col: #00ff88
artboard:
  width: 360px
  height: 220px
  background: #000000
nodes:
  - id: para
    type: text
    x: 10px
    y: 10px
    content: "MULTILINE WRAPPED TEXT BLOCK"
    font: @fonts/sans
    size: 18px
    max_width: 120px
    wrap: word
    text_align: center
    line_height: 1.2
    letter_spacing: 1.05
    italic: true
    fill: #ffffff

  - id: arc_txt
    type: text
    content: "CURVED ARC"
    font: @fonts/sans
    size: 20px
    fill: #ff4400
    path: "M 160 160 A 80 80 0 0 1 320 160"
    start_offset: 50%
    text_align: center

  - id: pivot_rect
    type: rect
    x: 40px
    y: 150px
    width: 20px
    height: 20px
    origin: center
    scale: 2.0
    fill: $box_col
    stroke:
      color: fill
      width: 2px
timeline:
  duration: 1.0s
  tracks:
    - target: arc_txt.start_offset
      keyframes[2]{time,value,ease}:
        0.0s,25%,linear
        1.0s,75%,linear
)");

    auto loaded = loader::load_project(tmp_dir);
    INFO(loaded.diagnostics().format_all());
    REQUIRE(loaded.ok());

    auto count_ink = [](const render::ImageBuffer& img, uint32_t x0, uint32_t y0, uint32_t x1,
                        uint32_t y1, auto pred) -> int {
        int cnt = 0;
        for (uint32_t y = y0; y < y1 && y < img.height; ++y) {
            for (uint32_t x = x0; x < x1 && x < img.width; ++x) {
                if (pred(sample_pixel(img, x, y))) ++cnt;
            }
        }
        return cnt;
    };

    // Frame at t=0.0s (start_offset = 25% -> left half of arc)
    eval::EvalOptions o0;
    o0.text_measurer = &session.text_measurer();
    o0.time_sec = 0.0;
    auto ev0 = eval::evaluate_project(loaded.value(), o0);
    INFO(ev0.diagnostics().format_all());
    REQUIRE(ev0.ok());

    // 1. Wrapped multi-line text has measured height > 2 * font_size (36px)
    const auto* para = ev0.value().find_by_id("para");
    REQUIRE(para != nullptr);
    CHECK(para->world_bounds.h > 40.0);

    auto r0 = render::render_scene(session, ev0.value());
    INFO(r0.diagnostics().format_all());
    REQUIRE(r0.ok());

    // Wrapped text ink exists in both top and lower lines
    const int para_ink = count_ink(r0.value(), 10, 10, 140, 110,
                                   [](const PixelRgba& p) { return p.r > 120 && p.g > 120; });
    CHECK(para_ink > 100);

    // 2. origin: center + scale: 2.0 on 20x20 rect at (40, 150) -> covers (30..70, 140..180)
    const auto pr_in = sample_pixel(r0.value(), 34, 144);
    const auto pr_out = sample_pixel(r0.value(), 25, 144);
    CHECK(pr_in.g > 220);
    CHECK(pr_out.g == 0);

    // 3. Curved text at t=0.0s (25%) has orange ink on LEFT half of arc (140..240)
    const int arc_left_t0 = count_ink(r0.value(), 140, 50, 240, 180,
                                      [](const PixelRgba& p) { return p.r > 150 && p.b < 50; });
    CHECK(arc_left_t0 > 40);

    // 4. Frame at t=1.0s (start_offset = 75%) shifts orange ink to RIGHT half of arc (240..350)
    eval::EvalOptions o1;
    o1.text_measurer = &session.text_measurer();
    o1.time_sec = 1.0;
    auto ev1 = eval::evaluate_project(loaded.value(), o1);
    REQUIRE(ev1.ok());
    auto r1 = render::render_scene(session, ev1.value());
    REQUIRE(r1.ok());
    const int arc_right_t1 = count_ink(r1.value(), 240, 50, 355, 180,
                                       [](const PixelRgba& p) { return p.r > 150 && p.b < 50; });
    CHECK(arc_right_t1 > 40);

    std::filesystem::remove_all(tmp_dir, ec);
}

TEST_CASE("render_animation_storyboard produces a valid contact-sheet PNG and rejects static scenes") {
    render::RenderSession session;
    REQUIRE(session.is_ready());

    const std::filesystem::path tmp_dir =
        std::filesystem::temp_directory_path() / "codlustrator_stage13_storyboard";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    std::filesystem::create_directories(tmp_dir / "art");

    auto write_f = [&](const std::filesystem::path& rel, const std::string& content) {
        std::ofstream out(tmp_dir / rel, std::ios::out | std::ios::binary);
        out << content;
    };

    write_f("project.toon", "name: sb\nentries:\n  default: @art/anim\n  still: @art/still\n");
    write_f("art/anim.toon", R"(kind: scene
artboard:
  width: 120px
  height: 80px
  background: #101020
nodes:
  - id: dot
    type: circle
    x: 10px
    y: 25px
    r: 15px
    fill: #ff4488
timeline:
  duration: 2.0s
  tracks:
    - target: dot.x
      keyframes[2]{time,value,ease}:
        0.0s,10px,linear
        2.0s,80px,linear
)");
    write_f("art/still.toon", R"(kind: scene
artboard:
  width: 120px
  height: 80px
  background: #101020
)");

    auto loaded = loader::load_project(tmp_dir);
    REQUIRE(loaded.ok());

    const std::filesystem::path out_png = tmp_dir / "sheet.png";
    render::StoryboardOptions sb_opts;
    sb_opts.cols = 4;
    sb_opts.rows = 2;
    auto res = render::render_animation_storyboard(session, loaded.value(), {}, out_png, sb_opts);
    INFO(res.diagnostics().format_all());
    REQUIRE(res.ok());
    CHECK(res.value() == 8);
    REQUIRE(std::filesystem::exists(out_png));
    CHECK(std::filesystem::file_size(out_png) > 500);

    // Static scene without timeline -> E505
    eval::EvalOptions still_opts;
    still_opts.entry = "still";
    auto bad = render::render_animation_storyboard(session, loaded.value(), still_opts,
                                                   tmp_dir / "bad.png", sb_opts);
    CHECK_FALSE(bad.ok());
    CHECK(bad.diagnostics().format_all().find("E505") != std::string::npos);

    std::filesystem::remove_all(tmp_dir, ec);
}

TEST_CASE("Renderer renders Stage 14 polar/items patterns and watertight animated polymesh with zero ThorVG changes") {
    render::RenderSession session;
    REQUIRE(session.is_ready());

    const std::filesystem::path tmp_dir =
        std::filesystem::temp_directory_path() / "codlustrator_stage14_render";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    std::filesystem::create_directories(tmp_dir / "art");
    std::filesystem::create_directories(tmp_dir / "styles");

    auto write_f = [&](const std::filesystem::path& rel, const std::string& content) {
        std::ofstream out(tmp_dir / rel, std::ios::out | std::ios::binary);
        out << content;
    };

    write_f("project.toon", "name: stage14-render\nentries:\n  default: @art/main\n");
    write_f("styles/facet.toon", "kind: style\nstroke:\n  color: fill\n  width: 0.8px\n");
    write_f("art/dot_comp.toon", R"(kind: component
params:
  col:
    type: Color
bounds:
  width: 20px
  height: 20px
nodes:
  - id: c
    type: circle
    r: 10px
    fill: $col
)");
    write_f("art/main.toon", R"(kind: scene
artboard:
  width: 300px
  height: 200px
  background: #000000
nodes:
  - id: clock_ticks
    type: pattern
    mode: polar
    x: 70px
    y: 100px
    count: 4
    radius: 40px
    start_angle: -90deg
    sweep: 360deg
    align_rotation: true
    node:
      type: rect
      width: 10px
      height: 10px
      origin: center
      fill: #00ff00

  - id: item_dots
    type: pattern
    mode: items
    items[2]{x,col}:
      140px,#ff0000
      170px,#0000ff
    node:
      type: use
      ref: @art/dot_comp
      x: $item.x
      y: 20px
      with:
        col: $item.col

  - id: gem
    type: polymesh
    style: @styles/facet
    vertices[4]{id,x,y}:
      top,240px,40px
      left,200px,100px
      right,280px,100px
      bot,240px,160px
    faces[2]{vertices,fill}:
      "top left right",#ff4488
      "left bot right",#4488ff

timeline:
  duration: 1.0s
  tracks:
    - target: gem.vertices.top.y
      keyframes[2]{time,value,ease}:
        0.0s,40px,linear
        1.0s,80px,linear
)");

    auto loaded = loader::load_project(tmp_dir);
    INFO(loaded.diagnostics().format_all());
    REQUIRE(loaded.ok());

    eval::EvalOptions o0;
    o0.time_sec = 0.0;
    auto ev0 = eval::evaluate_project(loaded.value(), o0);
    INFO(ev0.diagnostics().format_all());
    REQUIRE(ev0.ok());
    auto r0 = render::render_scene(session, ev0.value());
    REQUIRE(r0.ok());

    // 1. Polar clock_ticks: top tick at (70 + 0, 100 - 40) = (70, 60) is green
    const auto tick_top = sample_pixel(r0.value(), 75, 65);
    CHECK(tick_top.g > 200);

    // 2. Items component pattern: red dot at (150, 30), blue dot at (180, 30)
    const auto d0 = sample_pixel(r0.value(), 150, 30);
    const auto d1 = sample_pixel(r0.value(), 180, 30);
    CHECK(d0.r > 220);
    CHECK(d1.b > 220);

    // 3. Watertight polymesh at t=0.0s: upper face pink at (240, 60), lower face blue at (240, 130)
    const auto g_top_t0 = sample_pixel(r0.value(), 240, 60);
    const auto g_bot_t0 = sample_pixel(r0.value(), 240, 130);
    CHECK(g_top_t0.r > 220);
    CHECK(g_bot_t0.b > 220);

    // 4. At t=1.0s, top vertex moved down to y=80 -> (240, 60) is now black background!
    eval::EvalOptions o1;
    o1.time_sec = 1.0;
    auto ev1 = eval::evaluate_project(loaded.value(), o1);
    REQUIRE(ev1.ok());
    auto r1 = render::render_scene(session, ev1.value());
    REQUIRE(r1.ok());
    const auto g_top_t1 = sample_pixel(r1.value(), 240, 60);
    CHECK(g_top_t1.r == 0);
    CHECK(g_top_t1.b == 0);

    std::filesystem::remove_all(tmp_dir, ec);
}

TEST_CASE("Renderer composites translucent blend modes (opacity < 1.0 and alpha() inside effects groups) accurately") {
    render::RenderSession session;
    REQUIRE(session.is_ready());

    const std::filesystem::path tmp_dir =
        std::filesystem::temp_directory_path() / "codlustrator_blend_alpha_render";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    std::filesystem::create_directories(tmp_dir / "art");

    auto write_f = [&](const std::filesystem::path& rel, const std::string& content) {
        std::ofstream out(tmp_dir / rel, std::ios::out | std::ios::binary);
        out << content;
    };

    write_f("project.toon", "name: blend-alpha\nentries:\n  default: @art/main\n");
    write_f("art/main.toon", R"TOON(kind: scene
artboard:
  width: 300px
  height: 120px
  background: #FBF8F3
nodes:
  // Case 1 (hx-flyer): multiply with opacity 0.65 over light cream #FBF8F3
  - id: mult_op
    type: rect
    x: 10px
    y: 10px
    width: 80px
    height: 80px
    fill: #FDE7B2
    opacity: 0.65
    blend: multiply

  // Case 2 (hanging-vine): alpha(#071c12, 0.24) + multiply inside group with drop_shadow
  - id: leaf_group
    type: group
    x: 110px
    y: 10px
    effects:
      - type: drop_shadow
        color: #000000
        opacity: 0.25
        offset: [2px, 4px]
        blur: 4px
    nodes:
      - id: leaf_base
        type: rect
        x: 0px
        y: 0px
        width: 80px
        height: 80px
        fill: #3d9b64
      - id: lower_fold
        type: path
        d: "M 0 0 L 80 0 L 80 80 L 0 80 Z"
        fill: "alpha(#071c12, 0.24)"
        blend: multiply

  // Case 3 (hx-flyer): screen with opacity 0.5 over teal #1A8A9D
  - id: teal_bg
    type: rect
    x: 210px
    y: 10px
    width: 80px
    height: 80px
    fill: #1A8A9D
  - id: screen_op
    type: rect
    x: 210px
    y: 10px
    width: 80px
    height: 80px
    fill: #E85D38
    opacity: 0.5
    blend: screen
)TOON");

    auto loaded = loader::load_project(tmp_dir);
    INFO(loaded.diagnostics().format_all());
    REQUIRE(loaded.ok());
    auto ev = eval::evaluate_project(loaded.value());
    INFO(ev.diagnostics().format_all());
    REQUIRE(ev.ok());
    auto rendered = render::render_scene(session, ev.value());
    INFO(rendered.diagnostics().format_all());
    REQUIRE(rendered.ok());

    // 1. Expected ~(250, 233, 195), NOT dark brown/olive
    const auto p1 = sample_pixel(rendered.value(), 50, 50);
    CHECK(p1.r >= 240);
    CHECK(p1.g >= 220);
    CHECK(p1.b >= 180);

    // 2. Expected ~(47, 122, 78) subtle green shading, NOT solid black (#000000)
    const auto p2 = sample_pixel(rendered.value(), 150, 50);
    CHECK(p2.g >= 100);
    CHECK(p2.g <= 145);
    CHECK(p2.g > p2.r + 40);

    // 3. Expected ~(130, 160, 168) brightened pastel blend, NOT darkened gray
    const auto p3 = sample_pixel(rendered.value(), 250, 50);
    CHECK(p3.r >= 110);
    CHECK(p3.g >= 145);
    CHECK(p3.b >= 155);

    std::filesystem::remove_all(tmp_dir, ec);
}

TEST_CASE("Stage 17: visual debug overlays (--debug-grid, --debug-mesh, --debug-anchors) and storyboard") {
    render::RenderSession session;
    REQUIRE(session.is_ready());

    const std::filesystem::path tmp_dir =
        std::filesystem::temp_directory_path() / "codlustrator_stage17_debug_overlays";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    std::filesystem::create_directories(tmp_dir / "art");

    auto write_f = [&](const std::filesystem::path& rel, const std::string& content) {
        std::ofstream out(tmp_dir / rel, std::ios::out | std::ios::binary);
        out << content;
    };

    write_f("project.toon", "name: debug-ov\nentries:\n  default: @art/main\n");
    write_f("art/main.toon", R"(kind: scene
artboard:
  width: 240px
  height: 180px
  background: #101420
nodes:
  - id: card
    type: rect
    x: 20px
    y: 20px
    width: 80px
    height: 60px
    fill: #203050
    anchors:
      pin_mid: [50%, 50%]
  - id: gem
    type: polymesh
    vertices[4]{id,x,y}:
      top,170px,30px
      left,130px,90px
      right,210px,90px
      bot,170px,150px
    faces[2]{vertices,fill}:
      "top left right",#335577
      "left bot right",#224466
timeline:
  duration: 1.0s
  tracks:
    - target: card.x
      keyframes[2]{time,value,ease}:
        0s,20px,linear
        1s,60px,linear
)");

    auto loaded = loader::load_project(tmp_dir);
    REQUIRE(loaded.ok());
    auto ev = eval::evaluate_project(loaded.value());
    REQUIRE(ev.ok());

    auto count_diff = [](const render::ImageBuffer& a, const render::ImageBuffer& b) -> size_t {
        REQUIRE(a.pixels.size() == b.pixels.size());
        size_t diff = 0;
        for (size_t i = 0; i < a.pixels.size(); ++i) {
            if (a.pixels[i] != b.pixels[i]) ++diff;
        }
        return diff;
    };

    auto base = render::render_scene(session, ev.value());
    REQUIRE(base.ok());

    // 1. --debug-grid
    render::RenderOptions grid_opts;
    grid_opts.debug.grid = true;
    grid_opts.debug.grid_step_px = 50.0;
    auto with_grid = render::render_scene(session, ev.value(), grid_opts);
    REQUIRE(with_grid.ok());
    CHECK(count_diff(base.value(), with_grid.value()) > 500);

    // 2. --debug-mesh
    render::RenderOptions mesh_opts;
    mesh_opts.debug.mesh = true;
    auto with_mesh = render::render_scene(session, ev.value(), mesh_opts);
    REQUIRE(with_mesh.ok());
    CHECK(count_diff(base.value(), with_mesh.value()) > 300);

    // 3. --debug-anchors
    render::RenderOptions anchor_opts;
    anchor_opts.debug.anchors = true;
    auto with_anchors = render::render_scene(session, ev.value(), anchor_opts);
    REQUIRE(with_anchors.ok());
    CHECK(count_diff(base.value(), with_anchors.value()) > 300);

    // 4. Combined overlays at scale = 2.0
    render::RenderOptions scaled_opts;
    scaled_opts.scale = 2.0;
    scaled_opts.debug.grid = true;
    scaled_opts.debug.mesh = true;
    scaled_opts.debug.anchors = true;
    auto with_all_2x = render::render_scene(session, ev.value(), scaled_opts);
    REQUIRE(with_all_2x.ok());
    CHECK(with_all_2x.value().width == 480);
    CHECK(with_all_2x.value().height == 360);

    // 5. Storyboard with debug overlays
    const std::filesystem::path sb_png = tmp_dir / "storyboard_debug.png";
    render::StoryboardOptions sb_opts;
    sb_opts.cols = 2;
    sb_opts.rows = 1;
    sb_opts.debug.grid = true;
    sb_opts.debug.anchors = true;
    eval::EvalOptions eopts;
    auto sb_res = render::render_animation_storyboard(session, loaded.value(), eopts, sb_png, sb_opts);
    REQUIRE(sb_res.ok());
    CHECK(sb_res.value() == 2);
    CHECK(std::filesystem::exists(sb_png));

    std::filesystem::remove_all(tmp_dir, ec);
}

TEST_CASE("Stage 18: deformed/parametric scene renders identically after codlustrator bake") {
    render::RenderSession session;
    REQUIRE(session.is_ready());

    const std::filesystem::path tmp_dir =
        std::filesystem::temp_directory_path() / "codlustrator_stage18_bake_pixel";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    std::filesystem::create_directories(tmp_dir / "art");

    auto write_f = [&](const std::filesystem::path& rel, const std::string& content) {
        std::ofstream out(tmp_dir / rel, std::ios::out | std::ios::binary);
        out << content;
    };

    write_f("project.toon", "name: stage18-px\nentries:\n  default: @art/main\n");
    write_f("art/main.toon", R"TOON(kind: scene
artboard:
  width: 240px
  height: 240px
  background: #0d1117
nodes:
  - id: stem
    type: path
    curve: smooth
    points[3]{id,x,y}:
      p0,80px,20px
      p1,90px,120px
      p2,80px,220px
    stroke:
      color: #44dd88
      width: 6px
    deform:
      - type: sway
        amplitude: 35px
        anchor: start
        axis: x
  - id: dots
    type: pattern
    mode: path
    count: 4
    path: #stem
    node:
      type: circle
      r: 8px
      fill: #ff5588
  - id: banner
    type: rect
    x: 130px
    y: 40px
    width: 80px
    height: 140px
    rx: 12px
    fill: #3388ff
    deform:
      - type: bend
        angle: 25deg
        axis: y
        anchor: center
      - type: bulge
        amount: 0.25
        axis: y
        center: 0.5
)TOON");

    auto loaded = loader::load_project(tmp_dir);
    INFO(loaded.diagnostics().format_all());
    REQUIRE(loaded.ok());
    auto ev_live = eval::evaluate_project(loaded.value());
    INFO(ev_live.diagnostics().format_all());
    REQUIRE(ev_live.ok());
    auto img_live = render::render_scene(session, ev_live.value());
    REQUIRE(img_live.ok());

    // Bake whole scene and render it back
    bake::BakeOptions bake_opts;
    bake_opts.parts_dir_name = "baked";
    auto baked = bake::bake_scene(ev_live.value(), bake_opts);
    INFO(baked.diagnostics().format_all());
    REQUIRE(baked.ok());
    for (const auto& ef : baked.value().extra_files) {
        std::filesystem::create_directories((tmp_dir / "art" / ef.rel_path).parent_path());
        write_f(std::filesystem::path("art") / ef.rel_path, ef.content);
    }
    write_f("art/baked.toon", baked.value().main_content);

    auto loaded_baked = loader::load_project(tmp_dir);
    INFO(loaded_baked.diagnostics().format_all());
    REQUIRE(loaded_baked.ok());
    eval::EvalOptions bo;
    bo.entry = "@art/baked";
    auto ev_baked = eval::evaluate_project(loaded_baked.value(), bo);
    INFO(ev_baked.diagnostics().format_all());
    REQUIRE(ev_baked.ok());
    auto img_baked = render::render_scene(session, ev_baked.value());
    REQUIRE(img_baked.ok());

    REQUIRE(img_live.value().width == img_baked.value().width);
    REQUIRE(img_live.value().height == img_baked.value().height);

    // Compare pixels within anti-aliasing tolerance
    size_t significant_diff = 0;
    const size_t total_px = static_cast<size_t>(img_live.value().width) *
                            static_cast<size_t>(img_live.value().height);
    for (uint32_t y = 0; y < img_live.value().height; ++y) {
        for (uint32_t x = 0; x < img_live.value().width; ++x) {
            const auto a = sample_pixel(img_live.value(), x, y);
            const auto b = sample_pixel(img_baked.value(), x, y);
            const int dr = std::abs(static_cast<int>(a.r) - static_cast<int>(b.r));
            const int dg = std::abs(static_cast<int>(a.g) - static_cast<int>(b.g));
            const int db = std::abs(static_cast<int>(a.b) - static_cast<int>(b.b));
            if (dr > 12 || dg > 12 || db > 12) {
                ++significant_diff;
            }
        }
    }
    // Less than 0.5% AA edge pixels differ
    CHECK(static_cast<double>(significant_diff) / static_cast<double>(total_px) < 0.005);

    std::filesystem::remove_all(tmp_dir, ec);
}

TEST_CASE("Stage 16: ThorVG curved text_baseline/baseline_offset pixel shift and real max_height overflow") {
    render::RenderSession session;
    REQUIRE(session.is_ready());

    const std::filesystem::path tmp_dir =
        std::filesystem::temp_directory_path() / "codlustrator_stage16_render";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    std::filesystem::create_directories(tmp_dir / "art");
    std::filesystem::create_directories(tmp_dir / "fonts");

    auto write_f = [&](const std::filesystem::path& rel, const std::string& content) {
        std::ofstream out(tmp_dir / rel, std::ios::out | std::ios::binary);
        out << content;
    };

    write_f("project.toon", "name: stage16-px\nentries:\n  default: @art/main\n");
    write_f("fonts/sans.toon", "kind: font\nsource: system\nfamily: DejaVu Sans\nweight: 700\n");

    auto render_baseline = [&](const std::string& baseline_props) -> double {
        write_f("art/main.toon",
                "kind: scene\nartboard:\n  width: 240px\n  height: 200px\n  background: #000000\n"
                "nodes:\n  - id: lbl\n    type: text\n    content: \"HELLO\"\n"
                "    font: @fonts/sans\n    size: 36px\n    fill: #ffffff\n"
                "    path: \"M 20 100 L 220 100\"\n    text_align: center\n"
                "    start_offset: 50%\n" +
                    baseline_props);
        auto loaded = loader::load_project(tmp_dir);
        REQUIRE(loaded.ok());
        eval::EvalOptions eopts;
        eopts.text_measurer = &session.text_measurer();
        auto ev = eval::evaluate_project(loaded.value(), eopts);
        REQUIRE(ev.ok());
        auto img = render::render_scene(session, ev.value());
        REQUIRE(img.ok());

        double sum_y = 0.0;
        double count = 0.0;
        for (uint32_t y = 0; y < img.value().height; ++y) {
            for (uint32_t x = 0; x < img.value().width; ++x) {
                const auto p = sample_pixel(img.value(), x, y);
                if (p.r > 128) {
                    sum_y += static_cast<double>(y);
                    count += 1.0;
                }
            }
        }
        REQUIRE(count > 50.0);
        return sum_y / count;
    };

    const double cy_bottom = render_baseline("    text_baseline: bottom\n");
    const double cy_alpha = render_baseline("    text_baseline: alphabetic\n");
    const double cy_middle = render_baseline("    text_baseline: middle\n");
    const double cy_top = render_baseline("    text_baseline: top\n");
    const double cy_shift_up =
        render_baseline("    text_baseline: middle\n    baseline_offset: 18px\n");

    // In screen Y (+down): bottom sits highest (smallest Y), top hangs lowest (largest Y).
    CHECK(cy_bottom < cy_alpha);
    CHECK(cy_alpha < cy_middle);
    CHECK(cy_middle < cy_top);
    CHECK(cy_shift_up < cy_middle - 14.0);

    // Real ThorVG wrapped text max_height overflow measurement
    write_f("art/main.toon", R"TOON(kind: scene
artboard:
  width: 300px
  height: 300px
nodes:
  - id: overflow_txt
    type: text
    content: "This is a long wrapped paragraph that definitely exceeds a small max height box."
    font: @fonts/sans
    size: 20px
    max_width: 120px
    max_height: 30px
    wrap: word
  - id: fit_txt
    type: text
    content: "Short"
    font: @fonts/sans
    size: 20px
    max_width: 200px
    max_height: 120px
    wrap: word
)TOON");
    auto loaded_txt = loader::load_project(tmp_dir);
    REQUIRE(loaded_txt.ok());
    eval::EvalOptions topts;
    topts.text_measurer = &session.text_measurer();
    auto ev_txt = eval::evaluate_project(loaded_txt.value(), topts);
    REQUIRE(ev_txt.ok());
    const auto& ov_t = std::get<eval::EvaluatedText>(ev_txt.value().find_by_id("overflow_txt")->payload);
    const auto& fit_t = std::get<eval::EvaluatedText>(ev_txt.value().find_by_id("fit_txt")->payload);
    CHECK(ov_t.measured_height > ov_t.max_height);
    CHECK(fit_t.measured_height <= fit_t.max_height);

    std::filesystem::remove_all(tmp_dir, ec);
}

TEST_CASE("Stage 19 renders stroke order, align, miter_limit, trimpath, and expanded brushes") {
    const auto tmp_dir = std::filesystem::temp_directory_path() / "codl_stage19_render";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    auto write_f = [&](const std::filesystem::path& rel, const std::string& content) {
        std::filesystem::create_directories((tmp_dir / rel).parent_path());
        std::ofstream f(tmp_dir / rel, std::ios::binary);
        f << content;
    };
    write_f("project.toon", "name: s19r\nentries:\n  default: @art/main\n");

    render::RenderSession session;
    REQUIRE(session.is_ready());

    auto render_toon = [&](const std::string& scene_src, double t_sec = 0.0) -> render::ImageBuffer {
        write_f("art/main.toon", scene_src);
        auto loaded = loader::load_project(tmp_dir);
        INFO(loaded.diagnostics().format_all());
        REQUIRE(loaded.ok());
        eval::EvalOptions eopts;
        eopts.time_sec = t_sec;
        auto ev = eval::evaluate_project(loaded.value(), eopts);
        INFO(ev.diagnostics().format_all());
        REQUIRE(ev.ok());
        auto img = render::render_scene(session, ev.value());
        INFO(img.diagnostics().format_all());
        REQUIRE(img.ok());
        return img.take_value();
    };

    auto px_rgba = [](const render::ImageBuffer& img, int x, int y) {
        const uint32_t p = img.pixels[static_cast<size_t>(y) * img.width + static_cast<size_t>(x)];
        struct C { uint8_t r, g, b, a; };
        return C{static_cast<uint8_t>(p & 0xFFu), static_cast<uint8_t>((p >> 8) & 0xFFu),
                 static_cast<uint8_t>((p >> 16) & 0xFFu), static_cast<uint8_t>((p >> 24) & 0xFFu)};
    };

    // 1. stroke.order: over vs under on filled rect (check inner border pixel x=54, y=100)
    const auto img_over = render_toon(R"(kind: scene
artboard:
  width: 200px
  height: 200px
nodes:
  - type: rect
    x: 50px
    y: 50px
    width: 100px
    height: 100px
    fill: #00ff00
    stroke: { color: #ff0000, width: 20px, order: over }
)");
    const auto img_under = render_toon(R"(kind: scene
artboard:
  width: 200px
  height: 200px
nodes:
  - type: rect
    x: 50px
    y: 50px
    width: 100px
    height: 100px
    fill: #00ff00
    stroke: { color: #ff0000, width: 20px, order: under }
)");
    CHECK(px_rgba(img_over, 54, 100).r > 200);
    CHECK(px_rgba(img_under, 54, 100).g > 200);
    CHECK(px_rgba(img_under, 45, 100).r > 200);

    // 2. stroke.align: inside vs outside (opaque & transparent fill)
    const auto img_in = render_toon(R"(kind: scene
artboard:
  width: 200px
  height: 200px
nodes:
  - type: rect
    x: 50px
    y: 50px
    width: 100px
    height: 100px
    fill: #00ff00
    stroke: { color: #0000ff, width: 12px, align: inside }
)");
    CHECK(px_rgba(img_in, 48, 100).a == 0);   // zero bleed outside
    CHECK(px_rgba(img_in, 55, 100).b > 200);  // full 12px inside
    CHECK(px_rgba(img_in, 100, 100).g > 200); // center stays green

    const auto img_out_empty = render_toon(R"(kind: scene
artboard:
  width: 200px
  height: 200px
nodes:
  - type: rect
    x: 50px
    y: 50px
    width: 100px
    height: 100px
    stroke: { color: #0000ff, width: 12px, align: outside }
)");
    CHECK(px_rgba(img_out_empty, 45, 100).b > 200); // stroke outside
    CHECK(px_rgba(img_out_empty, 55, 100).a == 0);  // interior completely masked out

    // 3. stroke.align: left vs right on horizontal open line (left = UP/-Y, right = DOWN/+Y)
    const auto img_left = render_toon(R"(kind: scene
artboard:
  width: 200px
  height: 200px
nodes:
  - type: line
    x1: 20px
    y1: 100px
    x2: 180px
    y2: 100px
    stroke: { color: #ff0000, width: 16px, align: left }
)");
    const auto img_right = render_toon(R"(kind: scene
artboard:
  width: 200px
  height: 200px
nodes:
  - type: line
    x1: 20px
    y1: 100px
    x2: 180px
    y2: 100px
    stroke: { color: #ff0000, width: 16px, align: right }
)");
    CHECK(px_rgba(img_left, 100, 90).r > 200);
    CHECK(px_rgba(img_left, 100, 108).a == 0);
    CHECK(px_rgba(img_right, 100, 110).r > 200);
    CHECK(px_rgba(img_right, 100, 92).a == 0);

    // 4. trim_start / trim_end on filled rect preserves fill 100% while trimming stroke
    const auto img_trim = render_toon(R"(kind: scene
artboard:
  width: 200px
  height: 200px
nodes:
  - type: rect
    x: 50px
    y: 50px
    width: 100px
    height: 100px
    fill: #00ff00
    stroke: { color: #ff0000, width: 10px, trim_start: 0%, trim_end: 25% }
)");
    // ThorVG appendRect starts at top-right (x+w, y) going CW down the right edge first.
    CHECK(px_rgba(img_trim, 150, 100).r > 200); // right edge (0%..25%) stroked
    CHECK(px_rgba(img_trim, 47, 100).a == 0);   // left edge (50%..75%) untrimmed stroke absent
    CHECK(px_rgba(img_trim, 52, 100).r < 30);   // left inner edge stays unstroked
    CHECK(px_rgba(img_trim, 100, 100).g > 200); // center fill completely intact!

    // Zero-length trim draws no stroke pixels
    const auto img_trim0 = render_toon(R"(kind: scene
artboard:
  width: 200px
  height: 200px
nodes:
  - type: line
    x1: 20px
    y1: 100px
    x2: 180px
    y2: 100px
    stroke: { color: #ff0000, width: 12px, trim_start: 20%, trim_end: 20% }
)");
    int non_zero = 0;
    for (uint32_t p : img_trim0.pixels) {
        if ((p >> 24) > 0) ++non_zero;
    }
    CHECK(non_zero == 0);

    // 5. miter_limit: low limit bevels sharp spike, high limit extends it
    const auto miter_scene = [](const char* ml) {
        return std::string(R"(kind: scene
artboard:
  width: 200px
  height: 200px
nodes:
  - type: path
    d: "M 40 160 L 100 60 L 160 160"
    stroke: { color: #000000, width: 18px, join: miter, miter_limit: )") +
               ml + " }\n";
    };
    const auto img_m_low = render_toon(miter_scene("1.2"));
    const auto img_m_high = render_toon(miter_scene("10.0"));
    int top_low = 200, top_high = 200;
    for (int y = 0; y < 200; ++y) {
        if (px_rgba(img_m_low, 100, y).a > 128 && top_low == 200) top_low = y;
        if (px_rgba(img_m_high, 100, y).a > 128 && top_high == 200) top_high = y;
    }
    CHECK(top_high < top_low - 5);

    // 6. Calligraphic brush width anisotropy (horizontal vs vertical)
    const auto img_cal = render_toon(R"(kind: scene
artboard:
  width: 200px
  height: 200px
nodes:
  - type: line
    x1: 20px
    y1: 60px
    x2: 180px
    y2: 60px
    stroke: { color: #000000, width: 24px, brush: @std/brushes/calligraphy_45 }
  - type: line
    x1: 40px
    y1: 140px
    x2: 160px
    y2: 20px
    stroke: { color: #000000, width: 24px, brush: @std/brushes/calligraphy_45 }
)");
    int cal_px = 0;
    for (uint32_t p : img_cal.pixels) {
        if ((p >> 24) > 128) ++cal_px;
    }
    CHECK(cal_px > 500);

    // 7. Art brush repeat + animated cartoon_boil + gradient stroke + drop_shadow
    const std::string boil_scene = R"TOON(kind: scene
artboard:
  width: 260px
  height: 160px
nodes:
  - type: path
    d: "M 20 80 C 80 20 180 140 240 80"
    stroke:
      width: 16px
      brush: @std/brushes/cartoon_boil
      brush_variant: "floor($time * 8)"
      color:
        type: linear
        angle: 0deg
        stops[2]{offset,color}:
          0%,#ff3366
          100%,#3366ff
    effects:
      - type: drop_shadow
        color: #000000
        opacity: 0.4
        offset: [0px, 6px]
        blur: 6px
)TOON";
    const auto img_b0 = render_toon(boil_scene, 0.0);
    const auto img_b1 = render_toon(boil_scene, 0.15);
    int diff_px = 0;
    for (size_t i = 0; i < img_b0.pixels.size(); ++i) {
        if (img_b0.pixels[i] != img_b1.pixels[i]) ++diff_px;
    }
    CHECK(diff_px > 20);

    // 8. Tapered width_profile & dry_brush repeat
    const auto img_brushes = render_toon(R"(kind: scene
artboard:
  width: 260px
  height: 160px
nodes:
  - type: line
    x1: 20px
    y1: 50px
    x2: 240px
    y2: 50px
    stroke: { color: #000000, width: 14px, brush: @std/brushes/taper }
  - type: line
    x1: 20px
    y1: 110px
    x2: 240px
    y2: 110px
    stroke: { color: #222222, width: 18px, brush: @std/brushes/dry_brush }
)");
    CHECK(px_rgba(img_brushes, 130, 50).a > 200);
    CHECK(px_rgba(img_brushes, 22, 50).a < 180);
    CHECK(px_rgba(img_brushes, 130, 110).a > 128);

    std::filesystem::remove_all(tmp_dir, ec);
}

TEST_CASE("Stage 20 renders live clip #node_id, fill_rule evenodd, halftone, hatch, and grain") {
    const auto tmp_dir = std::filesystem::temp_directory_path() / "codlustrator_stage20_render";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    std::filesystem::create_directories(tmp_dir / "art");
    std::filesystem::create_directories(tmp_dir / "fonts");

    auto write_f = [&](const std::string& rel, const std::string& content) {
        std::filesystem::create_directories((tmp_dir / rel).parent_path());
        std::ofstream f(tmp_dir / rel, std::ios::binary);
        f << content;
    };
    write_f("project.toon", "name: s20r\nentries:\n  default: @art/main\n");
    write_f("fonts/sans.toon", "kind: font\nsource: system\nfamily: DejaVu Sans\nweight: 700\n");

    render::RenderSession session;
    REQUIRE(session.is_ready());

    auto render_toon = [&](const std::string& scene_src,
                           double scale = 1.0) -> render::ImageBuffer {
        write_f("art/main.toon", scene_src);
        auto loaded = loader::load_project(tmp_dir);
        INFO(loaded.diagnostics().format_all());
        REQUIRE(loaded.ok());
        auto ev = eval::evaluate_project(loaded.value());
        INFO(ev.diagnostics().format_all());
        REQUIRE(ev.ok());
        render::RenderOptions ropts;
        ropts.scale = scale;
        auto img = render::render_scene(session, ev.value(), ropts);
        INFO(img.diagnostics().format_all());
        REQUIRE(img.ok());
        return img.take_value();
    };

    auto px_rgba = [](const render::ImageBuffer& img, int x, int y) {
        const uint32_t p = img.pixels[static_cast<size_t>(y) * img.width + static_cast<size_t>(x)];
        struct C { uint8_t r, g, b, a; };
        return C{static_cast<uint8_t>(p & 0xFFu), static_cast<uint8_t>((p >> 8) & 0xFFu),
                 static_cast<uint8_t>((p >> 16) & 0xFFu), static_cast<uint8_t>((p >> 24) & 0xFFu)};
    };

    // 1. Live clip: #base on a transformed + deformed shape
    const auto img_clip = render_toon(R"(kind: scene
artboard:
  width: 200px
  height: 200px
nodes:
  - id: base
    type: rect
    x: 40px
    y: 40px
    width: 100px
    height: 100px
    fill: #00ff00
    deform:
      - type: skew
        angle: 15deg
        axis: x
        anchor: start
  - id: shading
    type: group
    clip: #base
    nodes:
      - type: rect
        x: 0px
        y: 0px
        width: 200px
        height: 200px
        fill: #ff0000
)");
    CHECK(px_rgba(img_clip, 90, 90).r > 220);
    CHECK(px_rgba(img_clip, 90, 90).g < 30);
    CHECK(px_rgba(img_clip, 10, 10).a == 0);
    CHECK(px_rgba(img_clip, 190, 190).a == 0);

    // 2. fill_rule: nonzero vs evenodd on concentric CW subpaths + clip honoring hole
    const auto img_nz = render_toon(R"(kind: scene
artboard: { width: 120px, height: 120px }
nodes:
  - id: donut
    type: path
    fill_rule: nonzero
    fill: #0000ff
    d: "M 10 10 H 110 V 110 H 10 Z M 35 35 H 85 V 85 H 35 Z"
)");
    const auto img_eo = render_toon(R"(kind: scene
artboard: { width: 120px, height: 120px }
nodes:
  - id: donut
    type: path
    fill_rule: evenodd
    fill: #0000ff
    d: "M 10 10 H 110 V 110 H 10 Z M 35 35 H 85 V 85 H 35 Z"
  - id: overlay
    type: rect
    width: 120px
    height: 120px
    fill: #ff0000
    clip: #donut
)");
    CHECK(px_rgba(img_nz, 60, 60).b > 220);  // nonzero fills inner CW subpath
    CHECK(px_rgba(img_eo, 20, 60).r > 220);  // evenodd ring clipped red
    CHECK(px_rgba(img_eo, 60, 60).a == 0);   // evenodd hole stays strictly transparent

    // 3. Halftone uniform (circle/diamond/square) at scale 1 and 2 + linear & radial fade + text & background
    auto count_ink = [](const render::ImageBuffer& img, int x0, int y0, int x1, int y1) {
        int n = 0;
        for (int y = y0; y < y1; ++y) {
            for (int x = x0; x < x1; ++x) {
                const uint32_t p =
                    img.pixels[static_cast<size_t>(y) * img.width + static_cast<size_t>(x)];
                if (((p >> 24) & 0xFFu) > 128 && (p & 0xFFu) < 100) ++n;
            }
        }
        return n;
    };

    const auto img_ht_fade = render_toon(R"(kind: scene
artboard:
  width: 200px
  height: 120px
  background:
    type: halftone
    color: #cccccc
    background: #ffffff
    spacing: 12px
    angle: 0deg
    shape: square
    radius: 25%
nodes:
  - type: rect
    width: 200px
    height: 80px
    fill:
      type: halftone
      color: #000000
      spacing: 10px
      angle: 0deg
      shape: circle
      radius_from: 48%
      radius_to: 10%
      fade_angle: 0deg
  - type: text
    x: 10px
    y: 80px
    content: "TONE"
    font: @fonts/sans
    size: 36px
    fill:
      type: halftone
      color: #111111
      spacing: 6px
      shape: diamond
      radius: 35%
)");
    const int left_ink = count_ink(img_ht_fade, 0, 0, 80, 80);
    const int right_ink = count_ink(img_ht_fade, 120, 0, 200, 80);
    CHECK(left_ink > right_ink * 2);
    CHECK(px_rgba(img_ht_fade, 195, 115).a == 255); // background halftone rendered

    const auto img_ht_2x = render_toon(R"(kind: scene
artboard: { width: 100px, height: 100px }
nodes:
  - type: rect
    width: 100px
    height: 100px
    fill:
      type: halftone
      color: #000000
      spacing: 10px
      angle: 0deg
      radius: 30%
)",
                                       2.0);
    CHECK(img_ht_2x.width == 200);
    CHECK(img_ht_2x.height == 200);
    CHECK(count_ink(img_ht_2x, 0, 0, 200, 200) > 1000);

    // 4. Hatch parallel, cross-hatch, and deterministic jitter + seed
    auto make_hatch_scene = [](const std::string& extra) {
        return R"(kind: scene
artboard: { width: 100px, height: 100px }
nodes:
  - type: rect
    width: 100px
    height: 100px
    fill:
      type: hatch
      color: #000000
      spacing: 10px
      line_width: 2px
      angle: 45deg
)" + extra;
    };
    const auto img_h_par = render_toon(make_hatch_scene(""));
    const auto img_h_cross = render_toon(make_hatch_scene("      cross_angle: -45deg\n"));
    CHECK(count_ink(img_h_cross, 0, 0, 100, 100) > count_ink(img_h_par, 0, 0, 100, 100));

    const auto img_h_j1a =
        render_toon(make_hatch_scene("      jitter: 1.5\n      seed: 42\n"));
    const auto img_h_j1b =
        render_toon(make_hatch_scene("      jitter: 1.5\n      seed: 42\n"));
    const auto img_h_j2 =
        render_toon(make_hatch_scene("      jitter: 1.5\n      seed: 99\n"));
    CHECK(img_h_j1a.pixels == img_h_j1b.pixels);
    CHECK(img_h_j1a.pixels != img_h_j2.pixels);

    // 5. Grain effect: deterministic, alpha-masked, monochrome vs RGB, all blend modes
    auto make_grain_scene = [](const std::string& opts) {
        return R"(kind: scene
artboard: { width: 120px, height: 120px }
nodes:
  - type: rect
    x: 20px
    y: 20px
    width: 80px
    height: 80px
    fill: #808080
    effects:
      - type: grain
)" + opts;
    };
    const auto img_g1a =
        render_toon(make_grain_scene("        amount: 0.6\n        seed: 7\n        blend: overlay\n"));
    const auto img_g1b =
        render_toon(make_grain_scene("        amount: 0.6\n        seed: 7\n        blend: overlay\n"));
    const auto img_g2 =
        render_toon(make_grain_scene("        amount: 0.6\n        seed: 8\n        blend: overlay\n"));
    const auto img_g_rgb = render_toon(make_grain_scene(
        "        amount: 0.6\n        seed: 7\n        monochrome: false\n        blend: soft-light\n"));
    const auto img_g_mul = render_toon(
        make_grain_scene("        amount: 0.6\n        seed: 7\n        blend: multiply\n"));

    CHECK(img_g1a.pixels == img_g1b.pixels);
    CHECK(img_g1a.pixels != img_g2.pixels);
    // Transparent border outside node MUST stay strictly zero
    for (int y = 0; y < 12; ++y) {
        for (int x = 0; x < 120; ++x) {
            CHECK(img_g1a.pixels[static_cast<size_t>(y) * 120 + static_cast<size_t>(x)] == 0u);
        }
    }
    // Monochrome gray stays R==G==B; RGB differs in at least one pixel
    bool mono_ok = true;
    bool rgb_diff = false;
    bool mul_darker = false;
    int sum_base_gray = 0;
    int sum_mul_gray = 0;
    for (int y = 30; y < 90; ++y) {
        for (int x = 30; x < 90; ++x) {
            const auto cm = px_rgba(img_g1a, x, y);
            if (!(cm.r == cm.g && cm.g == cm.b)) mono_ok = false;
            const auto cr = px_rgba(img_g_rgb, x, y);
            if (cr.r != cr.g || cr.g != cr.b) rgb_diff = true;
            sum_base_gray += 128;
            sum_mul_gray += px_rgba(img_g_mul, x, y).r;
        }
    }
    if (sum_mul_gray < sum_base_gray) mul_darker = true;
    CHECK(mono_ok);
    CHECK(rgb_diff);
    CHECK(mul_darker);

    std::filesystem::remove_all(tmp_dir, ec);
}

TEST_CASE("Render: warped mesh boundary edge clamping and exact GIF centisecond timing") {
    using namespace codlustrator::eval;
    using namespace codlustrator::render;

    SUBCASE("Warped 3x3 mesh smoothly interpolates pixels outside pulled-in perimeter edge") {
        EvaluatedMeshGradient mg;
        mg.rows = 3;
        mg.cols = 3;
        mg.interpolation = codlustrator::ir::MeshInterpolation::Linear;
        // Pull top-center (50, 0) down to (50, 30) so (50, 5) lies outside the warped boundary.
        mg.points = {
            {0.0, 0.0, {255, 0, 0, 255}},   {50.0, 30.0, {0, 255, 0, 255}}, {100.0, 0.0, {0, 0, 255, 255}},
            {0.0, 50.0, {255, 0, 0, 255}},  {50.0, 50.0, {0, 255, 0, 255}}, {100.0, 50.0, {0, 0, 255, 255}},
            {0.0, 100.0, {255, 0, 0, 255}}, {50.0, 100.0, {0, 255, 0, 255}},{100.0, 100.0, {0, 0, 255, 255}},
        };
        auto rg = rasterize_mesh_gradient(mg, WorldBounds{0.0, 0.0, 100.0, 100.0}, 1.0);
        REQUIRE(rg.width == 100);
        REQUIRE(rg.height == 100);

        auto sample_rgb = [&](int x, int y) {
            const uint32_t px = rg.pixels[static_cast<size_t>(y) * rg.width + static_cast<size_t>(x)];
            return std::tuple<int, int, int>{static_cast<int>(px & 0xFFu),
                                             static_cast<int>((px >> 8) & 0xFFu),
                                             static_cast<int>((px >> 16) & 0xFFu)};
        };

        // At (25, 5), nearest edge is (0,0)->(50,30) at t ~ 0.43 -> blended red+green (not pure vertex color).
        const auto [r_left, g_left, b_left] = sample_rgb(25, 5);
        CHECK(r_left > 80);
        CHECK(g_left > 60);
        CHECK(b_left < 20);
        // At (75, 5), nearest edge is (50,30)->(100,0) -> blended green+blue.
        const auto [r_right, g_right, b_right] = sample_rgb(75, 5);
        CHECK(b_right > 80);
        CHECK(g_right > 60);
        CHECK(r_right < 20);
    }

    SUBCASE("GIF export diffuses centisecond delays to match 6.0s @ 12fps exactly") {
        std::error_code ec;
        const auto tmp_dir =
            std::filesystem::temp_directory_path(ec) / "codlustrator_test_gif_timing";
        std::filesystem::remove_all(tmp_dir, ec);
        std::filesystem::create_directories(tmp_dir / "art", ec);
        {
            std::ofstream f(tmp_dir / "project.toon", std::ios::binary);
            f << "name: gif_timing\nentries:\n  default: @art/main\n";
        }
        {
            std::ofstream f(tmp_dir / "art" / "main.toon", std::ios::binary);
            f << R"(kind: scene
artboard: { width: 32px, height: 32px, background: #102030 }
nodes:
  - id: dot
    type: rect
    x: 4px
    y: 4px
    width: 8px
    height: 8px
    fill: #ff5588
timeline:
  duration: 6.0s
  loop: true
  tracks:
    - target: dot.x
      keyframes[2]{time,value}:
        0s,4px
        6s,20px
)";
        }
        auto loaded = codlustrator::loader::load_project(tmp_dir);
        REQUIRE(loaded.ok());
        RenderSession session;
        REQUIRE(session.is_ready());
        const auto gif_path = tmp_dir / "out.gif";
        AnimationExportOptions aopts;
        aopts.fps = 12.0;
        auto res = render_animation_to_gif(session, loaded.value(), {}, gif_path, aopts);
        REQUIRE(res.ok());
        CHECK(res.value() == 72u);

        std::ifstream gf(gif_path, std::ios::binary);
        std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(gf)),
                                   std::istreambuf_iterator<char>());
        uint32_t total_cs = 0;
        uint32_t gce_count = 0;
        for (size_t i = 0; i + 7 < bytes.size(); ++i) {
            if (bytes[i] == 0x21 && bytes[i + 1] == 0xF9 && bytes[i + 2] == 0x04 &&
                bytes[i + 7] == 0x00) {
                const uint32_t d = static_cast<uint32_t>(bytes[i + 4]) |
                                   (static_cast<uint32_t>(bytes[i + 5]) << 8);
                total_cs += d;
                ++gce_count;
            }
        }
        CHECK(gce_count == 72u);
        CHECK(total_cs == 600u);

        std::filesystem::remove_all(tmp_dir, ec);
    }
}

TEST_CASE("Render Stage 21: elliptical radial gradients render true ellipse falloff, rotate, scale, and bake") {
    render::RenderSession session;
    REQUIRE(session.is_ready());

    // Flat ellipse (300x60) with black center -> white edge radial gradient (rx: 150, ry: 30)
    auto make_scene = [&](double angle_deg) {
        eval::EvaluatedScene sc;
        sc.artboard_w = 400.0;
        sc.artboard_h = 200.0;
        sc.background = eval::EvaluatedColor{0, 0, 255, 255};

        eval::EvaluatedRadialGradient rg;
        rg.cx = 200.0;
        rg.cy = 100.0;
        rg.fx = 200.0;
        rg.fy = 100.0;
        rg.elliptical = true;
        rg.rx = 150.0;
        rg.ry = 30.0;
        rg.r = 150.0;
        rg.angle_deg = angle_deg;
        rg.stops = {
            eval::EvaluatedColorStop{0.0, eval::EvaluatedColor{0, 0, 0, 255}},
            eval::EvaluatedColorStop{1.0, eval::EvaluatedColor{255, 255, 255, 255}},
        };

        eval::EvaluatedNode rect;
        rect.id = "box";
        rect.type_name = "rect";
        rect.local_transform = eval::Matrix3x3::identity();
        rect.world_transform = rect.local_transform;
        rect.local_bounds = eval::WorldBounds{0.0, 0.0, 400.0, 200.0};
        rect.world_bounds = rect.local_bounds;
        rect.payload = eval::EvaluatedRect{400.0, 200.0, 0.0, 0.0, eval::EvaluatedPaint{rg},
                                           std::nullopt};
        sc.nodes.push_back(std::move(rect));
        return sc;
    };

    // Axis-aligned elliptical radial: center is black, (200, 130) is on minor edge (white),
    // and (230, 100) is only 20% along major axis (still very dark).
    const auto sc0 = make_scene(0.0);
    auto img0 = render::render_scene(session, sc0);
    REQUIRE(img0.ok());
    const auto p_center = sample_pixel(img0.value(), 200, 100);
    const auto p_minor_edge = sample_pixel(img0.value(), 200, 130);
    const auto p_major_30 = sample_pixel(img0.value(), 230, 100);
    const auto p_major_edge = sample_pixel(img0.value(), 350, 100);
    CHECK(p_center.r < 20);
    CHECK(p_minor_edge.r > 240);
    CHECK(p_major_30.r < 80);
    CHECK(p_major_edge.r > 240);

    // Rotated 45deg elliptical radial: (+25, +25) lies along major axis (darker) while
    // (+25, -25) lies along minor axis (much brighter).
    const auto sc45 = make_scene(45.0);
    auto img45 = render::render_scene(session, sc45);
    REQUIRE(img45.ok());
    const auto p_along_major = sample_pixel(img45.value(), 225, 125);
    const auto p_along_minor = sample_pixel(img45.value(), 225, 75);
    CHECK(p_along_major.r < 90);
    CHECK(p_along_minor.r > 220);

    // Vector scaling at 2.0x preserves elliptical proportions cleanly.
    render::RenderOptions ropts;
    ropts.scale = 2.0;
    auto img2x = render::render_scene(session, sc0, ropts);
    REQUIRE(img2x.ok());
    CHECK(img2x.value().width == 800u);
    CHECK(img2x.value().height == 400u);
    CHECK(sample_pixel(img2x.value(), 400, 260).r > 240);
    CHECK(sample_pixel(img2x.value(), 460, 200).r < 80);

    // Baker preserves rx, ry, and angle for elliptical radial gradients.
    auto baked = bake::bake_scene(sc45);
    REQUIRE(baked.ok());
    CHECK(baked.value().main_content.find("rx: 150px") != std::string::npos);
    CHECK(baked.value().main_content.find("ry: 30px") != std::string::npos);
    CHECK(baked.value().main_content.find("angle: 45deg") != std::string::npos);
}

TEST_CASE("Stage 22 renders text_box cap (default), ascent, tight, baseline alignment, and gradient") {
    const auto tmp_dir = std::filesystem::temp_directory_path() / "codl_stage22_textbox";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    std::filesystem::create_directories(tmp_dir / "art");
    std::filesystem::create_directories(tmp_dir / "fonts");

    auto write_f = [&](const std::filesystem::path& rel, const std::string& content) {
        std::ofstream f(tmp_dir / rel, std::ios::binary);
        f << content;
    };
    write_f("project.toon", "name: s22_textbox\nentries:\n  default: @art/main\n");
    write_f("fonts/sans.toon",
            "kind: font\nsource: system\nfamily: DejaVu Sans\nweight: 700\n");

    render::RenderSession session;
    REQUIRE(session.is_ready());

    auto measure_ink = [&](const std::string& body)
        -> std::tuple<int, int, eval::WorldBounds> {
        write_f("art/main.toon",
                "kind: scene\nartboard:\n  width: 400px\n  height: 200px\n  background: #000000\n"
                "nodes:\n" +
                    body);
        auto loaded = loader::load_project(tmp_dir);
        REQUIRE(loaded.ok());
        eval::EvalOptions eopts;
        eopts.text_measurer = &session.text_measurer();
        auto ev = eval::evaluate_project(loaded.value(), eopts);
        REQUIRE(ev.ok());
        auto img = render::render_scene(session, ev.value());
        REQUIRE(img.ok());

        int min_y = static_cast<int>(img.value().height);
        int max_y = -1;
        for (uint32_t y = 0; y < img.value().height; ++y) {
            for (uint32_t x = 0; x < img.value().width; ++x) {
                const auto p = sample_pixel(img.value(), x, y);
                if (p.r > 128) {
                    min_y = std::min(min_y, static_cast<int>(y));
                    max_y = std::max(max_y, static_cast<int>(y));
                }
            }
        }
        REQUIRE(max_y >= min_y);
        return {min_y, max_y, ev.value().find_by_id("t")->world_bounds};
    };

    const auto [cap_min, cap_max, cap_wb] = measure_ink(R"(  - id: t
    type: text
    x: 20px
    y: 80px
    content: "CFD"
    font: @fonts/sans
    size: 48px
    fill: #ffffff
)");
    const auto [acc_min, acc_max, acc_wb] = measure_ink(R"(  - id: t
    type: text
    x: 20px
    y: 80px
    content: "INSCRÍBETE"
    font: @fonts/sans
    size: 48px
    fill: #ffffff
)");
    const auto [asc_min, asc_max, asc_wb] = measure_ink(R"(  - id: t
    type: text
    x: 20px
    y: 80px
    content: "CFD"
    font: @fonts/sans
    size: 48px
    text_box: ascent
    fill: #ffffff
)");
    const auto [tight_min, tight_max, tight_wb] = measure_ink(R"(  - id: t
    type: text
    x: 20px
    y: 80px
    content: "CFD"
    font: @fonts/sans
    size: 48px
    text_box: tight
    fill: #ffffff
)");

    // Default text_box: cap shifts ink upward compared to ascent and matches world_bounds shift.
    CHECK(cap_min < asc_min - 5);
    CHECK(cap_max < asc_max - 5);
    CHECK(std::abs(static_cast<double>(cap_min - asc_min) - (cap_wb.y - asc_wb.y)) < 2.0);
    // Accented and unaccented titles share the exact same baseline under text_box: cap.
    CHECK(std::abs(cap_max - acc_max) <= 1);
    (void)acc_min;
    (void)acc_wb;
    // text_box: tight places top ink row and world_bounds.y right at y = 80.
    CHECK(std::abs(tight_min - 80) <= 2);
    CHECK(tight_wb.y == doctest::Approx(80.0));
    (void)tight_max;

    // Linear gradient on cap-trimmed text renders bright red on left and bright blue on right.
    write_f("art/main.toon", R"(kind: scene
artboard:
  width: 400px
  height: 200px
  background: #000000
nodes:
  - id: t
    type: text
    x: 20px
    y: 80px
    content: "MMMMMM"
    font: @fonts/sans
    size: 64px
    fill:
      type: linear
      angle: 0deg
      stops[2]{offset,color}:
        0%,#ff0000
        100%,#0000ff
)");
    auto gload = loader::load_project(tmp_dir);
    REQUIRE(gload.ok());
    eval::EvalOptions gopts;
    gopts.text_measurer = &session.text_measurer();
    auto gev = eval::evaluate_project(gload.value(), gopts);
    REQUIRE(gev.ok());
    auto gimg = render::render_scene(session, gev.value());
    REQUIRE(gimg.ok());
    const auto gwb = gev.value().find_by_id("t")->world_bounds;
    int left_red = 0, right_blue = 0;
    for (uint32_t y = static_cast<uint32_t>(std::max(0.0, gwb.y));
         y < std::min<uint32_t>(gimg.value().height, static_cast<uint32_t>(gwb.y + gwb.h)); ++y) {
        for (uint32_t x = static_cast<uint32_t>(std::max(0.0, gwb.x));
             x < std::min<uint32_t>(gimg.value().width, static_cast<uint32_t>(gwb.x + gwb.w));
             ++x) {
            const auto p = sample_pixel(gimg.value(), x, y);
            if (p.r > 150 && p.b < 80 && x < gwb.x + gwb.w * 0.25) ++left_red;
            if (p.b > 150 && p.r < 80 && x > gwb.x + gwb.w * 0.75) ++right_blue;
        }
    }
    CHECK(left_red > 10);
    CHECK(right_blue > 10);

    std::filesystem::remove_all(tmp_dir, ec);
}

TEST_CASE("Modular bake of composite deformed pattern renders identically to live scene") {
    const auto tmp_dir = std::filesystem::temp_directory_path() / "codl_modular_bake_pixel";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    std::filesystem::create_directories(tmp_dir / "art" / "parts");

    auto write_f = [&](const std::filesystem::path& rel, const std::string& content) {
        const auto p = tmp_dir / rel;
        std::filesystem::create_directories(p.parent_path());
        std::ofstream f(p, std::ios::binary);
        f << content;
    };

    write_f("project.toon", "name: mod-bake-px\nentries:\n  default: @art/main\n");
    write_f("art/parts/petal.toon", R"(kind: component
bounds: auto
nodes:
  - id: blade
    type: rect
    width: 36px
    height: 18px
    rx: 6px
    fill: #ff5588
)");
    write_f("art/parts/center.toon", R"(kind: component
bounds: auto
nodes:
  - id: core
    type: circle
    x: 10px
    y: 2px
    r: 7px
    fill: #ffcc00
)");
    write_f("art/parts/flower.toon", R"(kind: component
bounds: auto
nodes:
  - id: petal
    type: use
    ref: ./petal
  - id: center
    type: use
    ref: ./center
)");
    write_f("art/main.toon", R"(kind: scene
artboard:
  width: 320px
  height: 240px
  background: #101426
nodes:
  - id: row_clean
    type: pattern
    mode: linear
    x: 30px
    y: 30px
    count: 4
    step: [65px, 0px]
    node:
      type: use
      ref: @art/parts/flower
  - id: row_bent
    type: pattern
    mode: linear
    x: 30px
    y: 120px
    count: 4
    step: [65px, 0px]
    deform:
      - type: bend
        angle: 35deg
    node:
      type: use
      ref: @art/parts/flower
  - id: dots
    type: pattern
    mode: linear
    x: 40px
    y: 200px
    count: 5
    step: [50px, 0px]
    node:
      type: circle
      r: 8px
      fill: #38e8ff
)");

    render::RenderSession session;
    REQUIRE(session.is_ready());

    auto loaded = loader::load_project(tmp_dir);
    INFO(loaded.diagnostics().format_all());
    REQUIRE(loaded.ok());

    auto ev_live = eval::evaluate_project(loaded.value());
    INFO(ev_live.diagnostics().format_all());
    REQUIRE(ev_live.ok());
    auto img_live = render::render_scene(session, ev_live.value());
    REQUIRE(img_live.ok());

    bake::BakeOptions bopts;
    bopts.parts_dir_name = "baked_mod";
    auto baked = bake::bake_scene(ev_live.value(), bopts);
    INFO(baked.diagnostics().format_all());
    REQUIRE(baked.ok());
    REQUIRE_FALSE(baked.value().extra_files.empty());
    for (const auto& ef : baked.value().extra_files) {
        write_f(std::filesystem::path("art") / ef.rel_path, ef.content);
    }
    write_f("art/baked_mod.toon", baked.value().main_content);

    auto loaded_baked = loader::load_project(tmp_dir);
    INFO(loaded_baked.diagnostics().format_all());
    REQUIRE(loaded_baked.ok());
    eval::EvalOptions bo;
    bo.entry = "@art/baked_mod";
    auto ev_baked = eval::evaluate_project(loaded_baked.value(), bo);
    INFO(ev_baked.diagnostics().format_all());
    REQUIRE(ev_baked.ok());
    auto img_baked = render::render_scene(session, ev_baked.value());
    REQUIRE(img_baked.ok());

    REQUIRE(img_live.value().width == img_baked.value().width);
    REQUIRE(img_live.value().height == img_baked.value().height);

    size_t significant_diff = 0;
    const size_t total_px =
        static_cast<size_t>(img_live.value().width) * static_cast<size_t>(img_live.value().height);
    for (uint32_t y = 0; y < img_live.value().height; ++y) {
        for (uint32_t x = 0; x < img_live.value().width; ++x) {
            const auto a = sample_pixel(img_live.value(), x, y);
            const auto b = sample_pixel(img_baked.value(), x, y);
            const int dr = std::abs(static_cast<int>(a.r) - static_cast<int>(b.r));
            const int dg = std::abs(static_cast<int>(a.g) - static_cast<int>(b.g));
            const int db = std::abs(static_cast<int>(a.b) - static_cast<int>(b.b));
            if (dr > 12 || dg > 12 || db > 12) ++significant_diff;
        }
    }
    CHECK(static_cast<double>(significant_diff) / static_cast<double>(total_px) < 0.005);
    std::filesystem::remove_all(tmp_dir, ec);
}

TEST_CASE("Renderer preserves blend add when combined with outer_glow effects and opacity") {
    const std::filesystem::path tmp_dir =
        std::filesystem::temp_directory_path() / "codlustrator_test_blend_effects";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    std::filesystem::create_directories(tmp_dir / "art");

    auto write_f = [&](const std::filesystem::path& rel, const std::string& content) {
        std::ofstream out(tmp_dir / rel, std::ios::binary);
        out << content;
    };

    write_f("project.toon", R"(name: blend_effects
version: 0.1.0
entries:
  default: @art/main
)");
    write_f("art/main.toon", R"(kind: scene
artboard:
  width: 300px
  height: 120px
  background: #ff334b
nodes:
  // 1. Control: blend add WITHOUT effects (blue #0044ff over red #ff334b -> magenta #ff77ff)
  - id: ring_ctrl
    type: circle
    x: 20px
    y: 20px
    r: 35px
    blend: add
    fill: none
    stroke:
      color: #0044ff
      width: 12px

  // 2. blend add + outer_glow (solid color) at opacity 1.0
  - id: ring_glow_100
    type: circle
    x: 115px
    y: 20px
    r: 35px
    blend: add
    opacity: 1.0
    fill: none
    stroke:
      color: #0044ff
      width: 12px
    effects:
      - type: outer_glow
        color: #002244
        opacity: 0.8
        blur: 8px

  // 3. blend add + outer_glow (color: self) at opacity 0.5
  - id: ring_glow_50
    type: circle
    x: 210px
    y: 20px
    r: 35px
    blend: add
    opacity: 0.5
    fill: none
    stroke:
      color: #0044ff
      width: 12px
    effects:
      - type: outer_glow
        color: self
        opacity: 0.8
        blur: 8px
)");

    auto loaded = loader::load_project(tmp_dir);
    INFO(loaded.diagnostics().format_all());
    REQUIRE(loaded.ok());
    auto ev = eval::evaluate_project(loaded.value());
    INFO(ev.diagnostics().format_all());
    REQUIRE(ev.ok());

    render::RenderSession session;
    REQUIRE(session.is_ready());
    auto img = render::render_scene(session, ev.value());
    REQUIRE(img.ok());

    // Sample right side of each ring stroke (x = cx + r, y = cy = 55)
    const auto ctrl = sample_pixel(img.value(), 90, 55);
    const auto g100 = sample_pixel(img.value(), 185, 55);
    const auto g50 = sample_pixel(img.value(), 280, 55);

    CAPTURE(static_cast<int>(ctrl.r));
    CAPTURE(static_cast<int>(ctrl.g));
    CAPTURE(static_cast<int>(ctrl.b));
    CAPTURE(static_cast<int>(g100.r));
    CAPTURE(static_cast<int>(g100.g));
    CAPTURE(static_cast<int>(g100.b));
    CAPTURE(static_cast<int>(g50.r));
    CAPTURE(static_cast<int>(g50.g));
    CAPTURE(static_cast<int>(g50.b));

    // Additive #0044ff over #ff334b = (255, 119, 255). Normal would drop R toward 0!
    CHECK(ctrl.r >= 245);
    CHECK(ctrl.g >= 110);
    CHECK(ctrl.b >= 245);

    CHECK(g100.r >= 245);
    CHECK(g100.g >= 110);
    CHECK(g100.b >= 245);

    // At opacity 0.5, additive interpolates dst (255, 51, 75) toward clamped sum (255, 119, 255)
    // -> (255, 85, 165). Normal would darken R toward ~128!
    CHECK(g50.r >= 245);
    CHECK(g50.g >= 80);
    CHECK(g50.b >= 160);

    std::filesystem::remove_all(tmp_dir, ec);
}

TEST_CASE("Renderer brush expander fixes dry_brush flecks, closed seams, and rect alignment") {
    const std::filesystem::path tmp_dir =
        std::filesystem::temp_directory_path() / "codlustrator_test_brush_bugs";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    std::filesystem::create_directories(tmp_dir / "art");

    auto write_f = [&](const std::filesystem::path& rel, const std::string& content) {
        std::ofstream out(tmp_dir / rel, std::ios::binary);
        out << content;
    };

    write_f("project.toon", R"(name: brush_bugs
version: 0.1.0
entries:
  default: @art/main
)");
    write_f("art/main.toon", R"(kind: scene
artboard:
  width: 680px
  height: 260px
  background: #ffffff
nodes:
  // 1. Rounded rect align inside + gpen (top-left seam must be continuous & stay inside)
  - id: r_inside
    type: rect
    x: 30px
    y: 30px
    width: 140px
    height: 80px
    rx: 14px
    fill: #ffffff
    stroke:
      color: #202060
      width: 10px
      align: inside
      brush: @std/brushes/gpen

  // 2. Rounded rect align outside + brush_pen (must stay outside edge)
  - id: r_outside
    type: rect
    x: 210px
    y: 30px
    width: 140px
    height: 80px
    rx: 14px
    fill: #ffffff
    stroke:
      color: #801040
      width: 10px
      align: outside
      brush: @std/brushes/brush_pen

  // 3. Closed circle with gpen (no pinch at 3 o'clock seam)
  - id: c_gpen
    type: circle
    x: 390px
    y: 30px
    r: 40px
    stroke:
      color: #111111
      width: 12px
      brush: @std/brushes/gpen

  // 4. Closed circle with cartoon_boil (no open gap at 3 o'clock seam)
  - id: c_boil
    type: circle
    x: 510px
    y: 30px
    r: 40px
    stroke:
      color: #114455
      width: 12px
      brush: @std/brushes/cartoon_boil

  // 5. dry_brush on S-curve (no stray chord lines far above/below curve)
  - id: dry_s
    type: path
    x: 30px
    y: 160px
    d: "M 0 50 C 90 -15, 210 105, 300 30"
    stroke:
      color: #222222
      width: 22px
      brush: @std/brushes/dry_brush
      brush_seed: 6

  // 6. dry_brush on zigzag (no stray chords jumping across peaks)
  - id: dry_z
    type: path
    x: 390px
    y: 150px
    d: "M 0 80 L 60 10 L 120 80 L 180 10"
    stroke:
      color: #222222
      width: 22px
      brush: @std/brushes/dry_brush
      brush_seed: 6
      join: round
)");

    auto loaded = loader::load_project(tmp_dir);
    INFO(loaded.diagnostics().format_all());
    REQUIRE(loaded.ok());
    auto ev = eval::evaluate_project(loaded.value());
    INFO(ev.diagnostics().format_all());
    REQUIRE(ev.ok());

    render::RenderSession session;
    REQUIRE(session.is_ready());
    auto img = render::render_scene(session, ev.value());
    REQUIRE(img.ok());

    auto is_ink = [](const PixelRgba& c) { return c.r < 180 || c.g < 180 || c.b < 180; };
    auto is_white = [](const PixelRgba& c) { return c.r > 245 && c.g > 245 && c.b > 245; };

    // 1. r_inside: top edge (x=100, y=35) has ink; just outside (x=100, y=26) is clean white.
    CHECK(is_ink(sample_pixel(img.value(), 100, 35)));
    CHECK(is_white(sample_pixel(img.value(), 100, 26)));

    // 2. r_outside: just outside top edge (x=280, y=26) has ink; just inside (x=280, y=35) is clean white.
    CHECK(is_ink(sample_pixel(img.value(), 280, 26)));
    CHECK(is_white(sample_pixel(img.value(), 280, 35)));

    // 3. c_gpen: 3 o'clock seam (cx=430, cy=70 -> x=470, y=70) has ink (no taper pinch).
    CHECK(is_ink(sample_pixel(img.value(), 470, 70)));

    // 4. c_boil: 3 o'clock seam (cx=550, cy=70 -> x=590, y=70) has ink (no open gap).
    CHECK(is_ink(sample_pixel(img.value(), 590, 70)));

    // 5. dry_brush S-curve: empty white space well above right dip and below left hump.
    CHECK(is_white(sample_pixel(img.value(), 240, 148)));
    CHECK(is_white(sample_pixel(img.value(), 100, 232)));

    // 6. dry_brush zigzag: empty white valley between peaks (x=450..570, y=158 -> y=160)
    // and below center trough (x=510, y=248).
    CHECK(is_white(sample_pixel(img.value(), 510, 155)));
    CHECK(is_white(sample_pixel(img.value(), 510, 248)));

    std::filesystem::remove_all(tmp_dir, ec);
}

TEST_CASE("bake_scene prefixes numeric pattern child IDs consistently across sibling patterns") {
    const std::filesystem::path tmp_dir =
        std::filesystem::temp_directory_path() / "codlustrator_test_bake_ids";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    std::filesystem::create_directories(tmp_dir / "art");

    auto write_f = [&](const std::filesystem::path& rel, const std::string& content) {
        std::ofstream out(tmp_dir / rel, std::ios::binary);
        out << content;
    };

    write_f("project.toon", R"(name: bake_ids
version: 0.1.0
entries:
  default: @art/main
)");
    write_f("art/main.toon", R"(kind: scene
artboard:
  width: 300px
  height: 150px
  background: #ffffff
nodes:
  - id: p1
    type: pattern
    mode: linear
    count: 3
    step: [20px, 0px]
    node:
      type: circle
      r: 5px
      fill: #336699
  - id: p2
    type: pattern
    mode: linear
    count: 5
    step: [20px, 0px]
    y: 40px
    node:
      type: circle
      r: 5px
      fill: #993366
)");

    auto loaded = loader::load_project(tmp_dir);
    REQUIRE(loaded.ok());
    auto ev = eval::evaluate_project(loaded.value());
    REQUIRE(ev.ok());

    for (bool flat : {true, false}) {
        bake::BakeOptions bopts;
        bopts.flat = flat;
        bopts.parts_dir_name = flat ? "baked_flat" : "baked_mod";
        auto baked = bake::bake_scene(ev.value(), bopts);
        REQUIRE(baked.ok());
        const std::string& out = baked.value().main_content;
        CAPTURE(flat);
        CHECK(out.find("id: p1_0") != std::string::npos);
        CHECK(out.find("id: p1_2") != std::string::npos);
        CHECK(out.find("id: p2_0") != std::string::npos);
        CHECK(out.find("id: p2_4") != std::string::npos);
        CHECK(out.find("id: \"4\"") == std::string::npos);
        CHECK(out.find("id: 4\n") == std::string::npos);
    }

    std::filesystem::remove_all(tmp_dir, ec);
}
