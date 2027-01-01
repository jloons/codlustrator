#pragma once

#include "common/source_span.h"
#include "ir/effects.h"
#include "ir/paint.h"
#include "ir/prop.h"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace codlustrator::ir {

struct PathsIR {
    std::string art = "art";
    std::string palettes = "palettes";
    std::string styles = "styles";
    std::string brushes = "brushes";
    std::string fonts = "fonts";
    std::string assets = "assets";
    std::string renders = "renders";
};

struct DefaultsIR {
    double dpi = 96.0;
    std::string palette;
};

struct NamedEntry {
    std::string key;
    std::string value;
    SourceSpan span;
};

struct ManifestIR {
    std::string name;
    std::string version;
    PathsIR paths;
    DefaultsIR defaults;
    std::vector<NamedEntry> deps;
    std::vector<NamedEntry> entries;
    SourceSpan span;
};

struct PaletteColorIR {
    std::string id;
    ColorProp value;
    SourceSpan span;
};

struct PaletteIR {
    std::string id;
    std::vector<PaletteColorIR> colors;
    SourceSpan span;
};

enum class TextAlign {
    Left,
    Center,
    Right,
};

enum class TextWrapMode {
    None,
    Word,
    Character,
    Smart,
    Ellipsis,
};

enum class TextPathSide {
    Left,
    Right,
};

enum class TextPathOverflow {
    Auto,
    Clip,
    Wrap,
    Extend,
};

enum class TextBaseline {
    Alphabetic,
    Middle,
    Top,
    Bottom,
};

enum class TextBoxMode {
    Cap,
    Ascent,
    Tight,
};

enum class FillRule {
    NonZero,
    EvenOdd,
};

enum class StrokeOrder {
    Over,
    Under,
};

enum class StrokeAlign {
    Center,
    Inside,
    Outside,
    Left,
    Right,
};

enum class BrushMedium {
    Ink,
    Pen,
    Marker,
    Pencil,
    Charcoal,
    Paint,
    Pastel,
    Geometric,
};

enum class BrushType {
    WidthProfile,
    Calligraphic,
    ArtBrush,
};

enum class BrushInterpolation {
    Smooth,
    Linear,
};

enum class ArtBrushBodyMode {
    Stretch,
    Repeat,
};

struct WidthProfileSampleIR {
    double t = 0.0;
    std::optional<double> width;
    std::optional<double> left;
    std::optional<double> right;
    SourceSpan span;
};

struct BrushVariantIR {
    std::vector<WidthProfileSampleIR> profile;
    BrushInterpolation interpolation = BrushInterpolation::Smooth;
    double nib_angle_deg = 45.0;
    double roundness = 0.25;
    std::string silhouette_d;
    ArtBrushBodyMode body_mode = ArtBrushBodyMode::Stretch;
    double cap_start = 0.15;
    double cap_end = 0.15;
    double grain_scale = 1.0;
    SourceSpan span;
};

struct BrushIR {
    std::string id;
    BrushType type = BrushType::WidthProfile;
    BrushMedium medium = BrushMedium::Ink;
    std::vector<std::string> tags;
    std::vector<std::string> custom_tags;
    std::optional<std::pair<double, double>> recommended_width;
    std::string description;
    std::vector<BrushVariantIR> variants;
    SourceSpan span;
};

struct BrushGroupIR {
    std::string id;
    std::optional<BrushMedium> medium;
    std::vector<std::string> tags;
    std::vector<std::string> custom_tags;
    std::optional<std::pair<double, double>> recommended_width;
    std::string description;
    std::vector<std::string> brushes;
    SourceSpan span;
};

struct StrokeIR {
    std::optional<PaintIR> color;
    bool color_from_fill = false;
    std::optional<LengthProp> width;
    std::string cap;
    std::string join;
    std::vector<LengthProp> dash;
    std::optional<LengthProp> dash_offset;
    std::optional<NumberProp> miter_limit;
    std::optional<StrokeOrder> order;
    std::optional<StrokeAlign> align;
    std::optional<LengthProp> trim_start;
    std::optional<LengthProp> trim_end;
    std::optional<StringProp> brush;
    std::optional<NumberProp> brush_seed;
    std::optional<NumberProp> brush_variant;
    std::optional<NumberProp> brush_index;
    SourceSpan span;
};

struct StyleIR {
    std::string id;
    std::optional<PaintIR> fill;
    std::optional<StrokeIR> stroke;
    std::optional<NumberProp> opacity;
    std::optional<std::string> font;
    std::optional<LengthProp> font_size;
    std::optional<TextAlign> text_align;
    std::optional<TextWrapMode> wrap;
    std::optional<NumberProp> line_height;
    std::optional<NumberProp> letter_spacing;
    std::optional<NumberProp> italic;
    std::optional<TextBaseline> text_baseline;
    std::optional<LengthProp> baseline_offset;
    std::optional<TextBoxMode> text_box;
    std::optional<FillRule> fill_rule;
    std::vector<EffectIR> effects;
    std::optional<BlendMode> blend;
    SourceSpan span;
};

enum class FontSource {
    File,
    System,
};

struct FontDeclIR {
    std::string id;
    FontSource source = FontSource::File;
    std::string path;   // Used when source == File
    std::string family; // Used when source == System
    uint32_t weight = 400;
    bool italic = false;
    SourceSpan span;
};

} // namespace codlustrator::ir
