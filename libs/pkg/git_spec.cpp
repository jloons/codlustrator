#include "pkg/git_spec.h"

#include <cctype>

namespace codelustrator::pkg {

namespace {

bool has_unsafe_chars(std::string_view sv) noexcept {
    for (unsigned char c : sv) {
        if (c <= 0x20 || c == 0x7F) return true;
    }
    return false;
}

std::string sanitize_segment(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (unsigned char c : sv) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('_');
        }
    }
    if (out.empty() || out == "." || out == "..") {
        return "_";
    }
    return out;
}

std::string sanitize_repo_path(std::string_view raw) {
    if (raw.size() >= 4 && raw.substr(raw.size() - 4) == ".git") {
        raw.remove_suffix(4);
    }
    while (!raw.empty() && raw.front() == '/') {
        raw.remove_prefix(1);
    }
    while (!raw.empty() && raw.back() == '/') {
        raw.remove_suffix(1);
    }

    std::string out;
    size_t pos = 0;
    while (pos < raw.size()) {
        size_t slash = raw.find('/', pos);
        std::string_view seg =
            (slash == std::string_view::npos) ? raw.substr(pos) : raw.substr(pos, slash - pos);
        if (!seg.empty()) {
            if (!out.empty()) out.push_back('/');
            out += sanitize_segment(seg);
        }
        if (slash == std::string_view::npos) break;
        pos = slash + 1;
    }
    return out.empty() ? "repo" : out;
}

void extract_cache_key(std::string_view url, std::string& host_out, std::string& path_out) {
    if (url.starts_with("file://")) {
        host_out = "local";
        path_out = sanitize_repo_path(url.substr(7));
        return;
    }
    if (const size_t scheme = url.find("://"); scheme != std::string_view::npos) {
        std::string_view rest = url.substr(scheme + 3);
        const size_t slash = rest.find('/');
        if (slash == std::string_view::npos) {
            host_out = sanitize_segment(rest);
            path_out = "repo";
        } else {
            host_out = sanitize_segment(rest.substr(0, slash));
            path_out = sanitize_repo_path(rest.substr(slash + 1));
        }
        return;
    }
    // SCP-like SSH syntax: git@github.com:org/repo.git
    if (const size_t at = url.find('@'); at != std::string_view::npos) {
        const size_t colon = url.find(':', at + 1);
        if (colon != std::string_view::npos) {
            host_out = sanitize_segment(url.substr(at + 1, colon - at - 1));
            path_out = sanitize_repo_path(url.substr(colon + 1));
            return;
        }
    }
    host_out = "git";
    path_out = sanitize_repo_path(url);
}

} // namespace

bool is_git_dep(std::string_view dep_spec) noexcept {
    return dep_spec.starts_with("git:");
}

bool is_full_commit_sha(std::string_view ref) noexcept {
    if (ref.size() != 40) return false;
    for (unsigned char c : ref) {
        if (!std::isxdigit(c)) return false;
    }
    return true;
}

Result<GitDepSpec> parse_git_dep(std::string_view dep_spec, const SourceSpan& span) {
    if (!is_git_dep(dep_spec)) {
        return Result<GitDepSpec>::err("E323", "git dependency must start with 'git:'", span);
    }

    std::string_view body = dep_spec.substr(4);
    const size_t at = body.rfind('@');
    if (at == std::string_view::npos || at == 0 || at + 1 >= body.size()) {
        return Result<GitDepSpec>::err(
            "E323", "git dependency must specify '@<tag-or-commit>': '" + std::string(dep_spec) + "'",
            span);
    }

    std::string_view raw_url = body.substr(0, at);
    std::string_view raw_ref = body.substr(at + 1);

    if (raw_url.front() == '-' || has_unsafe_chars(raw_url)) {
        return Result<GitDepSpec>::err(
            "E323", "invalid git repository URL '" + std::string(raw_url) + "'", span);
    }
    if (raw_ref.front() == '-' || has_unsafe_chars(raw_ref) ||
        raw_ref.find("..") != std::string_view::npos) {
        return Result<GitDepSpec>::err(
            "E323", "invalid git tag/commit ref '" + std::string(raw_ref) + "'", span);
    }

    std::string normalized_url;
    if (raw_url.find("://") != std::string_view::npos || raw_url.starts_with("git@")) {
        normalized_url = std::string(raw_url);
    } else {
        // Go-style shorthand: github.com/acme/brand-tokens -> https://github.com/acme/brand-tokens.git
        if (raw_url.find('/') == std::string_view::npos) {
            return Result<GitDepSpec>::err(
                "E323", "malformed git shorthand URL '" + std::string(raw_url) + "'", span);
        }
        normalized_url = "https://" + std::string(raw_url);
        if (!normalized_url.ends_with(".git")) {
            normalized_url += ".git";
        }
    }

    GitDepSpec out;
    out.url = std::move(normalized_url);
    out.ref = std::string(raw_ref);
    extract_cache_key(out.url, out.cache_host, out.cache_repo_path);
    return Result<GitDepSpec>::ok(std::move(out));
}

} // namespace codelustrator::pkg
