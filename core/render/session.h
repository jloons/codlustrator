#pragma once

#include <cstdint>
#include <vector>

namespace codelustrator::render {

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

    bool is_ready() const noexcept { return initialized_; }

    bool render_solid_rect(uint32_t width, uint32_t height, uint8_t r, uint8_t g, uint8_t b,
                           uint8_t a, RgbaBuffer& out) const;

private:
    bool initialized_ = false;
};

} // namespace codelustrator::render
