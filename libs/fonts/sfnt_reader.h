#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace codlustrator::fonts {

struct FontMetadata {
    std::string family;
    std::string subfamily;
    uint32_t weight = 400;
    bool italic = false;
};

struct SfntVerticalMetrics {
    uint16_t units_per_em = 0;
    int16_t hhea_ascent = 0;
    int16_t hhea_descent = 0;
    int16_t hhea_linegap = 0;
    double cap_height = 0.0; // OS/2.sCapHeight (v>=2, >0), else hhea_ascent * 0.72
    bool has_os2_cap_height = false;
};

struct SfntCmap {
    // Sorted, coalesced inclusive codepoint ranges mapped to non-zero glyph IDs.
    std::vector<std::pair<uint32_t, uint32_t>> ranges;

    bool has_codepoint(uint32_t cp) const noexcept;
};

// Reads OpenType/SFNT (.ttf/.otf) name and OS/2 tables with strict bounds checking.
std::optional<FontMetadata> read_sfnt_metadata(const std::filesystem::path& path);

// Reads head.unitsPerEm, hhea metrics, and OS/2.sCapHeight (with 0.72 * hhea.ascent fallback).
std::optional<SfntVerticalMetrics> read_sfnt_vertical_metrics(const std::filesystem::path& path);
std::optional<SfntVerticalMetrics>
read_sfnt_vertical_metrics_from_bytes(std::span<const uint8_t> data);

// Reads OpenType/SFNT cmap table (prefers Format 12 full Unicode, falls back to Format 4 BMP).
std::optional<SfntCmap> read_sfnt_cmap(const std::filesystem::path& path);
std::optional<SfntCmap> read_sfnt_cmap_from_bytes(std::span<const uint8_t> data);

} // namespace codlustrator::fonts
