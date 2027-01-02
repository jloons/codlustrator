#pragma once

#include "common/source_span.h"
#include "ir/anchor.h"
#include "ir/deform.h"
#include "ir/effects.h"
#include "ir/prop.h"
#include "ir/resources.h"
#include "ir/timeline.h"

#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace codlustrator::ir {

struct NodeIR;

struct PathCommandIR {
    char op = 'M';
    NumberProp x1 = NumberProp::literal(0.0);
    NumberProp y1 = NumberProp::literal(0.0);
    NumberProp x2 = NumberProp::literal(0.0);
    NumberProp y2 = NumberProp::literal(0.0);
    NumberProp x = NumberProp::literal(0.0);
    NumberProp y = NumberProp::literal(0.0);
    SourceSpan span;
};

enum class PathCurveMode {
    Smooth,
    Polyline,
};

struct PathPointIR {
    std::string id;
    LengthProp x = LengthProp::literal(0.0);
    LengthProp y = LengthProp::literal(0.0);
    std::optional<RawExpr> point_ref;
    std::optional<LengthProp> in_x;
    std::optional<LengthProp> in_y;
    std::optional<LengthProp> out_x;
    std::optional<LengthProp> out_y;
    SourceSpan span;
};

struct PathPointsIR {
    PathCurveMode curve = PathCurveMode::Smooth;
    bool closed = false;
    std::vector<PathPointIR> points;
    SourceSpan span;
};

struct PathSegmentIR {
    StringProp ref;
    BoolProp reverse = BoolProp::literal(false);
    std::optional<LengthProp> range_start;
    std::optional<LengthProp> range_end;
    SourceSpan span;
};

struct PathSegmentsIR {
    std::vector<PathSegmentIR> segments;
    std::optional<bool> closed;
    SourceSpan span;
};

struct PathDataIR {
    std::variant<StringProp, std::vector<PathCommandIR>, PathPointsIR, PathSegmentsIR> data;
    SourceSpan span;

    bool is_svg_d() const noexcept { return std::holds_alternative<StringProp>(data); }
    bool is_command_table() const noexcept {
        return std::holds_alternative<std::vector<PathCommandIR>>(data);
    }
    bool is_points() const noexcept { return std::holds_alternative<PathPointsIR>(data); }
    bool is_segments() const noexcept { return std::holds_alternative<PathSegmentsIR>(data); }
};

struct RectIR {
    LengthProp width;
    LengthProp height;
    std::optional<LengthProp> rx;
    std::optional<LengthProp> ry;
    std::optional<PaintIR> fill;
    std::optional<StrokeIR> stroke;
};

struct CircleIR {
    LengthProp r;
    std::optional<PaintIR> fill;
    std::optional<StrokeIR> stroke;
};

struct EllipseIR {
    LengthProp rx;
    LengthProp ry;
    std::optional<PaintIR> fill;
    std::optional<StrokeIR> stroke;
};

struct LineIR {
    LengthProp x1;
    LengthProp y1;
    LengthProp x2;
    LengthProp y2;
    std::optional<StrokeIR> stroke;
};

struct PointExprIR {
    LengthProp x = LengthProp::literal(0.0);
    LengthProp y = LengthProp::literal(0.0);
    SourceSpan span;
    std::optional<RawExpr> point_ref = std::nullopt; // Optional `$point_var` reference.
};

struct OriginIR {
    std::optional<std::string> keyword; // Built-in anchor keyword or custom anchor name.
    std::optional<PointExprIR> point;   // Explicit `[ox, oy]` coordinates.
    std::optional<RawExpr> point_ref;   // `$point_var` reference.
    SourceSpan span;
};

struct PolygonIR {
    std::vector<PointExprIR> points;
    std::optional<PaintIR> fill;
    std::optional<StrokeIR> stroke;
};

struct PathIR {
    PathDataIR path;
    std::optional<FillRule> fill_rule;
    std::optional<PaintIR> fill;
    std::optional<StrokeIR> stroke;
};

struct TextIR {
    StringProp content;
    std::optional<std::string> font;
    std::optional<LengthProp> size;
    std::optional<PaintIR> fill;
    std::optional<StrokeIR> stroke;
    std::optional<TextAlign> text_align;
    std::optional<LengthProp> max_width;
    std::optional<LengthProp> max_height;
    std::optional<TextWrapMode> wrap;
    std::optional<NumberProp> line_height;
    std::optional<NumberProp> letter_spacing;
    std::optional<NumberProp> italic;
    std::optional<StringProp> path;
    std::optional<LengthProp> start_offset;
    TextPathSide side = TextPathSide::Left;
    TextPathOverflow path_overflow = TextPathOverflow::Auto;
    std::optional<TextBaseline> text_baseline;
    std::optional<LengthProp> baseline_offset;
    std::optional<TextBoxMode> text_box;
};

struct ImageIR {
    StringProp src;
    std::optional<LengthProp> width;
    std::optional<LengthProp> height;
    ImageFit fit = ImageFit::Contain;
    std::optional<LengthProp> align_x;
    std::optional<LengthProp> align_y;
    ImageFilter filter = ImageFilter::Bilinear;
};

struct GroupIR {
    std::optional<LengthProp> width;
    std::optional<LengthProp> height;
    std::optional<LengthProp> rx;
    std::optional<LengthProp> ry;
    bool clip = false;
    std::vector<NodeIR> children;
};

struct MaskIR {
    MaskMethod method = MaskMethod::Alpha;
    std::shared_ptr<NodeIR> node;
    SourceSpan span;
};

struct ParamBindingIR {
    std::string name;
    RawExpr value;
    SourceSpan span;
};

struct SlotBindingIR {
    std::string name;
    std::vector<NodeIR> nodes;
    SourceSpan span;
};

struct UseIR {
    std::string ref;
    SourceSpan ref_span;
    std::vector<ParamBindingIR> with;
    std::vector<SlotBindingIR> slots;
};

struct SlotIR {
    std::string name;
    std::vector<NodeIR> fallback;
};

enum class PatternMode {
    Linear,
    Polar,
    Grid,
    Path,
    Items,
};

struct PatternOverrideIR {
    size_t index = 0;
    std::optional<LengthProp> x;
    std::optional<LengthProp> y;
    std::optional<OriginIR> origin;
    std::optional<AngleProp> rotate;
    std::optional<NumberProp> scale;
    std::optional<NumberProp> scale_x;
    std::optional<NumberProp> scale_y;
    std::optional<NumberProp> opacity;
    std::optional<BoolProp> visible;
    std::optional<PaintIR> fill;
    std::optional<std::string> ref;
    SourceSpan ref_span;
    std::vector<ParamBindingIR> with;
    SourceSpan span;
};

struct PatternItemRowIR {
    std::vector<ParamBindingIR> columns;
    SourceSpan span;
};

struct PatternIR {
    PatternMode mode = PatternMode::Linear;
    std::optional<NumberProp> count;
    std::optional<LengthProp> step_x;
    std::optional<LengthProp> step_y;
    std::optional<LengthProp> radius;
    std::optional<AngleProp> start_angle;
    std::optional<AngleProp> sweep;
    std::optional<NumberProp> rows;
    std::optional<NumberProp> cols;
    std::optional<StringProp> path;
    std::optional<LengthProp> path_step;
    std::vector<LengthProp> offsets;
    std::optional<EasingIR> spacing_ease;
    std::optional<LengthProp> start_offset;
    std::optional<LengthProp> end_offset;
    bool align_rotation = false;
    bool align_origin = false;
    std::optional<std::string> anchor;
    SourceSpan anchor_span;
    std::vector<PatternItemRowIR> items;
    std::vector<size_t> skip;
    std::vector<PatternOverrideIR> overrides;
    std::optional<LengthProp> jitter_x;
    std::optional<LengthProp> jitter_y;
    std::optional<AngleProp> jitter_rotate;
    std::optional<NumberProp> jitter_scale;
    std::optional<NumberProp> seed;
    std::shared_ptr<NodeIR> template_node;
    SourceSpan span;
};

struct PolyMeshVertexIR {
    std::string id;
    LengthProp x;
    LengthProp y;
    SourceSpan span;
};

struct PolyMeshFaceIR {
    std::string id;
    std::vector<std::string> vertex_ids;
    std::optional<PaintIR> fill;
    std::optional<StrokeIR> stroke;
    std::optional<NumberProp> opacity;
    std::optional<std::string> style_ref;
    SourceSpan span;
};

struct PolyMeshIR {
    std::vector<PolyMeshVertexIR> vertices;
    std::vector<PolyMeshFaceIR> faces;
    SourceSpan span;
};

struct NodeIR {
    using Payload = std::variant<RectIR, CircleIR, EllipseIR, LineIR, PolygonIR, PathIR, TextIR,
                                 ImageIR, GroupIR, UseIR, SlotIR, PatternIR, PolyMeshIR>;

    std::string id;
    SourceSpan span;

    std::optional<LengthProp> x;
    std::optional<LengthProp> y;
    std::optional<OriginIR> origin;
    std::optional<AngleProp> rotate;
    std::optional<NumberProp> scale;
    std::optional<NumberProp> scale_x;
    std::optional<NumberProp> scale_y;
    std::optional<NumberProp> opacity;
    std::optional<BoolProp> visible;
    std::optional<std::string> style_ref;
    std::shared_ptr<NodeIR> clip_node;
    std::optional<StringProp> clip_ref;
    std::optional<MaskIR> mask;
    std::vector<EffectIR> effects;
    std::vector<DeformIR> deforms;
    std::optional<BlendMode> blend;

    std::vector<AnchorDeclIR> anchors;
    std::optional<AnchorLinkIR> anchor_link;

    Payload payload;
};

} // namespace codlustrator::ir
