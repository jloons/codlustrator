#pragma once

#include "common/source_span.h"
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

struct StrokeIR {
    std::optional<PaintIR> color;
    std::optional<LengthProp> width;
    std::string cap;
    std::string join;
    SourceSpan span;
};

struct StyleIR {
    std::string id;
    std::optional<PaintIR> fill;
    std::optional<StrokeIR> stroke;
    std::optional<NumberProp> opacity;
    std::optional<std::string> font;
    std::optional<LengthProp> font_size;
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
