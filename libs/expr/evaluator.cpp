#include "expr/evaluator.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>
#include <vector>

namespace codlustrator::expr {

namespace {

int hex_digit(char c) noexcept {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

uint8_t clamp_u8(double v) noexcept {
    if (v <= 0.0) return 0;
    if (v >= 255.0) return 255;
    return static_cast<uint8_t>(std::lround(v));
}

void rgb_to_hsl(const ColorValue& c, double& h, double& s, double& l) noexcept {
    const double r = c.r / 255.0;
    const double g = c.g / 255.0;
    const double b = c.b / 255.0;
    const double mx = std::max({r, g, b});
    const double mn = std::min({r, g, b});
    const double d = mx - mn;
    l = (mx + mn) * 0.5;
    if (d == 0.0) {
        h = 0.0;
        s = 0.0;
        return;
    }
    s = l > 0.5 ? d / (2.0 - mx - mn) : d / (mx + mn);
    if (mx == r) {
        h = (g - b) / d + (g < b ? 6.0 : 0.0);
    } else if (mx == g) {
        h = (b - r) / d + 2.0;
    } else {
        h = (r - g) / d + 4.0;
    }
    h *= 60.0;
}

double hue_to_rgb(double p, double q, double t) noexcept {
    if (t < 0.0) t += 1.0;
    if (t > 1.0) t -= 1.0;
    if (t < 1.0 / 6.0) return p + (q - p) * 6.0 * t;
    if (t < 0.5) return q;
    if (t < 2.0 / 3.0) return p + (q - p) * (2.0 / 3.0 - t) * 6.0;
    return p;
}

ColorValue hsl_to_rgb(double h, double s, double l, uint8_t a) noexcept {
    h = std::fmod(h, 360.0);
    if (h < 0.0) h += 360.0;
    s = std::clamp(s, 0.0, 1.0);
    l = std::clamp(l, 0.0, 1.0);

    if (s == 0.0) {
        const uint8_t v = clamp_u8(l * 255.0);
        return ColorValue{v, v, v, a};
    }
    const double q = l < 0.5 ? l * (1.0 + s) : l + s - l * s;
    const double p = 2.0 * l - q;
    const double hk = h / 360.0;
    return ColorValue{
        clamp_u8(hue_to_rgb(p, q, hk + 1.0 / 3.0) * 255.0),
        clamp_u8(hue_to_rgb(p, q, hk) * 255.0),
        clamp_u8(hue_to_rgb(p, q, hk - 1.0 / 3.0) * 255.0),
        a,
    };
}

std::string format_number(double v) {
    if (std::fabs(v - std::round(v)) < 1e-9 && std::fabs(v) < 1e15) {
        return std::to_string(static_cast<int64_t>(std::llround(v)));
    }
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.6g", v);
    return std::string(buf);
}

const char* value_type_name(const ExprValue& v) noexcept {
    if (v.is_number()) return "Number";
    if (v.is_length()) return "Length";
    if (v.is_angle()) return "Angle";
    if (v.is_color()) return "Color";
    if (v.is_string()) return "String";
    if (v.is_bool()) return "Bool";
    if (v.is_palette_ref()) return "PaletteRef";
    return "Unknown";
}

bool is_zero_number(const ExprValue& v) noexcept {
    return v.is_number() && v.as_number() == 0.0;
}

std::string value_to_string(const ExprValue& v, const ExprContext& ctx,
                            bool strip_length_unit = false) {
    if (v.is_string()) return v.as_string();
    if (v.is_number()) return format_number(v.as_number());
    if (v.is_length()) {
        std::string num = format_number(resolve_length_to_px(v.as_length(), ctx));
        return strip_length_unit ? num : (num + "px");
    }
    if (v.is_angle()) return format_number(v.as_angle().degrees) + "deg";
    if (v.is_color()) return format_color_hex(v.as_color());
    if (v.is_bool()) return v.as_bool() ? "true" : "false";
    if (v.is_palette_ref()) return v.as_palette_ref().ref;
    return {};
}

enum class TokKind {
    End,
    Number,
    Length,
    Angle,
    Color,
    String,
    Var,
    Ref,
    Ident,
    Plus,
    Minus,
    Star,
    Slash,
    Percent,
    EqEq,
    NotEq,
    Lt,
    Le,
    Gt,
    Ge,
    LParen,
    RParen,
    Comma,
};

struct ParsedVal {
    ExprValue value;
    bool is_zero_literal = false;
};

struct Token {
    TokKind kind = TokKind::End;
    std::string text;
    double num = 0.0;
    LengthUnit unit = LengthUnit::Px;
    ColorValue color{};
};

bool is_ident_start(char c) noexcept {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

bool is_ident_char(char c) noexcept {
    return is_ident_start(c) || (c >= '0' && c <= '9') || c == '-';
}

bool is_var_char(char c) noexcept {
    return is_ident_char(c) || c == '.';
}

bool is_ref_char(char c) noexcept {
    return is_ident_char(c) || c == '/' || c == '.';
}

class ExprParser {
public:
    ExprParser(std::string_view input, const SourceSpan& span, const ExprContext& ctx)
        : input_(input), span_(span), ctx_(ctx) {
        tokenize();
    }

    Result<ExprValue> parse() {
        if (diags_.has_errors()) {
            return Result<ExprValue>::err(std::move(diags_));
        }
        if (peek().kind == TokKind::End) {
            diags_.add_error("E300", "empty expression", span_);
            return Result<ExprValue>::err(std::move(diags_));
        }

        auto val = parse_equality();
        if (!val.has_value()) {
            return Result<ExprValue>::err(std::move(diags_));
        }
        if (peek().kind != TokKind::End) {
            diags_.add_error("E300", "unexpected token '" + peek().text + "' in expression", span_);
            return Result<ExprValue>::err(std::move(diags_));
        }
        if (diags_.has_errors()) {
            return Result<ExprValue>::err(std::move(diags_));
        }
        return Result<ExprValue>::ok(std::move(val->value), std::move(diags_));
    }

private:
    void tokenize() {
        size_t i = 0;
        while (i < input_.size()) {
            const char c = input_[i];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
                ++i;
                continue;
            }
            if (c == '+') {
                tokens_.push_back(Token{TokKind::Plus, "+", 0.0, LengthUnit::Px, {}});
                ++i;
            } else if (c == '-') {
                tokens_.push_back(Token{TokKind::Minus, "-", 0.0, LengthUnit::Px, {}});
                ++i;
            } else if (c == '*') {
                tokens_.push_back(Token{TokKind::Star, "*", 0.0, LengthUnit::Px, {}});
                ++i;
            } else if (c == '/') {
                tokens_.push_back(Token{TokKind::Slash, "/", 0.0, LengthUnit::Px, {}});
                ++i;
            } else if (c == '%') {
                tokens_.push_back(Token{TokKind::Percent, "%", 0.0, LengthUnit::Px, {}});
                ++i;
            } else if (c == '=') {
                if (i + 1 < input_.size() && input_[i + 1] == '=') {
                    tokens_.push_back(Token{TokKind::EqEq, "==", 0.0, LengthUnit::Px, {}});
                    i += 2;
                } else {
                    diags_.add_error(
                        "E300", "unexpected '=' (hint: use '==' for equality comparison)", span_);
                    return;
                }
            } else if (c == '!') {
                if (i + 1 < input_.size() && input_[i + 1] == '=') {
                    tokens_.push_back(Token{TokKind::NotEq, "!=", 0.0, LengthUnit::Px, {}});
                    i += 2;
                } else {
                    diags_.add_error(
                        "E300", "unexpected '!' (hint: use '!=' for inequality comparison)", span_);
                    return;
                }
            } else if (c == '<') {
                if (i + 1 < input_.size() && input_[i + 1] == '=') {
                    tokens_.push_back(Token{TokKind::Le, "<=", 0.0, LengthUnit::Px, {}});
                    i += 2;
                } else {
                    tokens_.push_back(Token{TokKind::Lt, "<", 0.0, LengthUnit::Px, {}});
                    ++i;
                }
            } else if (c == '>') {
                if (i + 1 < input_.size() && input_[i + 1] == '=') {
                    tokens_.push_back(Token{TokKind::Ge, ">=", 0.0, LengthUnit::Px, {}});
                    i += 2;
                } else {
                    tokens_.push_back(Token{TokKind::Gt, ">", 0.0, LengthUnit::Px, {}});
                    ++i;
                }
            } else if (c == '(') {
                tokens_.push_back(Token{TokKind::LParen, "(", 0.0, LengthUnit::Px, {}});
                ++i;
            } else if (c == ')') {
                tokens_.push_back(Token{TokKind::RParen, ")", 0.0, LengthUnit::Px, {}});
                ++i;
            } else if (c == ',') {
                tokens_.push_back(Token{TokKind::Comma, ",", 0.0, LengthUnit::Px, {}});
                ++i;
            } else if (c == '#') {
                size_t start = i++;
                while (i < input_.size() && hex_digit(input_[i]) >= 0) {
                    ++i;
                }
                std::string_view hex_sv = input_.substr(start, i - start);
                auto col = parse_hex_color(hex_sv);
                if (!col.has_value()) {
                    diags_.add_error("E300", "invalid hex color '" + std::string(hex_sv) + "'",
                                     span_);
                    return;
                }
                tokens_.push_back(Token{TokKind::Color, std::string(hex_sv), 0.0, LengthUnit::Px,
                                        *col});
            } else if (c == '"') {
                ++i;
                std::string s;
                bool closed = false;
                while (i < input_.size()) {
                    if (input_[i] == '"') {
                        closed = true;
                        ++i;
                        break;
                    }
                    if (input_[i] == '\\' && i + 1 < input_.size()) {
                        ++i;
                        switch (input_[i]) {
                            case 'n': s.push_back('\n'); break;
                            case 't': s.push_back('\t'); break;
                            case '"': s.push_back('"'); break;
                            case '\\': s.push_back('\\'); break;
                            default: s.push_back(input_[i]); break;
                        }
                        ++i;
                        continue;
                    }
                    s.push_back(input_[i++]);
                }
                if (!closed) {
                    diags_.add_error("E300", "unterminated string literal in expression", span_);
                    return;
                }
                tokens_.push_back(Token{TokKind::String, std::move(s), 0.0, LengthUnit::Px, {}});
            } else if (c == '$') {
                if (i + 1 < input_.size() && input_[i + 1] == '{') {
                    diags_.add_error(
                        "E300",
                        "unexpected '${...}' in expression (hint: remove '${' and '}'; '${...}' "
                        "is only for interpolated string literals)",
                        span_);
                    return;
                }
                size_t start = ++i;
                while (i < input_.size() && is_var_char(input_[i])) {
                    ++i;
                }
                if (i == start) {
                    diags_.add_error("E300", "expected variable name after '$'", span_);
                    return;
                }
                tokens_.push_back(
                    Token{TokKind::Var, std::string(input_.substr(start, i - start)), 0.0,
                          LengthUnit::Px, {}});
            } else if (c == '@') {
                size_t start = i++;
                while (i < input_.size() && is_ref_char(input_[i])) {
                    ++i;
                }
                if (i == start + 1) {
                    diags_.add_error("E300", "expected resource path after '@'", span_);
                    return;
                }
                tokens_.push_back(
                    Token{TokKind::Ref, std::string(input_.substr(start, i - start)), 0.0,
                          LengthUnit::Px, {}});
            } else if ((c >= '0' && c <= '9') ||
                       (c == '.' && i + 1 < input_.size() && input_[i + 1] >= '0' &&
                        input_[i + 1] <= '9')) {
                size_t start = i;
                while (i < input_.size() && (input_[i] >= '0' && input_[i] <= '9')) ++i;
                if (i < input_.size() && input_[i] == '.') {
                    ++i;
                    while (i < input_.size() && (input_[i] >= '0' && input_[i] <= '9')) ++i;
                }
                if (i < input_.size() && (input_[i] == 'e' || input_[i] == 'E')) {
                    size_t exp_pos = i + 1;
                    if (exp_pos < input_.size() &&
                        (input_[exp_pos] == '+' || input_[exp_pos] == '-')) {
                        ++exp_pos;
                    }
                    if (exp_pos < input_.size() && input_[exp_pos] >= '0' &&
                        input_[exp_pos] <= '9') {
                        i = exp_pos;
                        while (i < input_.size() && input_[i] >= '0' && input_[i] <= '9') ++i;
                    }
                }
                std::string num_str(input_.substr(start, i - start));
                double val = std::strtod(num_str.c_str(), nullptr);

                // Optional unit suffix.
                size_t ustart = i;
                if (i < input_.size() && input_[i] == '%') {
                    const size_t next = i + 1;
                    const bool followed_by_operand =
                        next < input_.size() &&
                        ((input_[next] >= '0' && input_[next] <= '9') ||
                         (input_[next] == '.' && next + 1 < input_.size() &&
                          input_[next + 1] >= '0' && input_[next + 1] <= '9') ||
                         input_[next] == '$' || input_[next] == '(' ||
                         is_ident_start(input_[next]));
                    if (!followed_by_operand) {
                        ++i;
                    }
                } else {
                    while (i < input_.size() &&
                           ((input_[i] >= 'a' && input_[i] <= 'z') ||
                            (input_[i] >= 'A' && input_[i] <= 'Z'))) {
                        ++i;
                    }
                }
                std::string_view unit_sv = input_.substr(ustart, i - ustart);
                if (unit_sv.empty()) {
                    tokens_.push_back(Token{TokKind::Number, num_str, val, LengthUnit::Px, {}});
                } else if (unit_sv == "px") {
                    tokens_.push_back(Token{TokKind::Length, num_str + "px", val, LengthUnit::Px,
                                            {}});
                } else if (unit_sv == "mm") {
                    tokens_.push_back(Token{TokKind::Length, num_str + "mm", val, LengthUnit::Mm,
                                            {}});
                } else if (unit_sv == "cm") {
                    tokens_.push_back(Token{TokKind::Length, num_str + "cm", val, LengthUnit::Cm,
                                            {}});
                } else if (unit_sv == "in") {
                    tokens_.push_back(Token{TokKind::Length, num_str + "in", val, LengthUnit::In,
                                            {}});
                } else if (unit_sv == "pt") {
                    tokens_.push_back(Token{TokKind::Length, num_str + "pt", val, LengthUnit::Pt,
                                            {}});
                } else if (unit_sv == "em") {
                    tokens_.push_back(Token{TokKind::Length, num_str + "em", val, LengthUnit::Em,
                                            {}});
                } else if (unit_sv == "%") {
                    tokens_.push_back(Token{TokKind::Length, num_str + "%", val,
                                            LengthUnit::Percent, {}});
                } else if (unit_sv == "deg") {
                    tokens_.push_back(Token{TokKind::Angle, num_str + "deg", val, LengthUnit::Px,
                                            {}});
                } else if (unit_sv == "rad") {
                    tokens_.push_back(Token{TokKind::Angle, num_str + "rad",
                                            val * 180.0 / std::numbers::pi, LengthUnit::Px, {}});
                } else {
                    diags_.add_error("E300", "unknown unit '" + std::string(unit_sv) + "'", span_);
                    return;
                }
            } else if (is_ident_start(c)) {
                size_t start = i++;
                while (i < input_.size() && is_ident_char(input_[i])) ++i;
                tokens_.push_back(
                    Token{TokKind::Ident, std::string(input_.substr(start, i - start)), 0.0,
                          LengthUnit::Px, {}});
            } else {
                diags_.add_error("E300", std::string("unexpected character '") + c + "'", span_);
                return;
            }
        }
        tokens_.push_back(Token{TokKind::End, "", 0.0, LengthUnit::Px, {}});
    }

    const Token& peek() const noexcept { return tokens_[pos_]; }
    const Token& advance() noexcept { return tokens_[pos_++]; }

    std::optional<double> to_px_checked(const LengthValue& len) {
        if (len.unit == LengthUnit::Percent && !ctx_.allow_percent) {
            diags_.add_error("E305", "percentage unit '%' is not allowed in this context", span_);
            return std::nullopt;
        }
        if (len.unit == LengthUnit::Em && ctx_.em_px <= 0.0) {
            diags_.add_error(
                "E305", "unit 'em' is only allowed in font-relative properties (e.g. 'line_height')",
                span_);
            return std::nullopt;
        }
        return resolve_length_to_px(len, ctx_);
    }

    void emit_comparison_type_error(const char* op_str, const ExprValue& lhs,
                                    const ExprValue& rhs) {
        std::string msg = std::string("incompatible types for '") + op_str +
                          "' operator: got " + value_type_name(lhs) + " and " +
                          value_type_name(rhs);
        if ((lhs.is_length() && is_zero_number(rhs)) ||
            (is_zero_number(lhs) && rhs.is_length())) {
            msg += " (hint: use '0px' instead of '0')";
        } else if ((lhs.is_angle() && is_zero_number(rhs)) ||
                   (is_zero_number(lhs) && rhs.is_angle())) {
            msg += " (hint: use '0deg' instead of '0')";
        }
        diags_.add_error("E302", std::move(msg), span_);
    }

    std::optional<ParsedVal> parse_equality() {
        auto lhs = parse_relational();
        if (!lhs.has_value()) return std::nullopt;

        while (peek().kind == TokKind::EqEq || peek().kind == TokKind::NotEq) {
            const TokKind op = advance().kind;
            const char* op_str = (op == TokKind::EqEq) ? "==" : "!=";
            auto rhs = parse_relational();
            if (!rhs.has_value()) return std::nullopt;

            bool eq = false;
            const ExprValue& lv = lhs->value;
            const ExprValue& rv = rhs->value;
            if (lv.is_number() && rv.is_number()) {
                eq = (lv.as_number() == rv.as_number());
            } else if (lv.is_length() && rv.is_length()) {
                auto a = to_px_checked(lv.as_length());
                auto b = to_px_checked(rv.as_length());
                if (!a || !b) return std::nullopt;
                eq = (*a == *b);
            } else if (lv.is_angle() && rv.is_angle()) {
                eq = (lv.as_angle().degrees == rv.as_angle().degrees);
            } else if (lv.is_string() && rv.is_string()) {
                eq = (lv.as_string() == rv.as_string());
            } else if (lv.is_bool() && rv.is_bool()) {
                eq = (lv.as_bool() == rv.as_bool());
            } else if (lv.is_color() && rv.is_color()) {
                eq = (lv.as_color() == rv.as_color());
            } else {
                emit_comparison_type_error(op_str, lv, rv);
                return std::nullopt;
            }
            lhs = ParsedVal{ExprValue::boolean(op == TokKind::EqEq ? eq : !eq), false};
        }
        return lhs;
    }

    std::optional<ParsedVal> parse_relational() {
        auto lhs = parse_add_sub();
        if (!lhs.has_value()) return std::nullopt;

        while (peek().kind == TokKind::Lt || peek().kind == TokKind::Le ||
               peek().kind == TokKind::Gt || peek().kind == TokKind::Ge) {
            const TokKind op = advance().kind;
            const char* op_str = (op == TokKind::Lt)
                                     ? "<"
                                     : (op == TokKind::Le ? "<=" : (op == TokKind::Gt ? ">" : ">="));
            auto rhs = parse_add_sub();
            if (!rhs.has_value()) return std::nullopt;

            auto eval_ord = [&](auto a, auto b) -> bool {
                if (op == TokKind::Lt) return a < b;
                if (op == TokKind::Le) return a <= b;
                if (op == TokKind::Gt) return a > b;
                return a >= b;
            };

            bool res = false;
            const ExprValue& lv = lhs->value;
            const ExprValue& rv = rhs->value;
            if (lv.is_number() && rv.is_number()) {
                res = eval_ord(lv.as_number(), rv.as_number());
            } else if (lv.is_length() && rv.is_length()) {
                auto a = to_px_checked(lv.as_length());
                auto b = to_px_checked(rv.as_length());
                if (!a || !b) return std::nullopt;
                res = eval_ord(*a, *b);
            } else if (lv.is_angle() && rv.is_angle()) {
                res = eval_ord(lv.as_angle().degrees, rv.as_angle().degrees);
            } else if (lv.is_string() && rv.is_string()) {
                res = eval_ord(lv.as_string(), rv.as_string());
            } else if (lv.is_bool() && rv.is_bool()) {
                res = eval_ord(lv.as_bool(), rv.as_bool());
            } else {
                emit_comparison_type_error(op_str, lv, rv);
                return std::nullopt;
            }
            lhs = ParsedVal{ExprValue::boolean(res), false};
        }
        return lhs;
    }

    std::optional<ParsedVal> parse_add_sub() {
        auto lhs = parse_mul_div();
        if (!lhs.has_value()) return std::nullopt;

        while (peek().kind == TokKind::Plus || peek().kind == TokKind::Minus) {
            const TokKind op = advance().kind;
            auto rhs = parse_mul_div();
            if (!rhs.has_value()) return std::nullopt;

            const double sign = (op == TokKind::Plus) ? 1.0 : -1.0;
            const ExprValue& lv = lhs->value;
            const ExprValue& rv = rhs->value;
            if (lv.is_number() && rv.is_number()) {
                lhs = ParsedVal{ExprValue::number(lv.as_number() + sign * rv.as_number()), false};
            } else if (lv.is_length() && rv.is_length()) {
                auto a = to_px_checked(lv.as_length());
                auto b = to_px_checked(rv.as_length());
                if (!a || !b) return std::nullopt;
                lhs = ParsedVal{ExprValue::length(*a + sign * *b, LengthUnit::Px), false};
            } else if (lhs->is_zero_literal && rv.is_length()) {
                auto b = to_px_checked(rv.as_length());
                if (!b) return std::nullopt;
                lhs = ParsedVal{ExprValue::length(sign * *b, LengthUnit::Px), false};
            } else if (lv.is_length() && rhs->is_zero_literal) {
                auto a = to_px_checked(lv.as_length());
                if (!a) return std::nullopt;
                lhs = ParsedVal{ExprValue::length(*a, LengthUnit::Px), false};
            } else if (lv.is_angle() && rv.is_angle()) {
                lhs = ParsedVal{
                    ExprValue::angle(lv.as_angle().degrees + sign * rv.as_angle().degrees), false};
            } else if (lhs->is_zero_literal && rv.is_angle()) {
                lhs = ParsedVal{ExprValue::angle(sign * rv.as_angle().degrees), false};
            } else if (lv.is_angle() && rhs->is_zero_literal) {
                lhs = ParsedVal{ExprValue::angle(lv.as_angle().degrees), false};
            } else {
                const char* op_ch = (op == TokKind::Plus) ? "+" : "-";
                std::string msg = std::string("incompatible types for '") + op_ch +
                                  "' operator: got " + value_type_name(lv) + " and " +
                                  value_type_name(rv);
                if ((lv.is_length() && is_zero_number(rv)) ||
                    (is_zero_number(lv) && rv.is_length())) {
                    msg += " (hint: use '0px' instead of '0', or negate with '-$len')";
                } else if ((lv.is_angle() && is_zero_number(rv)) ||
                           (is_zero_number(lv) && rv.is_angle())) {
                    msg += " (hint: use '0deg' instead of '0')";
                } else if ((lv.is_length() && rv.is_number()) ||
                           (lv.is_number() && rv.is_length())) {
                    msg += " (hint: add a length unit like 'px')";
                } else if ((lv.is_angle() && rv.is_number()) ||
                           (lv.is_number() && rv.is_angle())) {
                    msg += " (hint: add an angle unit like 'deg')";
                }
                diags_.add_error("E302", std::move(msg), span_);
                return std::nullopt;
            }
        }
        return lhs;
    }

    std::optional<ParsedVal> parse_mul_div() {
        auto lhs = parse_unary();
        if (!lhs.has_value()) return std::nullopt;

        while (peek().kind == TokKind::Star || peek().kind == TokKind::Slash ||
               peek().kind == TokKind::Percent) {
            const TokKind op = advance().kind;
            auto rhs = parse_unary();
            if (!rhs.has_value()) return std::nullopt;

            const ExprValue& lv = lhs->value;
            const ExprValue& rv = rhs->value;
            if (op == TokKind::Star) {
                if (lv.is_number() && rv.is_number()) {
                    lhs = ParsedVal{ExprValue::number(lv.as_number() * rv.as_number()), false};
                } else if (lv.is_length() && rv.is_number()) {
                    auto a = to_px_checked(lv.as_length());
                    if (!a) return std::nullopt;
                    lhs = ParsedVal{ExprValue::length(*a * rv.as_number(), LengthUnit::Px), false};
                } else if (lv.is_number() && rv.is_length()) {
                    auto b = to_px_checked(rv.as_length());
                    if (!b) return std::nullopt;
                    lhs = ParsedVal{ExprValue::length(lv.as_number() * *b, LengthUnit::Px), false};
                } else if (lv.is_angle() && rv.is_number()) {
                    lhs = ParsedVal{ExprValue::angle(lv.as_angle().degrees * rv.as_number()), false};
                } else if (lv.is_number() && rv.is_angle()) {
                    lhs = ParsedVal{ExprValue::angle(lv.as_number() * rv.as_angle().degrees), false};
                } else {
                    diags_.add_error("E302",
                                     std::string("incompatible types for '*' operator: got ") +
                                         value_type_name(lv) + " and " + value_type_name(rv),
                                     span_);
                    return std::nullopt;
                }
            } else if (op == TokKind::Slash) {
                if (lv.is_number() && rv.is_number()) {
                    if (rv.as_number() == 0.0) {
                        diags_.add_error("E303", "division by zero", span_);
                        return std::nullopt;
                    }
                    lhs = ParsedVal{ExprValue::number(lv.as_number() / rv.as_number()), false};
                } else if (lv.is_length() && rv.is_number()) {
                    if (rv.as_number() == 0.0) {
                        diags_.add_error("E303", "division by zero", span_);
                        return std::nullopt;
                    }
                    auto a = to_px_checked(lv.as_length());
                    if (!a) return std::nullopt;
                    lhs = ParsedVal{ExprValue::length(*a / rv.as_number(), LengthUnit::Px), false};
                } else if (lv.is_length() && rv.is_length()) {
                    auto a = to_px_checked(lv.as_length());
                    auto b = to_px_checked(rv.as_length());
                    if (!a || !b) return std::nullopt;
                    if (*b == 0.0) {
                        diags_.add_error("E303", "division by zero", span_);
                        return std::nullopt;
                    }
                    lhs = ParsedVal{ExprValue::number(*a / *b), false};
                } else if (lv.is_angle() && rv.is_number()) {
                    if (rv.as_number() == 0.0) {
                        diags_.add_error("E303", "division by zero", span_);
                        return std::nullopt;
                    }
                    lhs = ParsedVal{ExprValue::angle(lv.as_angle().degrees / rv.as_number()), false};
                } else {
                    diags_.add_error("E302",
                                     std::string("incompatible types for '/' operator: got ") +
                                         value_type_name(lv) + " and " + value_type_name(rv),
                                     span_);
                    return std::nullopt;
                }
            } else {
                if (lv.is_number() && rv.is_number()) {
                    if (rv.as_number() == 0.0) {
                        diags_.add_error("E303", "modulo by zero", span_);
                        return std::nullopt;
                    }
                    double rem = std::fmod(lv.as_number(), rv.as_number());
                    if (rem == 0.0) rem = 0.0;
                    lhs = ParsedVal{ExprValue::number(rem), false};
                } else {
                    diags_.add_error("E302",
                                     std::string("incompatible types for '%' operator: got ") +
                                         value_type_name(lv) + " and " + value_type_name(rv),
                                     span_);
                    return std::nullopt;
                }
            }
        }
        return lhs;
    }

    std::optional<ParsedVal> parse_unary() {
        if (peek().kind == TokKind::Minus) {
            advance();
            auto v = parse_unary();
            if (!v) return std::nullopt;
            if (v->value.is_number()) {
                return ParsedVal{ExprValue::number(-v->value.as_number()), v->is_zero_literal};
            }
            if (v->value.is_length()) {
                return ParsedVal{
                    ExprValue::length(-v->value.as_length().amount, v->value.as_length().unit),
                    false};
            }
            if (v->value.is_angle()) {
                return ParsedVal{ExprValue::angle(-v->value.as_angle().degrees), false};
            }
            diags_.add_error("E302", "unary '-' requires number, length, or angle", span_);
            return std::nullopt;
        }
        if (peek().kind == TokKind::Plus) {
            advance();
            return parse_unary();
        }
        return parse_primary();
    }

    std::optional<double> as_ratio_01(const ExprValue& v) {
        if (v.is_number()) return std::clamp(v.as_number(), 0.0, 1.0);
        if (v.is_length() && v.as_length().unit == LengthUnit::Percent) {
            return std::clamp(v.as_length().amount / 100.0, 0.0, 1.0);
        }
        diags_.add_error("E302", "expected number (0..1) or percentage (0%..100%)", span_);
        return std::nullopt;
    }

    std::optional<ExprValue> eval_function(const std::string& name,
                                           const std::vector<ExprValue>& args) {
        auto check_arity = [&](size_t expected) -> bool {
            if (args.size() != expected) {
                diags_.add_error("E304",
                                 "function '" + name + "' expects " + std::to_string(expected) +
                                     " arguments, got " + std::to_string(args.size()),
                                 span_);
                return false;
            }
            return true;
        };

        if (name == "abs" || name == "round" || name == "floor" || name == "ceil") {
            if (!check_arity(1)) return std::nullopt;
            auto apply = [&](double x) -> double {
                if (name == "abs") return std::fabs(x);
                if (name == "round") return std::round(x);
                if (name == "floor") return std::floor(x);
                return std::ceil(x);
            };
            if (args[0].is_number()) return ExprValue::number(apply(args[0].as_number()));
            if (args[0].is_length()) {
                auto px = to_px_checked(args[0].as_length());
                if (!px) return std::nullopt;
                return ExprValue::length(apply(*px), LengthUnit::Px);
            }
            diags_.add_error("E302", "function '" + name + "' expects number or length", span_);
            return std::nullopt;
        }

        if (name == "min" || name == "max") {
            if (!check_arity(2)) return std::nullopt;
            auto pick = [&](double a, double b) {
                return name == "min" ? std::min(a, b) : std::max(a, b);
            };
            if (args[0].is_number() && args[1].is_number()) {
                return ExprValue::number(pick(args[0].as_number(), args[1].as_number()));
            }
            if (args[0].is_length() && args[1].is_length()) {
                auto a = to_px_checked(args[0].as_length());
                auto b = to_px_checked(args[1].as_length());
                if (!a || !b) return std::nullopt;
                return ExprValue::length(pick(*a, *b), LengthUnit::Px);
            }
            diags_.add_error("E302",
                             "function '" + name +
                                 "' expects two numbers or two lengths, got " +
                                 value_type_name(args[0]) + " and " + value_type_name(args[1]),
                             span_);
            return std::nullopt;
        }

        if (name == "clamp") {
            if (!check_arity(3)) return std::nullopt;
            if (args[0].is_number() && args[1].is_number() && args[2].is_number()) {
                return ExprValue::number(
                    std::clamp(args[0].as_number(), args[1].as_number(), args[2].as_number()));
            }
            if (args[0].is_length() && args[1].is_length() && args[2].is_length()) {
                auto v = to_px_checked(args[0].as_length());
                auto lo = to_px_checked(args[1].as_length());
                auto hi = to_px_checked(args[2].as_length());
                if (!v || !lo || !hi) return std::nullopt;
                return ExprValue::length(std::clamp(*v, *lo, *hi), LengthUnit::Px);
            }
            diags_.add_error("E302",
                             std::string("clamp() expects three numbers or three lengths, got ") +
                                 value_type_name(args[0]) + ", " + value_type_name(args[1]) +
                                 ", and " + value_type_name(args[2]),
                             span_);
            return std::nullopt;
        }

        if (name == "lerp") {
            if (!check_arity(3) || !args[2].is_number()) {
                if (args.size() == 3) {
                    diags_.add_error("E302",
                                     std::string("lerp() 3rd argument must be a Number, got ") +
                                         value_type_name(args[2]),
                                     span_);
                }
                return std::nullopt;
            }
            const double t = args[2].as_number();
            if (args[0].is_number() && args[1].is_number()) {
                return ExprValue::number(args[0].as_number() +
                                         (args[1].as_number() - args[0].as_number()) * t);
            }
            if (args[0].is_length() && args[1].is_length()) {
                auto a = to_px_checked(args[0].as_length());
                auto b = to_px_checked(args[1].as_length());
                if (!a || !b) return std::nullopt;
                return ExprValue::length(*a + (*b - *a) * t, LengthUnit::Px);
            }
            diags_.add_error("E302",
                             std::string("lerp() expects two numbers or two lengths, got ") +
                                 value_type_name(args[0]) + " and " + value_type_name(args[1]),
                             span_);
            return std::nullopt;
        }

        if (name == "sin" || name == "cos" || name == "tan") {
            if (!check_arity(1)) return std::nullopt;
            double rad = 0.0;
            if (args[0].is_angle()) {
                rad = args[0].as_angle().degrees * std::numbers::pi / 180.0;
            } else if (args[0].is_number()) {
                rad = args[0].as_number();
            } else {
                diags_.add_error("E302", "function '" + name + "' expects angle or number", span_);
                return std::nullopt;
            }
            double res = 0.0;
            if (name == "sin") res = std::sin(rad);
            else if (name == "cos") res = std::cos(rad);
            else res = std::tan(rad);
            if (!std::isfinite(res)) {
                diags_.add_error("E303", "function '" + name + "' produced non-finite result",
                                 span_);
                return std::nullopt;
            }
            return ExprValue::number(res);
        }

        if (name == "sqrt") {
            if (!check_arity(1)) return std::nullopt;
            if (!args[0].is_number()) {
                diags_.add_error("E302", "sqrt() expects a number", span_);
                return std::nullopt;
            }
            const double x = args[0].as_number();
            if (x < 0.0 || !std::isfinite(x)) {
                diags_.add_error("E303", "sqrt() domain error (negative argument)", span_);
                return std::nullopt;
            }
            return ExprValue::number(std::sqrt(x));
        }

        if (name == "pow") {
            if (!check_arity(2)) return std::nullopt;
            if (!args[0].is_number() || !args[1].is_number()) {
                diags_.add_error("E302", "pow() expects two numbers", span_);
                return std::nullopt;
            }
            const double res = std::pow(args[0].as_number(), args[1].as_number());
            if (!std::isfinite(res)) {
                diags_.add_error("E303", "pow() produced non-finite result", span_);
                return std::nullopt;
            }
            return ExprValue::number(res);
        }

        if (name == "atan2") {
            if (!check_arity(2)) return std::nullopt;
            double y = 0.0, x = 0.0;
            if (args[0].is_number() && args[1].is_number()) {
                y = args[0].as_number();
                x = args[1].as_number();
            } else if (args[0].is_length() && args[1].is_length()) {
                auto py = to_px_checked(args[0].as_length());
                auto px = to_px_checked(args[1].as_length());
                if (!py || !px) return std::nullopt;
                y = *py;
                x = *px;
            } else {
                diags_.add_error("E302", "atan2() expects two numbers or two lengths", span_);
                return std::nullopt;
            }
            return ExprValue::angle(std::atan2(y, x) * 180.0 / std::numbers::pi);
        }

        if (name == "rgb") {
            if (!check_arity(3)) return std::nullopt;
            if (!args[0].is_number() || !args[1].is_number() || !args[2].is_number()) {
                diags_.add_error("E302", "rgb() expects three numbers (0..255)", span_);
                return std::nullopt;
            }
            return ExprValue::color(ColorValue{clamp_u8(args[0].as_number()),
                                               clamp_u8(args[1].as_number()),
                                               clamp_u8(args[2].as_number()), 255});
        }

        if (name == "rgba") {
            if (!check_arity(4)) return std::nullopt;
            if (!args[0].is_number() || !args[1].is_number() || !args[2].is_number()) {
                diags_.add_error("E302", "rgba() expects numeric RGB channels", span_);
                return std::nullopt;
            }
            auto a = as_ratio_01(args[3]);
            if (!a) return std::nullopt;
            return ExprValue::color(ColorValue{clamp_u8(args[0].as_number()),
                                               clamp_u8(args[1].as_number()),
                                               clamp_u8(args[2].as_number()), clamp_u8(*a * 255.0)});
        }

        if (name == "hsl") {
            if (!check_arity(3)) return std::nullopt;
            double h = 0.0;
            if (args[0].is_number()) h = args[0].as_number();
            else if (args[0].is_angle()) h = args[0].as_angle().degrees;
            else {
                diags_.add_error("E302", "hsl() hue must be number or angle", span_);
                return std::nullopt;
            }
            auto s = as_ratio_01(args[1]);
            auto l = as_ratio_01(args[2]);
            if (!s || !l) return std::nullopt;
            return ExprValue::color(hsl_to_rgb(h, *s, *l, 255));
        }

        if (name == "alpha") {
            if (!check_arity(2)) return std::nullopt;
            if (!args[0].is_color()) {
                diags_.add_error("E302", "alpha() expects a color as 1st argument", span_);
                return std::nullopt;
            }
            auto a = as_ratio_01(args[1]);
            if (!a) return std::nullopt;
            ColorValue c = args[0].as_color();
            c.a = clamp_u8(*a * 255.0);
            return ExprValue::color(c);
        }

        if (name == "darken" || name == "lighten") {
            if (!check_arity(2)) return std::nullopt;
            if (!args[0].is_color()) {
                diags_.add_error("E302", name + "() expects a color as 1st argument", span_);
                return std::nullopt;
            }
            auto delta = as_ratio_01(args[1]);
            if (!delta) return std::nullopt;
            ColorValue c = args[0].as_color();
            double h = 0.0, s = 0.0, l = 0.0;
            rgb_to_hsl(c, h, s, l);
            l = (name == "darken") ? std::clamp(l - *delta, 0.0, 1.0)
                                   : std::clamp(l + *delta, 0.0, 1.0);
            return ExprValue::color(hsl_to_rgb(h, s, l, c.a));
        }

        if (name == "mix") {
            if (!check_arity(3)) return std::nullopt;
            if (!args[0].is_color() || !args[1].is_color()) {
                diags_.add_error("E302", "mix() expects two colors", span_);
                return std::nullopt;
            }
            auto t = as_ratio_01(args[2]);
            if (!t) return std::nullopt;
            const ColorValue& a = args[0].as_color();
            const ColorValue& b = args[1].as_color();
            return ExprValue::color(ColorValue{
                clamp_u8(a.r + (b.r - a.r) * *t),
                clamp_u8(a.g + (b.g - a.g) * *t),
                clamp_u8(a.b + (b.b - a.b) * *t),
                clamp_u8(a.a + (b.a - a.a) * *t),
            });
        }

        if (name == "if") {
            if (!check_arity(3)) return std::nullopt;
            bool cond = false;
            if (args[0].is_bool()) {
                cond = args[0].as_bool();
            } else if (args[0].is_number()) {
                cond = (args[0].as_number() != 0.0);
            } else {
                diags_.add_error("E302",
                                 std::string("if() condition must be Bool or Number, got ") +
                                     value_type_name(args[0]),
                                 span_);
                return std::nullopt;
            }
            return cond ? args[1] : args[2];
        }

        if (name == "choose") {
            if (args.size() < 3) {
                diags_.add_error("E304",
                                 "function 'choose' expects at least 3 arguments (index and at "
                                 "least 2 values), got " +
                                     std::to_string(args.size()),
                                 span_);
                return std::nullopt;
            }
            if (!args[0].is_number()) {
                diags_.add_error("E302",
                                 std::string("choose() 1st argument must be a Number, got ") +
                                     value_type_name(args[0]),
                                 span_);
                return std::nullopt;
            }
            const double raw_idx = args[0].as_number();
            if (!std::isfinite(raw_idx)) {
                diags_.add_error("E303", "choose() index must be finite", span_);
                return std::nullopt;
            }
            const size_t n = args.size() - 1;
            double rem = std::fmod(std::floor(raw_idx), static_cast<double>(n));
            if (rem < 0.0) rem += static_cast<double>(n);
            const size_t idx = static_cast<size_t>(std::llround(rem)) % n;
            return args[1 + idx];
        }

        diags_.add_error("E304", "unknown function '" + name + "'", span_);
        return std::nullopt;
    }

    std::optional<ParsedVal> parse_primary() {
        const Token& tok = peek();
        if (tok.kind == TokKind::Number) {
            advance();
            return ParsedVal{ExprValue::number(tok.num), tok.num == 0.0};
        }
        if (tok.kind == TokKind::Length) {
            advance();
            if (tok.unit == LengthUnit::Percent && !ctx_.allow_percent) {
                diags_.add_error("E305", "percentage unit '%' is not allowed in this context",
                                 span_);
                return std::nullopt;
            }
            if (tok.unit == LengthUnit::Em && ctx_.em_px <= 0.0) {
                diags_.add_error(
                    "E305",
                    "unit 'em' is only allowed in font-relative properties (e.g. 'line_height')",
                    span_);
                return std::nullopt;
            }
            return ParsedVal{ExprValue::length(tok.num, tok.unit), false};
        }
        if (tok.kind == TokKind::Angle) {
            advance();
            return ParsedVal{ExprValue::angle(tok.num), false};
        }
        if (tok.kind == TokKind::Color) {
            advance();
            return ParsedVal{ExprValue::color(tok.color), false};
        }
        if (tok.kind == TokKind::String) {
            advance();
            return ParsedVal{ExprValue::string(tok.text), false};
        }
        if (tok.kind == TokKind::Var) {
            std::string name = advance().text;
            if (name == "artboard.w") {
                return ParsedVal{ExprValue::length(ctx_.artboard_w, LengthUnit::Px), false};
            }
            if (name == "artboard.h") {
                return ParsedVal{ExprValue::length(ctx_.artboard_h, LengthUnit::Px), false};
            }
            if (name == "parent.w") {
                return ParsedVal{ExprValue::length(ctx_.ref_w, LengthUnit::Px), false};
            }
            if (name == "parent.h") {
                return ParsedVal{ExprValue::length(ctx_.ref_h, LengthUnit::Px), false};
            }
            if (name == "time") {
                return ParsedVal{ExprValue::number(ctx_.time_sec), false};
            }
            if (name == "progress") {
                return ParsedVal{ExprValue::number(ctx_.progress), false};
            }
            if (ctx_.lookup_var) {
                if (auto found = ctx_.lookup_var(name)) {
                    return ParsedVal{*found, false};
                }
            }
            if (ctx_.is_suppressed_var && ctx_.is_suppressed_var(name)) {
                return std::nullopt;
            }
            diags_.add_error("E301", "unknown variable '$" + name + "'", span_);
            return std::nullopt;
        }
        if (tok.kind == TokKind::Ref) {
            std::string ref = advance().text;
            if (ctx_.lookup_ref) {
                if (auto found = ctx_.lookup_ref(ref)) {
                    return ParsedVal{*found, false};
                }
            }
            diags_.add_error("E301", "unknown reference '" + ref + "'", span_);
            return std::nullopt;
        }
        if (tok.kind == TokKind::Ident) {
            std::string id = advance().text;
            if (peek().kind == TokKind::LParen) {
                advance(); // '('
                std::vector<ExprValue> args;
                if (peek().kind != TokKind::RParen) {
                    while (true) {
                        auto arg = parse_equality();
                        if (!arg) return std::nullopt;
                        args.push_back(std::move(arg->value));
                        if (peek().kind == TokKind::Comma) {
                            advance();
                            continue;
                        }
                        break;
                    }
                }
                if (peek().kind != TokKind::RParen) {
                    diags_.add_error("E300", "expected ')' after arguments to '" + id + "'", span_);
                    return std::nullopt;
                }
                advance();
                auto fn_res = eval_function(id, args);
                if (!fn_res) return std::nullopt;
                return ParsedVal{std::move(*fn_res), false};
            }
            if (id == "true") return ParsedVal{ExprValue::boolean(true), false};
            if (id == "false") return ParsedVal{ExprValue::boolean(false), false};
            if (id == "pi") return ParsedVal{ExprValue::number(std::numbers::pi), false};
            if (id == "transparent" || id == "none") {
                return ParsedVal{ExprValue::color(ColorValue{0, 0, 0, 0}), false};
            }
            diags_.add_error("E300", "unexpected identifier '" + id + "'", span_);
            return std::nullopt;
        }
        if (tok.kind == TokKind::LParen) {
            advance();
            auto inner = parse_equality();
            if (!inner) return std::nullopt;
            if (peek().kind != TokKind::RParen) {
                diags_.add_error("E300", "expected closing ')'", span_);
                return std::nullopt;
            }
            advance();
            return inner;
        }

        diags_.add_error("E300", "unexpected token '" + tok.text + "'", span_);
        return std::nullopt;
    }

    std::string_view input_;
    SourceSpan span_;
    const ExprContext& ctx_;
    std::vector<Token> tokens_;
    size_t pos_ = 0;
    Diagnostics diags_;
};

} // namespace

std::optional<ColorValue> parse_hex_color(std::string_view text) {
    if (text == "transparent" || text == "none") {
        return ColorValue{0, 0, 0, 0};
    }
    if (text.empty() || text[0] != '#') {
        return std::nullopt;
    }
    std::string_view h = text.substr(1);
    auto byte2 = [&](size_t idx) -> int {
        int hi = hex_digit(h[idx]);
        int lo = hex_digit(h[idx + 1]);
        return (hi < 0 || lo < 0) ? -1 : (hi << 4) | lo;
    };
    auto byte1 = [&](size_t idx) -> int {
        int d = hex_digit(h[idx]);
        return d < 0 ? -1 : (d << 4) | d;
    };

    if (h.size() == 3) {
        int r = byte1(0), g = byte1(1), b = byte1(2);
        if (r < 0 || g < 0 || b < 0) return std::nullopt;
        return ColorValue{static_cast<uint8_t>(r), static_cast<uint8_t>(g), static_cast<uint8_t>(b),
                          255};
    }
    if (h.size() == 4) {
        int r = byte1(0), g = byte1(1), b = byte1(2), a = byte1(3);
        if (r < 0 || g < 0 || b < 0 || a < 0) return std::nullopt;
        return ColorValue{static_cast<uint8_t>(r), static_cast<uint8_t>(g), static_cast<uint8_t>(b),
                          static_cast<uint8_t>(a)};
    }
    if (h.size() == 6) {
        int r = byte2(0), g = byte2(2), b = byte2(4);
        if (r < 0 || g < 0 || b < 0) return std::nullopt;
        return ColorValue{static_cast<uint8_t>(r), static_cast<uint8_t>(g), static_cast<uint8_t>(b),
                          255};
    }
    if (h.size() == 8) {
        int r = byte2(0), g = byte2(2), b = byte2(4), a = byte2(6);
        if (r < 0 || g < 0 || b < 0 || a < 0) return std::nullopt;
        return ColorValue{static_cast<uint8_t>(r), static_cast<uint8_t>(g), static_cast<uint8_t>(b),
                          static_cast<uint8_t>(a)};
    }
    return std::nullopt;
}

std::string format_color_hex(const ColorValue& c) {
    char buf[16];
    if (c.a == 255) {
        std::snprintf(buf, sizeof(buf), "#%02x%02x%02x", c.r, c.g, c.b);
    } else {
        std::snprintf(buf, sizeof(buf), "#%02x%02x%02x%02x", c.r, c.g, c.b, c.a);
    }
    return std::string(buf);
}

double resolve_length_to_px(const LengthValue& len, const ExprContext& ctx) {
    switch (len.unit) {
        case LengthUnit::Px:
            return len.amount;
        case LengthUnit::In:
            return len.amount * ctx.dpi;
        case LengthUnit::Cm:
            return len.amount * ctx.dpi / 2.54;
        case LengthUnit::Mm:
            return len.amount * ctx.dpi / 25.4;
        case LengthUnit::Pt:
            return len.amount * ctx.dpi / 72.0;
        case LengthUnit::Em:
            return len.amount * ctx.em_px;
        case LengthUnit::Percent: {
            double basis = ctx.ref_w;
            if (ctx.axis == Axis::Vertical) {
                basis = ctx.ref_h;
            } else if (ctx.axis == Axis::Diagonal) {
                basis = std::sqrt(ctx.ref_w * ctx.ref_w + ctx.ref_h * ctx.ref_h) /
                        std::numbers::sqrt2;
            }
            return (len.amount / 100.0) * basis;
        }
    }
    return len.amount;
}

Result<ExprValue> eval_expression(std::string_view text, const SourceSpan& span,
                                  const ExprContext& ctx) {
    ExprParser parser(text, span, ctx);
    return parser.parse();
}

Result<double> eval_length_px(std::string_view text, const SourceSpan& span,
                              const ExprContext& ctx) {
    auto res = eval_expression(text, span, ctx);
    if (!res.ok()) {
        return Result<double>::err(res.take_diagnostics());
    }
    const ExprValue& v = res.value();
    if (v.is_length()) {
        if (v.as_length().unit == LengthUnit::Percent && !ctx.allow_percent) {
            return Result<double>::err("E305", "percentage unit '%' is not allowed in this context",
                                       span);
        }
        if (v.as_length().unit == LengthUnit::Em && ctx.em_px <= 0.0) {
            return Result<double>::err(
                "E305", "unit 'em' is only allowed in font-relative properties (e.g. 'line_height')",
                span);
        }
        return Result<double>::ok(resolve_length_to_px(v.as_length(), ctx),
                                  res.take_diagnostics());
    }
    if (v.is_number()) {
        return Result<double>::ok(v.as_number(), res.take_diagnostics());
    }
    return Result<double>::err("E302", "expected length or number", span);
}

Result<double> eval_angle_deg(std::string_view text, const SourceSpan& span,
                              const ExprContext& ctx) {
    auto res = eval_expression(text, span, ctx);
    if (!res.ok()) {
        return Result<double>::err(res.take_diagnostics());
    }
    const ExprValue& v = res.value();
    if (v.is_angle()) {
        return Result<double>::ok(v.as_angle().degrees, res.take_diagnostics());
    }
    if (v.is_number()) {
        return Result<double>::ok(v.as_number(), res.take_diagnostics());
    }
    return Result<double>::err("E302", "expected angle (deg/rad) or number", span);
}

Result<ColorValue> eval_color(std::string_view text, const SourceSpan& span,
                              const ExprContext& ctx) {
    auto res = eval_expression(text, span, ctx);
    if (!res.ok()) {
        return Result<ColorValue>::err(res.take_diagnostics());
    }
    const ExprValue& v = res.value();
    if (v.is_color()) {
        return Result<ColorValue>::ok(v.as_color(), res.take_diagnostics());
    }
    if (v.is_string()) {
        if (auto c = parse_hex_color(v.as_string())) {
            return Result<ColorValue>::ok(*c, res.take_diagnostics());
        }
    }
    return Result<ColorValue>::err("E302", "expected color value", span);
}

Result<std::string> eval_interpolated_string(std::string_view text, const SourceSpan& span,
                                             const ExprContext& ctx, bool strip_length_unit) {
    std::string out;
    out.reserve(text.size());
    Diagnostics diags;

    size_t i = 0;
    while (i < text.size()) {
        if (text[i] == '$' && i + 1 < text.size() && text[i + 1] == '{') {
            const size_t close = text.find('}', i + 2);
            if (close == std::string_view::npos) {
                diags.add_error("E300", "unterminated '${...}' interpolation in string", span);
                return Result<std::string>::err(std::move(diags));
            }
            std::string_view inner = text.substr(i + 2, close - (i + 2));
            // Allow bare variable name inside ${title} as shorthand for $title!
            std::string expr_text;
            size_t t0 = 0;
            while (t0 < inner.size() && inner[t0] == ' ') ++t0;
            size_t t1 = inner.size();
            while (t1 > t0 && inner[t1 - 1] == ' ') --t1;
            std::string_view trimmed = inner.substr(t0, t1 - t0);

            bool looks_like_bare_var = !trimmed.empty() && is_ident_start(trimmed[0]);
            for (size_t k = 1; looks_like_bare_var && k < trimmed.size(); ++k) {
                if (!is_var_char(trimmed[k])) {
                    looks_like_bare_var = false;
                }
            }
            if (looks_like_bare_var && trimmed != "true" && trimmed != "false") {
                expr_text = "$" + std::string(trimmed);
            } else {
                expr_text = std::string(trimmed);
            }

            auto eval_res = eval_expression(expr_text, span, ctx);
            diags.append(eval_res.take_diagnostics());
            if (eval_res.has_value()) {
                out += value_to_string(eval_res.value(), ctx, strip_length_unit);
            }
            i = close + 1;
            continue;
        }
        out.push_back(text[i++]);
    }

    if (diags.has_errors()) {
        return Result<std::string>::err(std::move(diags));
    }
    return Result<std::string>::ok(std::move(out), std::move(diags));
}

std::span<const std::string_view> all_expression_functions() noexcept {
    static constexpr std::array<std::string_view, 23> kFunctions = {{
        "abs",  "round", "floor", "ceil",  "min",     "max",     "clamp", "lerp",
        "sin",  "cos",   "tan",   "sqrt",  "pow",     "atan2",   "if",    "choose",
        "rgb",  "rgba",  "hsl",   "alpha", "darken",  "lighten", "mix",
    }};
    return kFunctions;
}

} // namespace codlustrator::expr
