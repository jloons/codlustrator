#pragma once

#include "common/source_span.h"
#include "ir/prop.h"

#include <optional>
#include <variant>

namespace codlustrator::ir {

enum class BlendMode {
    Normal,
    Multiply,
    Screen,
    Overlay,
    Darken,
    Lighten,
    ColorDodge,
    ColorBurn,
    HardLight,
    SoftLight,
    Difference,
    Exclusion,
    Hue,
    Saturation,
    Color,
    Luminosity,
    Add,
};

enum class MaskMethod {
    Alpha,
    InvAlpha,
    Luma,
    InvLuma,
    Add,
    Subtract,
    Intersect,
    Difference,
    Lighten,
    Darken,
};

enum class BlurDirection {
    Both,
    Horizontal,
    Vertical,
};

struct DropShadowEffectIR {
    std::optional<ColorProp> color;
    std::optional<NumberProp> opacity;
    std::optional<LengthProp> offset_x;
    std::optional<LengthProp> offset_y;
    std::optional<AngleProp> angle;
    std::optional<LengthProp> distance;
    std::optional<LengthProp> blur;
    std::optional<NumberProp> quality;
    SourceSpan span;
};

struct InnerShadowEffectIR {
    std::optional<ColorProp> color;
    std::optional<NumberProp> opacity;
    std::optional<LengthProp> offset_x;
    std::optional<LengthProp> offset_y;
    std::optional<AngleProp> angle;
    std::optional<LengthProp> distance;
    std::optional<LengthProp> blur;
    std::optional<NumberProp> quality;
    SourceSpan span;
};

struct OuterGlowEffectIR {
    bool self_color = true;
    std::optional<ColorProp> color;
    std::optional<NumberProp> opacity;
    std::optional<LengthProp> blur;
    std::optional<NumberProp> quality;
    SourceSpan span;
};

struct InnerGlowEffectIR {
    std::optional<ColorProp> color;
    std::optional<NumberProp> opacity;
    std::optional<LengthProp> blur;
    std::optional<NumberProp> quality;
    SourceSpan span;
};

struct BlurEffectIR {
    LengthProp sigma;
    BlurDirection direction = BlurDirection::Both;
    std::optional<NumberProp> quality;
    SourceSpan span;
};

struct EffectIR {
    using Variant = std::variant<DropShadowEffectIR, InnerShadowEffectIR, OuterGlowEffectIR,
                                 InnerGlowEffectIR, BlurEffectIR>;

    Variant value;
    SourceSpan span;
};

} // namespace codlustrator::ir
