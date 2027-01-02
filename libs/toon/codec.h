#pragma once

#include "common/diagnostics.h"
#include "toon/doc_node.h"

#include <array>
#include <cstddef>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace codlustrator::toon {

struct FieldMeta {
    std::string_view name;
    std::string_view type_desc;
    bool required = false;
    bool animatable = false;
    std::string_view notes = "";
};

struct ObjectSchema {
    std::string_view context_name;
    std::span<const FieldMeta> fields;
};

template <typename E>
struct EnumEntry {
    E value;
    std::string_view name;
};

template <typename E, size_t N>
struct EnumSpec {
    std::string_view type_name;
    std::array<EnumEntry<E>, N> entries;

    constexpr std::optional<E> parse(std::string_view s) const noexcept {
        for (const auto& entry : entries) {
            if (entry.name == s) return entry.value;
        }
        return std::nullopt;
    }

    constexpr std::string_view name_of(E v) const noexcept {
        for (const auto& entry : entries) {
            if (entry.value == v) return entry.name;
        }
        return "";
    }

    std::vector<std::string_view> all_names() const {
        std::vector<std::string_view> out;
        out.reserve(N);
        for (const auto& entry : entries) {
            out.push_back(entry.name);
        }
        return out;
    }

    std::string format_pipe_list() const {
        std::string out;
        for (size_t i = 0; i < N; ++i) {
            if (i > 0) out += " | ";
            out += entries[i].name;
        }
        return out;
    }

    std::optional<E> decode(const DocNode& node, Diagnostics& diags, std::string_view err_code,
                            std::string_view label) const {
        const std::string allowed = format_pipe_list();
        if (!node.is_string()) {
            diags.add_error(std::string(err_code),
                            "'" + std::string(label) + "' must be one of: " + allowed, node.span);
            return std::nullopt;
        }
        if (auto parsed = parse(node.as_string())) {
            return parsed;
        }
        diags.add_error(std::string(err_code),
                        "unknown " + std::string(label) + " '" + node.as_string() +
                            "' (expected " + allowed + ")",
                        node.span);
        return std::nullopt;
    }
};

template <typename E, size_t N>
constexpr EnumSpec<E, N> make_enum_spec(std::string_view type_name,
                                        const EnumEntry<E> (&entries)[N]) noexcept {
    EnumSpec<E, N> spec{type_name, {}};
    for (size_t i = 0; i < N; ++i) {
        spec.entries[i] = entries[i];
    }
    return spec;
}

using HintFn = std::string (*)(std::string_view key, const ObjectSchema& schema);

size_t levenshtein_distance(std::string_view a, std::string_view b);

// Validates that every key in `obj` exists in `schema`. Emits E220 errors with
// contextual hints (via `hint_fn`) or closest field name suggestions.
void validate_object_keys(const DocNode& obj, const ObjectSchema& schema, Diagnostics& diags,
                          HintFn hint_fn = nullptr);

std::string format_object_schema_table(const ObjectSchema& schema);

template <typename T, typename Ctx>
struct FieldBinding {
    using DecodeFn = std::function<void(const DocNode& val_node, T& out, Ctx& ctx, Diagnostics&)>;

    FieldMeta meta;
    DecodeFn decode_fn;
};

template <typename T, typename Ctx>
class ObjectCodec {
public:
    using ValidateFn =
        std::function<void(const DocNode& obj, T& out, Ctx& ctx, Diagnostics& diags)>;

    explicit ObjectCodec(std::string_view context_name) : context_name_(context_name) {}

    ObjectCodec& missing_error_code(std::string_view code) {
        missing_err_code_ = code;
        return *this;
    }

    ObjectCodec& hint_fn(HintFn fn) {
        hint_fn_ = fn;
        return *this;
    }

    ObjectCodec& tag(std::string_view key, std::string_view expected_literal,
                     std::string_view note = "", std::string_view type_desc = "String") {
        (void)expected_literal;
        metas_.push_back(FieldMeta{key, type_desc, true, false, note});
        entries_.push_back(FieldBinding<T, Ctx>{metas_.back(), nullptr});
        return *this;
    }

    template <typename Member, typename DecoderFn>
    ObjectCodec& field(std::string_view key, Member T::* ptr, DecoderFn&& dec,
                       std::string_view type_desc, bool required = false, bool animatable = false,
                       std::string_view notes = "") {
        FieldMeta meta{key, type_desc, required, animatable, notes};
        auto fn = [ptr, decoder = std::forward<DecoderFn>(dec)](const DocNode& val_node, T& out,
                                                                Ctx& ctx, Diagnostics& diags) {
            out.*ptr = decoder(val_node, ctx, diags);
        };
        metas_.push_back(meta);
        entries_.push_back(FieldBinding<T, Ctx>{meta, std::move(fn)});
        return *this;
    }

    template <typename E, size_t N>
    ObjectCodec& enum_field(std::string_view key, E T::* ptr, const EnumSpec<E, N>& spec,
                            std::string_view err_code, bool required = false,
                            std::string_view notes = "") {
        FieldMeta meta{key, spec.type_name, required, false, notes};
        auto fn = [ptr, key, &spec, err_code](const DocNode& val_node, T& out, Ctx&,
                                              Diagnostics& diags) {
            if (auto v = spec.decode(val_node, diags, err_code, key)) {
                out.*ptr = *v;
            }
        };
        metas_.push_back(meta);
        entries_.push_back(FieldBinding<T, Ctx>{meta, std::move(fn)});
        return *this;
    }

    template <typename E, size_t N>
    ObjectCodec& enum_field(std::string_view key, std::optional<E> T::* ptr,
                            const EnumSpec<E, N>& spec, std::string_view err_code,
                            bool required = false, std::string_view notes = "") {
        FieldMeta meta{key, spec.type_name, required, false, notes};
        auto fn = [ptr, key, &spec, err_code](const DocNode& val_node, T& out, Ctx&,
                                              Diagnostics& diags) {
            if (auto v = spec.decode(val_node, diags, err_code, key)) {
                out.*ptr = *v;
            }
        };
        metas_.push_back(meta);
        entries_.push_back(FieldBinding<T, Ctx>{meta, std::move(fn)});
        return *this;
    }

    template <typename MemberX, typename MemberY, typename Vec2DecoderFn>
    ObjectCodec& vec2_field(std::string_view key, MemberX T::* x_ptr, MemberY T::* y_ptr,
                            Vec2DecoderFn&& dec, std::string_view type_desc = "Vec2",
                            bool required = false, bool animatable = false,
                            std::string_view notes = "") {
        FieldMeta meta{key, type_desc, required, animatable, notes};
        auto fn = [x_ptr, y_ptr, key, decoder = std::forward<Vec2DecoderFn>(dec)](
                      const DocNode& val_node, T& out, Ctx& ctx, Diagnostics& diags) {
            decoder(val_node, key, out.*x_ptr, out.*y_ptr, ctx, diags);
        };
        metas_.push_back(meta);
        entries_.push_back(FieldBinding<T, Ctx>{meta, std::move(fn)});
        return *this;
    }

    template <typename CustomDecodeFn>
    ObjectCodec& custom_field(std::string_view key, std::string_view type_desc, bool required,
                              bool animatable, std::string_view notes, CustomDecodeFn&& dec) {
        FieldMeta meta{key, type_desc, required, animatable, notes};
        metas_.push_back(meta);
        entries_.push_back(FieldBinding<T, Ctx>{meta, std::forward<CustomDecodeFn>(dec)});
        return *this;
    }

    ObjectCodec& schema_field(std::string_view key, std::string_view type_desc,
                              bool required = false, bool animatable = false,
                              std::string_view notes = "") {
        FieldMeta meta{key, type_desc, required, animatable, notes};
        metas_.push_back(meta);
        entries_.push_back(FieldBinding<T, Ctx>{meta, nullptr});
        return *this;
    }

    ObjectCodec& include_fields(const std::vector<FieldBinding<T, Ctx>>& shared) {
        for (const auto& entry : shared) {
            metas_.push_back(entry.meta);
            entries_.push_back(entry);
        }
        return *this;
    }

    ObjectCodec& validate(ValidateFn fn) {
        validate_fn_ = std::move(fn);
        return *this;
    }

    ObjectSchema schema() const noexcept { return ObjectSchema{context_name_, metas_}; }

    const std::vector<FieldBinding<T, Ctx>>& bindings() const noexcept { return entries_; }

    bool decode(const DocNode& obj, T& out, Ctx& ctx, Diagnostics& diags,
                bool ignore_null_optional = false, bool check_required = true) const {
        if (!obj.is_object()) return false;
        const size_t before_errors = diags.error_count();

        validate_object_keys(obj, schema(), diags, hint_fn_);

        for (const auto& entry : entries_) {
            const DocNode* val = obj.get(entry.meta.name);
            if (!val || (ignore_null_optional && !entry.meta.required && val->is_null())) {
                if (check_required && entry.meta.required) {
                    diags.add_error(std::string(missing_err_code_),
                                    std::string(context_name_) + " requires '" +
                                        std::string(entry.meta.name) + "'",
                                    obj.span);
                }
                continue;
            }
            if (entry.decode_fn) {
                entry.decode_fn(*val, out, ctx, diags);
            }
        }

        if (validate_fn_) {
            validate_fn_(obj, out, ctx, diags);
        }
        return diags.error_count() == before_errors;
    }

    // Convenience helper to mutate a single field's metadata after include_fields().
    ObjectCodec& override_notes(std::string_view key, std::string_view new_notes) {
        for (size_t i = 0; i < metas_.size(); ++i) {
            if (metas_[i].name == key) {
                metas_[i].notes = new_notes;
                entries_[i].meta.notes = new_notes;
                break;
            }
        }
        return *this;
    }

    ObjectCodec& set_required(std::string_view key, bool required) {
        for (size_t i = 0; i < metas_.size(); ++i) {
            if (metas_[i].name == key) {
                metas_[i].required = required;
                entries_[i].meta.required = required;
                break;
            }
        }
        return *this;
    }

    ObjectCodec& set_animatable(std::string_view key, bool animatable) {
        for (size_t i = 0; i < metas_.size(); ++i) {
            if (metas_[i].name == key) {
                metas_[i].animatable = animatable;
                entries_[i].meta.animatable = animatable;
                break;
            }
        }
        return *this;
    }

private:
    std::string_view context_name_;
    std::string_view missing_err_code_ = "E211";
    HintFn hint_fn_ = nullptr;
    std::vector<FieldMeta> metas_;
    std::vector<FieldBinding<T, Ctx>> entries_;
    ValidateFn validate_fn_;
};

} // namespace codlustrator::toon
