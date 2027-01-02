# GEMINI.md — AI Agent Guide for codlustrator

This document defines the mandatory operating instructions for AI agents collaborating on **codlustrator**. Read [docs/rules.md](docs/rules.md) and [specs/README.md](specs/README.md) before making changes.

## Non-Negotiable Project Rules

1. **English Only:** All code, comments, identifiers, specs, documentation, commit messages, and committed examples MUST be written in English.
2. **Small, Atomic Commits & Release Tags:** Never bundle unrelated changes into one commit. Each commit should cover a single specification, module slice, or fix explainable in one concise Conventional Commit line (e.g., `libs/toon: parse tabular arrays with line spans`; version bumps use `release: bump version to X.Y.Z`). During approved implementation work, create small local atomic commits as each module slice is completed and verified rather than bundling an entire stage into one commit. Never run `git push` or create release tags unless explicitly requested by the user. Releases always use annotated tags `git tag -a vX.Y.Z -m "codlustrator vX.Y.Z"` matching root `VERSION`.
3. **Strict `thirdparty/` Isolation:**
   - Never `#include` headers from `thirdparty/` inside `core/` (except the dedicated renderer bridge module for ThorVG) or `cli/`.
   - Never modify vendored code in `thirdparty/` unless strictly necessary; any patch must be documented in `thirdparty/README.md`.
   - Preserve all upstream `LICENSE` files and copyright notices.
4. **C++20 Discipline & Error Handling:**
   - Target **C++20** compiled with **Clang**.
   - Use strict RAII (no raw owning `new`/`delete`).
   - Do **not** use C++ exceptions in `core/` or `libs/` (`-fno-exceptions`). Return `Result<T, Diagnostics>` with exact `SourceSpan` (`file:line:col`) and accumulate multiple diagnostics when possible.
   - **Clang 14+ portability:** Portable Linux CI/release builds use Debian 12 (Clang 14). Never capture structured bindings (`auto [a, b]`) in lambdas or `doctest` message macros (`CHECK_MESSAGE`, `REQUIRE_MESSAGE`, `WARN_MESSAGE`, `INFO`, `CAPTURE`); unpack into regular local variables instead.
   - Format all C/C++ changes with `.clang-format`.
5. **Build & Sanitizers:**
   - Use **SCons** with out-of-tree outputs under `build/` only. Never leave object files, archives, or binaries in the source tree.
   - Debug builds compile first-party code (`core/`, `libs/`, `cli/`, `tests/`) with `-Wall -Wextra -g -O1 -fno-omit-frame-pointer -fsanitize=address,undefined` and `thirdparty/` fast with `-O2` (no sanitizers).
   - Every code change must compile with zero warnings and pass `scons test` cleanly under ASan + UBSan.
6. **UI-Agnostic, Non-Locking `core/`:**
   - `core/` must never depend on GUI libraries, windowing systems, or terminal I/O.
   - `core/` must never hold persistent file locks or open handles on user project files. Read files into immutable snapshots; future disk writes must be atomic (write temp + rename).
7. **Specs-to-Docs Lifecycle & Single-Source-of-Truth Sync:**
   - `specs/` is a **temporary** numbered roadmap for planned work.
   - When completing a stage in `specs/`, write the real, implementation-accurate documentation in the relevant module's `docs/` directory (`core/docs/`, `libs/docs/`, `cli/docs/`, or root `docs/`), update `specs/README.md`, and remove/retire absorbed specs once their milestone is complete.
   - **Single source of truth for schemas, CLI, releases & guides:**
     - Root **`VERSION`** is the sole source of truth for the engine version (`SConstruct` injects it into C++; `release.yml` enforces `v$(cat VERSION) == tag`). Never hardcode engine version numbers in scripts or docs (use `latest` / `<tag>`).
     - **`core/schema/{enums.h,codecs.{h,cpp},registry.{h,cpp}}`** and **`cli/cli_registry.{h,cpp}`** are the single source of truth for all `.toon` keys, enums, IR decoding, animatable properties, CLI commands/flags, `--help`, and `codlustrator schema [topic]`. `cli/app.cpp` gates every option through `CliRegistry::is_flag_allowed()`.
     - **`skills/codlustrator/SKILL.md`** and **`skills/codlustrator/AGENTS.template.md`** are the canonical sources embedded at build time by `cli/SConscript` into `codlustrator guide` and `codlustrator init`. Never duplicate guide text inside C++, and never write manual tables duplicating `<!-- BEGIN GENERATED: ... -->` blocks.
   - **Mandatory TOON↔Core Bridge Rule (see [`core/docs/schema.md`](core/docs/schema.md)):**
     - Every new IR enum MUST be declared as an `EnumSpec` in `core/schema/enums.h` and covered by `verify_enum_coverage()` in `core/schema/registry.cpp` (`-Wswitch` guard). Never write ad-hoc string `if`/`else` enum switches in `core/loader/`.
     - Every new `.toon` object or field MUST be bound through `ObjectCodec` in `core/schema/codecs.{h,cpp}` (reusing shared binding sets such as `make_common_node_fields`, `make_flat_stroke_bindings`, `make_shadow_bindings`, and `make_brush_entry_bindings`). Never read raw `.toon` keys via `obj.get(...)` outside `core/schema/`.
     - Register new expression functions in `libs/expr/evaluator.cpp` (`all_expression_functions()`) and new CLI commands/flags in `cli/cli_registry.cpp`.
   - **Mandatory sync checklist (every feature & before release):**
     1. Bind new `.toon` enums, fields, and animatable properties in `core/schema/{enums.h,codecs.{h,cpp},registry.{h,cpp}}`, wire evaluator/loader hooks where needed, and register CLI commands/flags in `cli/cli_registry.cpp`.
     2. Run `scons && python3 scripts/sync_docs.py && scons && scons test` (the second `scons` re-embeds updated `skills/codlustrator/SKILL.md` into `embedded_guides.h`; `tests/test_schema_sync.cpp` enforces byte-for-byte sync of `CLI_REFERENCE`/`ANIMATABLE_REFERENCE`/`SCHEMA_REFERENCE`/`SUBSCHEMA_REFERENCE`, bidirectional CLI parity, enum/codec parity, and deep `load_project()` validation of all ```` ```toon ```` doc fences).
     3. Review and update affected narrative prose (workflow, recipes, behavioral gotchas not covered by generated blocks) in `skills/codlustrator/SKILL.md`, `AGENTS.template.md`, `docs/language.md`, `cli/docs/cli.md`, `README.md`, `docs/architecture.md`, and module `docs/`.
8. **Scope Discipline:**
   - Do not add new third-party dependencies or refactor modules outside the active stage without proposing it first.
   - Every new feature in `core/` or `libs/` must include `doctest` unit tests in `tests/`.
9. **Pre-1.0 Clean Evolution (No Backwards Compatibility, Zero Technical Debt):**
   - Until `v1.0.0` is released, always favor clean, idiomatic implementations over backwards compatibility.
   - Do **not** add shims, deprecated CLI flags, legacy aliases, or compatibility fallbacks for superseded `0.x` designs. Update all code, tests, examples, docs, and `SKILL.md` cleanly in one sweep and delete obsolete code immediately.

## Architecture Quick Reference

- `libs/toon/` — Custom C++20 TOON parser (core TOON spec + `//` line comments + `line:col` spans + strict table length validation), comment-preserving formatter, and declarative `ObjectCodec`/`EnumSpec` binding engine (`codec.{h,cpp}`).
- `libs/expr/` — Pure typed expression parser & evaluator (lengths, `%`, physical units via DPI, color functions, string interpolation).
- `libs/fonts/` — Cross-platform font registry (project `fonts/` + zero-dependency OS TTF/OTF directory scanner reading SFNT `name`/`OS/2` tables).
- `libs/pkg/` — Local alias/path resolver (MVP) and Git tag remote package fetcher + lockfile (Stage 07).
- `core/` — Project loader, declarative TOON↔IR schema codecs & registry (`core/schema/`), IR (with continuous `time_sec` in `EvalContext` and named `attach`/`pin` anchors), evaluator, baker, inspector, and ThorVG render bridge.
- `cli/` — Thin executable exposing `init`, `info`, `fmt`, `check`, `render`, `inspect`, `bake`, `brushes`, `deps`, `guide`, and `schema` (governed by `cli/cli_registry.cpp`).
- `feedback/` — Empirical cross-version friction & deferred-suggestion tracker (`feedback/friction-log.md`) used to measure recurring agent/user usability issues across test rounds.
- `tmp/` — Gitignored local scratch directory for temporary files, assets, and standalone evaluation projects (never committed).
