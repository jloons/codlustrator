#include "common/diagnostics.h"

#include <unordered_map>
#include <utility>

namespace codlustrator {

std::string_view severity_name(Severity severity) noexcept {
    switch (severity) {
        case Severity::Error:
            return "error";
        case Severity::Warning:
            return "warning";
        case Severity::Note:
            return "note";
    }
    return "error";
}

std::string format_span(const SourceSpan& span) {
    if (!span.is_valid()) {
        return {};
    }
    std::string out = span.file.empty() ? "<unknown>" : span.file;
    if (span.line > 0) {
        out += ':';
        out += std::to_string(span.line);
        if (span.col > 0) {
            out += ':';
            out += std::to_string(span.col);
        }
    }
    return out;
}

std::string format_diagnostic(const Diagnostic& diag) {
    std::string out;
    const std::string loc = format_span(diag.span);
    if (!loc.empty()) {
        out += loc;
        out += ": ";
    }
    out += severity_name(diag.severity);
    if (!diag.code.empty()) {
        out += '[';
        out += diag.code;
        out += ']';
    }
    out += ": ";
    out += diag.message;

    for (const auto& note : diag.notes) {
        out += "\n  ";
        const std::string note_loc = format_span(note.span);
        if (!note_loc.empty()) {
            out += note_loc;
            out += ": ";
        }
        out += "note: ";
        out += note.message;
    }
    return out;
}

void Diagnostics::add(Diagnostic diag) {
    if (diag.severity == Severity::Error) {
        ++error_count_;
    } else if (diag.severity == Severity::Warning) {
        ++warning_count_;
    }
    items_.push_back(std::move(diag));
}

void Diagnostics::add_error(std::string code, std::string message, SourceSpan span,
                            std::vector<DiagnosticNote> notes) {
    add(Diagnostic{Severity::Error, std::move(code), std::move(message), std::move(span),
                   std::move(notes)});
}

void Diagnostics::add_warning(std::string code, std::string message, SourceSpan span,
                              std::vector<DiagnosticNote> notes) {
    add(Diagnostic{Severity::Warning, std::move(code), std::move(message), std::move(span),
                   std::move(notes)});
}

void Diagnostics::add_note(std::string code, std::string message, SourceSpan span) {
    add(Diagnostic{Severity::Note, std::move(code), std::move(message), std::move(span), {}});
}

void Diagnostics::append(Diagnostics&& other) {
    items_.reserve(items_.size() + other.items_.size());
    for (auto& d : other.items_) {
        add(std::move(d));
    }
    other.items_.clear();
    other.error_count_ = 0;
    other.warning_count_ = 0;
}

void Diagnostics::append(const Diagnostics& other) {
    items_.reserve(items_.size() + other.items_.size());
    for (const auto& d : other.items_) {
        add(d);
    }
}

std::string Diagnostics::format_all() const {
    struct UniqueEntry {
        std::string text;
        size_t count = 0;
    };
    std::vector<UniqueEntry> unique;
    unique.reserve(items_.size());
    std::unordered_map<std::string, size_t> seen;
    seen.reserve(items_.size());

    for (const auto& item : items_) {
        std::string formatted = format_diagnostic(item);
        auto [it, inserted] = seen.emplace(formatted, unique.size());
        if (inserted) {
            unique.push_back(UniqueEntry{std::move(formatted), 1});
        } else {
            ++unique[it->second].count;
        }
    }

    std::string out;
    for (size_t i = 0; i < unique.size(); ++i) {
        if (i > 0) {
            out += '\n';
        }
        const auto& e = unique[i];
        if (e.count > 1) {
            const size_t nl = e.text.find('\n');
            if (nl == std::string::npos) {
                out += e.text;
                out += " (repeated " + std::to_string(e.count) + "x)";
            } else {
                out.append(e.text, 0, nl);
                out += " (repeated " + std::to_string(e.count) + "x)";
                out.append(e.text, nl, std::string::npos);
            }
        } else {
            out += e.text;
        }
    }
    return out;
}

} // namespace codlustrator
