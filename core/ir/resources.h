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

struct StrokeIR {
    std::optional<PaintIR> color;
    bool color_from_fill = false;
    std::optional<LengthProp> width;
    std::string cap;
    std::string join;
    std::vector<LengthProp> dash;
    std::optional<LengthProp> dash_offset;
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
