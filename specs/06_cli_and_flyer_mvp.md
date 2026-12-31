# Stage 06 — CLI Executable & End-to-End Flyer MVP

## Purpose

Deliver the thin **codelustrator** CLI executable (`cli/`) wired to `core/` and validate the entire architecture end-to-end with the reference **`examples/flyer/`** project (demonstrating component composition, template parameterization, palette swapping, named anchors, and AI-friendly inspection).

---

## 1. CLI Commands & Interface (`cli/`)

All commands accept `--project <dir>` (default: current working directory `.`) and return deterministic exit codes (`0` success, `1` validation/evaluation error, `2` CLI usage/I/O error).

### `codelustrator init [dir]`
- Scaffolds a minimal starter project (`project.toon`, `palettes/default.toon`, `fonts/`, `art/main.toon`).
- Fails safely if `project.toon` already exists (unless `--force` is passed).

### `codelustrator check [entry]`
- Loads the project, parses all `.toon` files, resolves imports/fonts/parameters/anchors, and runs evaluation without rasterizing pixels.
- Flags:
  - `--param <key>=<value>` (repeatable)
  - `--palette <ref>` (shorthand for `--param palette=<ref>`)
  - `--dpi <number>`
  - `--strict` (promotes portability warnings—such as unbundled OS fonts—to errors)
- Emits compiler-style diagnostics to `stderr`:
  ```text
  art/concert-flyer.toon:12:7: error[E204]: unknown anchor 'hero_card.bad_socket'
  ```

### `codelustrator render [entry] -o <output.png>`
- Evaluates the entry scene (default: `entries.default` in `project.toon`) and renders PNG via `core/render/`.
- Flags:
  - `-o, --out <path>` (required)
  - `--param <key>=<value>` (repeatable, e.g., `--param title="JAZZ NIGHT"`)
  - `--palette <ref>` (e.g., `--palette @palettes/warm-paper`)
  - `--dpi <number>` (e.g., `--dpi 300` for A5 print resolution)
  - `--scale <factor>` (optional output multiplier)

### `codelustrator inspect [entry]`
- Evaluates the entry scene and prints artboard metadata, resolved node bounding boxes (`x, y, w, h`), and resolved named anchor coordinates to `stdout`.
- Flags:
  - `--format <toon|json>` (default: `toon` — optimized for minimal tokens with AI agents)
  - `--param <key>=<value>`, `--palette <ref>`, `--dpi <number>`
  - `--anchors` (include all resolved named anchor coordinates)

---

## 2. Reference MVP Project (`examples/flyer/`)

Committed in English under `examples/flyer/` (plus a small companion local library `examples/flyer-lib/` to prove cross-project imports):
- **Palette theming:** `palettes/neon-night.toon` and `palettes/warm-paper.toon`.
- **Cross-project local import:** `deps:` in `project.toon` importing a reusable component/icon from `../flyer-lib` (`@flyerlib/components/star-badge`).
- **Section composition:** `art/components/header.toon`, `art/components/badge.toon`, `art/components/footer.toon`.
- **Template + slots + anchors:** `art/templates/event-flyer.toon` using A5 physical units (`148mm` x `210mm`), relative `%` sizes, named sockets (`badge_socket`, `title_anchor`), `attach` (badge rigidly attached to socket with `-8deg` tilt), and `pin` (centered headlines & footer).
- **Concrete variants:**
  - `art/concert-flyer.toon` (default entry, neon palette)
  - Generating an alternate flyer variant purely from CLI flags (`--palette @palettes/warm-paper --param title="DESIGN SUMMIT" --dpi 300`).

---

## 3. End-to-End Integration Tests (`tests/`)

- Run `check`, `inspect`, and `render` against `examples/flyer/` in automated tests:
  - `check` exits `0` cleanly on valid project and exits `1` with accurate `file:line:col` errors on fixture projects with broken refs, `%` on root artboard, missing required params, and anchor cycles.
  - `render` produces valid PNGs at both 96 DPI and 300 DPI with distinct visual output when swapping `--palette`.
  - `inspect --format toon` outputs valid TOON parseable back by `libs/toon/` with expected bounding boxes for `hero_card`, `featured_badge`, and `headline`.

## Acceptance Criteria

- [ ] `cli/` implements `init`, `check`, `render`, and `inspect` as a thin shell with zero direct `thirdparty/` includes.
- [ ] `examples/flyer/` and `examples/flyer-lib/` validate and render cleanly out of the box.
- [ ] All unit and end-to-end tests pass via `scons test` under ASan + UBSan.
- [ ] Documented in `cli/docs/cli.md`, and Stages 00–06 specs graduated into their respective `docs/` files.
