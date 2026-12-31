#pragma once

#include "common/diagnostics.h"

#include <cassert>
#include <optional>
#include <utility>

namespace codelustrator {

template <typename T>
class Result {
public:
    static Result ok(T value, Diagnostics diagnostics = {}) {
        return Result(std::move(value), std::move(diagnostics));
    }

    static Result err(Diagnostics diagnostics) {
        return Result(std::nullopt, std::move(diagnostics));
    }

    static Result err(std::string code, std::string message, SourceSpan span = {}) {
        Diagnostics diags;
        diags.add_error(std::move(code), std::move(message), std::move(span));
        return Result(std::nullopt, std::move(diags));
    }

    bool has_value() const noexcept { return value_.has_value(); }
    bool ok() const noexcept { return value_.has_value() && !diagnostics_.has_errors(); }
    explicit operator bool() const noexcept { return ok(); }

    T& value() noexcept {
        assert(value_.has_value());
        return *value_;
    }

    const T& value() const noexcept {
        assert(value_.has_value());
        return *value_;
    }

    T take_value() noexcept {
        assert(value_.has_value());
        T val = std::move(*value_);
        value_.reset();
        return val;
    }

    const Diagnostics& diagnostics() const noexcept { return diagnostics_; }
    Diagnostics& diagnostics() noexcept { return diagnostics_; }

    Diagnostics take_diagnostics() noexcept { return std::move(diagnostics_); }

private:
    Result(std::optional<T> value, Diagnostics diagnostics)
        : value_(std::move(value)), diagnostics_(std::move(diagnostics)) {}

    std::optional<T> value_;
    Diagnostics diagnostics_;
};

} // namespace codelustrator
