#pragma once

#include "ir/resources.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace codlustrator::eval {

struct TextBounds {
    double x = 0.0;
    double y = 0.0;
    double w = 0.0;
    double h = 0.0;
};

struct TextLayoutOptions {
    double max_width = 0.0;
    double max_height = 0.0;
    ir::TextWrapMode wrap = ir::TextWrapMode::None;
    ir::TextAlign align = ir::TextAlign::Left;
    double letter_spacing = 1.0;
    double line_height = 1.0;
    double italic = 0.0;
};

struct TextFontMetrics {
    double ascent = 0.0;
    double descent = 0.0;
    double linegap = 0.0;
    double advance = 0.0;
};

struct GlyphMetricInfo {
    std::string utf8;
    double advance = 0.0;
    double bearing = 0.0;
    double min_x = 0.0;
    double min_y = 0.0;
    double max_x = 0.0;
    double max_y = 0.0;
};

// Pure interface injected by core/render/ so core/eval/ never includes <thorvg.h>.
class ITextMeasurer {
public:
    virtual ~ITextMeasurer() = default;

    virtual TextBounds measure(const std::filesystem::path& font_path, double font_size_px,
                               std::string_view text,
                               const TextLayoutOptions& opts = {}) const = 0;

    virtual bool measure_glyphs(const std::filesystem::path& font_path, double font_size_px,
                                std::string_view text, double letter_spacing,
                                TextFontMetrics& out_font,
                                std::vector<GlyphMetricInfo>& out_glyphs) const = 0;
};

// Deterministic fallback used in headless evaluation when no renderer measurer is injected.
class FallbackTextMeasurer final : public ITextMeasurer {
public:
    TextBounds measure(const std::filesystem::path& /*font_path*/, double font_size_px,
                       std::string_view text, const TextLayoutOptions& opts = {}) const override {
        const double char_w = font_size_px * 0.6 * std::max(0.0, opts.letter_spacing);
        const double line_h = font_size_px * std::max(0.0, opts.line_height);
        const double raw_w = static_cast<double>(text.size()) * char_w;
        if (opts.max_width > 0.0 && opts.wrap != ir::TextWrapMode::None && raw_w > opts.max_width) {
            const int lines = std::max(1, static_cast<int>(std::ceil(raw_w / opts.max_width)));
            double h = static_cast<double>(lines) * line_h;
            if (opts.max_height > 0.0) h = std::min(h, opts.max_height);
            return TextBounds{0.0, 0.0, opts.max_width, h};
        }
        return TextBounds{0.0, 0.0, raw_w, line_h > 0.0 ? line_h : font_size_px};
    }

    bool measure_glyphs(const std::filesystem::path& /*font_path*/, double font_size_px,
                        std::string_view text, double letter_spacing, TextFontMetrics& out_font,
                        std::vector<GlyphMetricInfo>& out_glyphs) const override {
        out_glyphs.clear();
        out_font.ascent = font_size_px * 0.8;
        out_font.descent = -font_size_px * 0.2;
        out_font.linegap = 0.0;
        out_font.advance = font_size_px;

        const double adv = font_size_px * 0.6 * std::max(0.0, letter_spacing);
        size_t i = 0;
        while (i < text.size()) {
            const unsigned char c = static_cast<unsigned char>(text[i]);
            size_t len = 1;
            if ((c & 0xE0u) == 0xC0u) len = 2;
            else if ((c & 0xF0u) == 0xE0u) len = 3;
            else if ((c & 0xF8u) == 0xF0u) len = 4;
            if (i + len > text.size()) len = text.size() - i;

            GlyphMetricInfo g;
            g.utf8 = std::string(text.substr(i, len));
            g.advance = adv;
            g.max_x = adv;
            g.max_y = out_font.ascent;
            g.min_y = out_font.descent;
            out_glyphs.push_back(std::move(g));
            i += len;
        }
        return true;
    }
};

} // namespace codlustrator::eval
