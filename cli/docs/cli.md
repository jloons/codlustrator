# `codelustrator` CLI Reference (`cli/`)

## Overview

The `codelustrator` executable (`build/<mode>/bin/codelustrator`) is a thin shell over `core/` and `libs/` with zero direct third-party dependencies.

## Exit Codes

| Exit Code | Meaning |
| --- | --- |
| `0` | Command succeeded |
| `1` | Project load, schema validation, evaluation, or rendering error (compiler diagnostics printed to `stderr`) |
| `2` | CLI usage error (unknown command/flag, missing `-o`, invalid numeric flag, or `init` refusing overwrite) |

---

## Commands

### `codelustrator init [dir] [--force]`
Scaffolds a minimal, self-contained starter project (`project.toon`, `palettes/default.toon`, `fonts/`, `styles/`, `art/main.toon`) that passes `check --strict` and `render` out of the box.
- Refuses to overwrite an existing `project.toon` (exit `2`) unless `--force` is passed.

### `codelustrator check [entry]`
Loads and evaluates the project (including real glyph text measurement) without rasterizing pixels. Emits compiler-style diagnostics (`file:line:col: error[E...]: ...`) to `stderr`.
- `-p, --project <dir>`: Project root directory (default: `.`)
- `--param <key>=<value>`: Override a scene/template parameter (repeatable)
- `--palette <ref>`: Override active palette (e.g., `@palettes/warm-paper`)
- `--dpi <number>`: Override DPI for physical units (`mm`, `cm`, `in`, `pt`)
- `--strict`: Promote portability warnings (such as `W310` unbundled system fonts) to errors (`E312`)

### `codelustrator render [entry] -o <output.png>`
Evaluates the scene and writes a PNG atomically (temp `.png` + rename) using ThorVG's CPU engine.
- `-o, --out <path>` *(required)*: Output PNG file path
- `--scale <factor>`: Output resolution multiplier (default: `1.0`)
- Also accepts `--project`, `--param`, `--palette`, `--dpi`, `--strict`

### `codelustrator inspect [entry]`
Evaluates the scene and writes artboard metadata, world bounding boxes, and optional named anchor coordinates cleanly to `stdout` (warnings/errors go to `stderr`).
- `--format <toon|json>`: Output format (default: `toon`, compact and parseable by `libs/toon/`)
- `--anchors`: Include the `anchors` table/array with resolved world positions
- Also accepts `--project`, `--param`, `--palette`, `--dpi`, `--strict`

---

## Examples (Flyer MVP)

```bash
# Validate the reference flyer project
./build/debug/bin/codelustrator check --project examples/flyer

# Inspect bounding boxes and named anchors in compact TOON format
./build/debug/bin/codelustrator inspect --project examples/flyer --anchors

# Render default A5 flyer at 96 DPI (neon-night palette)
./build/debug/bin/codelustrator render --project examples/flyer -o flyer_neon.png

# Render a 300 DPI print variant with swapped palette and custom headline
./build/debug/bin/codelustrator render --project examples/flyer \
  --palette @palettes/warm-paper \
  --param "title=DESIGN SUMMIT" \
  --dpi 300 \
  -o flyer_print.png
```
