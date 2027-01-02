#include "toon/codec.h"

#include <algorithm>
#include <string>
#include <vector>

namespace codlustrator::toon {

size_t levenshtein_distance(std::string_view a, std::string_view b) {
    const size_t n = a.size();
    const size_t m = b.size();
    std::vector<size_t> prev(m + 1), cur(m + 1);
    for (size_t j = 0; j <= m; ++j) prev[j] = j;
    for (size_t i = 1; i <= n; ++i) {
        cur[0] = i;
        for (size_t j = 1; j <= m; ++j) {
            const size_t cost = (a[i - 1] == b[j - 1]) ? 0 : 1;
            cur[j] = std::min({prev[j] + 1, cur[j - 1] + 1, prev[j - 1] + cost});
        }
        std::swap(prev, cur);
    }
    return prev[m];
}

void validate_object_keys(const DocNode& obj, const ObjectSchema& schema, Diagnostics& diags,
                          HintFn hint_fn) {
    if (!obj.is_object()) return;
    for (const auto& field : obj.as_object()) {
        bool allowed = false;
        for (const auto& spec : schema.fields) {
            if (field.key == spec.name) {
                allowed = true;
                break;
            }
        }
        if (!allowed) {
            std::string msg = "unknown property '" + field.key + "' on " +
                              std::string(schema.context_name);
            std::string hint;
            if (hint_fn) {
                hint = hint_fn(field.key, schema);
            }
            if (hint.empty()) {
                std::string_view best;
                size_t best_dist = 3;
                for (const auto& f : schema.fields) {
                    const size_t d = levenshtein_distance(field.key, f.name);
                    if (d < best_dist) {
                        best_dist = d;
                        best = f.name;
                    }
                }
                if (!best.empty()) {
                    hint = "did you mean '" + std::string(best) + "'?";
                }
            }
            if (!hint.empty()) {
                msg += " (" + hint + ")";
            }
            diags.add_error("E220", std::move(msg), field.key_span);
        }
    }
}

std::string format_object_schema_table(const ObjectSchema& schema) {
    bool has_notes = false;
    for (const auto& f : schema.fields) {
        if (!f.notes.empty()) {
            has_notes = true;
            break;
        }
    }
    std::string out;
    out += "### `" + std::string(schema.context_name) + "`\n\n";
    if (has_notes) {
        out += "| Field | Type | Required | Animatable | Notes |\n";
        out += "| --- | --- | --- | --- | --- |\n";
        for (const auto& f : schema.fields) {
            out += "| `" + std::string(f.name) + "` | `" + std::string(f.type_desc) + "` | " +
                   (f.required ? "yes" : "no") + " | " + (f.animatable ? "yes" : "no") + " | " +
                   (f.notes.empty() ? "—" : std::string(f.notes)) + " |\n";
        }
    } else {
        out += "| Field | Type | Required | Animatable |\n";
        out += "| --- | --- | --- | --- |\n";
        for (const auto& f : schema.fields) {
            out += "| `" + std::string(f.name) + "` | `" + std::string(f.type_desc) + "` | " +
                   (f.required ? "yes" : "no") + " | " + (f.animatable ? "yes" : "no") + " |\n";
        }
    }
    return out;
}

} // namespace codlustrator::toon
