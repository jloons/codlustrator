#pragma once

#include "common/source_span.h"
#include "ir/prop.h"

#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace codlustrator::ir {

enum class DeformAnchor {
    Start,
    Center,
    End,
};

enum class DeformAxis {
    X,
    Y,
    Normal,
};

enum class DeformFade {
    None,
    Start,
    End,
    Both,
};

enum class DeformInterpolation {
    Smooth,
    Linear,
};

struct SwayDeformIR {
    LengthProp amplitude = LengthProp::literal(0.0);
    DeformAnchor anchor = DeformAnchor::Start;
    DeformAxis axis = DeformAxis::X;
    std::optional<NumberProp> power;
    SourceSpan span;
};

struct WaveDeformIR {
    LengthProp amplitude = LengthProp::literal(0.0);
    std::optional<NumberProp> frequency;
    std::optional<AngleProp> phase;
    DeformFade fade = DeformFade::None;
    DeformAxis axis = DeformAxis::Y;
    SourceSpan span;
};

struct BendDeformIR {
    AngleProp angle = AngleProp::literal(0.0);
    DeformAxis axis = DeformAxis::X;
    DeformAnchor anchor = DeformAnchor::Center;
    SourceSpan span;
};

struct BulgeDeformIR {
    NumberProp amount = NumberProp::literal(0.0);
    DeformAxis axis = DeformAxis::Y;
    std::optional<NumberProp> center;
    SourceSpan span;
};

struct TaperDeformIR {
    NumberProp amount = NumberProp::literal(0.0);
    DeformAxis axis = DeformAxis::Y;
    DeformAnchor anchor = DeformAnchor::Start;
    std::optional<NumberProp> center;
    SourceSpan span;
};

struct TwistDeformIR {
    AngleProp angle = AngleProp::literal(0.0);
    DeformAxis axis = DeformAxis::Y;
    DeformAnchor anchor = DeformAnchor::Center;
    SourceSpan span;
};

struct SkewDeformIR {
    AngleProp angle = AngleProp::literal(0.0);
    DeformAxis axis = DeformAxis::X;
    DeformAnchor anchor = DeformAnchor::Start;
    SourceSpan span;
};

struct RoughenDeformIR {
    LengthProp amount = LengthProp::literal(0.0);
    std::optional<NumberProp> detail;
    int seed = 0;
    SourceSpan span;
};

struct LatticePointIR {
    std::string id;
    LengthProp x = LengthProp::literal(0.0);
    LengthProp y = LengthProp::literal(0.0);
    SourceSpan span;
};

struct LatticeDeformIR {
    uint32_t rows = 2;
    uint32_t cols = 2;
    DeformInterpolation interpolation = DeformInterpolation::Smooth;
    std::vector<LatticePointIR> points;
    SourceSpan span;
};

struct PinControlIR {
    std::string id;
    LengthProp rest_x = LengthProp::literal(0.0);
    LengthProp rest_y = LengthProp::literal(0.0);
    std::optional<LengthProp> x;
    std::optional<LengthProp> y;
    std::optional<LengthProp> radius;
    std::optional<NumberProp> weight;
    std::optional<AngleProp> rotate;
    SourceSpan span;
};

struct PinsDeformIR {
    std::vector<PinControlIR> pins;
    SourceSpan span;
};

struct SpineDeformIR {
    StringProp guide;
    DeformAxis rest_axis = DeformAxis::Y;
    bool stretch = false;
    SourceSpan span;
};

struct DeformIR {
    using Variant =
        std::variant<SwayDeformIR, WaveDeformIR, BendDeformIR, BulgeDeformIR, TaperDeformIR,
                     TwistDeformIR, SkewDeformIR, RoughenDeformIR, LatticeDeformIR, PinsDeformIR,
                     SpineDeformIR>;

    Variant value;
    SourceSpan span;
};

} // namespace codlustrator::ir
