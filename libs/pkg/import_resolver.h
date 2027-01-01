#pragma once

#include "common/result.h"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace codlustrator::pkg {

enum class RefKind {
    Palette,
    Style,
    Brush,
    Font,
    Graphic,
    Asset,
    ProjectDefaultPalette,
};

struct ParsedRef {
    std::string package_alias; // Empty means current project
    RefKind kind = RefKind::Graphic;
    std::string resource_id; // e.g. "neon-night", "components/badge", "typography.display"
    std::string member;      // Optional trailing member (e.g. "accent" in @palettes/neon-night.accent)
};

// Parses '@project.palette', '@palettes/...', '@styles/...', '@fonts/...', '@art/...',
// or '@<dep_alias>/<section>/...'.
Result<ParsedRef> parse_at_ref(std::string_view ref_text,
                               const std::vector<std::string>& known_dep_aliases,
                               const SourceSpan& span);

// Resolves a relative graphic reference ('./components/badge.toon', '../badge') against
// the current graphic's canonical_id (e.g. 'templates/event-flyer') while rejecting any
// path traversal that escapes the art root.
Result<std::string> resolve_relative_graphic(std::string_view current_canonical_id,
                                             std::string_view rel_ref, const SourceSpan& span);

// Resolves a local dependency path declared in project.toon relative to the owning project root.
Result<std::filesystem::path> resolve_local_dep_dir(const std::filesystem::path& owner_root,
                                                    std::string_view dep_spec,
                                                    const SourceSpan& span);

// Resolves `rel_path` relative to `base_dir` while guaranteeing the result remains inside
// `jail_root` (rejecting absolute paths or '..' escapes with E321).
Result<std::filesystem::path> resolve_contained_path(const std::filesystem::path& base_dir,
                                                     std::string_view rel_path,
                                                     const std::filesystem::path& jail_root,
                                                     const SourceSpan& span);

} // namespace codlustrator::pkg
