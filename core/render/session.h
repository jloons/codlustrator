#pragma once

#include "eval/image_prober.h"
#include "eval/text_measurer.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace codlustrator::render {

struct RgbaBuffer {
    uint32_t width = 0;
    uint32_t height = 0;
    // Packed ABGR8888 pixels: on little-endian hosts, bytes in memory are [R, G, B, A].
    std::vector<uint32_t> pixels;
};

class RenderSession {
public:
    RenderSession();
    ~RenderSession();

    RenderSession(const RenderSession&) = delete;
    RenderSession& operator=(const RenderSession&) = delete;

    bool is_ready() const noexcept;

    // Pure C++20 interfaces backed by ThorVG metrics/probing (zero <thorvg.h> exposure).
    const eval::ITextMeasurer& text_measurer() const noexcept;
    const eval::IImageProber& image_prober() const noexcept;

    // Loads a TTF/OTF font into ThorVG memory cache keyed by canonical path (non-locking).
    bool ensure_font_loaded(const std::filesystem::path& font_path, std::string& out_key) const;

    // Stage 01 smoke helper: renders a solid rectangle on a software canvas.
    bool render_solid_rect(uint32_t width, uint32_t height, uint8_t r, uint8_t g, uint8_t b,
                           uint8_t a, RgbaBuffer& out) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace codlustrator::render
