# GEMINI.md — AI Agent Guide for codelustrator

This document defines the mandatory operating instructions for AI agents collaborating on **codelustrator**. Read [docs/rules.md](docs/rules.md) and [specs/README.md](specs/README.md) before making changes.

## Non-Negotiable Project Rules

1. **English Only:** All code, comments, identifiers, specs, documentation, commit messages, and committed examples MUST be written in English.
2. **Small, Atomic Commits:** Never bundle unrelated changes into one commit. Each commit should cover a single specification, module slice, or fix explainable in one concise Conventional Commit line (e.g., `libs/toon: parse tabular arrays with line spans`). Never commit or push unless explicitly requested by the user.
3. **Strict `thirdparty/` Isolation:**
   - Never `#include` headers from `thirdparty/` inside `core/` (except the dedicated renderer bridge module for ThorVG) or `cli/`.
   - Never modify vendored code in `thirdparty/` unless strictly necessary; any patch must be documented in `thirdparty/README.md`.
   - Preserve all upstream `LICENSE` files and copyright notices.
4. **C++20 Discipline & Error Handling:**
   - Target **C++20** compiled with **Clang**.
   - Use strict RAII (no raw owning `new`/`delete`).
   - Do **not** use C++ exceptions in `core/` or `libs/` (`-fno-exceptions`). Return `Result<T, Diagnostics>` with exact `SourceSpan` (`file:line:col`) and accumulate multiple diagnostics when possible.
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
   - **`skills/codelustrator/SKILL.md`** and **`skills/codelustrator/AGENTS.template.md`** are the single source of truth embedded at build time by `cli/SConscript` into `codelustrator guide` and `codelustrator init`. Never duplicate guide text inside C++.
   - **Mandatory sync check:** Whenever you modify `.toon` syntax, schema fields, units, expressions, anchors, CLI commands/flags, or exit codes, you MUST review and update in the same feature:
     - `skills/codelustrator/SKILL.md` (and `AGENTS.template.md` if layout/workflow changed),
     - `cli/app.cpp` `--help` messages (if CLI changed), and
     - `docs/language.md` / `cli/docs/cli.md` / module `docs/`.
8. **Scope Discipline:**
   - Do not add new third-party dependencies or refactor modules outside the active stage without proposing it first.
   - Every new feature in `core/` or `libs/` must include `doctest` unit tests in `tests/`.

## Architecture Quick Reference

- `libs/toon/` — Custom C++20 TOON parser (core TOON spec + `//` line comments + `line:col` spans + strict table length validation).
- `libs/expr/` — Pure typed expression parser & evaluator (lengths, `%`, physical units via DPI, color functions, string interpolation).
- `libs/fonts/` — Cross-platform font registry (project `fonts/` + zero-dependency OS TTF/OTF directory scanner reading SFNT `name`/`OS/2` tables).
- `libs/pkg/` — Local alias/path resolver (MVP) and Git tag remote package fetcher + lockfile (Stage 07).
- `core/` — Project loader, schema validator, IR (with continuous `time_sec` in `EvalContext` and named `attach`/`pin` anchors), evaluator, and ThorVG render bridge.
- `cli/` — Thin executable exposing `init`, `check`, `render`, and `inspect`.
