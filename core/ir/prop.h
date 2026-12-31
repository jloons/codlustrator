#pragma once

#include "common/source_span.h"

#include <string>
#include <utility>
#include <variant>

namespace codelustrator::ir {

struct RawExpr {
    std::string text;
    SourceSpan span;
};

template <typename T>
struct EvaluableProp {
    SourceSpan span;
    std::variant<T, RawExpr> source; // Stage 08 extends with KeyframeTrack<T>

    static EvaluableProp literal(T value, SourceSpan s = {}) {
        return EvaluableProp{std::move(s), std::move(value)};
    }

    static EvaluableProp expr(std::string text, SourceSpan s = {}) {
        SourceSpan expr_span = s;
        return EvaluableProp{std::move(s), RawExpr{std::move(text), std::move(expr_span)}};
    }

    bool is_literal() const noexcept { return std::holds_alternative<T>(source); }
    bool is_expr() const noexcept { return std::holds_alternative<RawExpr>(source); }

    const T* as_literal() const noexcept { return std::get_if<T>(&source); }
    const RawExpr* as_expr() const noexcept { return std::get_if<RawExpr>(&source); }
};

using LengthProp = EvaluableProp<double>;
using NumberProp = EvaluableProp<double>;
using AngleProp = EvaluableProp<double>;
using ColorProp = EvaluableProp<std::string>;
using StringProp = EvaluableProp<std::string>;
using BoolProp = EvaluableProp<bool>;

} // namespace codelustrator::ir
