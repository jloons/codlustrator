#pragma once

#include "common/source_span.h"
#include "ir/anchor.h"
#include "ir/node.h"
#include "ir/prop.h"
#include "ir/timeline.h"

#include <optional>
#include <string>
#include <vector>

namespace codlustrator::ir {

enum class GraphicKind {
    Scene,
    Template,
    Component,
};

enum class ParamType {
    Length,
    Number,
    String,
    Color,
    Bool,
    Palette,
    Font,
    Style,
    Brush,
};

struct ParamDeclIR {
    std::string name;
    ParamType type = ParamType::String;
    std::optional<RawExpr> default_value;
    SourceSpan span;
};

struct ArtboardIR {
    LengthProp width;
    LengthProp height;
    std::optional<PaintIR> background;
    bool clip = false;
    SourceSpan span;
};

struct BoundsIR {
    bool is_auto = false;
    LengthProp width;
    LengthProp height;
    SourceSpan span;
};

struct VarDeclIR {
    std::string name;
    std::variant<RawExpr, PointExprIR> value;
    SourceSpan span;
    bool quoted = false;
};

struct GraphicIR {
    std::string canonical_id;
    std::string source_file;
    GraphicKind kind = GraphicKind::Scene;
    SourceSpan span;

    std::vector<ParamDeclIR> params;
    std::vector<VarDeclIR> vars;
    std::optional<ArtboardIR> artboard;
    std::optional<BoundsIR> bounds;
    std::vector<AnchorDeclIR> anchors;

    // Optional top-level template instantiation (e.g. a scene using a template).
    std::optional<std::string> use_ref;
    SourceSpan use_span;
    std::vector<ParamBindingIR> with;
    std::vector<SlotBindingIR> slots;

    std::vector<NodeIR> nodes;
    std::optional<TimelineIR> timeline;
};

} // namespace codlustrator::ir
