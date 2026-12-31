#pragma once

#include "common/result.h"

#include <string>
#include <string_view>

namespace codelustrator::pkg {

struct GitDepSpec {
    std::string url;             // Normalized Git URL (https://..., ssh://..., git@..., file://...)
    std::string ref;             // Tag name or commit SHA
    std::string cache_host;      // Sanitized host segment for local cache path
    std::string cache_repo_path; // Sanitized repo path segment for local cache path
};

bool is_git_dep(std::string_view dep_spec) noexcept;
bool is_full_commit_sha(std::string_view ref) noexcept;

Result<GitDepSpec> parse_git_dep(std::string_view dep_spec, const SourceSpan& span);

} // namespace codelustrator::pkg
