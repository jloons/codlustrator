#include "pkg/package_manager.h"

#include "pkg/git_spec.h"
#include "pkg/import_resolver.h"
#include "toon/parser.h"

#include <cstdlib>
#include <unordered_map>
#include <unordered_set>

namespace codelustrator::pkg {

namespace fs = std::filesystem;

namespace {

fs::path effective_cache_dir(const PackageOptions& opts) {
    if (opts.cache_dir.has_value() && !opts.cache_dir->empty()) {
        return *opts.cache_dir;
    }
    return default_cache_dir();
}

fs::path snapshot_cache_path(const fs::path& cache_root, const GitDepSpec& spec,
                             std::string_view commit) {
    return cache_root / spec.cache_host / spec.cache_repo_path / std::string(commit);
}

struct SyncState {
    const IPackageFetcher* fetcher = nullptr;
    fs::path cache_root;
    Lockfile existing_lock;
    Lockfile new_lock;
    std::unordered_map<std::string, std::string> url_to_commit; // diamond conflict check
    std::unordered_set<std::string> visited_dirs;
    bool force_update = false;
    std::string alias_filter;
    Diagnostics diags;
};

void sync_project_recursive(const fs::path& project_dir, SyncState& st) {
    std::error_code ec;
    const std::string canonical_dir = fs::weakly_canonical(project_dir, ec).string();
    if (st.visited_dirs.count(canonical_dir) > 0) {
        return;
    }
    st.visited_dirs.insert(canonical_dir);

    const fs::path manifest_path = project_dir / "project.toon";
    if (!fs::exists(manifest_path, ec)) {
        st.diags.add_error("E324", "missing project.toon in '" + project_dir.string() + "'",
                           SourceSpan{manifest_path.string(), 0, 0, 0});
        return;
    }

    auto parsed = toon::parse_file(manifest_path);
    st.diags.append(parsed.take_diagnostics());
    if (!parsed.has_value()) {
        return;
    }

    const auto* deps = parsed.value().get("deps");
    if (!deps || !deps->is_object()) {
        return;
    }

    for (const auto& field : deps->as_object()) {
        const std::string& alias = field.key;
        const std::string dep_spec = field.value.as_string();

        if (!is_git_dep(dep_spec)) {
            auto local = resolve_local_dep_dir(project_dir, dep_spec, field.key_span);
            if (!local.ok()) {
                st.diags.append(local.take_diagnostics());
                continue;
            }
            sync_project_recursive(local.value(), st);
            continue;
        }

        auto git_res = parse_git_dep(dep_spec, field.value.span);
        if (!git_res.ok()) {
            st.diags.append(git_res.take_diagnostics());
            continue;
        }
        const GitDepSpec& gspec = git_res.value();

        const bool should_refresh =
            st.force_update && (st.alias_filter.empty() || st.alias_filter == alias);

        std::string commit;
        if (!should_refresh) {
            if (const auto* locked = st.existing_lock.find_by_alias(alias);
                locked && locked->url == gspec.url && locked->ref == gspec.ref) {
                commit = locked->commit;
            } else if (const auto* locked_ur =
                           st.existing_lock.find_by_url_ref(gspec.url, gspec.ref)) {
                commit = locked_ur->commit;
            }
        }

        if (commit.empty()) {
            auto resolved = st.fetcher->resolve_ref(gspec.url, gspec.ref, field.value.span);
            if (!resolved.ok()) {
                st.diags.append(resolved.take_diagnostics());
                continue;
            }
            commit = resolved.value();
        }

        // Diamond conflict check: same repository URL pinned to two different commits.
        if (auto it = st.url_to_commit.find(gspec.url);
            it != st.url_to_commit.end() && it->second != commit) {
            st.diags.add_error("E325",
                               "diamond dependency conflict for '" + gspec.url + "': commits '" +
                                   it->second.substr(0, 12) + "' vs '" + commit.substr(0, 12) + "'",
                               field.value.span);
            continue;
        }
        st.url_to_commit[gspec.url] = commit;

        const fs::path dest = snapshot_cache_path(st.cache_root, gspec, commit);
        auto fetched = st.fetcher->fetch_commit(gspec.url, gspec.ref, commit, dest, field.value.span);
        if (!fetched.ok()) {
            st.diags.append(fetched.take_diagnostics());
            continue;
        }

        // Record in new lockfile (deduplicated by alias+url).
        bool already_recorded = false;
        for (const auto& p : st.new_lock.packages) {
            if (p.alias == alias && p.url == gspec.url) {
                already_recorded = true;
                break;
            }
        }
        if (!already_recorded) {
            st.new_lock.packages.push_back(LockedPackage{alias, gspec.url, gspec.ref, commit});
        }

        // Recurse into transitive dependencies of the fetched package!
        sync_project_recursive(dest, st);
    }
}

} // namespace

fs::path default_cache_dir() {
    if (const char* override_env = std::getenv("CODELUSTRATOR_CACHE_DIR");
        override_env && *override_env != '\0') {
        return fs::path(override_env);
    }
#if defined(_WIN32)
    if (const char* local = std::getenv("LOCALAPPDATA"); local && *local != '\0') {
        return fs::path(local) / "codelustrator" / "Cache" / "pkgs";
    }
    return fs::temp_directory_path() / "codelustrator_pkgs";
#elif defined(__APPLE__)
    if (const char* home = std::getenv("HOME"); home && *home != '\0') {
        return fs::path(home) / "Library" / "Caches" / "codelustrator" / "pkgs";
    }
    return fs::temp_directory_path() / "codelustrator_pkgs";
#else
    if (const char* xdg = std::getenv("XDG_CACHE_HOME"); xdg && *xdg != '\0') {
        return fs::path(xdg) / "codelustrator" / "pkgs";
    }
    if (const char* home = std::getenv("HOME"); home && *home != '\0') {
        return fs::path(home) / ".cache" / "codelustrator" / "pkgs";
    }
    return fs::temp_directory_path() / "codelustrator_pkgs";
#endif
}

Result<fs::path> resolve_dependency_dir(const fs::path& owner_root, std::string_view alias,
                                        std::string_view dep_spec, const Lockfile& lockfile,
                                        const PackageOptions& opts, const SourceSpan& span) {
    if (!is_git_dep(dep_spec)) {
        return resolve_local_dep_dir(owner_root, dep_spec, span);
    }

    auto git_res = parse_git_dep(dep_spec, span);
    if (!git_res.ok()) {
        return Result<fs::path>::err(git_res.take_diagnostics());
    }
    const GitDepSpec& gspec = git_res.value();
    const fs::path cache_root = effective_cache_dir(opts);

    // 1. Check lockfile for pinned commit matching (alias, url, ref) or (url, ref).
    std::string pinned_commit;
    if (const auto* locked = lockfile.find_by_alias(alias);
        locked && locked->url == gspec.url && locked->ref == gspec.ref) {
        pinned_commit = locked->commit;
    } else if (const auto* locked_ur = lockfile.find_by_url_ref(gspec.url, gspec.ref)) {
        pinned_commit = locked_ur->commit;
    } else if (is_full_commit_sha(gspec.ref)) {
        pinned_commit = gspec.ref;
    }

    std::error_code ec;
    if (!pinned_commit.empty()) {
        const fs::path cached = snapshot_cache_path(cache_root, gspec, pinned_commit);
        if (fs::exists(cached / "project.toon", ec)) {
            return Result<fs::path>::ok(cached);
        }
    }

    if (opts.offline) {
        return Result<fs::path>::err(
            "E324",
            "remote dependency '" + std::string(alias) +
                "' is not in local cache under --offline mode (run 'codelustrator deps sync')",
            span);
    }

    GitCliFetcher default_fetcher;
    const IPackageFetcher* fetcher = opts.fetcher ? opts.fetcher : &default_fetcher;

    if (pinned_commit.empty()) {
        auto resolved = fetcher->resolve_ref(gspec.url, gspec.ref, span);
        if (!resolved.ok()) {
            return Result<fs::path>::err(resolved.take_diagnostics());
        }
        pinned_commit = resolved.value();
    }

    const fs::path cached = snapshot_cache_path(cache_root, gspec, pinned_commit);
    auto fetched = fetcher->fetch_commit(gspec.url, gspec.ref, pinned_commit, cached, span);
    if (!fetched.ok()) {
        return Result<fs::path>::err(fetched.take_diagnostics());
    }
    return Result<fs::path>::ok(cached);
}

Result<Lockfile> sync_dependencies(const fs::path& project_root, const PackageOptions& opts) {
    if (opts.offline) {
        return Result<Lockfile>::err("E324", "cannot run 'deps sync' in --offline mode", {});
    }

    const fs::path lock_path = project_root / "codelustrator.lock";
    auto existing = load_lockfile(lock_path);
    if (!existing.ok()) {
        return Result<Lockfile>::err(existing.take_diagnostics());
    }

    GitCliFetcher default_fetcher;
    SyncState st;
    st.fetcher = opts.fetcher ? opts.fetcher : &default_fetcher;
    st.cache_root = effective_cache_dir(opts);
    st.existing_lock = existing.take_value();
    st.force_update = false;

    sync_project_recursive(project_root, st);
    if (st.diags.has_errors()) {
        return Result<Lockfile>::err(std::move(st.diags));
    }

    auto saved = save_lockfile_atomic(lock_path, st.new_lock);
    if (!saved.ok()) {
        st.diags.append(saved.take_diagnostics());
        return Result<Lockfile>::err(std::move(st.diags));
    }
    return Result<Lockfile>::ok(std::move(st.new_lock), std::move(st.diags));
}

Result<Lockfile> update_dependencies(const fs::path& project_root, std::string_view alias_filter,
                                     const PackageOptions& opts) {
    if (opts.offline) {
        return Result<Lockfile>::err("E324", "cannot run 'deps update' in --offline mode", {});
    }

    const fs::path lock_path = project_root / "codelustrator.lock";
    auto existing = load_lockfile(lock_path);
    if (!existing.ok()) {
        return Result<Lockfile>::err(existing.take_diagnostics());
    }

    GitCliFetcher default_fetcher;
    SyncState st;
    st.fetcher = opts.fetcher ? opts.fetcher : &default_fetcher;
    st.cache_root = effective_cache_dir(opts);
    st.existing_lock = existing.take_value();
    st.force_update = true;
    st.alias_filter = std::string(alias_filter);

    sync_project_recursive(project_root, st);
    if (st.diags.has_errors()) {
        return Result<Lockfile>::err(std::move(st.diags));
    }

    auto saved = save_lockfile_atomic(lock_path, st.new_lock);
    if (!saved.ok()) {
        st.diags.append(saved.take_diagnostics());
        return Result<Lockfile>::err(std::move(st.diags));
    }
    return Result<Lockfile>::ok(std::move(st.new_lock), std::move(st.diags));
}

} // namespace codelustrator::pkg
