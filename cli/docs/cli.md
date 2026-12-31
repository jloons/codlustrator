# `codelustrator` CLI Reference (`cli/`)

## Overview

The `codelustrator` executable (`build/<mode>/bin/codelustrator`) is a thin shell over `core/` and `libs/` with zero direct third-party dependencies.

## Exit Codes

| Exit Code | Meaning |
| --- | --- |
| `0` | Command succeeded |
| `1` | Project load, schema validation, evaluation, or rendering error (compiler diagnostics printed to `stderr`) |
| `2` | CLI usage error (unknown command/flag, conflicting flags like `--all` + `-o`, invalid numeric flag, or `init` refusing overwrite) |

---

## Commands

Run `codelustrator <command> --help` for concise per-command usage.

### `codelustrator init [dir] [--force] [--no-agent]`
Scaffolds a minimal, self-contained starter project (`project.toon`, `.gitignore` ignoring `/renders/`, `palettes/default.toon`, `fonts/`, `styles/`, `art/main.toon`, plus `AGENTS.md` and `.agents/skills/codelustrator/SKILL.md`) that passes `check --strict` and `render` out of the box.
- `--force`: Overwrite an existing `project.toon` (without `--force`, exits `2`).
- `--no-agent`: Skip generating `AGENTS.md` and `.agents/skills/codelustrator/SKILL.md`.

### `codelustrator check [entry]`
Loads and evaluates the project (including real glyph text measurement) without rasterizing pixels. Emits compiler-style diagnostics (`file:line:col: error[E...]: ...`) to `stderr`.
- `[entry]`: Optional; accepts a short key from `entries:` in `project.toon`, `@art/...`, or a canonical ID (default: `entries.default`).
- `-p, --project <dir>`: Project root directory (default: `.`)
- `--param <key>=<value>`: Override a scene/template parameter (repeatable)
- `--palette <ref>`: Override active palette (e.g., `@palettes/warm-paper`)
- `--dpi <number>`: Override DPI for physical units (`mm`, `cm`, `in`, `pt`)
- `--strict`: Promote portability warnings (such as `W310` unbundled system fonts) to errors (`E312`)
- `--offline`: Forbid network fetches; require cached remote dependencies (`E324` if missing)

### `codelustrator render [entry] [-o <output.png>] [--all]`
Evaluates the entry scene(s) and writes PNG output(s) atomically (temp `.png` + rename) using ThorVG's CPU engine.
- `[entry]`: Optional; short key from `entries:` in `project.toon`, `@art/...`, or canonical ID (default: `entries.default`).
- `-o, --out <path>`: Optional explicit PNG output path. When omitted, writes to `<project>/<paths.renders>/<entry_stem>.png` (default directory: `renders/`).
- `--all`: Render every entry declared under `entries:` in `project.toon` into `<project>/<paths.renders>/<entry_key>.png` (cannot be combined with `-o` or `[entry]`).
- `--scale <factor>`: Output resolution multiplier (default: `1.0`)
- Also accepts `--project`, `--param`, `--palette`, `--dpi`, `--strict`

### `codelustrator inspect [entry]`
Evaluates the scene and writes artboard metadata, world bounding boxes, and optional named anchor coordinates cleanly to `stdout` (warnings/errors go to `stderr`).
- `--format <toon|json>`: Output format (default: `toon`, compact and parseable by `libs/toon/`)
- `--anchors`: Include the `anchors` table/array with resolved world positions
- Also accepts `--project`, `--param`, `--palette`, `--dpi`, `--strict`

### `codelustrator deps sync` / `codelustrator deps update [alias]`
Manages remote `git:` dependencies declared in `project.toon` and pinned in `codelustrator.lock`.
- `deps sync [-p/--project <dir>]`: Fetches missing direct and transitive remote dependencies into the local cache (`~/.cache/codelustrator/pkgs/` or `$CODELUSTRATOR_CACHE_DIR`) and writes `codelustrator.lock` atomically, preserving already-pinned commits.
- `deps update [alias] [-p/--project <dir>]`: Re-resolves the specified alias (or all remote dependencies if omitted) to the latest commit for its tag and updates `codelustrator.lock`.

### `codelustrator guide`
Prints the canonical, token-optimized `.toon` language, CLI, and AI-agent workflow guide to `stdout`. Embedded directly at build time by `cli/SConscript` from [skills/codelustrator/SKILL.md](../../skills/codelustrator/SKILL.md) (YAML frontmatter stripped) so CLI help and agent skills stay 100% synchronized.

---

## Examples (Flyer MVP)

```bash
# Validate the reference flyer project
./build/debug/bin/codelustrator check --project examples/flyer

# Inspect bounding boxes and named anchors in compact TOON format
./build/debug/bin/codelustrator inspect --project examples/flyer --anchors

# Compile default entry into examples/flyer/renders/concert-flyer.png
./build/debug/bin/codelustrator render --project examples/flyer

# Render a 300 DPI print variant with swapped palette and explicit output path
./build/debug/bin/codelustrator render --project examples/flyer \
  --palette @palettes/warm-paper \
  --param "title=DESIGN SUMMIT" \
  --dpi 300 \
  -o flyer_print.png

# Print the embedded AI/developer guide
./build/debug/bin/codelustrator guide
```
