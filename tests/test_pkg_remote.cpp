#include "cli/app.h"
#include "eval/evaluator.h"
#include "loader/project_loader.h"
#include "pkg/git_spec.h"
#include "pkg/lockfile.h"
#include "pkg/package_manager.h"

#include <cstdlib>
#include <doctest.h>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#if !defined(_WIN32)
#include <sys/wait.h>
#include <unistd.h>
#endif

using namespace codlustrator;

namespace {

namespace fs = std::filesystem;

struct TempWorkspace {
    fs::path path;

    explicit TempWorkspace(const std::string& name) {
        path = fs::temp_directory_path() / ("codlustrator_pkg_" + name);
        std::error_code ec;
        fs::remove_all(path, ec);
        fs::create_directories(path);
    }

    ~TempWorkspace() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }

    void write_file(const fs::path& rel, const std::string& content) const {
        const fs::path full = path / rel;
        fs::create_directories(full.parent_path());
        std::ofstream out(full, std::ios::out | std::ios::binary | std::ios::trunc);
        out << content;
    }
};

struct ScopedEnvVar {
    std::string key;
    bool had_prev = false;
    std::string prev_val;

    ScopedEnvVar(std::string k, const std::string& val) : key(std::move(k)) {
#if !defined(_WIN32)
        if (const char* cur = std::getenv(key.c_str())) {
            had_prev = true;
            prev_val = cur;
        }
        setenv(key.c_str(), val.c_str(), 1);
#endif
    }

    ~ScopedEnvVar() {
#if !defined(_WIN32)
        if (had_prev) {
            setenv(key.c_str(), prev_val.c_str(), 1);
        } else {
            unsetenv(key.c_str());
        }
#endif
    }
};

int run_cmd(const std::vector<std::string>& args) {
#if defined(_WIN32)
    (void)args;
    return -1;
#else
    const pid_t pid = fork();
    if (pid == 0) {
        std::vector<char*> argv;
        std::vector<std::string> mut = args;
        for (auto& a : mut) argv.push_back(a.data());
        argv.push_back(nullptr);
        execvp(argv[0], argv.data());
        _exit(127);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
}

int invoke_cli(const std::vector<std::string>& args, std::string& out_str, std::string& err_str) {
    std::vector<const char*> argv;
    argv.push_back("codlustrator");
    for (const auto& a : args) argv.push_back(a.c_str());
    std::ostringstream out, err;
    const int rc = cli::run(static_cast<int>(argv.size()), argv.data(), out, err);
    out_str = out.str();
    err_str = err.str();
    return rc;
}

void init_bare_repo_from_work(const fs::path& work_dir, const fs::path& bare_dir,
                              const std::string& tag_name) {
    REQUIRE(run_cmd({"git", "init", "-q", "-b", "main", work_dir.string()}) == 0);
    REQUIRE(run_cmd({"git", "-C", work_dir.string(), "config", "user.email", "test@example.com"}) ==
            0);
    REQUIRE(run_cmd({"git", "-C", work_dir.string(), "config", "user.name", "Test User"}) == 0);
    REQUIRE(run_cmd({"git", "-C", work_dir.string(), "add", "."}) == 0);
    REQUIRE(run_cmd({"git", "-C", work_dir.string(), "commit", "-q", "-m", "initial"}) == 0);
    // Annotated tag (tests ^{} dereferencing as well!)
    REQUIRE(run_cmd({"git", "-C", work_dir.string(), "tag", "-a", tag_name, "-m", "release"}) == 0);
    REQUIRE(run_cmd({"git", "clone", "-q", "--bare", work_dir.string(), bare_dir.string()}) == 0);
}

} // namespace

TEST_CASE("parse_git_dep normalizes HTTPS, SSH, file://, and Go-style shorthand safely") {
    SourceSpan sp{"project.toon", 10, 3, 10};

    auto r1 = pkg::parse_git_dep("git:github.com/acme/brand-tokens@v2.0.1", sp);
    REQUIRE(r1.ok());
    CHECK(r1.value().url == "https://github.com/acme/brand-tokens.git");
    CHECK(r1.value().ref == "v2.0.1");
    CHECK(r1.value().cache_host == "github.com");
    CHECK(r1.value().cache_repo_path == "acme/brand-tokens");

    auto r2 = pkg::parse_git_dep("git:https://codeberg.org/studio/vector-icons.git@v1.2.0", sp);
    REQUIRE(r2.ok());
    CHECK(r2.value().url == "https://codeberg.org/studio/vector-icons.git");
    CHECK(r2.value().cache_host == "codeberg.org");

    auto r3 = pkg::parse_git_dep("git:git@gitlab.com:team/assets.git@v0.5.0", sp);
    REQUIRE(r3.ok());
    CHECK(r3.value().url == "git@gitlab.com:team/assets.git");
    CHECK(r3.value().ref == "v0.5.0");
    CHECK(r3.value().cache_host == "gitlab.com");

    // Reject option injection or missing @ref
    CHECK_FALSE(pkg::parse_git_dep("git:--upload-pack=evil@v1.0.0", sp).ok());
    CHECK_FALSE(pkg::parse_git_dep("git:github.com/acme/repo@-badref", sp).ok());
    CHECK_FALSE(pkg::parse_git_dep("git:github.com/acme/repo", sp).ok());
}

TEST_CASE("Lockfile round-trips deterministically through libs/toon") {
    TempWorkspace tmp("lock_rt");
    pkg::Lockfile lock;
    lock.packages.push_back(
        {"icons", "https://codeberg.org/studio/icons.git", "v1.2.0",
         "0123456789abcdef0123456789abcdef01234567"});
    lock.packages.push_back(
        {"brand", "https://github.com/acme/brand.git", "v2.0.1",
         "fedcba9876543210fedcba9876543210fedcba98"});

    const fs::path lock_path = tmp.path / "codlustrator.lock";
    REQUIRE(pkg::save_lockfile_atomic(lock_path, lock).ok());

    auto loaded = pkg::load_lockfile(lock_path);
    INFO(loaded.diagnostics().format_all());
    REQUIRE(loaded.ok());
    REQUIRE(loaded.value().packages.size() == 2);
    // Sorted alphabetically by alias: brand then icons.
    CHECK(loaded.value().packages[0].alias == "brand");
    CHECK(loaded.value().packages[1].alias == "icons");
    CHECK(loaded.value().packages[1].commit == "0123456789abcdef0123456789abcdef01234567");
}

TEST_CASE("Remote bare-git sync, offline render after origin deletion, pinning, and deps update") {
    TempWorkspace tmp("bare_git_e2e");
    const fs::path cache_dir = tmp.path / "cache";
    ScopedEnvVar env_cache("CODLUSTRATOR_CACHE_DIR", cache_dir.string());

    // 1. Create a reusable remote library repo tagged v1.0.0 (#ff0000 red square).
    const fs::path lib_work = tmp.path / "lib_work";
    const fs::path lib_bare = tmp.path / "lib.git";
    tmp.write_file("lib_work/project.toon", "name: remote-lib\nversion: 1.0.0\n");
    tmp.write_file("lib_work/art/components/dot.toon", R"(kind: component
bounds:
  width: 40px
  height: 40px
nodes:
  - id: remote_box
    type: rect
    width: 40px
    height: 40px
    fill: "#ff0000"
)");
    init_bare_repo_from_work(lib_work, lib_bare, "v1.0.0");

    // 2. Create consumer project referencing git:file://<lib_bare>@v1.0.0
    const fs::path app_dir = tmp.path / "app";
    tmp.write_file("app/project.toon",
                   "name: consumer-app\n"
                   "deps:\n"
                   "  remotelib: \"git:file://" +
                       lib_bare.string() +
                       "@v1.0.0\"\n"
                       "entries:\n"
                       "  default: @art/main\n");
    tmp.write_file("app/art/main.toon", R"(kind: scene
artboard:
  width: 100px
  height: 100px
nodes:
  - id: inst
    type: use
    ref: @remotelib/components/dot
)");

    std::string out, err;
    // Before sync, --offline must fail with E324!
    CHECK(invoke_cli({"check", "--offline", "--project", app_dir.string()}, out, err) == 1);
    CHECK(err.find("E324") != std::string::npos);

    // Run `codlustrator deps sync`
    REQUIRE(invoke_cli({"deps", "sync", "--project", app_dir.string()}, out, err) == 0);
    CHECK(out.find("synced 1 remote package(s)") != std::string::npos);
    REQUIRE(fs::exists(app_dir / "codlustrator.lock"));

    auto lock1 = pkg::load_lockfile(app_dir / "codlustrator.lock");
    REQUIRE(lock1.ok());
    REQUIRE(lock1.value().packages.size() == 1);
    const std::string commit_v1 = lock1.value().packages[0].commit;
    CHECK(pkg::is_full_commit_sha(commit_v1));

    // Move v1.0.0 tag in the bare repo to a new commit (#00ff00 green square).
    tmp.write_file("lib_work/art/components/dot.toon", R"(kind: component
bounds:
  width: 40px
  height: 40px
nodes:
  - id: remote_box
    type: rect
    width: 40px
    height: 40px
    fill: "#00ff00"
)");
    REQUIRE(run_cmd({"git", "-C", lib_work.string(), "add", "."}) == 0);
    REQUIRE(run_cmd({"git", "-C", lib_work.string(), "commit", "-q", "-m", "v1 green"}) == 0);
    REQUIRE(run_cmd({"git", "-C", lib_work.string(), "tag", "-f", "v1.0.0"}) == 0);
    REQUIRE(run_cmd({"git", "-C", lib_work.string(), "push", "-q", "-f", lib_bare.string(),
                     "main", "refs/tags/v1.0.0"}) == 0);

    // Re-running `deps sync` MUST remain pinned to commit_v1 (reproducibility!).
    REQUIRE(invoke_cli({"deps", "sync", "--project", app_dir.string()}, out, err) == 0);
    auto lock_still = pkg::load_lockfile(app_dir / "codlustrator.lock");
    REQUIRE(lock_still.ok());
    CHECK(lock_still.value().packages[0].commit == commit_v1);

    // Running `deps update remotelib` advances lockfile to the new commit!
    REQUIRE(invoke_cli({"deps", "update", "remotelib", "--project", app_dir.string()}, out, err) ==
            0);
    auto lock2 = pkg::load_lockfile(app_dir / "codlustrator.lock");
    REQUIRE(lock2.ok());
    CHECK(lock2.value().packages[0].commit != commit_v1);

    // Delete the bare origin repository completely to prove 100% offline cache safety!
    std::error_code ec;
    fs::remove_all(lib_bare, ec);
    REQUIRE_FALSE(fs::exists(lib_bare));

    // Offline check & render MUST succeed from cache + lockfile and reflect updated green fill!
    REQUIRE(invoke_cli({"check", "--offline", "--project", app_dir.string()}, out, err) == 0);
    REQUIRE(invoke_cli({"render", "--offline", "--project", app_dir.string()}, out, err) == 0);
    CHECK(fs::exists(app_dir / "renders" / "main.png"));

    // Verify evaluated color is the updated #00ff00 green!
    auto proj = loader::load_project(app_dir);
    REQUIRE(proj.ok());
    eval::EvalOptions eopts;
    eopts.offline = true;
    auto eval_res = eval::evaluate_project(proj.value(), eopts);
    REQUIRE(eval_res.ok());
    const auto* rbox = eval_res.value().find_by_id("remote_box");
    REQUIRE(rbox != nullptr);
    const auto& rect = std::get<eval::EvaluatedRect>(rbox->payload);
    REQUIRE(rect.fill.has_value());
    REQUIRE(rect.fill->is_solid());
    CHECK(rect.fill->as_solid()->r == 0x00);
    CHECK(rect.fill->as_solid()->g == 0xff);
    CHECK(rect.fill->as_solid()->b == 0x00);
}
