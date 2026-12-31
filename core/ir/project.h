#pragma once

#include "ir/graphic.h"
#include "ir/resources.h"

#include <filesystem>
#include <string_view>
#include <vector>

namespace codelustrator::ir {

struct ProjectIR {
    std::filesystem::path root_dir;
    ManifestIR manifest;

    std::vector<PaletteIR> palettes;
    std::vector<StyleIR> styles;
    std::vector<FontDeclIR> fonts;
    std::vector<GraphicIR> graphics;

    const PaletteIR* find_palette(std::string_view id) const noexcept {
        for (const auto& p : palettes) {
            if (p.id == id) {
                return &p;
            }
        }
        return nullptr;
    }

    const StyleIR* find_style(std::string_view id) const noexcept {
        for (const auto& s : styles) {
            if (s.id == id) {
                return &s;
            }
        }
        return nullptr;
    }

    const FontDeclIR* find_font(std::string_view id) const noexcept {
        for (const auto& f : fonts) {
            if (f.id == id) {
                return &f;
            }
        }
        return nullptr;
    }

    const GraphicIR* find_graphic(std::string_view canonical_id) const noexcept {
        for (const auto& g : graphics) {
            if (g.canonical_id == canonical_id) {
                return &g;
            }
        }
        return nullptr;
    }
};

} // namespace codelustrator::ir
