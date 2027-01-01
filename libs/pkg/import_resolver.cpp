#include "pkg/import_resolver.h"

#include <algorithm>

namespace codlustrator::pkg {

namespace fs = std::filesystem;

namespace {

bool has_alias(const std::vector<std::string>& aliases, std::string_view name) {
    return std::find(aliases.begin(), aliases.end(), name) != aliases.end();
}

std::string strip_toon_ext(std::string_view path) {
    constexpr std::string_view kExt = ".toon";
    if (path.size() >= kExt.size() &&
        path.substr(path.size() - kExt.size()) == kExt) {
        return std::string(path.substr(0, path.size() - kExt.size()));
    }
    return std::string(path);
}

bool parse_section_kind(std::string_view section, RefKind& out) noexcept {
    if (section == "palettes") {
        out = RefKind::Palette;
        return true;
    }
    if (section == "styles") {
        out = RefKind::Style;
        return true;
    }
    if (section == "brushes") {
        out = RefKind::Brush;
        return true;
    }
    if (section == "fonts") {
        out = RefKind::Font;
        return true;
    }
    if (section == "art" || section == "components" || section == "templates" ||
        section == "scenes") {
        out = RefKind::Graphic;
        return true;
    }
    if (section == "assets") {
        out = RefKind::Asset;
        return true;
    }
    return false;
}

} // namespace

Result<ParsedRef> parse_at_ref(std::string_view ref_text,
                               const std::vector<std::string>& known_dep_aliases,
                               const SourceSpan& span) {
    if (ref_text.empty() || ref_text[0] != '@') {
        return Result<ParsedRef>::err("E320", "reference must start with '@'", span);
    }

    std::string_view body = ref_text.substr(1);
    if (body == "project.palette") {
        return Result<ParsedRef>::ok(ParsedRef{"", RefKind::ProjectDefaultPalette, "", ""});
    }

    const size_t slash = body.find('/');
    if (slash == std::string_view::npos || slash == 0 || slash + 1 >= body.size()) {
        return Result<ParsedRef>::err(
            "E320", "malformed reference '" + std::string(ref_text) + "'", span);
    }

    const std::string_view head = body.substr(0, slash);
    std::string_view rest = body.substr(slash + 1);

    ParsedRef out;
    if (head == "std") {
        const size_t slash2 = rest.find('/');
        if (slash2 == std::string_view::npos || slash2 == 0 || slash2 + 1 >= rest.size()) {
            return Result<ParsedRef>::err(
                "E320", "malformed std reference '" + std::string(ref_text) + "'", span);
        }
        const std::string_view sec = rest.substr(0, slash2);
        if (sec != "brushes") {
            return Result<ParsedRef>::err(
                "E320",
                "unknown std namespace '@std/" + std::string(sec) + "' (expected '@std/brushes/<id>')",
                span);
        }
        out.package_alias = "std";
        out.kind = RefKind::Brush;
        rest = rest.substr(slash2 + 1);
    } else if (head == "palettes" || head == "styles" || head == "brushes" || head == "fonts" ||
               head == "art" || head == "assets") {
        parse_section_kind(head, out.kind);
    } else if (has_alias(known_dep_aliases, head)) {
        out.package_alias = std::string(head);
        const size_t slash2 = rest.find('/');
        if (slash2 == std::string_view::npos || slash2 == 0 || slash2 + 1 >= rest.size()) {
            return Result<ParsedRef>::err(
                "E320", "malformed package reference '" + std::string(ref_text) + "'", span);
        }
        const std::string_view sec = rest.substr(0, slash2);
        if (sec == "palettes" || sec == "styles" || sec == "brushes" || sec == "fonts" ||
            sec == "assets") {
            parse_section_kind(sec, out.kind);
            rest = rest.substr(slash2 + 1);
        } else if (sec == "art") {
            out.kind = RefKind::Graphic;
            rest = rest.substr(slash2 + 1);
        } else {
            // Shorthand: @dep/components/star-badge -> graphic 'components/star-badge'
            out.kind = RefKind::Graphic;
        }
    } else {
        return Result<ParsedRef>::err(
            "E320", "unknown namespace or dependency alias '@" + std::string(head) + "'", span);
    }

    if (out.kind == RefKind::Palette) {
        const size_t dot = rest.find('.');
        if (dot != std::string_view::npos) {
            out.resource_id = strip_toon_ext(rest.substr(0, dot));
            out.member = std::string(rest.substr(dot + 1));
        } else {
            out.resource_id = strip_toon_ext(rest);
        }
    } else if (out.kind == RefKind::Asset) {
        out.resource_id = std::string(rest);
    } else {
        out.resource_id = strip_toon_ext(rest);
    }

    if (out.resource_id.empty()) {
        return Result<ParsedRef>::err(
            "E320", "empty resource identifier in '" + std::string(ref_text) + "'", span);
    }
    return Result<ParsedRef>::ok(std::move(out));
}

Result<std::string> resolve_relative_graphic(std::string_view current_canonical_id,
                                             std::string_view rel_ref, const SourceSpan& span) {
    if (rel_ref.empty() || rel_ref[0] != '.') {
        return Result<std::string>::err(
            "E320", "expected relative path starting with './' or '../'", span);
    }

    // Build segment stack from current graphic's parent directory.
    std::vector<std::string> segments;
    if (const size_t last_slash = current_canonical_id.rfind('/');
        last_slash != std::string_view::npos) {
        std::string_view dir = current_canonical_id.substr(0, last_slash);
        size_t pos = 0;
        while (pos < dir.size()) {
            size_t next = dir.find('/', pos);
            std::string_view seg =
                (next == std::string_view::npos) ? dir.substr(pos) : dir.substr(pos, next - pos);
            if (!seg.empty()) segments.emplace_back(seg);
            if (next == std::string_view::npos) break;
            pos = next + 1;
        }
    }

    const std::string stripped = strip_toon_ext(rel_ref);
    size_t pos = 0;
    while (pos < stripped.size()) {
        size_t next = stripped.find('/', pos);
        std::string_view seg = (next == std::string_view::npos)
                                   ? std::string_view(stripped).substr(pos)
                                   : std::string_view(stripped).substr(pos, next - pos);
        if (seg.empty() || seg == ".") {
            // no-op
        } else if (seg == "..") {
            if (segments.empty()) {
                return Result<std::string>::err(
                    "E321",
                    "relative import '" + std::string(rel_ref) + "' escapes the art directory root",
                    span);
            }
            segments.pop_back();
        } else {
            segments.emplace_back(seg);
        }
        if (next == std::string_view::npos) break;
        pos = next + 1;
    }

    if (segments.empty()) {
        return Result<std::string>::err(
            "E320", "relative import '" + std::string(rel_ref) + "' resolves to empty path", span);
    }

    std::string out;
    for (size_t i = 0; i < segments.size(); ++i) {
        if (i > 0) out += '/';
        out += segments[i];
    }
    return Result<std::string>::ok(std::move(out));
}

Result<fs::path> resolve_local_dep_dir(const fs::path& owner_root, std::string_view dep_spec,
                                       const SourceSpan& span) {
    if (dep_spec.starts_with("git:")) {
        return Result<fs::path>::err(
            "E320", "remote git dependency '" + std::string(dep_spec) + "' requires Stage 07 sync",
            span);
    }
    fs::path p(dep_spec);
    if (p.is_relative()) {
        p = owner_root / p;
    }
    std::error_code ec;
    fs::path canonical = fs::weakly_canonical(p, ec);
    if (ec || !fs::exists(canonical, ec) || !fs::is_directory(canonical, ec)) {
        return Result<fs::path>::err(
            "E320", "local dependency directory not found: '" + p.string() + "'", span);
    }
    return Result<fs::path>::ok(std::move(canonical));
}

Result<fs::path> resolve_contained_path(const fs::path& base_dir, std::string_view rel_path,
                                        const fs::path& jail_root, const SourceSpan& span) {
    if (rel_path.empty()) {
        return Result<fs::path>::err("E315", "empty asset path", span);
    }
    fs::path rel(rel_path);
    if (rel.is_absolute()) {
        return Result<fs::path>::err(
            "E321", "asset path '" + std::string(rel_path) + "' cannot be absolute", span);
    }

    std::error_code ec;
    const fs::path canonical_jail = fs::weakly_canonical(jail_root, ec);
    if (ec) {
        return Result<fs::path>::err("E321", "failed to resolve project root directory", span);
    }
    const fs::path canonical_target = fs::weakly_canonical(base_dir / rel, ec);
    if (ec) {
        return Result<fs::path>::err(
            "E321", "failed to resolve asset path '" + std::string(rel_path) + "'", span);
    }

    auto j_it = canonical_jail.begin();
    auto t_it = canonical_target.begin();
    for (; j_it != canonical_jail.end(); ++j_it, ++t_it) {
        if (t_it == canonical_target.end() || *j_it != *t_it) {
            return Result<fs::path>::err(
                "E321", "asset path '" + std::string(rel_path) + "' escapes project root", span);
        }
    }
    return Result<fs::path>::ok(canonical_target);
}

} // namespace codlustrator::pkg
