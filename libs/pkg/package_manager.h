#pragma once

#include "common/result.h"
#include "pkg/fetcher.h"
#include "pkg/lockfile.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace codelustrator::pkg {

struct PackageOptions {
    bool offline = false;
    std::optional<std::filesystem::path> cache_dir;
    const IPackageFetcher* fetcher = nullptr; // Defaults to GitCliFetcher if nullptr
};

std::filesystem::path default_cache_dir();

// Resolves either a local dependency or a 'git:' dependency to a directory on disk.
// Uses `lockfile` and local cache first (offline-safe); fetches via `opts.fetcher` only if
// uncached and `!opts.offline`.
Result<std::filesystem::path> resolve_dependency_dir(const std::filesystem::path& owner_root,
                                                     std::string_view alias,
                                                     std::string_view dep_spec,
                                                     const Lockfile& lockfile,
                                                     const PackageOptions& opts,
                                                     const SourceSpan& span);

// Syncs all direct and transitive 'git:' dependencies from project.toon + codelustrator.lock
// into the local cache and writes codelustrator.lock atomically.
Result<Lockfile> sync_dependencies(const std::filesystem::path& project_root,
                                   const PackageOptions& opts = {});

// Re-resolves tag(s) for `alias_filter` (or all remote deps if empty) to latest commit SHAs,
// fetches updated snapshots into the cache, and rewrites codelustrator.lock atomically.
Result<Lockfile> update_dependencies(const std::filesystem::path& project_root,
                                     std::string_view alias_filter = "",
                                     const PackageOptions& opts = {});

} // namespace codelustrator::pkg
