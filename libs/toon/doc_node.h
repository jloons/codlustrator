#pragma once

#include "common/source_span.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace codlustrator::toon {

struct DocField;

struct DocNode {
    using Array = std::vector<DocNode>;
    using Object = std::vector<DocField>;
    using Value = std::variant<std::monostate, bool, int64_t, double, std::string, Array, Object>;

    SourceSpan span;
    Value value;
    bool was_quoted = false;

    DocNode();
    ~DocNode();
    DocNode(const DocNode&);
    DocNode(DocNode&&) noexcept;
    DocNode& operator=(const DocNode&);
    DocNode& operator=(DocNode&&) noexcept;

    bool is_null() const noexcept { return std::holds_alternative<std::monostate>(value); }
    bool is_bool() const noexcept { return std::holds_alternative<bool>(value); }
    bool is_int() const noexcept { return std::holds_alternative<int64_t>(value); }
    bool is_double() const noexcept { return std::holds_alternative<double>(value); }
    bool is_number() const noexcept { return is_int() || is_double(); }
    bool is_string() const noexcept { return std::holds_alternative<std::string>(value); }
    bool is_array() const noexcept { return std::holds_alternative<Array>(value); }
    bool is_object() const noexcept { return std::holds_alternative<Object>(value); }

    bool as_bool() const noexcept;
    int64_t as_int() const noexcept;
    double as_number() const noexcept;
    const std::string& as_string() const noexcept;
    const Array& as_array() const noexcept;
    const Object& as_object() const noexcept;

    const DocField* find_field(std::string_view key) const noexcept;
    const DocNode* get(std::string_view key) const noexcept;
};

struct DocField {
    std::string key;
    SourceSpan key_span;
    DocNode value;
};

} // namespace codlustrator::toon
