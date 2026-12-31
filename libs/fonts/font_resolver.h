#pragma once

#include "common/result.h"
#include "fonts/sfnt_reader.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace codelustrator::fonts {

struct ResolvedFont {
    std::filesystem::path file_path;
    std::string family;
    uint32_t weight = 400;
    bool italic = false;
    bool is_system_font = false;
};

class FontResolver {
public:
    FontResolver();
    explicit FontResolver(std::vector<std::filesystem::path> custom_system_dirs);

    static std::vector<std::filesystem::path> default_system_font_dirs();

    Result<ResolvedFont> resolve_file_font(const std::filesystem::path& project_root,
                                           std::string_view rel_path, const SourceSpan& span) const;

    Result<ResolvedFont> resolve_system_font(std::string_view family, uint32_t weight, bool italic,
                                             const SourceSpan& span, bool strict = false) const;

private:
    struct IndexedFont {
        std::filesystem::path path;
        FontMetadata meta;
    };

    void ensure_indexed() const;

    std::vector<std::filesystem::path> system_dirs_;
    mutable bool indexed_ = false;
    mutable std::vector<IndexedFont> index_;
};

} // namespace codelustrator::fonts
