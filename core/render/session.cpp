#include "render/session.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <unordered_set>

#include <thorvg.h>

namespace codlustrator::render {

namespace fs = std::filesystem;

namespace {

class ThorvgTextMeasurer final : public eval::ITextMeasurer {
public:
    explicit ThorvgTextMeasurer(const RenderSession* session) : session_(session) {}

    eval::TextBounds measure(const fs::path& font_path, double font_size_px,
                             std::string_view text) const override {
        if (text.empty()) {
            return eval::TextBounds{0.0, 0.0, 0.0, font_size_px};
        }
        if (!session_ || !session_->is_ready() || font_path.empty() || font_size_px <= 0.0) {
            return fallback_.measure(font_path, font_size_px, text);
        }

        std::string key;
        if (!session_->ensure_font_loaded(font_path, key)) {
            return fallback_.measure(font_path, font_size_px, text);
        }

        auto* t = tvg::Text::gen();
        if (!t) {
            return fallback_.measure(font_path, font_size_px, text);
        }

        std::string utf8(text);
        eval::TextBounds out = fallback_.measure(font_path, font_size_px, text);
        if (t->font(key.c_str()) == tvg::Result::Success &&
            t->size(static_cast<float>(font_size_px)) == tvg::Result::Success &&
            t->text(utf8.c_str()) == tvg::Result::Success) {
            float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
            if (t->bounds(&x, &y, &w, &h) == tvg::Result::Success && w > 0.0f && h > 0.0f) {
                out = eval::TextBounds{static_cast<double>(x), static_cast<double>(y),
                                       static_cast<double>(w), static_cast<double>(h)};
            }
        }

        tvg::Paint::rel(t);
        return out;
    }

private:
    const RenderSession* session_ = nullptr;
    eval::FallbackTextMeasurer fallback_;
};

class ThorvgImageProber final : public eval::IImageProber {
public:
    explicit ThorvgImageProber(const RenderSession* session) : session_(session) {}

    std::optional<eval::ImageSize> probe(const fs::path& path) const override {
        if (auto fast = default_prober_.probe(path)) {
            return fast;
        }
        if (!session_ || !session_->is_ready()) return std::nullopt;
        auto* pic = tvg::Picture::gen();
        if (!pic) return std::nullopt;
        std::optional<eval::ImageSize> out;
        if (pic->load(path.string().c_str()) == tvg::Result::Success) {
            float w = 0.0f, h = 0.0f;
            if (pic->size(&w, &h) == tvg::Result::Success && w > 0.0f && h > 0.0f) {
                out = eval::ImageSize{static_cast<double>(w), static_cast<double>(h)};
            }
        }
        tvg::Paint::rel(pic);
        return out;
    }

private:
    const RenderSession* session_ = nullptr;
    eval::DefaultImageProber default_prober_;
};

std::string font_mime_from_ext(const fs::path& p) {
    std::string ext = p.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (ext == ".otf") return "otf";
    return "ttf";
}

} // namespace

struct RenderSession::Impl {
    bool initialized = false;
    std::unordered_set<std::string> loaded_fonts;
    ThorvgTextMeasurer measurer;
    ThorvgImageProber prober;

    explicit Impl(const RenderSession* owner) : measurer(owner), prober(owner) {
        initialized = (tvg::Initializer::init(0) == tvg::Result::Success);
    }

    ~Impl() {
        if (initialized) {
            for (const auto& key : loaded_fonts) {
                tvg::Text::load(key.c_str(), nullptr, 0);
            }
            loaded_fonts.clear();
            tvg::Initializer::term();
        }
    }
};

RenderSession::RenderSession() : impl_(std::make_unique<Impl>(this)) {}

RenderSession::~RenderSession() = default;

bool RenderSession::is_ready() const noexcept {
    return impl_ && impl_->initialized;
}

const eval::ITextMeasurer& RenderSession::text_measurer() const noexcept {
    return impl_->measurer;
}

const eval::IImageProber& RenderSession::image_prober() const noexcept {
    return impl_->prober;
}

bool RenderSession::ensure_font_loaded(const fs::path& font_path, std::string& out_key) const {
    if (!is_ready() || font_path.empty()) {
        return false;
    }

    std::error_code ec;
    fs::path canonical = fs::weakly_canonical(font_path, ec);
    out_key = ec ? font_path.string() : canonical.string();

    if (impl_->loaded_fonts.count(out_key) > 0) {
        return true;
    }

    std::ifstream file(font_path, std::ios::in | std::ios::binary | std::ios::ate);
    if (!file.is_open()) {
        return false;
    }
    const std::streamoff size = file.tellg();
    if (size <= 0) {
        return false;
    }
    file.seekg(0, std::ios::beg);
    std::vector<char> bytes(static_cast<size_t>(size));
    if (!file.read(bytes.data(), size)) {
        return false;
    }
    file.close(); // Non-locking: close immediately after reading snapshot.

    const std::string mime = font_mime_from_ext(font_path);
    if (tvg::Text::load(out_key.c_str(), bytes.data(), static_cast<uint32_t>(bytes.size()),
                        mime.c_str(), true) != tvg::Result::Success) {
        return false;
    }

    impl_->loaded_fonts.insert(out_key);
    return true;
}

bool RenderSession::render_solid_rect(uint32_t width, uint32_t height, uint8_t r, uint8_t g,
                                      uint8_t b, uint8_t a, RgbaBuffer& out) const {
    if (!is_ready() || width == 0 || height == 0) {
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

} // namespace codlustrator::render
