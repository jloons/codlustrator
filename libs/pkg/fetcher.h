#pragma once

#include "common/result.h"

#include <filesystem>
#include <string>
#include <string_view>

namespace codelustrator::pkg {

class IPackageFetcher {
public:
    virtual ~IPackageFetcher() = default;

    // Resolves a tag or ref on remote `url` to its full 40-char commit SHA.
    virtual Result<std::string> resolve_ref(std::string_view url, std::string_view ref,
                                            const SourceSpan& span) const = 0;

    // Fetches exact `commit` snapshot into `dest_dir` atomically (clean directory without .git).
    virtual Result<bool> fetch_commit(std::string_view url, std::string_view ref,
                                      std::string_view commit,
                                      const std::filesystem::path& dest_dir,
                                      const SourceSpan& span) const = 0;
};

// Default Git CLI fetcher using safe fork/execvp (no shell).
class GitCliFetcher final : public IPackageFetcher {
public:
    Result<std::string> resolve_ref(std::string_view url, std::string_view ref,
                                    const SourceSpan& span) const override;

    Result<bool> fetch_commit(std::string_view url, std::string_view ref, std::string_view commit,
                              const std::filesystem::path& dest_dir,
                              const SourceSpan& span) const override;
};

} // namespace codelustrator::pkg
