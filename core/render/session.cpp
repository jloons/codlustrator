#include "render/session.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <unordered_set>

#include <thorvg.h>

namespace codlustrator::render {

namespace fs = std::filesystem;

namespace {

constexpr double kPxToTvgPt = 72.0 / 96.0;

tvg::TextWrap to_tvg_text_wrap(ir::TextWrapMode mode) noexcept {
    switch (mode) {
        case ir::TextWrapMode::None: return tvg::TextWrap::None;
        case ir::TextWrapMode::Word: return tvg::TextWrap::Word;
        case ir::TextWrapMode::Character: return tvg::TextWrap::Character;
        case ir::TextWrapMode::Smart: return tvg::TextWrap::Smart;
        case ir::TextWrapMode::Ellipsis: return tvg::TextWrap::Ellipsis;
    }
    return tvg::TextWrap::None;
}

float to_tvg_text_align_x(ir::TextAlign align) noexcept {
    switch (align) {
        case ir::TextAlign::Left: return 0.0f;
        case ir::TextAlign::Center: return 0.5f;
        case ir::TextAlign::Right: return 1.0f;
    }
    return 0.0f;
}

class ThorvgTextMeasurer final : public eval::ITextMeasurer {
public:
    explicit ThorvgTextMeasurer(const RenderSession* session) : session_(session) {}

    eval::TextBounds measure(const fs::path& font_path, double font_size_px,
                             std::string_view text,
                             const eval::TextLayoutOptions& opts = {}) const override {
        if (text.empty()) {
            return eval::TextBounds{0.0, 0.0, 0.0, font_size_px};
        }
        if (!session_ || !session_->is_ready() || font_path.empty() || font_size_px <= 0.0) {
            return fallback_.measure(font_path, font_size_px, text, opts);
        }

        std::string key;
        if (!session_->ensure_font_loaded(font_path, key)) {
            return fallback_.measure(font_path, font_size_px, text, opts);
        }

        auto* t = tvg::Text::gen();
        if (!t) {
            return fallback_.measure(font_path, font_size_px, text, opts);
        }

        std::string utf8(text);
        eval::TextBounds out = fallback_.measure(font_path, font_size_px, text, opts);
        if (t->font(key.c_str()) == tvg::Result::Success &&
            t->size(static_cast<float>(font_size_px * kPxToTvgPt)) == tvg::Result::Success) {
            t->spacing(static_cast<float>(std::max(0.0, opts.letter_spacing)),
                       static_cast<float>(std::max(0.0, opts.line_height)));
            if (opts.italic > 0.0) {
                t->italic(static_cast<float>(std::clamp(opts.italic, 0.0, 0.5)));
            }
            if (opts.max_width > 0.0 || opts.max_height > 0.0) {
                t->layout(static_cast<float>(std::max(0.0, opts.max_width)),
                          static_cast<float>(std::max(0.0, opts.max_height)));
            }
            t->wrap(to_tvg_text_wrap(opts.wrap));
            t->align(to_tvg_text_align_x(opts.align), 0.0f);
            if (t->text(utf8.c_str()) == tvg::Result::Success) {
                float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
                if (t->bounds(&x, &y, &w, &h) == tvg::Result::Success && w > 0.0f && h > 0.0f) {
                    out = eval::TextBounds{static_cast<double>(x), static_cast<double>(y),
                                           static_cast<double>(w), static_cast<double>(h)};
                }
            }
        }

        tvg::Paint::rel(t);
        return out;
    }

    bool measure_font_metrics(const fs::path& font_path, double font_size_px,
                              eval::TextFontMetrics& out_font) const override {
        if (!session_ || !session_->is_ready() || font_path.empty() || font_size_px <= 0.0) {
            return fallback_.measure_font_metrics(font_path, font_size_px, out_font);
        }

        std::string key;
        if (!session_->ensure_font_loaded(font_path, key)) {
            return fallback_.measure_font_metrics(font_path, font_size_px, out_font);
        }

        auto* t = tvg::Text::gen();
        if (!t) {
            return fallback_.measure_font_metrics(font_path, font_size_px, out_font);
        }

        bool ok = false;
        if (t->font(key.c_str()) == tvg::Result::Success &&
            t->size(static_cast<float>(font_size_px * kPxToTvgPt)) == tvg::Result::Success) {
            tvg::TextMetrics tm{};
            if (t->metrics(tm) == tvg::Result::Success && tm.advance > 0.0f) {
                out_font.ascent = static_cast<double>(tm.ascent);
                out_font.descent = static_cast<double>(tm.descent);
                out_font.linegap = static_cast<double>(tm.linegap);
                out_font.advance = static_cast<double>(tm.advance);
                ok = true;
            }
        }

        tvg::Paint::rel(t);
        if (!ok) {
            return fallback_.measure_font_metrics(font_path, font_size_px, out_font);
        }
        return true;
    }

    bool measure_glyphs(const fs::path& font_path, double font_size_px, std::string_view text,
                        double letter_spacing, eval::TextFontMetrics& out_font,
                        std::vector<eval::GlyphMetricInfo>& out_glyphs) const override {
        if (!session_ || !session_->is_ready() || font_path.empty() || font_size_px <= 0.0) {
            return fallback_.measure_glyphs(font_path, font_size_px, text, letter_spacing, out_font,
                                            out_glyphs);
        }

        std::string key;
        if (!session_->ensure_font_loaded(font_path, key)) {
            return fallback_.measure_glyphs(font_path, font_size_px, text, letter_spacing, out_font,
                                            out_glyphs);
        }

        auto* t = tvg::Text::gen();
        if (!t) {
            return fallback_.measure_glyphs(font_path, font_size_px, text, letter_spacing, out_font,
                                            out_glyphs);
        }

        if (t->font(key.c_str()) != tvg::Result::Success ||
            t->size(static_cast<float>(font_size_px * kPxToTvgPt)) != tvg::Result::Success) {
            tvg::Paint::rel(t);
            return fallback_.measure_glyphs(font_path, font_size_px, text, letter_spacing, out_font,
                                            out_glyphs);
        }

        tvg::TextMetrics tm{};
        if (t->metrics(tm) == tvg::Result::Success) {
            out_font.ascent = static_cast<double>(tm.ascent);
            out_font.descent = static_cast<double>(tm.descent);
            out_font.linegap = static_cast<double>(tm.linegap);
            out_font.advance = static_cast<double>(tm.advance);
        } else {
            out_font.ascent = font_size_px * 0.8;
            out_font.descent = -font_size_px * 0.2;
            out_font.linegap = 0.0;
            out_font.advance = font_size_px;
        }

        out_glyphs.clear();
        const std::string utf8(text);
        const char* p = utf8.c_str();
        const char* end = p + utf8.size();
        const double sp = std::max(0.0, letter_spacing);

        while (p < end) {
            tvg::GlyphMetrics gm{};
            const char* next = nullptr;
            if (t->metrics(p, gm, &next) == tvg::Result::Success && next && next > p) {
                eval::GlyphMetricInfo info;
                info.utf8.assign(p, static_cast<size_t>(next - p));
                info.advance = static_cast<double>(gm.advance) * sp;
                info.bearing = static_cast<double>(gm.bearing);
                info.min_x = static_cast<double>(gm.min.x);
                info.min_y = static_cast<double>(gm.min.y);
                info.max_x = static_cast<double>(gm.max.x);
                info.max_y = static_cast<double>(gm.max.y);
                out_glyphs.push_back(std::move(info));
                p = next;
            } else {
                // Advance one UTF-8 codepoint on unmapped glyph.
                const unsigned char c = static_cast<unsigned char>(*p);
                size_t len = 1;
                if ((c & 0xE0u) == 0xC0u) len = 2;
                else if ((c & 0xF0u) == 0xE0u) len = 3;
                else if ((c & 0xF8u) == 0xF0u) len = 4;
                if (p + len > end) len = static_cast<size_t>(end - p);
                eval::GlyphMetricInfo info;
                info.utf8.assign(p, len);
                info.advance = font_size_px * 0.35 * sp;
                out_glyphs.push_back(std::move(info));
                p += len;
            }
        }

        tvg::Paint::rel(t);
        return true;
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
