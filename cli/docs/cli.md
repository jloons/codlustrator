# `codlustrator` CLI Reference (`cli/`)

## Overview

The `codlustrator` executable (`build/<mode>/bin/codlustrator`) is a thin shell over `core/` and `libs/` with zero direct third-party dependencies. For user installation on Linux (prebuilt binary or Podman/Docker container), see [docs/install.md](../../docs/install.md) and [docs/containers.md](../../docs/containers.md).

## Exit Codes

| Exit Code | Meaning |
| --- | --- |
| `0` | Command succeeded |
| `1` | Project load, schema validation, evaluation, or rendering error (compiler diagnostics printed to `stderr`) |
| `2` | CLI usage error (unknown command/flag, conflicting flags like `--all` + `-o`, invalid numeric flag, or `init` refusing overwrite) |

---

## Commands

Run `codlustrator <command> --help` for concise per-command usage.

### `codlustrator init [dir] [--force] [--no-agent]`
Scaffolds a minimal, self-contained starter project (`project.toon`, `.gitignore` ignoring `/renders/`, `palettes/default.toon`, `styles/`, `brushes/`, `fonts/`, `assets/`, `art/main.toon`, plus `AGENTS.md` and `.agents/skills/codlustrator/SKILL.md`) that passes `check --strict` and `render` out of the box.
- `--force`: Overwrite an existing `project.toon` (without `--force`, exits `2`).
- `--no-agent`: Skip generating `AGENTS.md` and `.agents/skills/codlustrator/SKILL.md`.

### `codlustrator info [entry] [--format toon|json] [-p/--project <dir>] [--palette <ref>]`
Prints a compact, read-only project summary (valid TOON or JSON) without expanding child trees or initializing ThorVG: project `name`, `version`, `dpi`, `active_palette`, `palettes`, and per-entry (or selected `[entry]`) `ref`, `kind`, `artboard` (`width`, `height`, `clip`), `timeline` (`duration`, `loop`), top-level `node_count`, and declared `params:` (`name`, `type`, `required`, `default`). Resolves `use:` template delegations and `with:` bindings automatically.
- `[entry]`: Optional; short key from `entries:` in `project.toon`, `@art/...`, or canonical ID (omitting lists all declared entries).
- `--format <toon|json>`: Output format (default: `toon`, round-trip parseable by `libs/toon/`).
- `-p, --project <dir>`: Project root directory (default: `.`).
- `--palette <ref>`: Override active palette (e.g., `@palettes/warm-paper`).

### `codlustrator fmt [--check] [--fix-counts] [-p/--project <dir>] [files...]`
Formats `.toon` files canonically with 2-space indentation while preserving `//` comments and single blank-line grouping, and writes changes atomically (temp file + rename). Keeps strict `[N]` validation in `libs/toon/parser.cpp` unchanged and post-validates every formatted output with the strict parser.
- `--check`: Check formatting without writing files (exits `1` if any file would change or has syntax/count errors).
- `--fix-counts`: Recalculate `[N]` headers on tabular arrays, multiline single-column arrays, empty brackets `[]`, and inline primitive arrays directly from actual rows on disk.
- `-p, --project <dir>`: Project root directory to scan recursively when no `[files...]` are given (default: `.`, skipping hidden directories).
- `[files...]`: Optional explicit `.toon` file or directory paths.

### `codlustrator check [entry] [--all] [--check-bounds]`
Loads and evaluates the project (including real glyph text measurement) without rasterizing pixels. Emits compiler-style diagnostics (`file:line:col: error[E...]: ...`) to `stderr`.
- `[entry]`: Optional; accepts a short key from `entries:` in `project.toon`, `@art/...`, or a canonical ID (default: `entries.default`).
- `--all`: Validate all entries declared in `project.toon` plus every `.toon` file in the project (cannot be combined with an explicit `[entry]`).
- `--check-bounds`: Warn (`W410`, or `E410` error under `--strict`) when visible unclipped nodes extend outside the artboard, and warn (`W412`, or `E412` error under `--strict`) when wrapped `text` nodes overflow `max_height` (checked even when `artboard.clip: true`). Out-of-bounds checks are suppressed when `artboard.clip: true` and sample evenly spaced timeline timestamps (`0%`, `25%`, `50%`, `75%`, `100%`) when `timeline:` is present: emits `N410` notes for nodes that start outside and animate into view, and `W410`/`E410` annotated with exit timestamp(s) when in-view nodes leave the artboard during the timeline.
- `--time <t>`: Evaluate scene at animation timestamp `t`.
- `-p, --project <dir>`: Project root directory (default: `.`)
- `--param <key>=<value>`: Override a scene/template parameter (repeatable)
- `--palette <ref>`: Override active palette (e.g., `@palettes/warm-paper`)
- `--dpi <number>`: Override DPI for physical units (`mm`, `cm`, `in`, `pt`)
- `--strict`: Promote portability, missing-glyph, bounds, text overflow, unsupported text stroke, unused-param, and shadowed-anchor warnings (`W310`, `W311`, `W410`, `W412`, `W414`, `W415`, `W416`) to errors (`E312`, `E311`, `E410`, `E412`, `E414`, `E415`, `E416`)
- `--offline`: Forbid network fetches; require cached remote dependencies (`E324` if missing)

### `codlustrator render [entry] [-o <output.png|output.gif>] [--all] [--time <t>] [--fps <N>] [--frames-dir <dir>] [--storyboard <cols>x<rows>]`
Evaluates the entry scene(s) and writes PNG, animated GIF, PNG frame-sequence, or contact-sheet storyboard outputs atomically (temp file + rename) using ThorVG's CPU engine.
- `[entry]`: Optional; short key from `entries:` in `project.toon`, `@art/...`, or canonical ID (default: `entries.default`).
- `-o, --out <path>`: Optional explicit `.png` or `.gif` output path. When omitted, writes to `<project>/<paths.renders>/<entry_stem>.png` (or `_storyboard.png` / `.gif`).
- `--all`: Render every entry declared under `entries:` in `project.toon` into `<project>/<paths.renders>/<entry_key>.png` (cannot be combined with `-o`, `[entry]`, `--fps`, `--frames-dir`, or `--storyboard`).
- `--time <t>`: Evaluate and render a single animation frame at timestamp `t` (e.g., `0.5s`, `500ms`; cannot be combined with `--fps`, `--frames-dir`, or `--storyboard`).
- `--fps <N>`: Frame rate for GIF or PNG frame-sequence export (default: `30` when exporting `.gif` or `--frames-dir`).
- `--frames-dir <dir>`: Export animation as numbered PNG frames (`frame_0001.png`, ...).
- `--storyboard <cols>x<rows>`: Sample `cols * rows` evenly spaced frames across `timeline.duration` onto a single contact-sheet PNG with 1px cell borders and timestamp badges (`0.00s`, ...).
- `--scale <factor>`: Output resolution multiplier (default: `1.0`)
- `--debug-anchors`: Overlay node bounding boxes, anchor crosshairs, and `id.anchor` labels
- `--debug-mesh`: Overlay `polymesh` triangle/N-gon wireframes and vertex ID labels
- `--debug-grid [step]`: Overlay coordinate grid and ruler ticks (default: `50px`, supports `100` or `100px`)
- Also accepts `--project`, `--param`, `--palette`, `--dpi`, `--strict`, `--offline`

### `codlustrator inspect [entry]`
Evaluates the scene and writes artboard metadata, dot-qualified hierarchical world bounding boxes, optional transform/paint details, and optional named anchor coordinates cleanly to `stdout` (warnings/errors go to `stderr`).
- `--format <toon|json>`: Output format (default: `toon`, compact and parseable by `libs/toon/`)
- `--anchors`: Include the `anchors` table/array with resolved world positions and qualified node IDs
- `--details`: Include decomposed local `rotate`, `scale_x`, `scale_y`, evaluated `fill`/`stroke` summaries, `path_sample` (`sample_x`, `sample_y`, `tangent_deg`) on `pattern` (`mode: path`) children, `line_advance_px` on `text` nodes, and `path_length`/`path_overflow` (`mode`, `clipped`) on curved `text.path` nodes
- `--depth <N>`: Limit node tree traversal depth (`1` = top-level scene nodes only)
- `--filter <glob>`: Filter nodes and anchors by glob (`*`, `?`) or prefix on qualified node IDs
- `--summary`: Collapse expanded children of `pattern`, `polymesh`, and `use` nodes into their parent row with a `children` count
- `--check-bounds`: Emit `W410` warnings (`E410` errors under `--strict`) for visible unclipped nodes outside the artboard (respects `artboard.clip: true` and timeline animation entrances via `N410`) and `W412` warnings (`E412` errors under `--strict`) for wrapped `text` nodes that overflow `max_height` (checked even when `artboard.clip: true`)
- `--time <t>`: Evaluate scene at animation timestamp `t` (e.g., `0.5s`, `500ms`)
- Also accepts `--project`, `--param`, `--palette`, `--dpi`, `--strict`, `--offline`

### `codlustrator bake [entry] -o <out.toon>`
Evaluates the target scene (or subtree `--node <qualified_id>`) at `--time <t>`, flattens deformed shapes, splines, composed segments, and expanded patterns into compact normalized cubic Bézier `type: path` nodes (`d: "M ... C ... Z"`), strips `deform:`, and writes standalone round-trip parseable `.toon` output atomically. Always requires `-o`/`--out`, never mutates source `.toon` files in-place, and prints only a concise summary line to `stdout`. By default, preserves modular component boundaries (`use:` and multi-instance `pattern:` items) as deduplicated, self-contained `kind: component` files under `<out_stem>/` referenced via relative `./` imports.
- `-o, --out <path>`: Output baked `.toon` file path (required)
- `--node <qualified_id>`: Bake a single node or subtree as a standalone `kind: component`
- `--bake-strokes`: Materialize expanded brush strokes into concrete filled `type: path` nodes
- `--flat`: Emit a single monolithic `.toon` file instead of modular component files (mutually exclusive with `--keep-refs`)
- `--keep-refs`: Opt-in: preserve original `type: use` references (`@art/...`) for subcomponents proven unmodified by deformers, overrides, or dynamic subtrees (mutually exclusive with `--flat`)
- `--time <t>`: Evaluate scene at animation timestamp `t` before baking
- Also accepts `--project`, `--param`, `--palette`, `--dpi`, `--strict`, `--offline`

### `codlustrator brushes [options]`
Lists canonical brush mediums, tags (including project and dependency `custom_tags`, which also work with `--tag`), and matching built-in `@std/brushes/*`, local `brushes/`, and dependency brushes (with variant counts and `recommended_width`) in TOON or JSON.
- `--tag <tag>`: Filter brushes by tag (repeatable; requires all specified tags)
- `--medium <medium>`: Filter brushes by canonical medium (`ink`, `pen`, `marker`, `pencil`, `charcoal`, `paint`, `pastel`, `geometric`)
- `-p, --project <dir>`: Optional project root directory (auto-loads `./project.toon` when present and also scans resolved `deps:`)
- `--format <toon|json>`: Output format (default: `toon`)

### `codlustrator deps sync` / `codlustrator deps update [alias]`
Manages remote `git:` dependencies declared in `project.toon` and pinned in `codlustrator.lock`.
- `deps sync [-p/--project <dir>]`: Fetches missing direct and transitive remote dependencies into the local cache (`~/.cache/codlustrator/pkgs/` or `$CODLUSTRATOR_CACHE_DIR`) and writes `codlustrator.lock` atomically, preserving already-pinned commits.
- `deps update [alias] [-p/--project <dir>]`: Re-resolves the specified alias (or all remote dependencies if omitted) to the latest commit for its tag and updates `codlustrator.lock`.

### `codlustrator guide`
Prints the canonical, token-optimized `.toon` language, CLI, and AI-agent workflow guide to `stdout`. Embedded directly at build time by `cli/SConscript` from [skills/codlustrator/SKILL.md](../../skills/codlustrator/SKILL.md) (YAML frontmatter stripped) so CLI help and agent skills stay 100% synchronized.

### `codlustrator schema [topic]`
Prints the live `.toon` schema and CLI reference compiled into the binary directly from `SchemaRegistry` and `CliRegistry`. Omit `[topic]` for an overview, or pass a topic (`text`, `rect`, `effects`, `gradients`, `style`, `cli`, `expr`, ...) for full field tables.

## Auto-Generated CLI Reference Table

<!-- BEGIN GENERATED: CLI_REFERENCE -->
| Command | Usage | Options | Purpose |
| --- | --- | --- | --- |
| `init` | `codlustrator init [dir] [--force] [--no-agent]` | `--force`, `--no-agent` | Scaffold a starter project (with .gitignore & agent skill) |
| `info` | `codlustrator info [entry] [--format toon|json] [-p/--project <dir>] [--palette <ref>]` | `--format`, `--project`, `--palette` | Inspect project metadata, entries, palettes, and declared params |
| `fmt` | `codlustrator fmt [--check] [--fix-counts] [-p/--project <dir>] [files...]` | `--check`, `--fix-counts`, `--project` | Format .toon files (2-space indent, optional --fix-counts) |
| `check` | `codlustrator check [entry] [options]` | `--all`, `--check-bounds`, `--time`, `--project`, `--param`, `--palette`, `--dpi`, `--strict`, `--offline` | Validate project schemas, imports, params, and anchors |
| `render` | `codlustrator render [entry] [options]` | `--out`, `--all`, `--time`, `--fps`, `--frames-dir`, `--storyboard`, `--scale`, `--debug-anchors`, `--debug-mesh`, `--debug-grid`, `--project`, `--param`, `--palette`, `--dpi`, `--strict`, `--offline` | Compile entry scene(s) to PNG, GIF, frames, or storyboard |
| `inspect` | `codlustrator inspect [entry] [options]` | `--format`, `--anchors`, `--details`, `--depth`, `--filter`, `--summary`, `--check-bounds`, `--time`, `--project`, `--param`, `--palette`, `--dpi`, `--strict`, `--offline` | Print evaluated bounding boxes, details, and anchors (TOON/JSON) |
| `bake` | `codlustrator bake [entry] -o <out.toon> [options]` | `--out`, `--node`, `--bake-strokes`, `--flat`, `--keep-refs`, `--time`, `--project`, `--param`, `--palette`, `--dpi`, `--strict`, `--offline` | Bake deformed/parametric scene or subtree to modular .toon |
| `brushes` | `codlustrator brushes [options]` | `--tag`, `--medium`, `--project`, `--format` | Discover @std/brushes/*, local brushes/, and deps brushes |
| `deps` | `codlustrator deps <sync|update> [alias] [-p/--project <dir>]` | `--project` | Sync or update remote Git dependencies and lockfile |
| `guide` | `codlustrator guide` | — | Print compact .toon language & AI workflow guide |
| `schema` | `codlustrator schema [topic]` | — | List schema topics (no args) or print live field tables |
<!-- END GENERATED: CLI_REFERENCE -->

---

## Examples (Flyer MVP)

```bash
# Validate the reference flyer project
./build/debug/bin/codlustrator check --project examples/flyer

# Inspect bounding boxes and named anchors in compact TOON format
./build/debug/bin/codlustrator inspect --project examples/flyer --anchors

# Compile default entry into examples/flyer/renders/concert-flyer.png
./build/debug/bin/codlustrator render --project examples/flyer

# Render a 300 DPI print variant with swapped palette and explicit output path
./build/debug/bin/codlustrator render --project examples/flyer \
  --palette @palettes/warm-paper \
  --param "title=DESIGN SUMMIT" \
  --dpi 300 \
  -o flyer_print.png

# Print the embedded AI/developer guide
./build/debug/bin/codlustrator guide

# Inspect an animated articulated rig at t=0.5s and export as GIF or PNG sequence
./build/debug/bin/codlustrator inspect --project examples/rig --time 0.5s --anchors
./build/debug/bin/codlustrator render --project examples/rig --fps 15 -o waving-arm.gif
./build/debug/bin/codlustrator render --project examples/rig --fps 10 --frames-dir frames/
```
