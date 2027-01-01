# Stage 23 — CLI Discovery, Full-Timeline Bounds & TOON Formatter

**Status:** `planned`  
**Milestone:** 5  
**Motivation:** Evaluation projects in `v0.2.0` and `v0.2.1` (`dragon-head`, `frog-top`, `water-lily`, `water-lily-a`, `water-lily-b`) repeatedly requested three CLI workflow tools for autonomous AI loops: (1) inspecting declared entries, palettes, and `params:` without reading raw `.toon` files; (2) an opt-in formatter to recalculate `[N]` TOON table row counts (`FR-011`, 3 hits across 2 rounds) while preserving strict parser validation; and (3) extending `--check-bounds` to detect animated nodes that *leave* the artboard at intermediate timestamps (not just those that *enter* view).

---

## 1. Scope & Goals

### 1.1 Project & Parameter Discovery (`codlustrator info`)
- Register a new read-only `codlustrator info [entry] [--format toon|json] [-p/--project <dir>] [--palette <ref>]` command in `cli/cli_registry.{h,cpp}`.
- Prints a compact, machine-readable summary (guaranteed valid TOON or JSON):
  - Project name, active palette, DPI, and declared `entries:`.
  - Per-entry (or selected `[entry]`): artboard dimensions (`width`, `height`, `clip`), timeline `duration` and `loop`, and declared `params:` table (`name`, `type`, `required`, `default`).
  - Also considers node count summary without expanding child trees.

### 1.2 Opt-In TOON Formatter & Table Count Auto-Sync (`codlustrator fmt`, `FR-011`)
- Keep strict `[N]` row-count validation in `libs/toon` unchanged (catches truncated LLM edits at parse time).
- Add `codlustrator fmt [--check] [--fix-counts] [files...]` (defaults to all `.toon` files under `-p/--project`):
  - Canonicalizes indentation (2 spaces) and preserves `//` comments and blank-line grouping.
  - With `--fix-counts`, recalculates `[N]` headers on tabular/multiline arrays (`colors[N]`, `stops[N]`, `vertices[N]`, `faces[N]`, `keyframes[N]`, etc.) directly from the actual row count on disk.
  - With `--check`, exits non-zero if any file would change (useful for CI).
  - Writes files atomically (temp file + rename) per non-locking project rules.

### 1.3 Full-Timeline Out-of-Bounds Sampling (`--check-bounds`)
- Extend Stage 17's animation-aware `check_project_bounds()` in `core/inspect/inspector.cpp`:
  - Currently, animated scenes only downgrade `W410` to `N410` when a node starts outside at `t=0` and later enters the artboard.
  - Add reverse detection: sample evenly spaced timeline timestamps (`0%, 25%, 50%, 75%, 100%`) for all `animated_spatial_nodes` and emit `W410` (or `E410` under `--strict`) annotated with the timestamp(s) where an in-view node exits the artboard (unless `artboard.clip: true`).

---

## 2. Module Impact

- `cli/cli_registry.{h,cpp}` & `cli/app.cpp` — Register and implement `info` and `fmt` subcommands with all flags gated through `CliRegistry::is_flag_allowed()`.
- `libs/toon/` — Add comment-preserving formatter / row-count recalculation helper (strictly separated from the core read-only parser).
- `core/inspect/inspector.cpp` — Implement full-timeline exit-bounds sampling in `check_project_bounds()` and structured project summary helper for `info`.
- `tests/` — Add unit and CLI integration tests in `test_toon.cpp`, `test_inspect.cpp`, `test_cli.cpp`, and `test_schema_sync.cpp`.
- `skills/codlustrator/SKILL.md`, `cli/docs/cli.md`, `README.md` — Sync via `scripts/sync_docs.py`.

---

## 3. Acceptance Criteria

1. `codlustrator info` outputs valid TOON and JSON listing all entries, artboards, timelines, and declared `params:` with types and defaults.
2. `codlustrator fmt --fix-counts` recalculates mismatched `[N]` headers atomically while preserving `//` comments; `codlustrator fmt --check` exits non-zero when formatting or count fixes are needed.
3. `--check-bounds` flags animated nodes that begin inside the artboard at `t=0` but exit artboard bounds at intermediate sampled timestamps (`W410` / `E410` with timestamp info).
4. `scons && python3 scripts/sync_docs.py && scons test` passes cleanly under Clang + ASan + UBSan.
