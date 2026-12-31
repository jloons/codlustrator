#include "eval/evaluator.h"
#include "fonts/font_resolver.h"
#include "loader/project_loader.h"
#include "render/renderer.h"
#include "render/session.h"

#include <array>
#include <cstdint>
#include <doctest.h>
#include <filesystem>
#include <fstream>

using namespace codelustrator;

namespace {

std::filesystem::path fixtures_dir() {
    return std::filesystem::path(CODELUSTRATOR_FIXTURES_DIR);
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
    const eval::TextBounds small = measurer.measure(font.value().file_path, 16.0, "CODELUSTRATOR");
    const eval::TextBounds large = measurer.measure(font.value().file_path, 42.0, "CODELUSTRATOR");

    CHECK(small.w > 20.0);
    CHECK(small.h > 8.0);
    CHECK(large.w > small.w * 2.0);
    CHECK(large.h > small.h * 2.0);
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
        std::filesystem::temp_directory_path() / "codelustrator_stage05_flyer_neon.png";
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
