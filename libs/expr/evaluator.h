#pragma once

#include "common/result.h"
#include "expr/value.h"

#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace codlustrator::expr {

struct ExprContext {
    double dpi = 96.0;
    double ref_w = 0.0;
    double ref_h = 0.0;
    double artboard_w = 0.0;
    double artboard_h = 0.0;
    double time_sec = 0.0;
    double progress = 0.0;
    double em_px = 0.0;
    Axis axis = Axis::Horizontal;
    bool allow_percent = true;

    std::function<std::optional<ExprValue>(std::string_view)> lookup_var;
    std::function<std::optional<ExprValue>(std::string_view)> lookup_ref;
    std::function<bool(std::string_view)> is_suppressed_var;
};

std::optional<ColorValue> parse_hex_color(std::string_view text);
std::string format_color_hex(const ColorValue& c);
double resolve_length_to_px(const LengthValue& len, const ExprContext& ctx);

Result<ExprValue> eval_expression(std::string_view text, const SourceSpan& span,
                                  const ExprContext& ctx);
Result<double> eval_length_px(std::string_view text, const SourceSpan& span,
                              const ExprContext& ctx);
Result<double> eval_angle_deg(std::string_view text, const SourceSpan& span,
                              const ExprContext& ctx);
Result<ColorValue> eval_color(std::string_view text, const SourceSpan& span,
                              const ExprContext& ctx);
Result<std::string> eval_interpolated_string(std::string_view text, const SourceSpan& span,
                                             const ExprContext& ctx,
                                             bool strip_length_unit = false);

std::span<const std::string_view> all_expression_functions() noexcept;

} // namespace codlustrator::expr
