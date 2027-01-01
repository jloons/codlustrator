#pragma once

#include <cstdint>
#include <string>
#include <variant>

namespace codlustrator::expr {

enum class LengthUnit {
    Px,
    Mm,
    Cm,
    In,
    Pt,
    Percent,
    Em,
};

enum class Axis {
    Horizontal,
    Vertical,
    Diagonal,
};

struct LengthValue {
    double amount = 0.0;
    LengthUnit unit = LengthUnit::Px;
};

struct AngleValue {
    double degrees = 0.0;
};

struct ColorValue {
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
    uint8_t a = 255;

    bool operator==(const ColorValue& o) const noexcept {
        return r == o.r && g == o.g && b == o.b && a == o.a;
    }
};

struct PaletteRefValue {
    std::string ref;
};

struct ExprValue {
    using Variant =
        std::variant<double, LengthValue, AngleValue, ColorValue, std::string, bool,
                     PaletteRefValue>;

    Variant data = 0.0;

    static ExprValue number(double v) { return ExprValue{v}; }
    static ExprValue length(double amount, LengthUnit unit = LengthUnit::Px) {
        return ExprValue{LengthValue{amount, unit}};
    }
    static ExprValue angle(double deg) { return ExprValue{AngleValue{deg}}; }
    static ExprValue color(ColorValue c) { return ExprValue{c}; }
    static ExprValue string(std::string s) { return ExprValue{std::move(s)}; }
    static ExprValue boolean(bool b) { return ExprValue{b}; }
    static ExprValue palette_ref(std::string ref) {
        return ExprValue{PaletteRefValue{std::move(ref)}};
    }

    bool is_number() const noexcept { return std::holds_alternative<double>(data); }
    bool is_length() const noexcept { return std::holds_alternative<LengthValue>(data); }
    bool is_angle() const noexcept { return std::holds_alternative<AngleValue>(data); }
    bool is_color() const noexcept { return std::holds_alternative<ColorValue>(data); }
    bool is_string() const noexcept { return std::holds_alternative<std::string>(data); }
    bool is_bool() const noexcept { return std::holds_alternative<bool>(data); }
    bool is_palette_ref() const noexcept { return std::holds_alternative<PaletteRefValue>(data); }

    double as_number() const noexcept { return std::get<double>(data); }
    const LengthValue& as_length() const noexcept { return std::get<LengthValue>(data); }
    const AngleValue& as_angle() const noexcept { return std::get<AngleValue>(data); }
    const ColorValue& as_color() const noexcept { return std::get<ColorValue>(data); }
    const std::string& as_string() const noexcept { return std::get<std::string>(data); }
    bool as_bool() const noexcept { return std::get<bool>(data); }
    const PaletteRefValue& as_palette_ref() const noexcept {
        return std::get<PaletteRefValue>(data);
    }
};

} // namespace codlustrator::expr
