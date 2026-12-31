#pragma once

#include "common/source_span.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace codelustrator {

enum class Severity {
    Error,
    Warning,
    Note,
};

struct DiagnosticNote {
    std::string message;
    SourceSpan span;
};

struct Diagnostic {
    Severity severity = Severity::Error;
    std::string code;
    std::string message;
    SourceSpan span;
    std::vector<DiagnosticNote> notes;
};

std::string_view severity_name(Severity severity) noexcept;
std::string format_span(const SourceSpan& span);
std::string format_diagnostic(const Diagnostic& diag);

class Diagnostics {
public:
    void add(Diagnostic diag);
    void add_error(std::string code, std::string message, SourceSpan span = {},
                   std::vector<DiagnosticNote> notes = {});
    void add_warning(std::string code, std::string message, SourceSpan span = {},
                     std::vector<DiagnosticNote> notes = {});
    void add_note(std::string code, std::string message, SourceSpan span = {});

    void append(Diagnostics&& other);
    void append(const Diagnostics& other);

    bool empty() const noexcept { return items_.empty(); }
    bool has_errors() const noexcept { return error_count_ > 0; }
    size_t size() const noexcept { return items_.size(); }
    size_t error_count() const noexcept { return error_count_; }
    size_t warning_count() const noexcept { return warning_count_; }

    const std::vector<Diagnostic>& items() const noexcept { return items_; }

    std::string format_all() const;

private:
    std::vector<Diagnostic> items_;
    size_t error_count_ = 0;
    size_t warning_count_ = 0;
};

} // namespace codelustrator
