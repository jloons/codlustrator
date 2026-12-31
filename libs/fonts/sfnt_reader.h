#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

namespace codelustrator::fonts {

struct FontMetadata {
    std::string family;
    std::string subfamily;
    uint32_t weight = 400;
    bool italic = false;
};

// Reads OpenType/SFNT (.ttf/.otf) name and OS/2 tables with strict bounds checking.
std::optional<FontMetadata> read_sfnt_metadata(const std::filesystem::path& path);

} // namespace codelustrator::fonts
