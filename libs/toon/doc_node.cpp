#include "toon/doc_node.h"

namespace codelustrator::toon {

namespace {
const std::string kEmptyString;
const DocNode::Array kEmptyArray;
const DocNode::Object kEmptyObject;
} // namespace

DocNode::DocNode() = default;
DocNode::~DocNode() = default;
DocNode::DocNode(const DocNode&) = default;
DocNode::DocNode(DocNode&&) noexcept = default;
DocNode& DocNode::operator=(const DocNode&) = default;
DocNode& DocNode::operator=(DocNode&&) noexcept = default;

bool DocNode::as_bool() const noexcept {
    if (const auto* b = std::get_if<bool>(&value)) {
        return *b;
    }
    return false;
}

int64_t DocNode::as_int() const noexcept {
    if (const auto* i = std::get_if<int64_t>(&value)) {
        return *i;
    }
    return 0;
}

double DocNode::as_number() const noexcept {
    if (const auto* d = std::get_if<double>(&value)) {
        return *d;
    }
    if (const auto* i = std::get_if<int64_t>(&value)) {
        return static_cast<double>(*i);
    }
    return 0.0;
}

const std::string& DocNode::as_string() const noexcept {
    if (const auto* s = std::get_if<std::string>(&value)) {
        return *s;
    }
    return kEmptyString;
}

const DocNode::Array& DocNode::as_array() const noexcept {
    if (const auto* a = std::get_if<Array>(&value)) {
        return *a;
    }
    return kEmptyArray;
}

const DocNode::Object& DocNode::as_object() const noexcept {
    if (const auto* o = std::get_if<Object>(&value)) {
        return *o;
    }
    return kEmptyObject;
}

const DocField* DocNode::find_field(std::string_view key) const noexcept {
    const auto* obj = std::get_if<Object>(&value);
    if (!obj) {
        return nullptr;
    }
    for (const auto& field : *obj) {
        if (field.key == key) {
            return &field;
        }
    }
    return nullptr;
}

const DocNode* DocNode::get(std::string_view key) const noexcept {
    const auto* field = find_field(key);
    return field ? &field->value : nullptr;
}

} // namespace codelustrator::toon
