#include "fonts/font_resolver.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <limits>

namespace codelustrator::fonts {

namespace fs = std::filesystem;

namespace {

std::string to_lower(std::string_view sv) {
    std::string out(sv.size(), '\0');
    std::transform(sv.begin(), sv.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

bool is_font_extension(const fs::path& p) {
    const std::string ext = to_lower(p.extension().string());
    return ext == ".ttf" || ext == ".otf";
}

} // namespace

std::vector<fs::path> FontResolver::default_system_font_dirs() {
    std::vector<fs::path> dirs;
#if defined(_WIN32)
    dirs.emplace_back("C:\\Windows\\Fonts");
    if (const char* local = std::getenv("LOCALAPPDATA")) {
        dirs.push_back(fs::path(local) / "Microsoft" / "Windows" / "Fonts");
    }
#elif defined(__APPLE__)
    dirs.emplace_back("/System/Library/Fonts");
    dirs.emplace_back("/Library/Fonts");
    if (const char* home = std::getenv("HOME")) {
        dirs.push_back(fs::path(home) / "Library" / "Fonts");
    }
#else
    dirs.emplace_back("/usr/share/fonts");
    dirs.emplace_back("/usr/local/share/fonts");
    if (const char* xdg = std::getenv("XDG_DATA_HOME"); xdg && *xdg != '\0') {
        dirs.push_back(fs::path(xdg) / "fonts");
    } else if (const char* home = std::getenv("HOME")) {
        dirs.push_back(fs::path(home) / ".local" / "share" / "fonts");
    }
    if (const char* home = std::getenv("HOME")) {
        dirs.push_back(fs::path(home) / ".fonts");
    }
#endif
    return dirs;
}

FontResolver::FontResolver() : system_dirs_(default_system_font_dirs()) {}

FontResolver::FontResolver(std::vector<fs::path> custom_system_dirs)
    : system_dirs_(std::move(custom_system_dirs)) {}

void FontResolver::ensure_indexed() const {
    if (indexed_) return;
    indexed_ = true;

    std::error_code ec;
    for (const auto& dir : system_dirs_) {
        if (!fs::exists(dir, ec) || !fs::is_directory(dir, ec)) {
            continue;
        }
        std::vector<fs::path> candidates;
        for (const auto& entry :
             fs::recursive_directory_iterator(dir, fs::directory_options::skip_permission_denied,
                                              ec)) {
            if (!ec && entry.is_regular_file() && is_font_extension(entry.path())) {
                candidates.push_back(entry.path());
            }
        }
        std::sort(candidates.begin(), candidates.end());
        for (const auto& p : candidates) {
            if (auto meta = read_sfnt_metadata(p)) {
                index_.push_back(IndexedFont{p, std::move(*meta)});
            }
        }
    }
}

Result<ResolvedFont> FontResolver::resolve_file_font(const fs::path& project_root,
                                                     std::string_view rel_path,
                                                     const SourceSpan& span) const {
    const fs::path full = project_root / fs::path(rel_path);
    std::error_code ec;
    if (!fs::exists(full, ec) || !fs::is_regular_file(full, ec)) {
        return Result<ResolvedFont>::err(
            "E310", "bundled font file not found: '" + full.string() + "'", span);
    }

    ResolvedFont out;
    out.file_path = full;
    out.is_system_font = false;
    if (auto meta = read_sfnt_metadata(full)) {
        out.family = meta->family;
        out.weight = meta->weight;
        out.italic = meta->italic;
    } else {
        out.family = full.stem().string();
    }
    return Result<ResolvedFont>::ok(std::move(out));
}

Result<ResolvedFont> FontResolver::resolve_system_font(std::string_view family, uint32_t weight,
                                                       bool italic, const SourceSpan& span,
                                                       bool strict) const {
    ensure_indexed();

    const std::string target_fam = to_lower(family);
    const IndexedFont* best = nullptr;
    int best_score = std::numeric_limits<int>::max();

    for (const auto& item : index_) {
        if (to_lower(item.meta.family) != target_fam) {
            continue;
        }
        const int weight_diff =
            std::abs(static_cast<int>(item.meta.weight) - static_cast<int>(weight));
        const int italic_penalty = (item.meta.italic == italic) ? 0 : 1000;
        const int score = weight_diff + italic_penalty;
        if (score < best_score) {
            best_score = score;
            best = &item;
        }
    }

    if (!best) {
        return Result<ResolvedFont>::err(
            "E311", "system font family '" + std::string(family) + "' not found on this machine",
            span);
    }

    Diagnostics diags;
    const std::string msg =
        "system font '" + std::string(family) + "' is not bundled with the project";
    if (strict) {
        diags.add_error("E312", msg + " (--strict mode)", span);
        return Result<ResolvedFont>::err(std::move(diags));
    }
    diags.add_warning("W310", msg, span);

    ResolvedFont out;
    out.file_path = best->path;
    out.family = best->meta.family;
    out.weight = best->meta.weight;
    out.italic = best->meta.italic;
    out.is_system_font = true;
    return Result<ResolvedFont>::ok(std::move(out), std::move(diags));
}

} // namespace codelustrator::fonts
