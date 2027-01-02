# Engineering Rules & Conventions

This document establishes the engineering standards for **codlustrator**. All contributors—human and AI—must follow these rules.

---

## 1. Language Policy

- **Everything in the repository must be in English:** source code, identifiers, comments, error messages, `README.md`, `GEMINI.md`, `docs/`, `specs/`, commit messages, and every example project tracked by Git.

---

## 2. Git, Commits & Release Versioning Conventions

- **Atomic commits:** Keep every commit focused on a single specification, feature slice, or bug fix that can be summarized in one short line.
- **Commit message style:** Use concise Conventional Commits in English:
  - `docs: add engineering rules and module guidelines`
  - `specs: refine stage 02 flyer schema`
  - `libs/toon: implement tabular array parser`
  - `core/eval: resolve named anchor pin constraints`
  - `cli: add inspect subcommand with TOON output`
  - `release: bump version to 0.1.1` (dedicated commit when bumping `VERSION`)
- **Clean working tree & `tmp/` scratch workspace:** Never commit build artifacts, editor swap files, or temporary rendered images. All build outputs must live under `build/`. Local temporary files, throwaway resources, and standalone AI evaluation projects belong in `tmp/` (fully gitignored via `.gitignore`).
- **Versioning scheme (SemVer `MAJOR.MINOR.PATCH`):**
  - The root `VERSION` file stores the exact version **without** a `v` prefix (e.g., `0.1.1`). It is the sole source of truth for the engine version.
  - While pre-1.0 (`0.x.y`): increment `MINOR` (`0.2.0`) for new features or breaking `.toon`/CLI changes, and `PATCH` (`0.1.1`) for fixes, packaging, or polish releases.
  - Optional pre-release versions use a hyphenated suffix (e.g., `0.2.0-rc.1`); `release.yml` automatically skips updating the `:latest` container tag when a tag contains `-`.
- **Git tag convention & message:**
  - Always create **annotated tags** prefixed with `v` matching `VERSION` verbatim, using the message format `codlustrator vX.Y.Z`:
    ```bash
    git tag -a vX.Y.Z -m "codlustrator vX.Y.Z"
    ```
  - Never create lightweight tags (missing `-a`) or tags without the `v` prefix. `.github/workflows/release.yml` triggers on `v*` and fails immediately if `v$(cat VERSION)` does not match the tag.
- **OCI image tags:** Published automatically by `release.yml` without the `v` prefix (`ghcr.io/jloons/codlustrator:X.Y.Z`, `:X.Y`, and `:latest` for non-prerelease tags).
- **Release workflow:**
  1. Update `VERSION` to `X.Y.Z` and commit with `release: bump version to X.Y.Z`.
  2. Push `main` (`git push origin main`) and confirm `CI` is green.
  3. Create and push the matching annotated tag:
     ```bash
     git tag -a vX.Y.Z -m "codlustrator vX.Y.Z"
     git push origin vX.Y.Z
     ```

---

## 3. Architectural Boundaries

- **Layered separation:**
  - `thirdparty/` contains vendored external libraries only.
  - `libs/` contains self-contained first-party libraries with minimal dependencies (no dependency on `core/` or `cli/`).
  - `core/` depends only on `libs/` and internal adapters (such as its isolated ThorVG renderer bridge). `core/` is a non-executable library.
  - `cli/` is a thin shell over `core/` and `libs/`. Business logic must never live in `cli/`.
- **Strict `thirdparty/` boundary:**
  - `cli/` must never include headers from `thirdparty/`.
  - `core/` must isolate ThorVG usage inside a dedicated render bridge (`core/render/`) so the IR and evaluator remain renderer-independent.
  - Upstream code in `thirdparty/` must remain unmodified except for minimal patches explicitly recorded in `thirdparty/README.md`.
  - All upstream `LICENSE` files and copyright notices must be preserved verbatim.
- **UI-agnostic, non-locking `core/`:**
  - `core/` must never depend on windowing, GUI frameworks, or terminal output.
  - `core/` must never hold persistent file locks or open file handles on user projects between calls. Source files are read into memory snapshots so external editors, Git, AI agents, and future VS Code-style visual editors can safely read/write the same project simultaneously.
  - Any future file-writing operation must be atomic (write to temporary sibling file, then rename).

---

## 4. C++20 Coding Standards

- **Standard & Compiler:** C++20 compiled with **Clang**.
- **Formatting:** Follow [.clang-format](../.clang-format). Contributors editing C/C++ files are recommended to run `clang-format` before committing (optional; not required for build-only or CI environments — see [docs/build.md](build.md)).
- **Memory safety & RAII:**
  - Never use raw owning `new`/`delete` in first-party code. Prefer value semantics, `std::unique_ptr`, `std::vector`, `std::string`, and `std::string_view`.
- **Error handling:**
  - First-party libraries (`core/`, `libs/`) compile without exceptions (`-fno-exceptions`) and use explicit `Result<T, Diagnostics>` return types.
  - Diagnostics must carry structured `SourceSpan { file, line, col }`, severity (`error`, `warning`, `note`), and clear actionable messages formatted like compiler diagnostics (`file:line:col: error: ...`).
  - Validators should collect and report multiple diagnostics in a single pass whenever safe.
- **Zero-warning policy:** First-party code compiles with `-Wall -Wextra` (and `-Wpedantic` where practical) and must emit zero warnings.
- **Clang 14+ portability (Debian 12 release target):** Portable Linux release binaries are built on Debian 12 (`bookworm`, Clang 14). Never capture structured bindings (`auto [a, b] = ...`) inside lambdas or `doctest` message macros (`CHECK_MESSAGE`, `REQUIRE_MESSAGE`, `WARN_MESSAGE`, `INFO`, `CAPTURE`), which expand to lambdas internally — Clang < 16 rejects capturing structured bindings (`reference to local binding '...' declared in enclosing function`). Unpack `.first`/`.second` (or struct fields) into regular local variables instead.

---

## 5. Build System & Sanitizers

- **Build tool:** **SCons** with out-of-tree compilation using `VariantDir` into `build/<mode>/`.
- **Build modes:**
  - `debug` (default during development):
    - First-party code (`core/`, `libs/`, `cli/`, `tests/`): `-g -O1 -fno-omit-frame-pointer -fsanitize=address,undefined`
    - Third-party code (`thirdparty/`): `-O2` without sanitizers (compiled once and cached as static libraries).
  - `release`:
    - All code compiled with `-O3 -DNDEBUG` without sanitizers.
- **Cleanliness:** No `.o`, `.a`, or binary artifacts may ever be emitted outside `build/`.

---

## 6. Testing Policy

- **Framework:** `doctest` (single-header MIT, vendored in `thirdparty/doctest/`).
- **Mandatory coverage:** Every new module, parser feature, expression operator, anchor rule, or renderer capability in `libs/` or `core/` must add corresponding tests in `tests/`.
- **Verification gate:** `scons test` must build cleanly and pass all tests under **ASan + UBSan** with zero memory leaks or undefined behavior before a stage or feature is considered done.
- **Clang 14 compatibility in `doctest` macros:** Never reference structured bindings (`auto [a, b]`) inside `CHECK_MESSAGE`, `REQUIRE_MESSAGE`, `WARN_MESSAGE`, `INFO`, or `CAPTURE` — they expand to lambdas, which fail to compile on the Debian 12 / Clang 14 portable Linux CI target. Bind regular local variables instead.

---

## 7. Documentation Lifecycle (`specs/` -> `docs/`) & Single Source of Truth

- **`specs/` is temporary:** It holds numbered, forward-looking design specifications (`00_...`, `01_...`, ...) describing what we plan to build.
- **`docs/` is permanent and distributed:** Root documentation lives in `docs/`, while implementation documentation lives alongside each module (`core/docs/`, `libs/docs/`, `cli/docs/`).
- **Graduation rule:** A stage in `specs/` is only marked `done` in `specs/README.md` once:
  1. The implementation builds cleanly and passes `scons test` under ASan + UBSan.
  2. Real, implementation-accurate documentation has been written in the corresponding module `docs/` directory.
- Once a milestone's specs have been fully absorbed into `docs/`, those temporary spec files should be removed to keep a single source of truth.
- **Canonical Version (`VERSION`):**
  - The root `VERSION` file is the single source of truth for the `codlustrator` release version (`SConstruct` injects it into `libs/common/version.cpp`, and `.github/workflows/release.yml` fails immediately if a `v*` Git tag does not match `v$(cat VERSION)`).
  - Never hardcode engine version numbers in scripts, docs, or `SKILL.md` default commands (use `latest` or `<tag>` placeholders).
- **Canonical Schema & CLI Registries (`core/schema/` & `CliRegistry`):**
  - `core/schema/{enums.h,codecs.{h,cpp},registry.{h,cpp}}` and `cli/cli_registry.{h,cpp}` are the single source of truth for all `.toon` enums, object schemas (`E220`), IR decoding, animatable properties (`E218`), CLI subcommands/flags, `--help`, and `codlustrator schema [topic]`. See [core/docs/schema.md](../core/docs/schema.md) for architecture, extension rules, and known limitations.
  - **Bridge-first mandate:** never write ad-hoc string `if`/`else` enum switches in `core/loader/` and never read raw `.toon` keys via `obj.get(...)` outside `core/schema/`. Every IR enum belongs in `core/schema/enums.h` (covered by `verify_enum_coverage()`), every `.toon` object/field belongs in an `ObjectCodec` in `core/schema/codecs.{h,cpp}` (reusing shared binding sets such as `make_common_node_fields` and `make_flat_stroke_bindings`), expression functions belong in `libs/expr/evaluator.cpp` (`all_expression_functions()`), and `cli/app.cpp` MUST gate all option parsing through `CliRegistry::is_flag_allowed()`.
  - Auto-generated reference tables (`<!-- BEGIN GENERATED: CLI_REFERENCE|SCHEMA_REFERENCE|SUBSCHEMA_REFERENCE|ANIMATABLE_REFERENCE -->`) are synchronized by `scripts/sync_docs.py` and verified byte-for-byte on every `scons test` run by `tests/test_schema_sync.cpp`. Never edit generated blocks manually or add duplicate hand-written tables next to them.
- **Canonical Agent Skill & CLI Guide (Single Source of Truth):**
  - `skills/codlustrator/SKILL.md` and `skills/codlustrator/AGENTS.template.md` are the single canonical sources for agent skills and compact CLI help.
  - `cli/SConscript` embeds them at build time into `build/<mode>/cli/embedded_guides.h`, which directly powers both `codlustrator guide` and `codlustrator init` (`.agents/skills/codlustrator/SKILL.md` + `AGENTS.md`). Never duplicate guide text manually inside C++ source files.
- **Mandatory End-of-Feature & Pre-Release Sync Checklist:**
  1. Bind all new `.toon` enums, fields, and animatable properties in `core/schema/{enums.h,codecs.{h,cpp},registry.{h,cpp}}` and register CLI commands/flags in `cli/cli_registry.cpp`.
  2. Run `scons && python3 scripts/sync_docs.py && scons && scons test` (the second `scons` re-embeds updated `skills/codlustrator/SKILL.md` into `embedded_guides.h`) and confirm zero anti-drift or test failures.
  3. Review and update affected narrative prose (workflow, recipes, behavioral gotchas not covered by generated blocks) in `skills/codlustrator/SKILL.md`, `AGENTS.template.md`, `docs/language.md`, `cli/docs/cli.md`, `README.md`, `docs/architecture.md`, and module `docs/`.

---

## 8. Pre-1.0 Clean Evolution Policy (Zero Technical Debt)

- **No backwards compatibility before `v1.0.0`:** While **codlustrator** is in `0.x` development releases, clean, idiomatic architecture takes absolute priority over backwards compatibility.
- **Zero legacy shims or dead code:** Never keep deprecated flags, compatibility aliases, dual parsers for superseded `.toon` syntax, or dead fallback branches just to preserve older `0.x` behavior.
- **Atomic clean sweeps:** When a schema field, CLI flag, IR structure, or library API is improved or renamed, update every call site, test, example project, reference doc, and `skills/codlustrator/SKILL.md` cleanly in the same change and delete the old mechanism immediately.
- Once `v1.0.0` is released, this policy transitions to standard SemVer backwards-compatibility guarantees.
