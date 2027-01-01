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

enum class GrainBlend {
    Overlay,
    SoftLight,
    Multiply,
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

struct GrainEffectIR {
    std::optional<NumberProp> amount;   // 0.0..1.0 (default 0.15)
    std::optional<NumberProp> scale;    // texel size in px (default 1.0, > 0)
    std::optional<BoolProp> monochrome; // default true
    GrainBlend blend = GrainBlend::Overlay;
    std::optional<NumberProp> seed;     // default 0
    SourceSpan span;
};

struct EffectIR {
    using Variant = std::variant<DropShadowEffectIR, InnerShadowEffectIR, OuterGlowEffectIR,
                                 InnerGlowEffectIR, BlurEffectIR, GrainEffectIR>;

    Variant value;
    SourceSpan span;
};

} // namespace codlustrator::ir
