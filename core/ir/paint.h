#pragma once

#include "common/source_span.h"
#include "ir/prop.h"

#include <cstdint>
#include <optional>
#include <variant>
#include <vector>

namespace codlustrator::ir {

enum class GradientSpread {
    Pad,
    Reflect,
    Repeat,
};

enum class MeshInterpolation {
    Smooth,
    Linear,
};

enum class ImageFit {
    Contain,
    Cover,
    Stretch,
};

enum class ImageFilter {
    Bilinear,
    Nearest,
};

struct ImageFillIR {
    StringProp src;
    ImageFit fit = ImageFit::Cover;
    std::optional<LengthProp> align_x;
    std::optional<LengthProp> align_y;
    std::optional<LengthProp> offset_x;
    std::optional<LengthProp> offset_y;
    std::optional<NumberProp> scale;
    std::optional<AngleProp> rotate;
    ImageFilter filter = ImageFilter::Bilinear;
    SourceSpan span;
};

struct GradientStopIR {
    NumberProp offset; // [0..1] number or 0%..100% percentage expression
    ColorProp color;
    SourceSpan span;
};

struct LinearGradientIR {
    std::optional<AngleProp> angle;
    std::optional<LengthProp> from_x;
    std::optional<LengthProp> from_y;
    std::optional<LengthProp> to_x;
    std::optional<LengthProp> to_y;
    GradientSpread spread = GradientSpread::Pad;
    std::vector<GradientStopIR> stops;
    SourceSpan span;
};

struct RadialGradientIR {
    std::optional<LengthProp> cx;
    std::optional<LengthProp> cy;
    std::optional<LengthProp> r;
    std::optional<LengthProp> fx;
    std::optional<LengthProp> fy;
    std::optional<LengthProp> fr;
    GradientSpread spread = GradientSpread::Pad;
    std::vector<GradientStopIR> stops;
    SourceSpan span;
};

struct ConicGradientIR {
    std::optional<LengthProp> cx;
    std::optional<LengthProp> cy;
    std::optional<AngleProp> angle;
    std::vector<GradientStopIR> stops;
    SourceSpan span;
};

struct FreeformPointIR {
    LengthProp x;
    LengthProp y;
    ColorProp color;
    std::optional<NumberProp> weight;
    std::optional<LengthProp> radius;
    SourceSpan span;
};

struct FreeformGradientIR {
    std::optional<NumberProp> power;
    std::optional<ColorProp> background;
    std::vector<FreeformPointIR> points;
    SourceSpan span;
};

struct MeshPointIR {
    LengthProp x;
    LengthProp y;
    ColorProp color;
    SourceSpan span;
};

struct MeshGradientIR {
    uint32_t rows = 0;
    uint32_t cols = 0;
    MeshInterpolation interpolation = MeshInterpolation::Smooth;
    std::vector<MeshPointIR> points;
    SourceSpan span;
};

struct PaintIR {
    using Variant = std::variant<ColorProp, LinearGradientIR, RadialGradientIR, ConicGradientIR,
                                 FreeformGradientIR, MeshGradientIR, ImageFillIR>;

    Variant value;
    SourceSpan span;

    static PaintIR solid(ColorProp c) {
        SourceSpan s = c.span;
        return PaintIR{std::move(c), std::move(s)};
    }

    bool is_solid() const noexcept { return std::holds_alternative<ColorProp>(value); }
    const ColorProp* as_solid() const noexcept { return std::get_if<ColorProp>(&value); }
};

} // namespace codlustrator::ir
