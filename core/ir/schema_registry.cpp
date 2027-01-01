#include "ir/schema_registry.h"

#include "ir/brush_catalog.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <string>
#include <vector>

namespace codlustrator::ir {

namespace {

constexpr std::array<FieldSpec, 6> kManifestFields = {{
    {"name", "String", true, false},
    {"version", "String", false, false},
    {"paths", "Object", false, false},
    {"defaults", "Object", false, false},
    {"deps", "Object", false, false},
    {"entries", "Object", false, false},
}};

constexpr std::array<FieldSpec, 7> kManifestPathsFields = {{
    {"art", "String", false, false},
    {"palettes", "String", false, false},
    {"styles", "String", false, false},
    {"brushes", "String", false, false},
    {"fonts", "String", false, false},
    {"assets", "String", false, false},
    {"renders", "String", false, false},
}};

constexpr std::array<FieldSpec, 2> kManifestDefaultsFields = {{
    {"dpi", "Number", false, false},
    {"palette", "PaletteRef", false, false},
}};

constexpr std::array<FieldSpec, 2> kPaletteFields = {{
    {"kind", "String", true, false},
    {"colors", "Table|Object", true, false},
}};

constexpr std::array<FieldSpec, 2> kPaletteRowFields = {{
    {"id", "String", true, false},
    {"value", "Color", true, false},
}};

constexpr std::array<FieldSpec, 31> kStyleFields = {{
    {"kind", "String", true, false},
    {"fill", "Paint", false, false},
    {"fill_rule", "FillRule", false, false, "nonzero | evenodd (default nonzero)"},
    {"stroke", "Stroke", false, false},
    {"stroke.color", "Paint", false, false},
    {"stroke.width", "Length", false, false},
    {"stroke.cap", "String", false, false},
    {"stroke.join", "String", false, false},
    {"stroke.dash_offset", "Length", false, false},
    {"stroke.miter_limit", "Number", false, false},
    {"stroke.order", "StrokeOrder", false, false},
    {"stroke.align", "StrokeAlign", false, false},
    {"stroke.trim_start", "Length|Percent", false, false},
    {"stroke.trim_end", "Length|Percent", false, false},
    {"stroke.brush", "BrushRef", false, false},
    {"stroke.brush_seed", "Int", false, false},
    {"stroke.brush_variant", "Expr", false, false},
    {"stroke.brush_index", "Expr", false, false},
    {"opacity", "Number", false, false},
    {"font", "FontRef", false, false},
    {"size", "Length", false, false},
    {"text_align", "TextAlign", false, false},
    {"wrap", "TextWrap", false, false},
    {"line_height", "Number|Length", false, false,
     "Bare Number multiplies native hhea advance (default 1.0); Length (px/mm/pt/em) sets explicit advance"},
    {"letter_spacing", "Number", false, false},
    {"italic", "Bool|Number", false, false},
    {"text_baseline", "TextBaseline", false, false},
    {"baseline_offset", "Length", false, false},
    {"text_box", "TextBox", false, false,
     "cap | ascent | tight (default cap; trims hhea.ascent dead space above capitals)"},
    {"effects", "EffectList", false, false},
    {"blend", "BlendMode", false, false},
}};

constexpr std::array<FieldSpec, 2> kStyleCollectionFields = {{
    {"kind", "String", true, false},
    {"styles", "Table|Object", true, false},
}};

constexpr std::array<FieldSpec, 30> kStyleEntryFields = {{
    {"fill", "Paint", false, false},
    {"fill_rule", "FillRule", false, false, "nonzero | evenodd (default nonzero)"},
    {"stroke", "Stroke", false, false},
    {"stroke.color", "Paint", false, false},
    {"stroke.width", "Length", false, false},
    {"stroke.cap", "String", false, false},
    {"stroke.join", "String", false, false},
    {"stroke.dash_offset", "Length", false, false},
    {"stroke.miter_limit", "Number", false, false},
    {"stroke.order", "StrokeOrder", false, false},
    {"stroke.align", "StrokeAlign", false, false},
    {"stroke.trim_start", "Length|Percent", false, false},
    {"stroke.trim_end", "Length|Percent", false, false},
    {"stroke.brush", "BrushRef", false, false},
    {"stroke.brush_seed", "Int", false, false},
    {"stroke.brush_variant", "Expr", false, false},
    {"stroke.brush_index", "Expr", false, false},
    {"opacity", "Number", false, false},
    {"font", "FontRef", false, false},
    {"size", "Length", false, false},
    {"text_align", "TextAlign", false, false},
    {"wrap", "TextWrap", false, false},
    {"line_height", "Number|Length", false, false,
     "Bare Number multiplies native hhea advance (default 1.0); Length (px/mm/pt/em) sets explicit advance"},
    {"letter_spacing", "Number", false, false},
    {"italic", "Bool|Number", false, false},
    {"text_baseline", "TextBaseline", false, false},
    {"baseline_offset", "Length", false, false},
    {"text_box", "TextBox", false, false,
     "cap | ascent | tight (default cap; trims hhea.ascent dead space above capitals)"},
    {"effects", "EffectList", false, false},
    {"blend", "BlendMode", false, false},
}};

constexpr std::array<FieldSpec, 31> kStyleRowFields = {{
    {"id", "String", true, false},
    {"fill", "Paint", false, false},
    {"fill_rule", "FillRule", false, false, "nonzero | evenodd (default nonzero)"},
    {"stroke", "Stroke", false, false},
    {"stroke.color", "Paint", false, false},
    {"stroke.width", "Length", false, false},
    {"stroke.cap", "String", false, false},
    {"stroke.join", "String", false, false},
    {"stroke.dash_offset", "Length", false, false},
    {"stroke.miter_limit", "Number", false, false},
    {"stroke.order", "StrokeOrder", false, false},
    {"stroke.align", "StrokeAlign", false, false},
    {"stroke.trim_start", "Length|Percent", false, false},
    {"stroke.trim_end", "Length|Percent", false, false},
    {"stroke.brush", "BrushRef", false, false},
    {"stroke.brush_seed", "Int", false, false},
    {"stroke.brush_variant", "Expr", false, false},
    {"stroke.brush_index", "Expr", false, false},
    {"opacity", "Number", false, false},
    {"font", "FontRef", false, false},
    {"size", "Length", false, false},
    {"text_align", "TextAlign", false, false},
    {"wrap", "TextWrap", false, false},
    {"line_height", "Number|Length", false, false,
     "Bare Number multiplies native hhea advance (default 1.0); Length (px/mm/pt/em) sets explicit advance"},
    {"letter_spacing", "Number", false, false},
    {"italic", "Bool|Number", false, false},
    {"text_baseline", "TextBaseline", false, false},
    {"baseline_offset", "Length", false, false},
    {"text_box", "TextBox", false, false,
     "cap | ascent | tight (default cap; trims hhea.ascent dead space above capitals)"},
    {"effects", "EffectList", false, false},
    {"blend", "BlendMode", false, false},
}};

constexpr std::array<FieldSpec, 15> kStrokeFields = {{
    {"color", "Paint", false, true},
    {"width", "Length", false, true},
    {"cap", "String", false, false},
    {"join", "String", false, false},
    {"dash", "LengthList", false, false},
    {"dash_offset", "Length", false, true},
    {"miter_limit", "Number", false, false, "Default 4.0 (>= 0)"},
    {"order", "StrokeOrder", false, false, "over | under (default over)"},
    {"align", "StrokeAlign", false, false,
     "center | inside | outside | left | right (default center)"},
    {"trim_start", "Length|Percent", false, true, "Default 0%"},
    {"trim_end", "Length|Percent", false, true, "Default 100%"},
    {"brush", "BrushRef", false, false,
     "@std/brushes/<id>, @brushes/<id>, @<dep>/brushes/<id>, or brush_group"},
    {"brush_seed", "Int", false, false, "Deterministic variant hash seed (default 0)"},
    {"brush_variant", "Expr", false, false,
     "Explicit variant index expression (supports $i, $t, $time, params)"},
    {"brush_index", "Expr", false, false,
     "Explicit brush_group member (or variant) index expression"},
}};

constexpr std::array<FieldSpec, 17> kBrushFields = {{
    {"kind", "String", true, false, "'brush'"},
    {"type", "BrushType", true, false, "width_profile | calligraphic | art_brush"},
    {"medium", "BrushMedium", true, false, "Canonical medium enum"},
    {"tags", "StringList", false, false, "Canonical tags (or declared in custom_tags)"},
    {"custom_tags", "StringList", false, false, "Optional local custom tag declarations"},
    {"recommended_width", "Range2", false, false, "[min, max] width hint in px"},
    {"description", "String", false, false},
    {"variants", "VariantList", false, false, "Optional organic variant pool"},
    {"profile", "Table", false, false, "profile[N]{t,width} or {t,left,right}"},
    {"interpolation", "String", false, false, "smooth | linear (default smooth)"},
    {"nib_angle", "Angle", false, false, "Calligraphic nib angle (default 45deg)"},
    {"roundness", "Number", false, false, "Calligraphic nib roundness 0.05..1.0"},
    {"silhouette", "String", false, false, "Normalized SVG path d (u in [0,1], v in [-1,1])"},
    {"body_mode", "String", false, false, "stretch | repeat (default stretch)"},
    {"cap_start", "Number", false, false, "Art brush start cap ratio (default 0.15)"},
    {"cap_end", "Number", false, false, "Art brush end cap ratio (default 0.15)"},
    {"grain_scale", "Number", false, false, "Repeat body grain scale > 0 (default 1.0)"},
}};

constexpr std::array<FieldSpec, 3> kBrushCollectionFields = {{
    {"kind", "String", true, false, "'brush_collection'"},
    {"custom_tags", "StringList", false, false, "Local custom tags shared by entries"},
    {"brushes", "Object", true, false, "Map of brush_id -> brush entry"},
}};

constexpr std::array<FieldSpec, 16> kBrushEntryFields = {{
    {"type", "BrushType", true, false, "width_profile | calligraphic | art_brush"},
    {"medium", "BrushMedium", true, false, "Canonical medium enum"},
    {"tags", "StringList", false, false, "Canonical tags (or declared in custom_tags)"},
    {"custom_tags", "StringList", false, false, "Optional local custom tag declarations"},
    {"recommended_width", "Range2", false, false, "[min, max] width hint in px"},
    {"description", "String", false, false},
    {"variants", "VariantList", false, false, "Optional organic variant pool"},
    {"profile", "Table", false, false, "profile[N]{t,width} or {t,left,right}"},
    {"interpolation", "String", false, false, "smooth | linear (default smooth)"},
    {"nib_angle", "Angle", false, false, "Calligraphic nib angle (default 45deg)"},
    {"roundness", "Number", false, false, "Calligraphic nib roundness 0.05..1.0"},
    {"silhouette", "String", false, false, "Normalized SVG path d (u in [0,1], v in [-1,1])"},
    {"body_mode", "String", false, false, "stretch | repeat (default stretch)"},
    {"cap_start", "Number", false, false, "Art brush start cap ratio (default 0.15)"},
    {"cap_end", "Number", false, false, "Art brush end cap ratio (default 0.15)"},
    {"grain_scale", "Number", false, false, "Repeat body grain scale > 0 (default 1.0)"},
}};

constexpr std::array<FieldSpec, 9> kBrushVariantFields = {{
    {"profile", "Table", false, false, "profile[N]{t,width} or {t,left,right}"},
    {"interpolation", "String", false, false, "smooth | linear"},
    {"nib_angle", "Angle", false, false},
    {"roundness", "Number", false, false},
    {"silhouette", "String", false, false},
    {"body_mode", "String", false, false, "stretch | repeat"},
    {"cap_start", "Number", false, false},
    {"cap_end", "Number", false, false},
    {"grain_scale", "Number", false, false},
}};

constexpr std::array<FieldSpec, 4> kBrushProfileRowFields = {{
    {"t", "Number", true, false, "Normalized arc length 0..1"},
    {"width", "Number", false, false, "Symmetric width multiplier (>= 0)"},
    {"left", "Number", false, false, "Asymmetric left half-width multiplier"},
    {"right", "Number", false, false, "Asymmetric right half-width multiplier"},
}};

constexpr std::array<FieldSpec, 7> kBrushGroupFields = {{
    {"kind", "String", true, false, "'brush_group'"},
    {"brushes", "StringList", true, false, "Member brush refs (non-empty)"},
    {"medium", "BrushMedium", false, false},
    {"tags", "StringList", false, false},
    {"custom_tags", "StringList", false, false},
    {"recommended_width", "Range2", false, false},
    {"description", "String", false, false},
}};

constexpr std::array<FieldSpec, 6> kFontFileFields = {{
    {"kind", "String", true, false},
    {"source", "String", true, false},
    {"path", "String", false, false},
    {"family", "String", false, false},
    {"weight", "Int", false, false},
    {"italic", "Bool", false, false},
}};

constexpr std::array<FieldSpec, 2> kFontCollectionFields = {{
    {"kind", "String", true, false},
    {"fonts", "Table", true, false},
}};

constexpr std::array<FieldSpec, 6> kFontRowFields = {{
    {"id", "String", true, false},
    {"source", "String", true, false},
    {"path", "String", false, false},
    {"family", "String", false, false},
    {"weight", "Int", false, false},
    {"italic", "Bool", false, false},
}};

constexpr std::array<FieldSpec, 11> kSceneFields = {{
    {"kind", "String", true, false},
    {"params", "Object", false, false},
    {"vars", "Object", false, false},
    {"artboard", "Object", false, false},
    {"bounds", "Object|auto", false, false,
     "Explicit { width, height } or 'auto' to derive tightly from evaluated child geometry"},
    {"anchors", "Object", false, false},
    {"use", "GraphicRef", false, false},
    {"with", "Object", false, false},
    {"slots", "Object", false, false},
    {"nodes", "NodeList", false, false},
    {"timeline", "Object", false, false},
}};

constexpr std::array<FieldSpec, 8> kTemplateFields = {{
    {"kind", "String", true, false},
    {"params", "Object", false, false},
    {"vars", "Object", false, false},
    {"artboard", "Object", false, false},
    {"bounds", "Object|auto", false, false,
     "Explicit { width, height } or 'auto' to derive tightly from evaluated child geometry"},
    {"anchors", "Object", false, false},
    {"nodes", "NodeList", false, false},
    {"timeline", "Object", false, false},
}};

constexpr std::array<FieldSpec, 6> kComponentFields = {{
    {"kind", "String", true, false},
    {"params", "Object", false, false},
    {"vars", "Object", false, false},
    {"bounds", "Object|auto", false, false,
     "Explicit { width, height } or 'auto' to derive tightly from evaluated child geometry"},
    {"anchors", "Object", false, false,
     "Custom [x, y] coordinates are relative to local_bounds top-left (use [50%, 50%] for center)"},
    {"nodes", "NodeList", false, false},
}};

constexpr std::array<FieldSpec, 4> kArtboardFields = {{
    {"width", "Length", true, false},
    {"height", "Length", true, false},
    {"background", "Color", false, false},
    {"clip", "Bool", false, false,
     "When true, suppress W410 bleed warnings in --check-bounds for elements extending past the artboard"},
}};

constexpr std::array<FieldSpec, 2> kBoundsFields = {{
    {"width", "Length", true, false},
    {"height", "Length", true, false},
}};

constexpr std::array<FieldSpec, 2> kParamDeclFields = {{
    {"type", "ParamType", true, false},
    {"default", "Expr", false, false},
}};

constexpr std::array<FieldSpec, 3> kAnchorLinkFields = {{
    {"self", "String", false, false},
    {"target", "AnchorRef", true, false},
    {"offset", "Vec2", false, false},
}};

constexpr std::array<FieldSpec, 7> kPathCommandRowFields = {{
    {"op", "Char", true, false},
    {"x1", "Number", false, false},
    {"y1", "Number", false, false},
    {"x2", "Number", false, false},
    {"y2", "Number", false, false},
    {"x", "Number", false, false},
    {"y", "Number", false, false},
}};

constexpr std::array<FieldSpec, 8> kPathPointRowFields = {{
    {"id", "String", false, false, "Optional point ID (defaults to p0, p1, ...); animatable via points.<id>.*"},
    {"x", "Length", false, true, "Point X coordinate (required unless 'point: $var' is given)"},
    {"y", "Length", false, true, "Point Y coordinate (required unless 'point: $var' is given)"},
    {"point", "PointVar", false, false, "Optional $point_var shorthand setting both x and y"},
    {"in_x", "Length", false, true, "Optional incoming handle X offset relative to (x, y); 0px for sharp cusp"},
    {"in_y", "Length", false, true, "Optional incoming handle Y offset relative to (x, y)"},
    {"out_x", "Length", false, true, "Optional outgoing handle X offset relative to (x, y); 0px for sharp cusp"},
    {"out_y", "Length", false, true, "Optional outgoing handle Y offset relative to (x, y)"},
}};

constexpr std::array<FieldSpec, 3> kPathSegmentFields = {{
    {"ref", "String", true, false, "Live '#path_id' reference, '$string_var', or SVG path string"},
    {"reverse", "Bool", false, false, "Reverse segment direction (default false)"},
    {"range", "Range2", false, false, "Optional [start, end] arc-length slice (Length or %, default [0%, 100%])"},
}};

constexpr std::array<FieldSpec, 5> kSwayDeformFields = {{
    {"type", "String", true, false, "'sway'"},
    {"amplitude", "Length", true, true, "Maximum displacement at the free end"},
    {"anchor", "DeformAnchor", false, false, "start | center | end (default start)"},
    {"axis", "DeformAxis", false, false, "x | y | normal (default x)"},
    {"power", "Number", false, true, "Progressive bend exponent (default 2.0)"},
}};

constexpr std::array<FieldSpec, 6> kWaveDeformFields = {{
    {"type", "String", true, false, "'wave'"},
    {"amplitude", "Length", true, true, "Wave peak displacement"},
    {"frequency", "Number", false, true, "Full sine cycles across length (default 1.0)"},
    {"phase", "Angle", false, true, "Phase offset (default 0deg)"},
    {"fade", "DeformFade", false, false, "none | start | end | both (default none)"},
    {"axis", "DeformAxis", false, false, "x | y | normal (default y)"},
}};

constexpr std::array<FieldSpec, 4> kBendDeformFields = {{
    {"type", "String", true, false, "'bend'"},
    {"angle", "Angle", true, true, "Total circular arc bend angle"},
    {"axis", "DeformAxis", false, false, "x | y (default x)"},
    {"anchor", "DeformAnchor", false, false, "start | center | end (default center)"},
}};

constexpr std::array<FieldSpec, 4> kBulgeDeformFields = {{
    {"type", "String", true, false, "'bulge'"},
    {"amount", "Number", true, true, "Perpendicular scale delta at center (e.g. 0.4 = +40%, -0.3 = pinch)"},
    {"axis", "DeformAxis", false, false, "x | y (default y)"},
    {"center", "Number|Percent", false, true, "Peak position along axis 0..1 / 0%..100% (default 0.5)"},
}};

constexpr std::array<FieldSpec, 5> kTaperDeformFields = {{
    {"type", "String", true, false, "'taper'"},
    {"amount", "Number", true, true, "End width scale delta (e.g. -0.8 narrows to 20%)"},
    {"axis", "DeformAxis", false, false, "x | y (default y)"},
    {"anchor", "DeformAnchor", false, false, "start | center | end (default start)"},
    {"center", "Number|Percent", false, true, "Optional pivot position along axis 0..1"},
}};

constexpr std::array<FieldSpec, 4> kTwistDeformFields = {{
    {"type", "String", true, false, "'twist'"},
    {"angle", "Angle", true, true, "Progressive rotation angle from anchor"},
    {"axis", "DeformAxis", false, false, "x | y (default y)"},
    {"anchor", "DeformAnchor", false, false, "start | center | end (default center)"},
}};

constexpr std::array<FieldSpec, 4> kSkewDeformFields = {{
    {"type", "String", true, false, "'skew'"},
    {"angle", "Angle", true, true, "Shear angle (-89deg..89deg)"},
    {"axis", "DeformAxis", false, false, "x | y (default x)"},
    {"anchor", "DeformAnchor", false, false, "start | center | end (default start)"},
}};

constexpr std::array<FieldSpec, 4> kRoughenDeformFields = {{
    {"type", "String", true, false, "'roughen'"},
    {"amount", "Length", true, true, "Maximum hand-drawn displacement amplitude"},
    {"detail", "Number", false, true, "Perturbation frequency per 100px (default 4.0)"},
    {"seed", "Int", false, false, "Deterministic noise seed (default 0)"},
}};

constexpr std::array<FieldSpec, 5> kLatticeDeformFields = {{
    {"type", "String", true, false, "'lattice'"},
    {"rows", "Int", true, false, "Grid rows (>= 2)"},
    {"cols", "Int", true, false, "Grid columns (>= 2)"},
    {"interpolation", "String", false, false, "smooth | linear (default smooth)"},
    {"points", "Table", true, false, "points[R*C]{id,x,y}: (animatable via deform[i].points.<pid>.x/y)"},
}};

constexpr std::array<FieldSpec, 3> kLatticePointRowFields = {{
    {"id", "String", true, false},
    {"x", "Length", true, true},
    {"y", "Length", true, true},
}};

constexpr std::array<FieldSpec, 2> kPinsDeformFields = {{
    {"type", "String", true, false, "'pins'"},
    {"pins", "Table", true, false, "pins[N]{id,rest_x,rest_y,x,y,radius,weight,rotate}:"},
}};

constexpr std::array<FieldSpec, 8> kPinRowFields = {{
    {"id", "String", true, false},
    {"rest_x", "Length", true, false},
    {"rest_y", "Length", true, false},
    {"x", "Length", false, true, "Target X (defaults to rest_x)"},
    {"y", "Length", false, true, "Target Y (defaults to rest_y)"},
    {"radius", "Length", false, false, "Optional Gaussian falloff radius (0 = global)"},
    {"weight", "Number", false, false, "Relative pin weight (default 1.0)"},
    {"rotate", "Angle", false, true, "Optional local pin rotation (default 0deg)"},
}};

constexpr std::array<FieldSpec, 4> kSpineDeformFields = {{
    {"type", "String", true, false, "'spine'"},
    {"guide", "String", true, false, "Live '#path_id' reference, '$string_var', or SVG path string"},
    {"rest_axis", "DeformAxis", false, false, "x | y (default y)"},
    {"stretch", "Bool", false, false, "Stretch geometry to fill full guide length (default false)"},
}};

constexpr std::array<FieldSpec, 2> kPointObjectFields = {{
    {"x", "Length", true, false},
    {"y", "Length", true, false},
}};

constexpr std::array<FieldSpec, 3> kTimelineFields = {{
    {"duration", "Time", true, false},
    {"loop", "Bool", false, false},
    {"tracks", "List", false, false},
}};

constexpr std::array<FieldSpec, 2> kTrackFields = {{
    {"target", "String", true, false},
    {"keyframes", "Table", true, false},
}};

constexpr std::array<FieldSpec, 3> kKeyframeFields = {{
    {"time", "Time", true, false},
    {"value", "Expr", true, false},
    {"ease", "Easing", false, false},
}};

constexpr std::array<FieldSpec, 6> kLinearGradientFields = {{
    {"type", "String", true, false},
    {"angle", "Angle", false, true, "0deg = +X (right), 90deg = +Y (down), clockwise"},
    {"from", "Vec2", false, false},
    {"to", "Vec2", false, false},
    {"spread", "String", false, false},
    {"stops", "Table", true, false},
}};

constexpr std::array<FieldSpec, 10> kRadialGradientFields = {{
    {"type", "String", true, false, "'radial'"},
    {"center", "Vec2", false, false, "Gradient center (default [50%, 50%])"},
    {"r", "Length", false, true,
     "% resolves against normalized diagonal (50% = center-to-edge radius; mutually exclusive with rx/ry)"},
    {"rx", "Length", false, true,
     "% resolves against width (50% = center-to-edge; requires ry, mutually exclusive with r)"},
    {"ry", "Length", false, true,
     "% resolves against height (50% = center-to-edge; requires rx, mutually exclusive with r)"},
    {"angle", "Angle", false, true,
     "Optional ellipse rotation around center in degrees (default 0deg)"},
    {"focal", "Vec2", false, false, "Optional focal point [fx, fy]"},
    {"fr", "Length", false, true, "Focal radius (default 0px)"},
    {"spread", "String", false, false, "pad | reflect | repeat"},
    {"stops", "Table", true, false, "stops[N]{offset,color}:"},
}};

constexpr std::array<FieldSpec, 4> kConicGradientFields = {{
    {"type", "String", true, false},
    {"center", "Vec2", false, false},
    {"angle", "Angle", false, true, "0deg = +X (right), 90deg = +Y (down), clockwise"},
    {"stops", "Table", true, false},
}};

constexpr std::array<FieldSpec, 2> kGradientStopRowFields = {{
    {"offset", "Number|Percent", true, false},
    {"color", "Color", true, false},
}};

constexpr std::array<FieldSpec, 4> kFreeformGradientFields = {{
    {"type", "String", true, false},
    {"power", "Number", false, false},
    {"background", "Color", false, false},
    {"points", "Table", true, false},
}};

constexpr std::array<FieldSpec, 5> kFreeformPointRowFields = {{
    {"x", "Length", true, true, "Animatable via fill.points[i].x"},
    {"y", "Length", true, true, "Animatable via fill.points[i].y"},
    {"color", "Color", true, true, "Animatable via fill.points[i].color"},
    {"weight", "Number", false, true, "Animatable via fill.points[i].weight"},
    {"radius", "Length", false, false},
}};

constexpr std::array<FieldSpec, 5> kMeshGradientFields = {{
    {"type", "String", true, false},
    {"rows", "Int", true, false},
    {"cols", "Int", true, false},
    {"interpolation", "String", false, false},
    {"points", "Table", true, false},
}};

constexpr std::array<FieldSpec, 3> kMeshPointRowFields = {{
    {"x", "Length", true, true, "Animatable via fill.points[i].x"},
    {"y", "Length", true, true, "Animatable via fill.points[i].y"},
    {"color", "Color", true, true, "Animatable via fill.points[i].color"},
}};

constexpr std::array<FieldSpec, 8> kImageFillFields = {{
    {"type", "String", true, false, "'image'"},
    {"src", "String", true, false, "@assets/... or @<dep>/assets/..."},
    {"fit", "ImageFit", false, false, "cover | contain | stretch (default cover)"},
    {"align", "Anchor|Vec2", false, false, "Default center ([50%, 50%])"},
    {"offset", "Vec2", false, false, "Static [dx, dy] (animate via fill.offset_x / fill.offset_y)"},
    {"scale", "Number", false, true, "Default 1.0"},
    {"rotate", "Angle", false, true, "Default 0deg"},
    {"filter", "ImageFilter", false, false, "bilinear | nearest"},
}};

constexpr std::array<FieldSpec, 15> kHalftoneFillFields = {{
    {"type", "String", true, false, "'halftone'"},
    {"color", "Color", true, true, "Dot ink color"},
    {"background", "Color", false, true, "Optional background color (default transparent)"},
    {"spacing", "Length", false, true, "Dot grid pitch (default 8px)"},
    {"angle", "Angle", false, true, "Screen rotation angle (default 45deg)"},
    {"shape", "String", false, false, "circle | diamond | square (default circle)"},
    {"radius", "Length|Percent", false, true,
     "Dot radius in px, or % of spacing (50% = touching dots); default 25%"},
    {"radius_from", "Length|Percent", false, true, "Fade start dot radius (pair with radius_to)"},
    {"radius_to", "Length|Percent", false, true, "Fade end dot radius (pair with radius_from)"},
    {"fade", "String", false, false, "linear | radial (default linear; radial if center/fade_r set)"},
    {"fade_angle", "Angle", false, true, "Linear fade direction (default 90deg)"},
    {"from", "Vec2", false, false, "Linear fade start point [x, y] (pair with to)"},
    {"to", "Vec2", false, false, "Linear fade end point [x, y] (pair with from)"},
    {"center", "Vec2", false, false, "Radial fade center [x, y] (default [50%, 50%])"},
    {"fade_r", "Length", false, false, "Radial fade radius (default 50% diagonal)"},
}};

constexpr std::array<FieldSpec, 9> kHatchFillFields = {{
    {"type", "String", true, false, "'hatch'"},
    {"color", "Color", true, true, "Hatch ink color"},
    {"background", "Color", false, true, "Optional background color (default transparent)"},
    {"spacing", "Length", false, true, "Line spacing (default 8px)"},
    {"line_width", "Length", false, true, "Stroke thickness (default 1.5px)"},
    {"angle", "Angle", false, true, "Primary line angle (default 45deg)"},
    {"cross_angle", "Angle", false, true, "Optional second line angle for cross-hatching"},
    {"jitter", "Number", false, false, "Deterministic hand-drawn wobble amount >= 0 (default 0.0)"},
    {"seed", "Int", false, false, "Deterministic noise seed (default 0)"},
}};

constexpr std::array<FieldSpec, 2> kMaskFields = {{
    {"method", "MaskMethod", false, false},
    {"node", "Node", true, false},
}};

constexpr std::array<FieldSpec, 8> kDropShadowEffectFields = {{
    {"type", "String", true, false, "'drop_shadow'"},
    {"color", "Color", false, true, "Default #000000"},
    {"opacity", "Number", false, true, "Default 0.5"},
    {"offset", "Vec2", false, false, "Static [dx, dy] (animate via effects[i].offset_x / offset_y)"},
    {"angle", "Angle", false, true, "Polar alternative to offset"},
    {"distance", "Length", false, true, "Polar alternative to offset"},
    {"blur", "Length", false, true, "Default 12px"},
    {"quality", "Int", false, false, "0..100 (default 50)"},
}};

constexpr std::array<FieldSpec, 8> kInnerShadowEffectFields = {{
    {"type", "String", true, false, "'inner_shadow'"},
    {"color", "Color", false, true, "Default #000000"},
    {"opacity", "Number", false, true, "Default 0.5"},
    {"offset", "Vec2", false, false, "Static [dx, dy] (animate via effects[i].offset_x / offset_y)"},
    {"angle", "Angle", false, true, "Polar alternative to offset"},
    {"distance", "Length", false, true, "Polar alternative to offset"},
    {"blur", "Length", false, true, "Default 10px"},
    {"quality", "Int", false, false, "0..100 (default 50)"},
}};

constexpr std::array<FieldSpec, 5> kOuterGlowEffectFields = {{
    {"type", "String", true, false},
    {"color", "Color|self", false, true},
    {"opacity", "Number", false, true},
    {"blur", "Length", false, true},
    {"quality", "Int", false, false},
}};

constexpr std::array<FieldSpec, 5> kInnerGlowEffectFields = {{
    {"type", "String", true, false},
    {"color", "Color", false, true},
    {"opacity", "Number", false, true},
    {"blur", "Length", false, true},
    {"quality", "Int", false, false},
}};

constexpr std::array<FieldSpec, 4> kBlurEffectFields = {{
    {"type", "String", true, false},
    {"sigma", "Length", true, true},
    {"direction", "BlurDirection", false, false},
    {"quality", "Int", false, false},
}};

constexpr std::array<FieldSpec, 6> kGrainEffectFields = {{
    {"type", "String", true, false, "'grain'"},
    {"amount", "Number", false, true, "0.0..1.0 (default 0.15)"},
    {"scale", "Number", false, true, "Grain texel size in px > 0 (default 1.0)"},
    {"monochrome", "Bool", false, false, "Monochrome grain when true (default true)"},
    {"blend", "GrainBlend", false, false, "overlay | soft-light | multiply (default overlay)"},
    {"seed", "Int", false, true, "Deterministic noise seed (default 0)"},
}};

constexpr std::array<FieldSpec, 12> kPatternOverrideFields = {{
    {"x", "Length", false, false},
    {"y", "Length", false, false},
    {"origin", "Anchor|Vec2", false, false, "Built-in or custom anchor name, [x, y], or $point_var"},
    {"rotate", "Angle", false, false},
    {"scale", "Number", false, false},
    {"scale_x", "Number", false, false},
    {"scale_y", "Number", false, false},
    {"opacity", "Number", false, false},
    {"visible", "Bool", false, false},
    {"fill", "Paint", false, false},
    {"ref", "GraphicRef", false, false, "Swaps component ref (only valid when prototype is type: use)"},
    {"with", "Object", false, false},
}};

constexpr std::array<FieldSpec, 3> kPolyMeshVertexRowFields = {{
    {"id", "String", true, false},
    {"x", "Length", true, false},
    {"y", "Length", true, false},
}};

constexpr std::array<FieldSpec, 15> kPolyMeshFaceRowFields = {{
    {"vertices", "String", true, false, "Space-separated vertex IDs (e.g. \"v1 v2 v3\", >= 3)"},
    {"fill", "Paint", false, false},
    {"stroke", "Stroke", false, false},
    {"stroke.color", "Paint", false, false, "Supports 'fill' to inherit face solid fill"},
    {"stroke.width", "Length", false, false},
    {"stroke.cap", "String", false, false},
    {"stroke.join", "String", false, false},
    {"stroke.dash_offset", "Length", false, false},
    {"stroke.miter_limit", "Number", false, false},
    {"stroke.order", "StrokeOrder", false, false},
    {"stroke.align", "StrokeAlign", false, false},
    {"stroke.brush", "BrushRef", false, false},
    {"opacity", "Number", false, false},
    {"style", "StyleRef", false, false, "Overrides polymesh-level inherited style"},
    {"id", "String", false, false, "Default face_0, face_1, ..."},
}};

// Per-node schemas (19 common fields + payload-specific fields).
#define CODLUSTRATOR_COMMON_NODE_FIELDS_EX(X_NOTE, Y_NOTE, STYLE_NOTE)                             \
    {"id", "String", false, false},                                                                \
    {"type", "String", true, false},                                                               \
    {"x", "Length", false, true, X_NOTE},                                                          \
    {"y", "Length", false, true, Y_NOTE},                                                          \
    {"origin", "Anchor|Vec2", false, false, "Built-in or custom anchor name, [x, y], or $point_var"},                                                       \
    {"rotate", "Angle", false, true},                                                              \
    {"scale", "Number", false, true},                                                              \
    {"scale_x", "Number", false, true},                                                            \
    {"scale_y", "Number", false, true},                                                            \
    {"opacity", "Number", false, true},                                                            \
    {"visible", "Bool", false, false},                                                             \
    {"style", "StyleRef", false, false, STYLE_NOTE},                                               \
    {"clip", "Bool|Node|NodeRef", false, false,                                                    \
     "Bool on group, inline shape node, or live '#node_id' reference"},                            \
    {"mask", "Mask", false, false},                                                                \
    {"effects", "EffectList", false, false},                                                       \
    {"blend", "BlendMode", false, false},                                                          \
    {"anchors", "Object", false, false},                                                           \
    {"pin", "AnchorLink", false, false},                                                           \
    {"attach", "AnchorLink", false, false}

#define CODLUSTRATOR_COMMON_NODE_FIELDS CODLUSTRATOR_COMMON_NODE_FIELDS_EX("", "", "")

constexpr std::array<FieldSpec, 26> kRectNodeFields = {{
    CODLUSTRATOR_COMMON_NODE_FIELDS,
    {"width", "Length", true, true},
    {"height", "Length", true, true},
    {"rx", "Length", false, true},
    {"ry", "Length", false, true},
    {"fill", "Paint", false, true},
    {"stroke", "Stroke", false, false},
    {"deform", "DeformList", false, false},
}};

constexpr std::array<FieldSpec, 23> kCircleNodeFields = {{
    CODLUSTRATOR_COMMON_NODE_FIELDS_EX(
        "Top-left X of 2r x 2r box (center is x+r; use pin: { self: center, ... } to center)",
        "Top-left Y of 2r x 2r box (center is y+r; use pin: { self: center, ... } to center)", ""),
    {"r", "Length", true, true},
    {"fill", "Paint", false, true},
    {"stroke", "Stroke", false, false},
    {"deform", "DeformList", false, false},
}};

constexpr std::array<FieldSpec, 24> kEllipseNodeFields = {{
    CODLUSTRATOR_COMMON_NODE_FIELDS_EX(
        "Top-left X of 2rx x 2ry box (center is x+rx; use pin: { self: center, ... } to center)",
        "Top-left Y of 2rx x 2ry box (center is y+ry; use pin: { self: center, ... } to center)", ""),
    {"rx", "Length", true, true},
    {"ry", "Length", true, true},
    {"fill", "Paint", false, true},
    {"stroke", "Stroke", false, false},
    {"deform", "DeformList", false, false},
}};

constexpr std::array<FieldSpec, 25> kLineNodeFields = {{
    CODLUSTRATOR_COMMON_NODE_FIELDS,
    {"x1", "Length", true, false},
    {"y1", "Length", true, false},
    {"x2", "Length", true, false},
    {"y2", "Length", true, false},
    {"stroke", "Stroke", false, false},
    {"deform", "DeformList", false, false},
}};

constexpr std::array<FieldSpec, 23> kPolygonNodeFields = {{
    CODLUSTRATOR_COMMON_NODE_FIELDS,
    {"points", "PointList", true, false},
    {"fill", "Paint", false, true},
    {"stroke", "Stroke", false, false},
    {"deform", "DeformList", false, false},
}};

constexpr std::array<FieldSpec, 29> kPathNodeFields = {{
    CODLUSTRATOR_COMMON_NODE_FIELDS,
    {"d", "String", false, false, "SVG path string (mutually exclusive with commands/points/segments)"},
    {"commands", "Table", false, false, "Explicit M/L/C/Z table (mutually exclusive with d/points/segments)"},
    {"points", "Table|PointList", false, false, "Named parametric spline/polyline points (mutually exclusive with d/commands/segments)"},
    {"curve", "String", false, false, "smooth | polyline (for points:, default smooth)"},
    {"closed", "Bool", false, false, "Close path contour (for points: and segments:, default false)"},
    {"segments", "SegmentList", false, false, "Composed curve segments referencing #path_id or $var (mutually exclusive with d/commands/points)"},
    {"fill_rule", "FillRule", false, false, "nonzero | evenodd (default nonzero)"},
    {"fill", "Paint", false, true},
    {"stroke", "Stroke", false, false},
    {"deform", "DeformList", false, false},
}};

constexpr std::array<FieldSpec, 38> kTextNodeFields = {{
    CODLUSTRATOR_COMMON_NODE_FIELDS,
    {"content", "String", true, false, "Supports $var and \"${expr}\" interpolation"},
    {"font", "FontRef", false, false},
    {"size", "Length", false, false, "Default 16px"},
    {"fill", "Paint", false, true},
    {"stroke", "Stroke", false, false},
    {"text_align", "TextAlign", false, false, "left | center | right (default left)"},
    {"max_width", "Length", false, false, "Enables word wrapping by default"},
    {"max_height", "Length", false, false},
    {"wrap", "TextWrap", false, false, "none | word | character | smart | ellipsis"},
    {"line_height", "Number|Length", false, true,
     "Bare Number multiplies native hhea advance (default 1.0); Length (px/mm/pt/em) sets explicit advance"},
    {"letter_spacing", "Number", false, true, "Advance multiplier (default 1.0 = normal, NOT additive)"},
    {"italic", "Bool|Number", false, false, "true/false or shear 0.0..0.5"},
    {"path", "String", false, false, "Live '#path_id' reference, SVG path string, $var, or \"${expr}\""},
    {"start_offset", "Length", false, true, "Distance along path (% resolves to path arc length)"},
    {"side", "TextPathSide", false, false, "left | right"},
    {"path_overflow", "TextPathOverflow", false, false, "clip | wrap | extend"},
    {"text_baseline", "TextBaseline", false, false, "alphabetic | middle | top | bottom (curved text_path, default alphabetic)"},
    {"baseline_offset", "Length", false, true, "Perpendicular offset on curved text_path (+ shifts upward/above path; % resolves to font size)"},
    {"text_box", "TextBox", false, false,
     "cap | ascent | tight (default cap; trims hhea.ascent dead space above capitals)"},
}};

constexpr std::array<FieldSpec, 25> kImageNodeFields = {{
    CODLUSTRATOR_COMMON_NODE_FIELDS,
    {"src", "String", true, false},
    {"width", "Length", false, true},
    {"height", "Length", false, true},
    {"fit", "ImageFit", false, false},
    {"align", "Anchor|Vec2", false, false},
    {"filter", "ImageFilter", false, false},
}};

constexpr std::array<FieldSpec, 25> kGroupNodeFields = {{
    CODLUSTRATOR_COMMON_NODE_FIELDS,
    {"width", "Length", false, true},
    {"height", "Length", false, true},
    {"rx", "Length", false, true},
    {"ry", "Length", false, true},
    {"nodes", "NodeList", false, false},
    {"deform", "DeformList", false, false},
}};

constexpr std::array<FieldSpec, 23> kUseNodeFields = {{
    CODLUSTRATOR_COMMON_NODE_FIELDS_EX(
        "Unscaled bounding-box top-left X (origin only sets rotate/scale pivot; use pin to center)",
        "Unscaled bounding-box top-left Y (origin only sets rotate/scale pivot; use pin to center)",
        ""),
    {"ref", "GraphicRef", true, false},
    {"with", "Object", false, false},
    {"slots", "Object", false, false},
    {"deform", "DeformList", false, false},
}};

constexpr std::array<FieldSpec, 21> kSlotNodeFields = {{
    CODLUSTRATOR_COMMON_NODE_FIELDS,
    {"name", "String", true, false},
    {"nodes", "NodeList", false, false},
}};

constexpr std::array<FieldSpec, 44> kPatternNodeFields = {{
    CODLUSTRATOR_COMMON_NODE_FIELDS,
    {"mode", "PatternMode", true, false, "linear | polar | grid | path | items"},
    {"count", "Int", false, false, "Linear (required), polar (XOR items), path (XOR step/offsets), max 4096"},
    {"step", "Vec2|Length", false, false, "Linear/grid static [dx, dy] (animate via step_x/step_y); path scalar Length (supports %)"},
    {"offsets", "LengthList", false, false, "Explicit path distances/percentages (mutually exclusive with count/step/start_offset/end_offset/spacing_ease)"},
    {"spacing_ease", "Easing", false, false, "Path spacing easing: linear | ease-in | ease-out | ease-in-out | step | cubic(x1,y1,x2,y2)"},
    {"radius", "Length", false, true, "Required for polar"},
    {"start_angle", "Angle", false, true, "Polar start angle (default 0deg = +X)"},
    {"sweep", "Angle", false, true, "Polar sweep angle (default 360deg)"},
    {"rows", "Int", false, false, "Required for grid"},
    {"cols", "Int", false, false, "Required for grid"},
    {"path", "String", false, false, "Required for path; optional for items with t/offset column (live '#path_id', SVG string, $var, or \"${expr}\")"},
    {"start_offset", "Length", false, true, "Path start distance from 0 (supports %)"},
    {"end_offset", "Length", false, true, "Absolute distance from path start, NOT end margin (supports %, e.g. 90% or \"100% - 24px\")"},
    {"align_rotation", "Bool", false, false, "0deg = +X; path aligns to tangent, polar adds angle + 90deg"},
    {"align_origin", "Bool", false, false, "Place child origin directly on pattern point (mutually exclusive with anchor)"},
    {"anchor", "String", false, false, "Place child built-in or custom anchor directly on pattern point (mutually exclusive with align_origin)"},
    {"items", "Table", false, false, "Required for items; optional for polar XOR count (binds $item.<col>)"},
    {"skip", "IntList", false, false, "0-based indices to omit"},
    {"overrides", "Object", false, false,
     "Per-index overrides keyed by 0-based index (x/y replace prototype x/y before adding $step_x/$step_y)"},
    {"jitter_x", "Length", false, false, "Deterministic uniform X offset in [-jitter_x, +jitter_x] (default 0px)"},
    {"jitter_y", "Length", false, false, "Deterministic uniform Y offset in [-jitter_y, +jitter_y] (default 0px)"},
    {"jitter_rotate", "Angle", false, false, "Deterministic uniform rotation delta in [-jitter_rotate, +jitter_rotate] (default 0deg)"},
    {"jitter_scale", "Number", false, false, "Deterministic uniform scale multiplier in [1 - jitter_scale, 1 + jitter_scale], clamped >= 0 (default 0)"},
    {"seed", "Int", false, false, "Deterministic PRNG seed keyed by (seed, $i) (default 0)"},
    {"node", "Node", true, false, "Prototype node instantiated per item"},
}};

constexpr std::array<FieldSpec, 22> kPolyMeshNodeFields = {{
    CODLUSTRATOR_COMMON_NODE_FIELDS_EX(
        "", "", "Inherited by all faces (e.g. stroke: { color: fill, width: 1.0px } to seal AA seams)"),
    {"vertices", "Table", true, false, "vertices[M]{id,x,y}:"},
    {"faces", "Table", true, false, "faces[N]{vertices,fill,...}: (space-separated vertex IDs)"},
    {"deform", "DeformList", false, false},
}};

#undef CODLUSTRATOR_COMMON_NODE_FIELDS
#undef CODLUSTRATOR_COMMON_NODE_FIELDS_EX

constexpr ObjectSchema kManifestSchema{"project.toon", kManifestFields};
constexpr ObjectSchema kManifestPathsSchema{"project.toon 'paths'", kManifestPathsFields};
constexpr ObjectSchema kManifestDefaultsSchema{"project.toon 'defaults'", kManifestDefaultsFields};
constexpr ObjectSchema kPaletteSchema{"palette", kPaletteFields};
constexpr ObjectSchema kPaletteRowSchema{"palette color row", kPaletteRowFields};
constexpr ObjectSchema kStyleSchema{"style", kStyleFields};
constexpr ObjectSchema kStyleCollectionSchema{"style_collection", kStyleCollectionFields};
constexpr ObjectSchema kStyleEntrySchema{"style entry", kStyleEntryFields};
constexpr ObjectSchema kStyleRowSchema{"style_collection row", kStyleRowFields};
constexpr ObjectSchema kStrokeSchema{"stroke", kStrokeFields};
constexpr ObjectSchema kBrushSchema{"brush", kBrushFields};
constexpr ObjectSchema kBrushCollectionSchema{"brush_collection", kBrushCollectionFields};
constexpr ObjectSchema kBrushEntrySchema{"brush entry", kBrushEntryFields};
constexpr ObjectSchema kBrushVariantSchema{"brush variant", kBrushVariantFields};
constexpr ObjectSchema kBrushProfileRowSchema{"brush profile row", kBrushProfileRowFields};
constexpr ObjectSchema kBrushGroupSchema{"brush_group", kBrushGroupFields};
constexpr ObjectSchema kFontFileSchema{"font", kFontFileFields};
constexpr ObjectSchema kFontCollectionSchema{"font_collection", kFontCollectionFields};
constexpr ObjectSchema kFontRowSchema{"font_collection row", kFontRowFields};
constexpr ObjectSchema kSceneSchema{"scene", kSceneFields};
constexpr ObjectSchema kTemplateSchema{"template", kTemplateFields};
constexpr ObjectSchema kComponentSchema{"component", kComponentFields};
constexpr ObjectSchema kArtboardSchema{"artboard", kArtboardFields};
constexpr ObjectSchema kBoundsSchema{"bounds", kBoundsFields};
constexpr ObjectSchema kParamDeclSchema{"param declaration", kParamDeclFields};
constexpr ObjectSchema kAnchorLinkSchema{"anchor constraint", kAnchorLinkFields};
constexpr ObjectSchema kPathCommandRowSchema{"path command row", kPathCommandRowFields};
constexpr ObjectSchema kPathPointRowSchema{"path point row", kPathPointRowFields};
constexpr ObjectSchema kPathSegmentSchema{"path segment", kPathSegmentFields};
constexpr ObjectSchema kSwayDeformSchema{"sway deformer", kSwayDeformFields};
constexpr ObjectSchema kWaveDeformSchema{"wave deformer", kWaveDeformFields};
constexpr ObjectSchema kBendDeformSchema{"bend deformer", kBendDeformFields};
constexpr ObjectSchema kBulgeDeformSchema{"bulge deformer", kBulgeDeformFields};
constexpr ObjectSchema kTaperDeformSchema{"taper deformer", kTaperDeformFields};
constexpr ObjectSchema kTwistDeformSchema{"twist deformer", kTwistDeformFields};
constexpr ObjectSchema kSkewDeformSchema{"skew deformer", kSkewDeformFields};
constexpr ObjectSchema kRoughenDeformSchema{"roughen deformer", kRoughenDeformFields};
constexpr ObjectSchema kLatticeDeformSchema{"lattice deformer", kLatticeDeformFields};
constexpr ObjectSchema kLatticePointRowSchema{"lattice point row", kLatticePointRowFields};
constexpr ObjectSchema kPinsDeformSchema{"pins deformer", kPinsDeformFields};
constexpr ObjectSchema kPinRowSchema{"pin control row", kPinRowFields};
constexpr ObjectSchema kSpineDeformSchema{"spine deformer", kSpineDeformFields};
constexpr ObjectSchema kPointObjectSchema{"point", kPointObjectFields};
constexpr ObjectSchema kTimelineSchema{"timeline", kTimelineFields};
constexpr ObjectSchema kTrackSchema{"timeline track", kTrackFields};
constexpr ObjectSchema kKeyframeSchema{"keyframe row", kKeyframeFields};
constexpr ObjectSchema kLinearGradientSchema{"linear gradient", kLinearGradientFields};
constexpr ObjectSchema kRadialGradientSchema{"radial gradient", kRadialGradientFields};
constexpr ObjectSchema kConicGradientSchema{"conic gradient", kConicGradientFields};
constexpr ObjectSchema kGradientStopRowSchema{"gradient stop row", kGradientStopRowFields};
constexpr ObjectSchema kFreeformGradientSchema{"freeform gradient", kFreeformGradientFields};
constexpr ObjectSchema kFreeformPointRowSchema{"freeform point row", kFreeformPointRowFields};
constexpr ObjectSchema kMeshGradientSchema{"mesh gradient", kMeshGradientFields};
constexpr ObjectSchema kMeshPointRowSchema{"mesh point row", kMeshPointRowFields};
constexpr ObjectSchema kImageFillSchema{"image fill", kImageFillFields};
constexpr ObjectSchema kHalftoneFillSchema{"halftone fill", kHalftoneFillFields};
constexpr ObjectSchema kHatchFillSchema{"hatch fill", kHatchFillFields};
constexpr ObjectSchema kMaskSchema{"mask", kMaskFields};
constexpr ObjectSchema kDropShadowEffectSchema{"drop_shadow effect", kDropShadowEffectFields};
constexpr ObjectSchema kInnerShadowEffectSchema{"inner_shadow effect", kInnerShadowEffectFields};
constexpr ObjectSchema kOuterGlowEffectSchema{"outer_glow effect", kOuterGlowEffectFields};
constexpr ObjectSchema kInnerGlowEffectSchema{"inner_glow effect", kInnerGlowEffectFields};
constexpr ObjectSchema kBlurEffectSchema{"blur effect", kBlurEffectFields};
constexpr ObjectSchema kGrainEffectSchema{"grain effect", kGrainEffectFields};
constexpr ObjectSchema kPatternOverrideSchema{"pattern override", kPatternOverrideFields};
constexpr ObjectSchema kPolyMeshVertexRowSchema{"polymesh vertex row", kPolyMeshVertexRowFields};
constexpr ObjectSchema kPolyMeshFaceRowSchema{"polymesh face row", kPolyMeshFaceRowFields};

constexpr ObjectSchema kRectNodeSchema{"rect node", kRectNodeFields};
constexpr ObjectSchema kCircleNodeSchema{"circle node", kCircleNodeFields};
constexpr ObjectSchema kEllipseNodeSchema{"ellipse node", kEllipseNodeFields};
constexpr ObjectSchema kLineNodeSchema{"line node", kLineNodeFields};
constexpr ObjectSchema kPolygonNodeSchema{"polygon node", kPolygonNodeFields};
constexpr ObjectSchema kPathNodeSchema{"path node", kPathNodeFields};
constexpr ObjectSchema kTextNodeSchema{"text node", kTextNodeFields};
constexpr ObjectSchema kImageNodeSchema{"image node", kImageNodeFields};
constexpr ObjectSchema kGroupNodeSchema{"group node", kGroupNodeFields};
constexpr ObjectSchema kUseNodeSchema{"use node", kUseNodeFields};
constexpr ObjectSchema kSlotNodeSchema{"slot node", kSlotNodeFields};
constexpr ObjectSchema kPatternNodeSchema{"pattern node", kPatternNodeFields};
constexpr ObjectSchema kPolyMeshNodeSchema{"polymesh node", kPolyMeshNodeFields};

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

std::string suggest_hint(std::string_view key, const ObjectSchema& schema) {
    // High-signal contextual hints for common SVG/CSS/schema mistakes.
    if (key == "clip_path") {
        return "use 'clip: { type: path, d: ... }' or 'clip: #node_id' instead";
    }
    if (schema.context_name == "group node" && key == "children") {
        return "did you mean 'nodes'?";
    }
    if (schema.context_name == "ellipse node" && key == "r") {
        return "use 'rx'/'ry' on ellipse, or 'type: circle' for 'r'";
    }
    if ((schema.context_name == "circle node" || schema.context_name == "ellipse node") &&
        (key == "cx" || key == "cy")) {
        return key == "cx" ? "use 'x' or 'pin'" : "use 'y' or 'pin'";
    }
    if (schema.context_name == "text node") {
        if (key == "text" || key == "value") return "did you mean 'content'?";
        if (key == "font_size" || key == "font-size") return "did you mean 'size'?";
    }
    if (schema.context_name == "component" && (key == "width" || key == "height")) {
        return "use 'bounds: { width: ..., height: ... }'";
    }
    if (schema.context_name == "style" && key == "styles") {
        return "did you mean 'kind: style_collection'?";
    }

    // Fallback: closest field name within Levenshtein distance <= 2.
    std::string_view best;
    size_t best_dist = 3;
    for (const auto& f : schema.fields) {
        const size_t d = levenshtein_distance(key, f.name);
        if (d < best_dist) {
            best_dist = d;
            best = f.name;
        }
    }
    if (!best.empty()) {
        return "did you mean '" + std::string(best) + "'?";
    }
    return {};
}

} // namespace

const ObjectSchema& manifest_schema() noexcept { return kManifestSchema; }
const ObjectSchema& manifest_paths_schema() noexcept { return kManifestPathsSchema; }
const ObjectSchema& manifest_defaults_schema() noexcept { return kManifestDefaultsSchema; }
const ObjectSchema& palette_schema() noexcept { return kPaletteSchema; }
const ObjectSchema& palette_row_schema() noexcept { return kPaletteRowSchema; }
const ObjectSchema& style_schema() noexcept { return kStyleSchema; }
const ObjectSchema& style_collection_schema() noexcept { return kStyleCollectionSchema; }
const ObjectSchema& style_entry_schema() noexcept { return kStyleEntrySchema; }
const ObjectSchema& style_row_schema() noexcept { return kStyleRowSchema; }
const ObjectSchema& stroke_schema() noexcept { return kStrokeSchema; }
const ObjectSchema& brush_schema() noexcept { return kBrushSchema; }
const ObjectSchema& brush_collection_schema() noexcept { return kBrushCollectionSchema; }
const ObjectSchema& brush_entry_schema() noexcept { return kBrushEntrySchema; }
const ObjectSchema& brush_variant_schema() noexcept { return kBrushVariantSchema; }
const ObjectSchema& brush_profile_row_schema() noexcept { return kBrushProfileRowSchema; }
const ObjectSchema& brush_group_schema() noexcept { return kBrushGroupSchema; }
const ObjectSchema& font_file_schema() noexcept { return kFontFileSchema; }
const ObjectSchema& font_collection_schema() noexcept { return kFontCollectionSchema; }
const ObjectSchema& font_row_schema() noexcept { return kFontRowSchema; }

const ObjectSchema& graphic_schema(GraphicKind kind) noexcept {
    switch (kind) {
        case GraphicKind::Scene: return kSceneSchema;
        case GraphicKind::Template: return kTemplateSchema;
        case GraphicKind::Component: return kComponentSchema;
    }
    return kSceneSchema;
}

const ObjectSchema& artboard_schema() noexcept { return kArtboardSchema; }
const ObjectSchema& bounds_schema() noexcept { return kBoundsSchema; }
const ObjectSchema& param_decl_schema() noexcept { return kParamDeclSchema; }
const ObjectSchema& anchor_link_schema() noexcept { return kAnchorLinkSchema; }
const ObjectSchema& path_command_row_schema() noexcept { return kPathCommandRowSchema; }
const ObjectSchema& path_point_row_schema() noexcept { return kPathPointRowSchema; }
const ObjectSchema& path_segment_schema() noexcept { return kPathSegmentSchema; }
const ObjectSchema& sway_deform_schema() noexcept { return kSwayDeformSchema; }
const ObjectSchema& wave_deform_schema() noexcept { return kWaveDeformSchema; }
const ObjectSchema& bend_deform_schema() noexcept { return kBendDeformSchema; }
const ObjectSchema& bulge_deform_schema() noexcept { return kBulgeDeformSchema; }
const ObjectSchema& taper_deform_schema() noexcept { return kTaperDeformSchema; }
const ObjectSchema& twist_deform_schema() noexcept { return kTwistDeformSchema; }
const ObjectSchema& skew_deform_schema() noexcept { return kSkewDeformSchema; }
const ObjectSchema& roughen_deform_schema() noexcept { return kRoughenDeformSchema; }
const ObjectSchema& lattice_deform_schema() noexcept { return kLatticeDeformSchema; }
const ObjectSchema& lattice_point_row_schema() noexcept { return kLatticePointRowSchema; }
const ObjectSchema& pins_deform_schema() noexcept { return kPinsDeformSchema; }
const ObjectSchema& pin_row_schema() noexcept { return kPinRowSchema; }
const ObjectSchema& spine_deform_schema() noexcept { return kSpineDeformSchema; }
const ObjectSchema& point_object_schema() noexcept { return kPointObjectSchema; }
const ObjectSchema& timeline_schema() noexcept { return kTimelineSchema; }
const ObjectSchema& track_schema() noexcept { return kTrackSchema; }
const ObjectSchema& keyframe_schema() noexcept { return kKeyframeSchema; }
const ObjectSchema& linear_gradient_schema() noexcept { return kLinearGradientSchema; }
const ObjectSchema& radial_gradient_schema() noexcept { return kRadialGradientSchema; }
const ObjectSchema& conic_gradient_schema() noexcept { return kConicGradientSchema; }
const ObjectSchema& gradient_stop_row_schema() noexcept { return kGradientStopRowSchema; }
const ObjectSchema& freeform_gradient_schema() noexcept { return kFreeformGradientSchema; }
const ObjectSchema& freeform_point_row_schema() noexcept { return kFreeformPointRowSchema; }
const ObjectSchema& mesh_gradient_schema() noexcept { return kMeshGradientSchema; }
const ObjectSchema& mesh_point_row_schema() noexcept { return kMeshPointRowSchema; }
const ObjectSchema& image_fill_schema() noexcept { return kImageFillSchema; }
const ObjectSchema& halftone_fill_schema() noexcept { return kHalftoneFillSchema; }
const ObjectSchema& hatch_fill_schema() noexcept { return kHatchFillSchema; }
const ObjectSchema& mask_schema() noexcept { return kMaskSchema; }
const ObjectSchema& drop_shadow_effect_schema() noexcept { return kDropShadowEffectSchema; }
const ObjectSchema& inner_shadow_effect_schema() noexcept { return kInnerShadowEffectSchema; }
const ObjectSchema& outer_glow_effect_schema() noexcept { return kOuterGlowEffectSchema; }
const ObjectSchema& inner_glow_effect_schema() noexcept { return kInnerGlowEffectSchema; }
const ObjectSchema& blur_effect_schema() noexcept { return kBlurEffectSchema; }
const ObjectSchema& grain_effect_schema() noexcept { return kGrainEffectSchema; }
const ObjectSchema& pattern_override_schema() noexcept { return kPatternOverrideSchema; }
const ObjectSchema& polymesh_vertex_row_schema() noexcept { return kPolyMeshVertexRowSchema; }
const ObjectSchema& polymesh_face_row_schema() noexcept { return kPolyMeshFaceRowSchema; }

const ObjectSchema* node_schema(std::string_view node_type) noexcept {
    if (node_type == "rect") return &kRectNodeSchema;
    if (node_type == "circle") return &kCircleNodeSchema;
    if (node_type == "ellipse") return &kEllipseNodeSchema;
    if (node_type == "line") return &kLineNodeSchema;
    if (node_type == "polygon") return &kPolygonNodeSchema;
    if (node_type == "path") return &kPathNodeSchema;
    if (node_type == "text") return &kTextNodeSchema;
    if (node_type == "image") return &kImageNodeSchema;
    if (node_type == "group") return &kGroupNodeSchema;
    if (node_type == "use") return &kUseNodeSchema;
    if (node_type == "slot") return &kSlotNodeSchema;
    if (node_type == "pattern") return &kPatternNodeSchema;
    if (node_type == "polymesh") return &kPolyMeshNodeSchema;
    return nullptr;
}

std::optional<ParsedGradientTrackProp> parse_gradient_track_prop(std::string_view prop) noexcept {
    GradientTrackTarget target = GradientTrackTarget::Fill;
    std::string_view rest;
    if (prop.starts_with("fill.")) {
        target = GradientTrackTarget::Fill;
        rest = prop.substr(5);
    } else if (prop.starts_with("stroke.color.")) {
        target = GradientTrackTarget::StrokeColor;
        rest = prop.substr(13);
    } else {
        return std::nullopt;
    }

    if (rest == "angle") return ParsedGradientTrackProp{target, GradientTrackField::Angle, 0};
    if (rest == "from.x") return ParsedGradientTrackProp{target, GradientTrackField::FromX, 0};
    if (rest == "from.y") return ParsedGradientTrackProp{target, GradientTrackField::FromY, 0};
    if (rest == "to.x") return ParsedGradientTrackProp{target, GradientTrackField::ToX, 0};
    if (rest == "to.y") return ParsedGradientTrackProp{target, GradientTrackField::ToY, 0};
    if (rest == "center.x") return ParsedGradientTrackProp{target, GradientTrackField::CenterX, 0};
    if (rest == "center.y") return ParsedGradientTrackProp{target, GradientTrackField::CenterY, 0};
    if (rest == "r") return ParsedGradientTrackProp{target, GradientTrackField::R, 0};
    if (rest == "rx") return ParsedGradientTrackProp{target, GradientTrackField::Rx, 0};
    if (rest == "ry") return ParsedGradientTrackProp{target, GradientTrackField::Ry, 0};
    if (rest == "focal.x") return ParsedGradientTrackProp{target, GradientTrackField::FocalX, 0};
    if (rest == "focal.y") return ParsedGradientTrackProp{target, GradientTrackField::FocalY, 0};
    if (rest == "fr") return ParsedGradientTrackProp{target, GradientTrackField::Fr, 0};
    if (target == GradientTrackTarget::Fill) {
        if (rest == "offset_x") return ParsedGradientTrackProp{target, GradientTrackField::OffsetX, 0};
        if (rest == "offset_y") return ParsedGradientTrackProp{target, GradientTrackField::OffsetY, 0};
        if (rest == "scale") return ParsedGradientTrackProp{target, GradientTrackField::Scale, 0};
        if (rest == "rotate") return ParsedGradientTrackProp{target, GradientTrackField::Rotate, 0};
        if (rest == "spacing") return ParsedGradientTrackProp{target, GradientTrackField::Spacing, 0};
        if (rest == "radius") return ParsedGradientTrackProp{target, GradientTrackField::Radius, 0};
        if (rest == "radius_from") {
            return ParsedGradientTrackProp{target, GradientTrackField::RadiusFrom, 0};
        }
        if (rest == "radius_to") {
            return ParsedGradientTrackProp{target, GradientTrackField::RadiusTo, 0};
        }
        if (rest == "fade_angle") {
            return ParsedGradientTrackProp{target, GradientTrackField::FadeAngle, 0};
        }
        if (rest == "line_width") {
            return ParsedGradientTrackProp{target, GradientTrackField::LineWidth, 0};
        }
        if (rest == "cross_angle") {
            return ParsedGradientTrackProp{target, GradientTrackField::CrossAngle, 0};
        }
        if (rest == "color") return ParsedGradientTrackProp{target, GradientTrackField::Color, 0};
        if (rest == "background") {
            return ParsedGradientTrackProp{target, GradientTrackField::Background, 0};
        }
    }

    auto parse_indexed = [&](std::string_view prefix, size_t& out_idx,
                             std::string_view& out_member) -> bool {
        if (!rest.starts_with(prefix)) return false;
        std::string_view tail = rest.substr(prefix.size());
        const size_t rbrack = tail.find("].");
        if (rbrack == std::string_view::npos || rbrack == 0) return false;
        std::string_view idx_sv = tail.substr(0, rbrack);
        size_t idx = 0;
        const auto res = std::from_chars(idx_sv.data(), idx_sv.data() + idx_sv.size(), idx);
        if (res.ec != std::errc{} || res.ptr != idx_sv.data() + idx_sv.size()) return false;
        out_idx = idx;
        out_member = tail.substr(rbrack + 2);
        return true;
    };

    size_t idx = 0;
    std::string_view member;
    if (parse_indexed("stops[", idx, member)) {
        if (member == "color") {
            return ParsedGradientTrackProp{target, GradientTrackField::StopColor, idx};
        }
        if (member == "offset") {
            return ParsedGradientTrackProp{target, GradientTrackField::StopOffset, idx};
        }
        return std::nullopt;
    }

    if (target == GradientTrackTarget::Fill && parse_indexed("points[", idx, member)) {
        if (member == "color") {
            return ParsedGradientTrackProp{target, GradientTrackField::PointColor, idx};
        }
        if (member == "x") {
            return ParsedGradientTrackProp{target, GradientTrackField::PointX, idx};
        }
        if (member == "y") {
            return ParsedGradientTrackProp{target, GradientTrackField::PointY, idx};
        }
        if (member == "weight") {
            return ParsedGradientTrackProp{target, GradientTrackField::PointWeight, idx};
        }
        return std::nullopt;
    }

    return std::nullopt;
}

std::optional<ParsedEffectTrackProp> parse_effect_track_prop(std::string_view prop) noexcept {
    constexpr std::string_view kPrefix = "effects[";
    if (!prop.starts_with(kPrefix)) return std::nullopt;
    std::string_view tail = prop.substr(kPrefix.size());
    const size_t rbrack = tail.find("].");
    if (rbrack == std::string_view::npos || rbrack == 0) return std::nullopt;
    std::string_view idx_sv = tail.substr(0, rbrack);
    size_t idx = 0;
    const auto res = std::from_chars(idx_sv.data(), idx_sv.data() + idx_sv.size(), idx);
    if (res.ec != std::errc{} || res.ptr != idx_sv.data() + idx_sv.size()) return std::nullopt;

    std::string_view member = tail.substr(rbrack + 2);
    if (member == "blur") return ParsedEffectTrackProp{idx, EffectTrackField::Blur};
    if (member == "sigma") return ParsedEffectTrackProp{idx, EffectTrackField::Sigma};
    if (member == "opacity") return ParsedEffectTrackProp{idx, EffectTrackField::Opacity};
    if (member == "color") return ParsedEffectTrackProp{idx, EffectTrackField::Color};
    if (member == "offset_x") return ParsedEffectTrackProp{idx, EffectTrackField::OffsetX};
    if (member == "offset_y") return ParsedEffectTrackProp{idx, EffectTrackField::OffsetY};
    if (member == "distance") return ParsedEffectTrackProp{idx, EffectTrackField::Distance};
    if (member == "angle") return ParsedEffectTrackProp{idx, EffectTrackField::Angle};
    if (member == "amount") return ParsedEffectTrackProp{idx, EffectTrackField::Amount};
    if (member == "scale") return ParsedEffectTrackProp{idx, EffectTrackField::Scale};
    if (member == "seed") return ParsedEffectTrackProp{idx, EffectTrackField::Seed};
    return std::nullopt;
}

std::optional<ParsedPolyMeshTrackProp> parse_polymesh_track_prop(std::string_view prop) {
    if (!prop.starts_with("vertices.")) return std::nullopt;
    std::string_view rest = prop.substr(9);
    const size_t dot = rest.rfind('.');
    if (dot == std::string_view::npos || dot == 0 || dot + 1 >= rest.size()) return std::nullopt;
    const std::string_view vid = rest.substr(0, dot);
    const std::string_view axis = rest.substr(dot + 1);
    if (axis != "x" && axis != "y") return std::nullopt;
    return ParsedPolyMeshTrackProp{std::string(vid), axis == "y"};
}

std::optional<ParsedPathPointTrackProp> parse_path_point_track_prop(std::string_view prop) {
    if (!prop.starts_with("points.")) return std::nullopt;
    std::string_view rest = prop.substr(7);
    const size_t dot = rest.rfind('.');
    if (dot == std::string_view::npos || dot == 0 || dot + 1 >= rest.size()) return std::nullopt;
    const std::string_view pid = rest.substr(0, dot);
    const std::string_view member = rest.substr(dot + 1);
    if (member == "x") return ParsedPathPointTrackProp{std::string(pid), PathPointTrackField::X};
    if (member == "y") return ParsedPathPointTrackProp{std::string(pid), PathPointTrackField::Y};
    if (member == "in_x") return ParsedPathPointTrackProp{std::string(pid), PathPointTrackField::InX};
    if (member == "in_y") return ParsedPathPointTrackProp{std::string(pid), PathPointTrackField::InY};
    if (member == "out_x") return ParsedPathPointTrackProp{std::string(pid), PathPointTrackField::OutX};
    if (member == "out_y") return ParsedPathPointTrackProp{std::string(pid), PathPointTrackField::OutY};
    return std::nullopt;
}

std::optional<ParsedDeformTrackProp> parse_deform_track_prop(std::string_view prop) {
    constexpr std::string_view kPrefix = "deform[";
    if (!prop.starts_with(kPrefix)) return std::nullopt;
    std::string_view tail = prop.substr(kPrefix.size());
    const size_t rbrack = tail.find("].");
    if (rbrack == std::string_view::npos || rbrack == 0) return std::nullopt;
    std::string_view idx_sv = tail.substr(0, rbrack);
    size_t idx = 0;
    const auto res = std::from_chars(idx_sv.data(), idx_sv.data() + idx_sv.size(), idx);
    if (res.ec != std::errc{} || res.ptr != idx_sv.data() + idx_sv.size()) return std::nullopt;

    std::string_view member = tail.substr(rbrack + 2);
    if (member == "amplitude") return ParsedDeformTrackProp{idx, DeformTrackField::Amplitude, ""};
    if (member == "power") return ParsedDeformTrackProp{idx, DeformTrackField::Power, ""};
    if (member == "frequency") return ParsedDeformTrackProp{idx, DeformTrackField::Frequency, ""};
    if (member == "phase") return ParsedDeformTrackProp{idx, DeformTrackField::Phase, ""};
    if (member == "angle") return ParsedDeformTrackProp{idx, DeformTrackField::Angle, ""};
    if (member == "amount") return ParsedDeformTrackProp{idx, DeformTrackField::Amount, ""};
    if (member == "center") return ParsedDeformTrackProp{idx, DeformTrackField::Center, ""};
    if (member == "detail") return ParsedDeformTrackProp{idx, DeformTrackField::Detail, ""};

    if (member.starts_with("points.")) {
        std::string_view rest = member.substr(7);
        const size_t dot = rest.rfind('.');
        if (dot == std::string_view::npos || dot == 0 || dot + 1 >= rest.size()) return std::nullopt;
        const std::string_view pid = rest.substr(0, dot);
        const std::string_view axis = rest.substr(dot + 1);
        if (axis == "x") return ParsedDeformTrackProp{idx, DeformTrackField::PointX, std::string(pid)};
        if (axis == "y") return ParsedDeformTrackProp{idx, DeformTrackField::PointY, std::string(pid)};
        return std::nullopt;
    }
    if (member.starts_with("pins.")) {
        std::string_view rest = member.substr(5);
        const size_t dot = rest.rfind('.');
        if (dot == std::string_view::npos || dot == 0 || dot + 1 >= rest.size()) return std::nullopt;
        const std::string_view pid = rest.substr(0, dot);
        const std::string_view sub = rest.substr(dot + 1);
        if (sub == "x") return ParsedDeformTrackProp{idx, DeformTrackField::PinX, std::string(pid)};
        if (sub == "y") return ParsedDeformTrackProp{idx, DeformTrackField::PinY, std::string(pid)};
        if (sub == "rotate") return ParsedDeformTrackProp{idx, DeformTrackField::PinRotate, std::string(pid)};
        return std::nullopt;
    }
    return std::nullopt;
}

bool is_known_animatable_property(std::string_view prop) noexcept {
    if (prop == "x" || prop == "y" || prop == "rotate" || prop == "scale" || prop == "scale_x" ||
        prop == "scale_y" || prop == "opacity" || prop == "width" || prop == "height" ||
        prop == "r" || prop == "rx" || prop == "ry" || prop == "fill" || prop == "stroke.color" ||
        prop == "stroke.width" || prop == "stroke.dash_offset" || prop == "stroke.trim_start" ||
        prop == "stroke.trim_end" || prop == "start_offset" || prop == "end_offset" ||
        prop == "baseline_offset" || prop == "line_height" || prop == "letter_spacing" ||
        prop == "radius" || prop == "start_angle" || prop == "sweep" || prop == "step_x" ||
        prop == "step_y") {
        return true;
    }
    return parse_gradient_track_prop(prop).has_value() ||
           parse_effect_track_prop(prop).has_value() ||
           parse_polymesh_track_prop(prop).has_value() ||
           parse_path_point_track_prop(prop).has_value() ||
           parse_deform_track_prop(prop).has_value();
}

bool is_animatable_on_node(std::string_view node_type, std::string_view prop) noexcept {
    const ObjectSchema* schema = node_schema(node_type);
    if (!schema) return false;
    if (parse_effect_track_prop(prop).has_value()) {
        return true;
    }
    if (parse_polymesh_track_prop(prop).has_value()) {
        return node_type == "polymesh";
    }
    if (parse_path_point_track_prop(prop).has_value()) {
        return node_type == "path";
    }
    if (parse_deform_track_prop(prop).has_value()) {
        for (const auto& f : schema->fields) {
            if (f.name == "deform") return true;
        }
        return false;
    }
    if (node_type == "pattern" && (prop == "step_x" || prop == "step_y")) {
        return true;
    }
    if (auto gprop = parse_gradient_track_prop(prop)) {
        const std::string_view required_field =
            (gprop->target == GradientTrackTarget::Fill) ? "fill" : "stroke";
        for (const auto& f : schema->fields) {
            if (f.name == required_field) return true;
        }
        return false;
    }
    if (prop == "stroke.color" || prop == "stroke.width" || prop == "stroke.dash_offset" ||
        prop == "stroke.trim_start" || prop == "stroke.trim_end") {
        if ((prop == "stroke.trim_start" || prop == "stroke.trim_end") && node_type == "text") {
            return false;
        }
        for (const auto& f : schema->fields) {
            if (f.name == "stroke") return true;
        }
        return false;
    }
    for (const auto& f : schema->fields) {
        if (f.name == prop && f.animatable) return true;
    }
    return false;
}

std::vector<std::pair<std::string_view, std::string_view>> all_animatable_pairs() {
    static constexpr std::array<std::string_view, 11> kEvaluatedNodeTypes = {{
        "rect",  "circle", "ellipse", "line",    "polygon", "path",
        "text",  "image",  "group",   "pattern", "polymesh",
    }};
    std::vector<std::pair<std::string_view, std::string_view>> out;
    for (std::string_view ntype : kEvaluatedNodeTypes) {
        const ObjectSchema* schema = node_schema(ntype);
        if (!schema) continue;
        bool has_stroke = false;
        for (const auto& f : schema->fields) {
            if (f.animatable) {
                out.emplace_back(ntype, f.name);
            }
            if (f.name == "stroke") {
                has_stroke = true;
            }
        }
        if (has_stroke) {
            out.emplace_back(ntype, "stroke.color");
            out.emplace_back(ntype, "stroke.width");
            out.emplace_back(ntype, "stroke.dash_offset");
            if (ntype != "text") {
                out.emplace_back(ntype, "stroke.trim_start");
                out.emplace_back(ntype, "stroke.trim_end");
            }
        }
        if (ntype == "pattern") {
            out.emplace_back(ntype, "step_x");
            out.emplace_back(ntype, "step_y");
        }
    }
    return out;
}

void validate_object_keys(const toon::DocNode& obj, const ObjectSchema& schema,
                          Diagnostics& diags) {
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
            if (const std::string hint = suggest_hint(field.key, schema); !hint.empty()) {
                msg += " (" + hint + ")";
            }
            diags.add_error("E220", std::move(msg), field.key_span);
        }
    }
}

namespace {

std::string join_csv(const std::vector<std::string_view>& items) {
    std::string out;
    for (size_t i = 0; i < items.size(); ++i) {
        if (i > 0) out += ", ";
        out += "`";
        out += items[i];
        out += "`";
    }
    return out;
}

std::string format_object_schema_table(const ObjectSchema& s) {
    bool has_notes = false;
    for (const auto& f : s.fields) {
        if (!f.notes.empty()) {
            has_notes = true;
            break;
        }
    }
    std::string out;
    out += "### `" + std::string(s.context_name) + "`\n\n";
    if (has_notes) {
        out += "| Field | Type | Required | Animatable | Notes |\n";
        out += "| --- | --- | --- | --- | --- |\n";
        for (const auto& f : s.fields) {
            out += "| `" + std::string(f.name) + "` | `" + std::string(f.type_desc) + "` | " +
                   (f.required ? "yes" : "no") + " | " + (f.animatable ? "yes" : "no") + " | " +
                   (f.notes.empty() ? "—" : std::string(f.notes)) + " |\n";
        }
    } else {
        out += "| Field | Type | Required | Animatable |\n";
        out += "| --- | --- | --- | --- |\n";
        for (const auto& f : s.fields) {
            out += "| `" + std::string(f.name) + "` | `" + std::string(f.type_desc) + "` | " +
                   (f.required ? "yes" : "no") + " | " + (f.animatable ? "yes" : "no") + " |\n";
        }
    }
    return out;
}

} // namespace

std::vector<std::string_view> all_entity_kinds() {
    return {"palette", "style", "style_collection", "brush", "brush_collection", "brush_group",
            "font",    "font_collection", "scene",  "template", "component"};
}

std::vector<std::string_view> all_node_types() {
    return {"rect", "circle", "ellipse", "line", "polygon", "path",     "text",
            "image","group",  "use",     "slot", "pattern", "polymesh"};
}

std::vector<std::string_view> all_gradient_types() {
    return {"linear", "radial", "conic", "freeform", "mesh"};
}

std::vector<std::string_view> all_procedural_fill_types() {
    return {"image", "halftone", "hatch"};
}

std::vector<std::string_view> all_effect_types() {
    return {"drop_shadow", "inner_shadow", "outer_glow", "inner_glow", "blur", "grain"};
}

std::vector<std::string_view> all_deform_types() {
    return {"sway", "wave", "bend",    "bulge", "taper", "twist",
            "skew", "roughen", "lattice", "pins",  "spine"};
}

std::vector<std::string_view> all_mask_methods() {
    return {"alpha",     "inv-alpha",  "luma",       "inv-luma", "add",
            "subtract",  "intersect",  "difference", "lighten",  "darken"};
}

std::vector<std::string_view> all_blend_modes() {
    return {"normal",     "multiply",   "screen",    "overlay",    "darken",   "lighten",
            "color-dodge","color-burn", "hard-light","soft-light", "difference","exclusion",
            "hue",        "saturation", "color",     "luminosity", "add"};
}

std::vector<std::string_view> all_expression_functions() {
    return {"abs", "round", "floor", "ceil", "min", "max", "clamp", "lerp",
            "sin", "cos",   "tan",   "sqrt", "pow", "atan2", "if", "choose",
            "rgb", "rgba",  "hsl",   "alpha","darken","lighten","mix"};
}

std::vector<std::string_view> all_schema_topics() {
    return {"project",    "palette",    "style",       "stroke",      "brush",       "font",
            "scene",      "template",   "component",   "timeline",    "pin",
            "rect",       "circle",     "ellipse",     "line",        "polygon",
            "path",       "text",       "image",       "group",       "use",
            "slot",       "pattern",    "polymesh",    "gradients",   "linear",
            "radial",     "conic",      "freeform",    "mesh",        "image_fill",
            "halftone",   "hatch",      "clip",        "mask",        "effects",     "drop_shadow",
            "inner_shadow","outer_glow","inner_glow",  "blur",        "grain",
            "deform",     "expr",       "cli"};
}

const ObjectSchema* schema_by_topic(std::string_view topic) noexcept {
    if (const ObjectSchema* ns = node_schema(topic)) return ns;
    if (topic == "project" || topic == "manifest") return &manifest_schema();
    if (topic == "palette") return &palette_schema();
    if (topic == "style") return &style_schema();
    if (topic == "stroke") return &stroke_schema();
    if (topic == "brush") return &brush_schema();
    if (topic == "font") return &font_file_schema();
    if (topic == "scene") return &graphic_schema(GraphicKind::Scene);
    if (topic == "template") return &graphic_schema(GraphicKind::Template);
    if (topic == "component") return &graphic_schema(GraphicKind::Component);
    if (topic == "timeline") return &timeline_schema();
    if (topic == "pin" || topic == "attach") return &anchor_link_schema();
    if (topic == "linear") return &linear_gradient_schema();
    if (topic == "radial") return &radial_gradient_schema();
    if (topic == "conic") return &conic_gradient_schema();
    if (topic == "freeform") return &freeform_gradient_schema();
    if (topic == "mesh") return &mesh_gradient_schema();
    if (topic == "image_fill") return &image_fill_schema();
    if (topic == "halftone") return &halftone_fill_schema();
    if (topic == "hatch") return &hatch_fill_schema();
    if (topic == "mask") return &mask_schema();
    if (topic == "drop_shadow") return &drop_shadow_effect_schema();
    if (topic == "inner_shadow") return &inner_shadow_effect_schema();
    if (topic == "outer_glow") return &outer_glow_effect_schema();
    if (topic == "inner_glow") return &inner_glow_effect_schema();
    if (topic == "blur") return &blur_effect_schema();
    if (topic == "grain") return &grain_effect_schema();
    return nullptr;
}

std::string format_schema_overview() {
    std::string out;
    out += "# codlustrator Live Schema Overview\n\n";
    out += "- **Entity `kind`s:** " + join_csv(all_entity_kinds()) + "\n";
    out += "- **Node `type`s:** " + join_csv(all_node_types()) + "\n";
    out += "- **Gradient types:** " + join_csv(all_gradient_types()) + "\n";
    out += "- **Procedural fill types:** " + join_csv(all_procedural_fill_types()) + "\n";
    out += "- **Effect types:** " + join_csv(all_effect_types()) + "\n";
    out += "- **Deformer types:** " + join_csv(all_deform_types()) + "\n";
    out += "- **Mask methods:** " + join_csv(all_mask_methods()) + "\n";
    out += "- **Blend modes:** " + join_csv(all_blend_modes()) + "\n";
    out += "- **Expression functions:** " + join_csv(all_expression_functions()) + "\n\n";
    out += "Run `codlustrator schema <topic>` for full field tables.\n";
    out += "Topics: " + join_csv(all_schema_topics()) + "\n";
    return out;
}

std::optional<std::string> format_schema_topic(std::string_view topic) {
    if (topic == "project" || topic == "manifest") {
        std::string out = format_object_schema_table(manifest_schema()) + "\n";
        out += format_object_schema_table(manifest_paths_schema()) + "\n";
        out += format_object_schema_table(manifest_defaults_schema());
        return out;
    }
    if (topic == "palette") {
        std::string out = format_object_schema_table(palette_schema()) + "\n";
        out += format_object_schema_table(palette_row_schema());
        return out;
    }
    if (topic == "style") {
        std::string out = format_object_schema_table(style_schema()) + "\n";
        out += format_object_schema_table(style_collection_schema()) + "\n";
        out += format_object_schema_table(style_entry_schema()) + "\n";
        out += format_object_schema_table(style_row_schema()) + "\n";
        out += format_object_schema_table(stroke_schema()) + "\n";
        out += "Notes:\n"
               "- In tabular `style_collection` rows, `null` cells omit optional fields cleanly.\n"
               "- Nested object/list fields (`stroke`, `effects`) cannot be written as quoted "
               "strings inside tabular rows; use `kind: style` (or object-map `styles:`) instead.\n";
        return out;
    }
    if (topic == "brush") {
        std::string out = "## Brush Library Schemas (`brushes/` & `@std/brushes/*`)\n\n";
        std::vector<std::string_view> mediums(all_brush_mediums().begin(),
                                              all_brush_mediums().end());
        std::vector<std::string_view> tags(all_brush_tags().begin(), all_brush_tags().end());
        out += "- **Canonical `medium:`:** " + join_csv(mediums) + "\n";
        out += "- **Canonical `tags:`:** " + join_csv(tags) + "\n\n";
        out += format_object_schema_table(brush_schema()) + "\n";
        out += format_object_schema_table(brush_collection_schema()) + "\n";
        out += format_object_schema_table(brush_entry_schema()) + "\n";
        out += format_object_schema_table(brush_variant_schema()) + "\n";
        out += format_object_schema_table(brush_profile_row_schema()) + "\n";
        out += format_object_schema_table(brush_group_schema());
        return out;
    }
    if (topic == "font") {
        std::string out = format_object_schema_table(font_file_schema()) + "\n";
        out += format_object_schema_table(font_collection_schema()) + "\n";
        out += format_object_schema_table(font_row_schema());
        return out;
    }
    if (topic == "scene") {
        std::string out = format_object_schema_table(graphic_schema(GraphicKind::Scene)) + "\n";
        out += format_object_schema_table(param_decl_schema()) + "\n";
        out += format_object_schema_table(artboard_schema()) + "\n";
        out += format_object_schema_table(bounds_schema());
        return out;
    }
    if (topic == "template") {
        std::string out = format_object_schema_table(graphic_schema(GraphicKind::Template)) + "\n";
        out += format_object_schema_table(param_decl_schema()) + "\n";
        out += format_object_schema_table(artboard_schema()) + "\n";
        out += format_object_schema_table(bounds_schema());
        return out;
    }
    if (topic == "component") {
        std::string out = format_object_schema_table(graphic_schema(GraphicKind::Component)) + "\n";
        out += format_object_schema_table(param_decl_schema()) + "\n";
        out += format_object_schema_table(bounds_schema()) + "\n";
        out += "Note: Component custom `anchors:` coordinates resolve relative to `local_bounds` "
               "top-left (not local `(0, 0)` when children have negative coordinates); use "
               "`[50%, 50%]` for center.\n";
        return out;
    }
    if (topic == "clip") {
        return "## `clip` Property Reference\n\n"
               "`clip` is available on all nodes (`group`, shapes, `text`, `image`, `use`, etc.) "
               "and accepts three forms:\n\n"
               "1. **Group bounds clip (`type: group` only):** `clip: true` (uses `width`, "
               "`height`, optional `rx`/`ry`).\n"
               "2. **Inline vector shape clip:** `clip: { type: rect|circle|ellipse|polygon|path, ... }` "
               "in node-local coordinates.\n"
               "3. **Live node reference clip:** `clip: #node_id` (or `#parent.child`) clipping "
               "to the referenced shape's evaluated world-space fill silhouette (tracks transforms, "
               "animations, and `deform:`).\n";
    }
    if (topic == "path") {
        std::string out = format_object_schema_table(*node_schema("path")) + "\n";
        out += format_object_schema_table(path_command_row_schema()) + "\n";
        out += format_object_schema_table(path_point_row_schema()) + "\n";
        out += format_object_schema_table(path_segment_schema()) + "\n";
        out += "Note: Bare `$var` works as a full-value reference (`d: $body_d`). Inside SVG path "
               "strings, wrap variables and expressions in `\"${...}\"` (e.g. `\"M ${$x} ${$y}\"`). "
               "`Length` values automatically serialize as unitless `px` numbers inside path strings.\n";
        return out;
    }
    if (topic == "deform") {
        std::string out = "## Vector Deformer Schemas (`deform:`)\n\n";
        out += format_object_schema_table(sway_deform_schema()) + "\n";
        out += format_object_schema_table(wave_deform_schema()) + "\n";
        out += format_object_schema_table(bend_deform_schema()) + "\n";
        out += format_object_schema_table(bulge_deform_schema()) + "\n";
        out += format_object_schema_table(taper_deform_schema()) + "\n";
        out += format_object_schema_table(twist_deform_schema()) + "\n";
        out += format_object_schema_table(skew_deform_schema()) + "\n";
        out += format_object_schema_table(roughen_deform_schema()) + "\n";
        out += format_object_schema_table(lattice_deform_schema()) + "\n";
        out += format_object_schema_table(lattice_point_row_schema()) + "\n";
        out += format_object_schema_table(pins_deform_schema()) + "\n";
        out += format_object_schema_table(pin_row_schema()) + "\n";
        out += format_object_schema_table(spine_deform_schema());
        return out;
    }
    if (topic == "pattern") {
        const ObjectSchema& s = *node_schema("pattern");
        auto find_field = [&](std::string_view name) -> const FieldSpec* {
            for (const auto& f : s.fields) {
                if (f.name == name) return &f;
            }
            return nullptr;
        };
        auto append_subset_table = [&](std::string& dst, std::string_view heading,
                                       std::initializer_list<std::string_view> names) {
            dst += "### " + std::string(heading) + "\n\n";
            dst += "| Field | Type | Required | Animatable | Notes |\n";
            dst += "| --- | --- | --- | --- | --- |\n";
            for (std::string_view name : names) {
                const FieldSpec* f = find_field(name);
                if (!f) continue;
                dst += "| `" + std::string(f->name) + "` | `" + std::string(f->type_desc) +
                       "` | " + (f->required ? "yes" : "no") + " | " +
                       (f->animatable ? "yes" : "no") + " | " +
                       (f->notes.empty() ? "—" : std::string(f->notes)) + " |\n";
            }
            dst += "\n";
        };

        std::string out;
        out += "## `pattern` Node Schema (Grouped by Mode)\n\n";
        append_subset_table(out, "Core & Common Fields (all modes)",
                            {"id", "type", "mode", "node", "skip", "overrides", "align_origin",
                             "anchor", "x", "y", "origin", "rotate", "scale", "scale_x", "scale_y",
                             "opacity", "visible", "style", "clip", "mask", "effects", "blend",
                             "anchors", "pin", "attach"});
        append_subset_table(out, "Mode: `linear`", {"count", "step"});
        append_subset_table(out, "Mode: `polar`",
                            {"count", "items", "radius", "start_angle", "sweep", "align_rotation"});
        append_subset_table(out, "Mode: `grid`", {"rows", "cols", "step"});
        append_subset_table(out, "Mode: `path`",
                            {"count", "step", "offsets", "spacing_ease", "path", "start_offset",
                             "end_offset", "align_rotation"});
        append_subset_table(out, "Mode: `items`",
                            {"items", "path", "start_offset", "end_offset", "align_rotation"});
        append_subset_table(out, "Organic Jitter (all modes)",
                            {"jitter_x", "jitter_y", "jitter_rotate", "jitter_scale", "seed"});

        out += "### Loop Variables (available inside `node:` & `overrides:` expressions)\n\n";
        out += "| Variable | Type | Modes | Description |\n";
        out += "| --- | --- | --- | --- |\n";
        out += "| `$i` | `Number` | all | 0-based instance index (`0 .. count - 1`) |\n";
        out += "| `$kept_i` | `Number` | all | 0-based index incrementing only for non-skipped instances |\n";
        out += "| `$count` | `Number` | all | Total instance count before `skip` |\n";
        out += "| `$t` | `Number` | all | Normalized progress `0.0 .. 1.0` (`i / (count - 1)`; normalized path position `s / total_length` for `offsets` and `items`+`path`) |\n";
        out += "| `$step_x` | `Length` | all | Computed X layout offset for this instance (`px`) |\n";
        out += "| `$step_y` | `Length` | all | Computed Y layout offset for this instance (`px`) |\n";
        out += "| `$angle` | `Angle` | `polar`, `path`, `items`+`path` | Polar angle or sampled path tangent angle (`deg`) |\n";
        out += "| `$row` | `Number` | `grid` | 0-based grid row index |\n";
        out += "| `$col` | `Number` | `grid` | 0-based grid column index |\n";
        out += "| `$item.<col>` | `Expr` | `items`, `polar` | Column `<col>` value from the current `items` row |\n\n";

        out += format_object_schema_table(pattern_override_schema()) + "\n";
        out += "Notes:\n"
               "- `mode: polar` defaults to origin `(0, 0)` (top-left of parent/artboard); pass "
               "`x: 50%` and `y: 50%` to center a radial ring.\n"
               "- `overrides.<index>.x/y` replaces the prototype `x`/`y` **before** adding "
               "`$step_x`/`$step_y`.\n";
        out += "\nCentered `polar` example:\n```toon\n"
               "- id: petals\n"
               "  type: pattern\n"
               "  mode: polar\n"
               "  x: 50%\n"
               "  y: 50%\n"
               "  count: 8\n"
               "  radius: 60px\n"
               "  align_rotation: true\n"
               "  node:\n"
               "    type: ellipse\n"
               "    rx: 18px\n"
               "    ry: 8px\n"
               "    fill: #ff6699\n"
               "```\n";
        return out;
    }
    if (topic == "polymesh") {
        std::string out = format_object_schema_table(*node_schema("polymesh")) + "\n";
        out += format_object_schema_table(polymesh_vertex_row_schema()) + "\n";
        out += format_object_schema_table(polymesh_face_row_schema()) + "\n";
        out += "Example (note space-separated vertex IDs and inherited `style:` for seam sealing):\n";
        out += "```toon\n";
        out += "- id: gem\n";
        out += "  type: polymesh\n";
        out += "  style: @styles/seam_fix // e.g. stroke: { color: fill, width: 1.0px } (increase on dark bg)\n";
        out += "  vertices[4]{id,x,y}:\n";
        out += "    top,200px,40px\n";
        out += "    left,120px,160px\n";
        out += "    right,280px,160px\n";
        out += "    bot,200px,280px\n";
        out += "  faces[2]{vertices,fill}:\n";
        out += "    \"top left right\",#ff4488\n";
        out += "    \"left bot right\",#8822ff\n";
        out += "```\n";
        return out;
    }
    if (topic == "timeline") {
        std::string out = format_object_schema_table(timeline_schema()) + "\n";
        out += format_object_schema_table(track_schema()) + "\n";
        out += format_object_schema_table(keyframe_schema()) + "\n";
        out += "Note: Keyframe `value` expressions may reference `$base` for the property's "
               "statically evaluated (pre-timeline) value, including `pattern` loop expressions "
               "and `overrides` (e.g. `\"$base + 8deg\"`, `\"lighten($base, 0.2)\"`).\n";
        return out;
    }
    if (topic == "gradients") {
        std::string out = "## Gradient Schemas\n\n";
        out += format_object_schema_table(linear_gradient_schema()) + "\n";
        out += format_object_schema_table(radial_gradient_schema()) + "\n";
        out += format_object_schema_table(conic_gradient_schema()) + "\n";
        out += format_object_schema_table(gradient_stop_row_schema()) + "\n";
        out += format_object_schema_table(freeform_gradient_schema()) + "\n";
        out += format_object_schema_table(freeform_point_row_schema()) + "\n";
        out += format_object_schema_table(mesh_gradient_schema()) + "\n";
        out += format_object_schema_table(mesh_point_row_schema());
        return out;
    }
    if (topic == "linear" || topic == "radial" || topic == "conic") {
        const ObjectSchema* s = schema_by_topic(topic);
        return format_object_schema_table(*s) + "\n" +
               format_object_schema_table(gradient_stop_row_schema());
    }
    if (topic == "freeform") {
        return format_object_schema_table(freeform_gradient_schema()) + "\n" +
               format_object_schema_table(freeform_point_row_schema());
    }
    if (topic == "mesh") {
        return format_object_schema_table(mesh_gradient_schema()) + "\n" +
               format_object_schema_table(mesh_point_row_schema());
    }
    if (topic == "effects") {
        std::string out = "## Visual Effects Schemas\n\n";
        out += format_object_schema_table(drop_shadow_effect_schema()) + "\n";
        out += format_object_schema_table(inner_shadow_effect_schema()) + "\n";
        out += format_object_schema_table(outer_glow_effect_schema()) + "\n";
        out += format_object_schema_table(inner_glow_effect_schema()) + "\n";
        out += format_object_schema_table(blur_effect_schema()) + "\n";
        out += format_object_schema_table(grain_effect_schema());
        return out;
    }
    if (topic == "expr") {
        std::string out = "## Expression Functions & Constants\n\n";
        out += "- **Operators:** `+`, `-`, `*`, `/`, `%` (modulo on `Number`, `E303` on zero), "
               "`==`, `!=`, `<`, `<=`, `>`, `>=` (matching operand types, returns `Bool`)\n";
        out += "- **Literal-`0` Identity:** Exact numeric literal `0` acts as additive identity "
               "with `Length` (`0 - $rx` == `0px - $rx`) and `Angle` (`0 - $ang` == `0deg - $ang`).\n";
        out += "- **Constants & Context Vars:** `pi`, `$artboard.w`, `$artboard.h`, `$parent.w`, "
               "`$parent.h`, `$time` (seconds), `$progress` (0..1 timeline phase), `$base` (in "
               "`timeline.tracks` keyframes)\n";
        out += "- **Functions:** " + join_csv(all_expression_functions()) + "\n";
        out += "- **Conditionals & Cyclic Selection:** `if(cond, then_val, else_val)` and "
               "`choose(index, v0, v1, ...)` (wraps `floor(index)` modulo value count, handling "
               "negative indices cleanly).\n";
        out += "- **String interpolation:** Single-variable shorthand `\"${var}\"` omits `$`, "
               "whereas compound expressions require `$` on every variable (e.g. "
               "`\"${$w * 2}\"`). In SVG path strings (`path.d`, `pattern.path`, `text.path`), "
               "`Length` values serialize without the `px` suffix.\n";
        return out;
    }
    if (const ObjectSchema* s = schema_by_topic(topic)) {
        return format_object_schema_table(*s);
    }
    return std::nullopt;
}

std::string suggest_schema_topic(std::string_view unknown_topic) {
    const auto topics = all_schema_topics();
    // Exact singular match for common plural queries (e.g., 'fonts' -> 'font', 'palettes' -> 'palette').
    if (unknown_topic.size() > 1 && unknown_topic.back() == 's') {
        const std::string_view singular = unknown_topic.substr(0, unknown_topic.size() - 1);
        for (std::string_view t : topics) {
            if (t == singular) return std::string(t);
        }
    }
    std::string_view best;
    size_t best_dist = 3;
    for (std::string_view t : topics) {
        const size_t d = levenshtein_distance(unknown_topic, t);
        if (d < best_dist) {
            best_dist = d;
            best = t;
        }
    }
    return std::string(best);
}

std::string format_animatable_markdown_reference() {
    std::string out;
    out += "| Category | Target Properties (Timeline Tracks) | Interpolation |\n";
    out += "| --- | --- | --- |\n";
    out += "| Transform & Opacity | `x`, `y`, `rotate`, `scale`, `scale_x`, `scale_y`, `opacity` | Linear in resolved `px` / degrees / scalar after easing |\n";
    out += "| Geometry | `width`, `height`, `r`, `rx`, `ry` | Linear in resolved `px` after easing |\n";
    out += "| Stroke | `stroke.color`, `stroke.width`, `stroke.dash_offset`, `stroke.trim_start`, `stroke.trim_end` | RGBA color / resolved `px` or `%` after easing |\n";
    out += "| Text | `start_offset`, `baseline_offset`, `line_height`, `letter_spacing` | Resolved `px` / scalar after easing |\n";
    out += "| Solid & Gradient Paint | `fill`, `fill.angle`, `fill.from.x/y`, `fill.to.x/y`, `fill.center.x/y`, `fill.r`, `fill.rx`, `fill.ry`, `fill.focal.x/y`, `fill.fr`, `fill.stops[i].color/offset`, `fill.points[i].color/x/y/weight`, `stroke.color.<angle/from/to/center/r/rx/ry/focal/fr/stops[i].*>` | RGBA color / resolved `px` / degrees / scalar |\n";
    out += "| Image Fill | `fill.offset_x`, `fill.offset_y` (track sub-targets for static `offset: [dx, dy]`), `fill.scale`, `fill.rotate` | Resolved `px` / scalar / degrees |\n";
    out += "| Procedural Fills (`halftone`, `hatch`) | `fill.angle`, `fill.spacing`, `fill.radius`, `fill.radius_from`, `fill.radius_to`, `fill.fade_angle`, `fill.line_width`, `fill.cross_angle`, `fill.color`, `fill.background` | Resolved `px` / `%` (of `spacing`) / degrees / RGBA |\n";
    out += "| Effects | `effects[i].blur`, `effects[i].sigma`, `effects[i].opacity`, `effects[i].color`, `effects[i].offset_x`, `effects[i].offset_y` (track sub-targets for static `offset: [dx, dy]`), `effects[i].distance`, `effects[i].angle`, `effects[i].amount`, `effects[i].scale`, `effects[i].seed` | Resolved `px` / scalar / RGBA / degrees / int |\n";
    out += "| Patterns (`pattern`) | `radius`, `start_angle`, `sweep`, `start_offset`, `end_offset`, `step_x`, `step_y` (track sub-targets for static `step: [dx, dy]`), and qualified instance tracks `<pattern_id>.<index>.<prop>` | Resolved `px` / degrees / per-instance property |\n";
    out += "| PolyMesh (`polymesh`) | `vertices.<vid>.x`, `vertices.<vid>.y` | Watertight shared vertex `px` coordinates |\n";
    out += "| Path Points (`path`) | `points.<pid>.x`, `points.<pid>.y`, `points.<pid>.in_x`, `points.<pid>.in_y`, `points.<pid>.out_x`, `points.<pid>.out_y` | Control point & relative handle `px` coordinates |\n";
    out += "| Deformers (`deform`) | `deform[i].amplitude`, `deform[i].power`, `deform[i].frequency`, `deform[i].phase`, `deform[i].angle`, `deform[i].amount`, `deform[i].center`, `deform[i].detail`, `deform[i].points.<pid>.x/y`, `deform[i].pins.<pid>.x/y/rotate` | Resolved `px` / degrees / scalar after easing |\n";
    return out;
}

std::string format_schema_markdown_reference() {
    std::string out;
    out += "- **Entity `kind`s:** " + join_csv(all_entity_kinds()) + "\n";
    out += "- **Node `type`s:** " + join_csv(all_node_types()) + "\n";
    out += "- **Gradient types:** " + join_csv(all_gradient_types()) + "\n";
    out += "- **Procedural fill types:** " + join_csv(all_procedural_fill_types()) + "\n";
    out += "- **Effect types:** " + join_csv(all_effect_types()) + "\n";
    out += "- **Deformer types:** " + join_csv(all_deform_types()) + "\n";
    out += "- **Mask methods:** " + join_csv(all_mask_methods()) + "\n";
    out += "- **Blend modes:** " + join_csv(all_blend_modes()) + "\n";
    out += "- **Expression functions:** " + join_csv(all_expression_functions()) + "\n\n";

    out += "| Node Type | Fields |\n";
    out += "| --- | --- |\n";
    for (std::string_view ntype : all_node_types()) {
        const ObjectSchema* s = node_schema(ntype);
        if (!s) continue;
        std::vector<std::string_view> names;
        names.reserve(s->fields.size());
        for (const auto& f : s->fields) names.push_back(f.name);
        out += "| `" + std::string(ntype) + "` | " + join_csv(names) + " |\n";
    }
    return out;
}

} // namespace codlustrator::ir
