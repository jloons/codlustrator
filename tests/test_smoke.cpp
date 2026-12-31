#include "common/version.h"
#include "render/session.h"

#include <cstdint>
#include <doctest.h>

TEST_CASE("common version string is populated from VERSION") {
    CHECK_FALSE(codlustrator::version_string().empty());
    CHECK(codlustrator::version_string() != "0.0.0-unknown");
}

TEST_CASE("RenderSession renders a solid rectangle via ThorVG CPU engine") {
    codlustrator::render::RenderSession session;
    REQUIRE(session.is_ready());

    codlustrator::render::RgbaBuffer buffer;
    constexpr uint32_t kWidth = 64;
    constexpr uint32_t kHeight = 64;
    constexpr uint8_t kR = 255;
    constexpr uint8_t kG = 46;
    constexpr uint8_t kB = 136;
    constexpr uint8_t kA = 255;

    REQUIRE(session.render_solid_rect(kWidth, kHeight, kR, kG, kB, kA, buffer));
    REQUIRE(buffer.width == kWidth);
    REQUIRE(buffer.height == kHeight);
    REQUIRE(buffer.pixels.size() == static_cast<size_t>(kWidth) * static_cast<size_t>(kHeight));

    const uint32_t center_pixel = buffer.pixels[(kHeight / 2) * kWidth + (kWidth / 2)];
    const uint8_t r = static_cast<uint8_t>(center_pixel & 0xFFu);
    const uint8_t g = static_cast<uint8_t>((center_pixel >> 8) & 0xFFu);
    const uint8_t b = static_cast<uint8_t>((center_pixel >> 16) & 0xFFu);
    const uint8_t a = static_cast<uint8_t>((center_pixel >> 24) & 0xFFu);

    CHECK(r == kR);
    CHECK(g == kG);
    CHECK(b == kB);
    CHECK(a == kA);
}

TEST_CASE("RenderSession rejects zero-sized render targets") {
    codlustrator::render::RenderSession session;
    REQUIRE(session.is_ready());

    codlustrator::render::RgbaBuffer buffer;
    CHECK_FALSE(session.render_solid_rect(0, 64, 255, 255, 255, 255, buffer));
    CHECK_FALSE(session.render_solid_rect(64, 0, 255, 255, 255, 255, buffer));
}
