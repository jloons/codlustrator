#include "pkg/fetcher.h"

#include "pkg/git_spec.h"

#include <atomic>
#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#if !defined(_WIN32)
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace codelustrator::pkg {

namespace fs = std::filesystem;

namespace {

struct ExecResult {
    int exit_code = -1;
    std::string stdout_text;
    std::string stderr_text;
};

ExecResult run_git(const std::vector<std::string>& args) {
    ExecResult res;
#if defined(_WIN32)
    (void)args;
    res.stderr_text = "GitCliFetcher subprocess execution is not yet implemented on Windows";
    return res;
#else
    int out_pipe[2] = {-1, -1};
    int err_pipe[2] = {-1, -1};
    if (pipe(out_pipe) != 0) {
        res.stderr_text = "failed to create stdout pipe";
        return res;
    }
    if (pipe(err_pipe) != 0) {
        close(out_pipe[0]);
        close(out_pipe[1]);
        res.stderr_text = "failed to create stderr pipe";
        return res;
    }

    const pid_t pid = fork();
    if (pid < 0) {
        close(out_pipe[0]);
        close(out_pipe[1]);
        close(err_pipe[0]);
        close(err_pipe[1]);
        res.stderr_text = "fork() failed";
        return res;
    }

    if (pid == 0) {
        // Child process: redirect stdout/stderr, disable interactive git prompts, execvp("git").
        dup2(out_pipe[1], STDOUT_FILENO);
        dup2(err_pipe[1], STDERR_FILENO);
        close(out_pipe[0]);
        close(out_pipe[1]);
        close(err_pipe[0]);
        close(err_pipe[1]);

        setenv("GIT_TERMINAL_PROMPT", "0", 1);

        std::vector<char*> argv;
        argv.reserve(args.size() + 2);
        std::string prog = "git";
        argv.push_back(prog.data());
        std::vector<std::string> mutable_args = args;
        for (auto& a : mutable_args) {
            argv.push_back(a.data());
        }
        argv.push_back(nullptr);

        execvp("git", argv.data());
        _exit(127);
    }

    close(out_pipe[1]);
    close(err_pipe[1]);

    auto drain_fd = [](int fd, std::string& dst) {
        char buf[1024];
        while (true) {
            const ssize_t n = read(fd, buf, sizeof(buf));
            if (n > 0) {
                dst.append(buf, static_cast<size_t>(n));
            } else if (n < 0 && errno == EINTR) {
                continue;
            } else {
                break;
            }
        }
        close(fd);
    };

    drain_fd(out_pipe[0], res.stdout_text);
    drain_fd(err_pipe[0], res.stderr_text);

    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    if (WIFEXITED(status)) {
        res.exit_code = WEXITSTATUS(status);
    } else {
        res.exit_code = -1;
    }
    return res;
#endif
}

std::string trim_ws(std::string_view sv) {
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' ||
                           sv.front() == '\n')) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' ||
                           sv.back() == '\n')) {
        sv.remove_suffix(1);
    }
    return std::string(sv);
}

std::string extract_ls_remote_sha(std::string_view output) {
    std::string plain_sha;
    std::string peeled_sha;

    size_t pos = 0;
    while (pos < output.size()) {
        size_t nl = output.find('\n', pos);
        std::string_view line =
            (nl == std::string_view::npos) ? output.substr(pos) : output.substr(pos, nl - pos);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);

        const size_t tab = line.find('\t');
        if (tab != std::string_view::npos) {
            const std::string_view sha = line.substr(0, tab);
            const std::string_view refname = line.substr(tab + 1);
            if (is_full_commit_sha(sha)) {
                if (refname.ends_with("^{}")) {
                    peeled_sha = std::string(sha);
                } else if (plain_sha.empty()) {
                    plain_sha = std::string(sha);
                }
            }
        }
        if (nl == std::string_view::npos) break;
        pos = nl + 1;
    }

    return !peeled_sha.empty() ? peeled_sha : plain_sha;
}

std::atomic<uint64_t> g_stage_counter{0};

} // namespace

Result<std::string> GitCliFetcher::resolve_ref(std::string_view url, std::string_view ref,
                                               const SourceSpan& span) const {
    if (is_full_commit_sha(ref)) {
        return Result<std::string>::ok(std::string(ref));
    }

    // Prefer exact tag resolution (supporting both lightweight and annotated tags via ^{}).
    const std::string tag_ref = "refs/tags/" + std::string(ref);
    const std::string peeled_tag_ref = tag_ref + "^{}";

    ExecResult r = run_git({"ls-remote", "--", std::string(url), tag_ref, peeled_tag_ref});
    if (r.exit_code != 0) {
        return Result<std::string>::err(
            "E324",
            "git ls-remote failed for '" + std::string(url) + "': " + trim_ws(r.stderr_text), span);
    }

    std::string sha = extract_ls_remote_sha(r.stdout_text);
    if (sha.empty()) {
        // Fallback: allow resolving branch/head refs directly.
        ExecResult r2 = run_git({"ls-remote", "--", std::string(url), std::string(ref)});
        if (r2.exit_code == 0) {
            sha = extract_ls_remote_sha(r2.stdout_text);
        }
    }

    if (sha.empty()) {
        return Result<std::string>::err(
            "E324",
            "git ref '" + std::string(ref) + "' not found in '" + std::string(url) + "'", span);
    }
    return Result<std::string>::ok(std::move(sha));
}

Result<bool> GitCliFetcher::fetch_commit(std::string_view url, std::string_view ref,
                                         std::string_view commit, const fs::path& dest_dir,
                                         const SourceSpan& span) const {
    std::error_code ec;
    if (fs::exists(dest_dir / "project.toon", ec)) {
        return Result<bool>::ok(true);
    }

    const fs::path parent = dest_dir.parent_path();
    fs::create_directories(parent, ec);
    if (ec) {
        return Result<bool>::err(
            "E324", "failed to create cache directory '" + parent.string() + "'", span);
    }

    const uint64_t seq = g_stage_counter.fetch_add(1, std::memory_order_relaxed);
    const fs::path tmp = parent / (".fetch.tmp." + std::to_string(seq));
    fs::remove_all(tmp, ec);

    auto cleanup = [&]() {
        std::error_code cec;
        fs::remove_all(tmp, cec);
    };

    if (run_git({"init", "-q", tmp.string()}).exit_code != 0) {
        cleanup();
        return Result<bool>::err("E324", "git init failed in cache staging directory", span);
    }

    if (run_git({"-C", tmp.string(), "remote", "add", "origin", "--", std::string(url)})
            .exit_code != 0) {
        cleanup();
        return Result<bool>::err("E324", "git remote add failed for '" + std::string(url) + "'",
                                 span);
    }

    // Attempt direct shallow commit fetch first; fallback to shallow tag/ref fetch.
    ExecResult fetch_res =
        run_git({"-C", tmp.string(), "fetch", "-q", "--depth", "1", "origin", std::string(commit)});
    if (fetch_res.exit_code != 0) {
        fetch_res = run_git({"-C", tmp.string(), "fetch", "-q", "--depth", "1", "origin", "tag",
                             std::string(ref)});
        if (fetch_res.exit_code != 0) {
            fetch_res = run_git(
                {"-C", tmp.string(), "fetch", "-q", "--depth", "1", "origin", std::string(ref)});
        }
    }
    if (fetch_res.exit_code != 0) {
        cleanup();
        return Result<bool>::err(
            "E324",
            "git fetch failed for '" + std::string(url) + "@" + std::string(ref) +
                "': " + trim_ws(fetch_res.stderr_text),
            span);
    }

    ExecResult co = run_git({"-C", tmp.string(), "checkout", "-q", std::string(commit)});
    if (co.exit_code != 0) {
        co = run_git({"-C", tmp.string(), "checkout", "-q", "FETCH_HEAD"});
    }
    if (co.exit_code != 0) {
        cleanup();
        return Result<bool>::err(
            "E324", "git checkout failed for commit '" + std::string(commit) + "'", span);
    }

    // Verify checked-out HEAD matches pinned commit SHA.
    ExecResult head_res = run_git({"-C", tmp.string(), "rev-parse", "HEAD"});
    const std::string actual_head = trim_ws(head_res.stdout_text);
    if (head_res.exit_code != 0 || actual_head != commit) {
        cleanup();
        return Result<bool>::err(
            "E324",
            "fetched commit '" + actual_head + "' does not match pinned commit '" +
                std::string(commit) + "'",
            span);
    }

    // Strip .git metadata so cached snapshot is clean and lightweight.
    fs::remove_all(tmp / ".git", ec);

    fs::rename(tmp, dest_dir, ec);
    if (ec) {
        if (fs::exists(dest_dir / "project.toon", ec)) {
            cleanup();
            return Result<bool>::ok(true);
        }
        cleanup();
        return Result<bool>::err(
            "E324", "failed moving fetched package into cache '" + dest_dir.string() + "'", span);
    }

    return Result<bool>::ok(true);
}

} // namespace codelustrator::pkg
