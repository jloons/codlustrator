#pragma once

#include <filesystem>
#include <string_view>

namespace codelustrator::eval {

struct TextBounds {
    double x = 0.0;
    double y = 0.0;
    double w = 0.0;
    double h = 0.0;
};

// Pure interface injected by core/render/ in Stage 05 so core/eval/ never includes <thorvg.h>.
class ITextMeasurer {
public:
    virtual ~ITextMeasurer() = default;
    virtual TextBounds measure(const std::filesystem::path& font_path, double font_size_px,
                               std::string_view text) const = 0;
};

// Deterministic fallback used in headless evaluation when no renderer measurer is injected.
class FallbackTextMeasurer final : public ITextMeasurer {
public:
    TextBounds measure(const std::filesystem::path& /*font_path*/, double font_size_px,
                       std::string_view text) const override {
        const double w = static_cast<double>(text.size()) * font_size_px * 0.6;
        const double h = font_size_px;
        return TextBounds{0.0, 0.0, w, h};
    }
};

} // namespace codelustrator::eval
