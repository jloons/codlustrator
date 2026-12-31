#pragma once

#include "common/source_span.h"
#include "ir/prop.h"

#include <optional>
#include <string>

namespace codlustrator::ir {

struct AnchorDeclIR {
    std::string name;
    LengthProp x = LengthProp::literal(0.0);
    LengthProp y = LengthProp::literal(0.0);
    SourceSpan span;
    std::optional<RawExpr> point_ref = std::nullopt; // Optional `$point_var` reference.
};

enum class AnchorMode {
    Pin,
    Attach,
};

struct AnchorLinkIR {
    AnchorMode mode = AnchorMode::Pin;
    std::string self_anchor; // default: "top-left" for Pin, "origin" for Attach
    std::string target_node_id; // Single id or dot-qualified path (e.g. "cat.body").
    std::string target_anchor;
    std::optional<LengthProp> offset_x;
    std::optional<LengthProp> offset_y;
    SourceSpan span;
    std::optional<RawExpr> offset_point_ref; // Optional `$point_var` reference.
};

} // namespace codlustrator::ir
