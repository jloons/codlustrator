#include "render/session.h"

#include <memory>

#include <thorvg.h>

namespace codelustrator::render {

RenderSession::RenderSession() {
    initialized_ = (tvg::Initializer::init(0) == tvg::Result::Success);
}

RenderSession::~RenderSession() {
    if (initialized_) {
        tvg::Initializer::term();
    }
}

bool RenderSession::render_solid_rect(uint32_t width, uint32_t height, uint8_t r, uint8_t g,
                                      uint8_t b, uint8_t a, RgbaBuffer& out) const {
    if (!initialized_ || width == 0 || height == 0) {
        return false;
    }

    auto canvas = std::unique_ptr<tvg::SwCanvas>(tvg::SwCanvas::gen());
    if (!canvas) {
        return false;
    }

    out.width = width;
    out.height = height;
    out.pixels.assign(static_cast<size_t>(width) * static_cast<size_t>(height), 0u);

    if (canvas->target(out.pixels.data(), width, width, height, tvg::ColorSpace::ABGR8888) !=
        tvg::Result::Success) {
        return false;
    }

    auto* shape = tvg::Shape::gen();
    if (!shape) {
        return false;
    }

    shape->appendRect(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), 0.0f,
                      0.0f);
    shape->fill(r, g, b, a);

    if (canvas->add(shape) != tvg::Result::Success) {
        tvg::Paint::rel(shape);
        return false;
    }

    if (canvas->draw(true) != tvg::Result::Success) {
        return false;
    }

    return canvas->sync() == tvg::Result::Success;
}

} // namespace codelustrator::render
