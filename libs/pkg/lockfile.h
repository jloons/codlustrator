#pragma once

#include "common/result.h"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace codelustrator::pkg {

struct LockedPackage {
    std::string alias;
    std::string url;
    std::string ref;
    std::string commit;
};

struct Lockfile {
    int lock_version = 1;
    std::vector<LockedPackage> packages;

    const LockedPackage* find_by_alias(std::string_view alias) const noexcept {
        for (const auto& p : packages) {
            if (p.alias == alias) return &p;
        }
        return nullptr;
    }

    const LockedPackage* find_by_url_ref(std::string_view url,
                                         std::string_view ref) const noexcept {
        for (const auto& p : packages) {
            if (p.url == url && p.ref == ref) return &p;
        }
        return nullptr;
    }
};

Result<Lockfile> load_lockfile(const std::filesystem::path& lock_path);
Result<bool> save_lockfile_atomic(const std::filesystem::path& lock_path, const Lockfile& lock);

} // namespace codelustrator::pkg
