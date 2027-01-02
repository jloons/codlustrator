---
name: codlustrator
description: Author, validate, inspect, and render declarative multi-file vector illustrations using the codlustrator CLI and .toon format. Use when creating or editing codlustrator projects, templates, palettes, components, or SVG-alternative vector artwork.
---

# codlustrator — Vector Graphics as Code Guide

Use **codlustrator** to build modular, parameterized, Git-friendly 2D vector illustrations and animations, and render them to PNG, animated GIF, PNG frame sequences, or contact-sheet storyboards via ThorVG.

## Locating & Running the CLI

Never assume `codlustrator` is preinstalled globally in `PATH`. Resolve the executable in this order:

1. **System / user `PATH` (`~/.local/bin/codlustrator` native binary or container wrapper):** `command -v codlustrator`
2. **Local engine build (if working inside the engine repo):** `./build/release/bin/codlustrator` or `./build/debug/bin/codlustrator`
3. **Container image (Podman or Docker, no host install required):**
   ```bash
   # Podman
   podman run --rm -v "$PWD:$PWD" -w "$PWD" \
     -v "${HOME}/.cache/codlustrator:/codlustrator-cache" \
     -e CODLUSTRATOR_CACHE_DIR=/codlustrator-cache \
     ghcr.io/jloons/codlustrator:latest <subcommand> [args...]

   # Docker (Linux UID-safe)
   docker run --rm -u "$(id -u):$(id -g)" -e HOME=/tmp \
     -v "$PWD:$PWD" -w "$PWD" \
     -v "${HOME}/.cache/codlustrator:/codlustrator-cache" \
     -e CODLUSTRATOR_CACHE_DIR=/codlustrator-cache \
     ghcr.io/jloons/codlustrator:latest <subcommand> [args...]
   ```
   *(If a project uses local `deps:` outside `$PWD`, mount the shared parent directory via `CODLUSTRATOR_ROOT=<parent>` with the wrapper or adjust `-v <parent>:<parent>`.)*
4. **Linux user installer (if missing):**
   ```bash
   # Native user binary (~/.local/bin/codlustrator; requires host `git` for remote `git:` deps)
   curl -fsSL https://raw.githubusercontent.com/jloons/codlustrator/main/scripts/install.sh | bash
   # Or container-backed wrapper (Podman/Docker):
   curl -fsSL https://raw.githubusercontent.com/jloons/codlustrator/main/scripts/install.sh | bash -s -- --container
   ```

## Recommended AI & Developer Workflow

Always iterate in this tight feedback loop instead of guessing coordinates:

1. **Discover** project entries/params, live schema fields, or CLI flags anytime without guessing:
   ```bash
   codlustrator info [-p <dir>] [entry] [--format json]
   codlustrator schema [topic]   # e.g. text, gradients, effects, pattern, polymesh, timeline, cli
   ```
2. **Edit** small `.toon` files (`palettes/`, `styles/`, `brushes/`, `fonts/`, `assets/`, `art/`), optionally running `codlustrator fmt --fix-counts` to canonicalize 2-space indent and recalculate `[N]` table row counts.
3. **Validate** syntax, strict schemas (`E220`), imports, params, bounds, and anchor cycles:
   ```bash
   codlustrator check [--project <dir>] [--all] [--check-bounds] [--strict]
   ```
4. **Inspect** computed pixel bounding boxes, transform/paint details, and resolved anchors in compact TOON:
   ```bash
   codlustrator inspect [--project <dir>] --summary --anchors [--details] [--depth 2] [--filter "*.eye*"] [--check-bounds]
   ```
   Use `--summary` on `pattern`/`polymesh`/`use`-heavy scenes to collapse expanded children into parent rows with `children` counts, and `--depth`/`--filter` to zoom into specific subtrees.
5. **Render** to `<renders_dir>/<entry>.png` (or `-o <file.png>`, `--storyboard 4x2`, `--fps 15`) and visually verify (optionally with non-invasive `--debug-grid [step]`, `--debug-anchors`, or `--debug-mesh` overlays):
   ```bash
   codlustrator render [--project <dir>] [entry] [-o out.png] [--debug-grid 50] [--debug-anchors] [--debug-mesh]
   ```

## CLI Quick Reference

<!-- BEGIN GENERATED: CLI_REFERENCE -->
| Command | Usage | Options | Purpose |
| --- | --- | --- | --- |
| `init` | `codlustrator init [dir] [--force] [--no-agent]` | `--force`, `--no-agent` | Scaffold a starter project (with .gitignore & agent skill) |
| `info` | `codlustrator info [entry] [--format toon|json] [-p/--project <dir>] [--palette <ref>]` | `--format`, `--project`, `--palette` | Inspect project metadata, entries, palettes, and declared params |
| `fmt` | `codlustrator fmt [--check] [--fix-counts] [-p/--project <dir>] [files...]` | `--check`, `--fix-counts`, `--project` | Format .toon files (2-space indent, optional --fix-counts) |
| `check` | `codlustrator check [entry] [options]` | `--all`, `--check-bounds`, `--time`, `--project`, `--param`, `--palette`, `--dpi`, `--strict`, `--offline` | Validate project schemas, imports, params, and anchors |
| `render` | `codlustrator render [entry] [options]` | `--out`, `--all`, `--time`, `--fps`, `--frames-dir`, `--storyboard`, `--scale`, `--debug-anchors`, `--debug-mesh`, `--debug-grid`, `--project`, `--param`, `--palette`, `--dpi`, `--strict`, `--offline` | Compile entry scene(s) to PNG, GIF, frames, or storyboard |
| `inspect` | `codlustrator inspect [entry] [options]` | `--format`, `--anchors`, `--details`, `--depth`, `--filter`, `--summary`, `--check-bounds`, `--time`, `--project`, `--param`, `--palette`, `--dpi`, `--strict`, `--offline` | Print evaluated bounding boxes, details, and anchors (TOON/JSON) |
| `bake` | `codlustrator bake [entry] -o <out.toon> [options]` | `--out`, `--node`, `--bake-strokes`, `--time`, `--project`, `--param`, `--palette`, `--dpi`, `--strict`, `--offline` | Bake deformed/parametric scene or subtree to standalone .toon |
| `brushes` | `codlustrator brushes [options]` | `--tag`, `--medium`, `--project`, `--format` | Discover @std/brushes/*, local brushes/, and deps brushes |
| `deps` | `codlustrator deps <sync|update> [alias] [-p/--project <dir>]` | `--project` | Sync or update remote Git dependencies and lockfile |
| `guide` | `codlustrator guide` | — | Print compact .toon language & AI workflow guide |
| `schema` | `codlustrator schema [topic]` | — | List schema topics (no args) or print live field tables |
<!-- END GENERATED: CLI_REFERENCE -->

Exit codes: `0` success, `1` project/schema/eval/render error (`file:line:col` on `stderr`), `2` CLI usage error.

## Project Layout (`project.toon`)

```toon
// Project manifest
name: my-illustration
version: 0.1.0

paths:
  art: art
  palettes: palettes
  styles: styles
  brushes: brushes
  fonts: fonts
  assets: assets
  renders: renders

defaults:
  dpi: 96
  palette: @palettes/default

deps:
  // Local paths or remote Git tags/commits (pinned in codlustrator.lock via `deps sync`)
  // icons: ../shared-icons
  // brand: git:github.com/acme/brand-tokens@v1.0.0

entries:
  default: @art/main
```

- **Schema dirs:** `palettes/`, `styles/`, `brushes/`, `fonts/` hold single-entity or tabular collection `.toon` files.
- **Asset dir (`assets/` default):** PNG, JPEG, and SVG media referenced via `@assets/<path>` (strict containment, `E321` on escape).
- **Graphic dir (`art/` default):** free nested folder tree of `kind: scene | template | component` files.
- **Output dir (`renders/` default):** generated PNG/GIF/storyboard renders (gitignored).

## TOON Syntax Rules

- **Spaces only:** never use tabs (`E101`).
- **Comments:** `//` at line start (after indentation) or preceded by a space outside double quotes. Never conflicts with `#RRGGBB` hex colors or `https://...` URLs.
- **Tabular arrays:** `colors[3]{id,value}:` followed by exactly `3` comma-separated rows (quote cells containing commas).
- **Inline arrays & objects:** `[50%, 100%]`, `[0px, -12mm]`, `{ color: $palette.accent, width: 2px }`, `{ socket_name: [50%, 50%] }`.
- **Sequence lists:** `- id: card` followed by aligned sibling fields; block lists under a key (e.g. `effects:`) must be indented deeper than that key.
- **Strict validation:** Unknown property keys in any `.toon` file fail `check` with `E220` (with suggestions). Unknown `style:` refs (`E311`), unknown `with:` params (`E406`), and invalid `timeline.tracks` targets (`E218`) also fail `check`.

## Coordinates, Units & Pure Expressions

- **Origin:** top-left `(0, 0)`, `+X` right, `+Y` down. Canonical unit: `px`.
  - **Circles & ellipses:** `(x, y)` is the **top-left of the bounding box** (`2r×2r` / `2rx×2ry`), NOT the center. To center a circle at `(cx, cy)`, use `x: "cx - r", y: "cy - r"` or `pin: { self: center, target: artboard.center }`.
- **Physical units (converted via `dpi`):** `mm`, `cm`, `in`, `pt` (plus font-relative `em` in `line_height`).
- **Relative `%`:** `x/width/rx` -> ref width; `y/height/ry` -> ref height; `r/stroke.width` -> normalized diagonal (so `radial.r: 50%` = center-to-edge radius); `anchors:` -> element's own bounding box.
  - **Rule:** Root `artboard` `width`/`height` CANNOT use `%` (`E305`). Inside an unsized `group`, `%` resolves against the nearest bounded ancestor.
- **Expressions:** `+`, `-`, `*`, `/`, `%`, `==`, `!=`, `<`, `<=`, `>`, `>=`, literal-`0` identity (`0 - $rx`, `0 - $ang`), `pi`, `$param`, `$palette.<color>`, `$artboard.w`, `$artboard.h`, `$parent.w`, `$parent.h`, `@palettes/<id>.<color>`, math (`min`, `max`, `clamp`, `abs`, `round`, `floor`, `ceil`, `lerp`, `sin`, `cos`, `tan`, `sqrt`, `pow`, `atan2`), conditionals/cycling (`if(cond, a, b)`, `choose(idx, v0, v1, ...)`), color (`rgb`, `rgba`, `hsl`, `alpha`, `darken`, `lighten`, `mix`). Use bare `$var` as a full-value ref (e.g. `d: $my_path`); inside strings (`text.content`, `path.d`, `pattern.path`, `text.path`, `image.src`, `fill.src`, `stroke.brush`, `clip:`, `path.segments[].ref`, `deform[].guide`), embed expressions with `"${expr}"` (single-variable `"${var}"` omits `$`, compound expressions require `$` like `"${$w * 2}"`; `Length` values automatically strip `px` inside SVG path strings).

## Primitives & Paths

Node `type` values across three tiers:
- **Basic Primitives:** `rect`, `circle`, `ellipse`, `line`, `polygon`, `path`, `text`, `image`.
- **Structural Nodes:** `group`, `use`, `slot`.
- **Compound / Generative Nodes:** `pattern` (CAD-style `linear`/`polar`/`grid`/`path`/`items`, plus hybrids `items`+`path` with `t`/`offset` columns and `polar`+`items`, with `$i`/`$kept_i`/`$count`/`$t`/`$step_x`/`$step_y`/`$angle`/`$row`/`$col`/`$item.*`, `skip`, `overrides` including `origin`/`scale_x`/`scale_y`/`ref`, deterministic organic jitter `jitter_x`/`jitter_y`/`jitter_rotate`/`jitter_scale`/`seed`, `align_origin`/`anchor`, cap `4096` `E407`, real children `<id>.0`, ...; in `mode: path`, specify exactly one of `count`, scalar `step: <Length>`, or explicit `offsets: [...]`, optional `spacing_ease:` for `count`/`step`; `end_offset` is absolute from path start and supports `%` like `90%` or `"100% - 24px"`; `align_rotation` uses `0deg = +X`, path tangent, or polar `angle + 90deg`) and `polymesh` (shared `vertices[M]{id,x,y}:` + watertight N-gon `faces[N]{vertices,fill,...}:` with **space-separated** vertex IDs `"v1 v2 v3"`, `E222`, inherits node-level `style:` onto all faces e.g. `stroke: { color: fill, width: 1.0px }` to seal AA seams — increase slightly on dark backgrounds, animatable `vertices.<vid>.x/y`).

- **Typography & Curved Text (`type: text` & `styles/`):**
  - Multi-line layout: `text_align: left|center|right`, `max_width`, `max_height` (`--check-bounds` flags overflows as `W412` / `E412` under `--strict`), `wrap: none|word|character|smart|ellipsis`, `line_height` (bare `Number` multiplies native `hhea` advance, default `1.0`; `px`/`mm`/`pt`/`em` sets explicit advance and animates across compatible units), `text_box: cap|ascent|tight` (default `cap`, trimming `hhea.ascent - capHeight` dead space above capitals while keeping bounds/anchors synced), `letter_spacing` (**advance multiplier, default `1.0` = normal, NOT additive**), `italic` (`true`/`false` or `0.0..0.5`). Missing glyphs in a font's SFNT `cmap` emit `W311` (`E311` under `--strict`).
  - Curved `text_path`: `path: "M ... A ..."` (or live `#path_id`), `start_offset: 50%` (animatable), `text_align`, `side: left|right`, `path_overflow: clip|wrap|extend`, `text_baseline: alphabetic|middle|top|bottom` (default `alphabetic`), and animatable `baseline_offset: <Length>` (`+` shifts upward above path; `%` resolves to font size; both inheritable via `styles/`).
- **Transforms & Strokes:** `origin: center | <custom_anchor> | [50%, 50%] | $pt` sets local pivot for `rotate`/`scale` (accepts built-in keywords and custom node/component `anchors:`); `scale:` sets uniform scaling (animatable); `stroke.color: fill` inherits the node's solid `fill` color. Advanced stroke controls (inheritable via `styles/`): `miter_limit` (default `4.0`), `order: over|under` (default `over`), `align: center|inside|outside|left|right` (default `center`), and animatable `trim_start`/`trim_end` (`0%`–`100%` or `px`; warns `W414` on `text`).
- **Brushes & Brush Libraries (`brushes/`, `@std/brushes/*`, `codlustrator brushes`):** Reference curated built-in brushes (`@std/brushes/<id>`, listed in the auto-generated `SCHEMA_REFERENCE` below), local `brushes/` (`@brushes/<id>`, `kind: brush | brush_collection | brush_group`), or dependency packs (`@<dep>/brushes/<id>`) via `stroke.brush`. Use `brush_seed` for deterministic flicker-free variation across organic `variants:` or `brush_variant`/`brush_index` expressions (`$i`, `$t`, `$time`, `params:`; e.g., `"floor($time * 8)"` for line boil). Discover canonical `medium:`/`tags:` via `codlustrator brushes [--tag <tag>] [--medium <medium>] [--project <dir>] [--format toon|json]`, inspect schemas via `codlustrator schema brush`, and materialize expanded ribbons into filled `path` nodes via `codlustrator bake --bake-strokes`.
- **Gradients (`fill`, `artboard.background`, `styles/`, and `linear`/`radial`/`conic` on `stroke.color`):**
  - `linear`: `angle` (or `from: [x1, y1]` + `to: [x2, y2]`), `spread: pad|reflect|repeat`, `stops[N]{offset,color}:`.
  - `radial`: `center: [cx, cy]`, scalar `r` **or** elliptical `rx` + `ry` (with optional `angle`, `%` of width/height, mutually exclusive with `r`), optional `focal: [fx, fy]`, `fr`, `spread`, `stops[N]{offset,color}:`.
  - `conic`: `center: [cx, cy]`, `angle`, `stops[N]{offset,color}:`.
  - `freeform` (arbitrary color nodes): `power`, optional `background`, `points[N]{x,y,color,weight,radius}:`.
  - `mesh` (`rows × cols` deformable grid): `rows`, `cols`, `interpolation: smooth|linear`, `points[R*C]{x,y,color}:`.
- **Images & Shape Frames (`@assets/<path>` or `@<dep>/assets/<path>` for PNG/JPEG/SVG):**
  - Standalone `type: image`: `src`, optional `width`/`height` (giving only one axis preserves aspect ratio automatically), `fit: contain|cover|stretch`, `align: center|top-left|...|[ax, ay]`, `filter: bilinear|nearest`.
  - Image-filled shape frame: `fill: { type: image, src: @assets/photo.jpg, fit: cover, align: center|[50%, 50%], offset: [0px, 0px], scale: 1.0, rotate: 0deg, filter: bilinear }` on any shape (`rect`, `circle`, `ellipse`, `polygon`, `path`) or `text` — clips to the shape and draws `stroke` (including `dash: [10px, 6px]` and `dash_offset`) on top.
- **Clipping, Masking, Blend Modes & Effects:**
  - Group clip: `type: group` with `width`, `height`, optional `rx`/`ry`, `clip: true`.
  - Vector `clip:`: `{ type: rect|circle|ellipse|polygon|path, ... }` in node-local space (animatable if given an `id:`), **or live reference `clip: #<node_path>`** (e.g., `clip: #hair_base`, `clip: #character.skin_base`) clipping to the target shape's evaluated world-space fill silhouette (tracking transforms, animations, and deformers; rejects unknown targets `E405`, non-shape targets `E222`, and cycles `E404`).
  - Compound `path` fill rule: `fill_rule: nonzero | evenodd` (default `nonzero`; inheritable via `styles/`, preserved across `deform:` and `clip: #node_id`).
  - Procedural pattern fills (`fill`, `text`, `artboard.background`, `styles/`, `pattern.overrides`, `polymesh`):
    - `halftone`: `color`, optional `background`, `spacing` (default `8px`), `angle` (`45deg`), `shape: circle|diamond|square`, uniform `radius` (`%` of `spacing`, default `25%`) **or** fade (`radius_from` + `radius_to` with `fade: linear` + `fade_angle`/`from`+`to`, or `fade: radial` + `center`/`fade_r`).
    - `hatch`: `color`, optional `background`, `spacing` (`8px`), `line_width` (`1.5px`), `angle` (`45deg`), optional `cross_angle`, deterministic `jitter`, `seed`.
  - `mask:`: `{ method: alpha|inv-alpha|luma|inv-luma|add|subtract|intersect|difference|lighten|darken, node: { ... } }`.
  - `blend:`: `normal`, `multiply`, `screen`, `overlay`, `darken`, `lighten`, `color-dodge`, `color-burn`, `hard-light`, `soft-light`, `difference`, `exclusion`, `hue`, `saturation`, `color`, `luminosity`, `add`.
  - `effects:` (ordered list, inheritable via `styles/`): `drop_shadow`, `inner_shadow`, `outer_glow` (`color: self` or color), `inner_glow`, `blur` (`sigma`, `direction: both|horizontal|vertical`), `grain` (`amount`, `scale`, `monochrome: true|false`, `blend: overlay|soft-light|multiply`, animatable `seed`).
- **Character Shading Recipe (`clip: #base` + Stage 18 Outline):**
  ```toon
  kind: scene
  artboard: { width: 400px, height: 400px }
  nodes:
    - id: hair_base
      type: path
      fill_rule: evenodd
      d: "M 100 80 C 180 40 280 40 300 180 L 120 200 Z"
      fill: #4b3b6e
    - id: hair_shading
      type: group
      clip: #hair_base
      effects:
        - type: grain
          amount: 0.12
          scale: 1.5
          blend: overlay
          seed: 7
      nodes:
        - id: screentone
          type: rect
          width: 400px
          height: 400px
          fill: { type: halftone, color: #24193d, spacing: 6px, radius_from: 42%, radius_to: 8%, fade_angle: 90deg }
    - id: hair_outline
      type: path
      segments: [{ ref: "#hair_base" }]
      stroke: { brush: @std/brushes/gpen, width: 3px, color: #151020 }
  ```
- **Parametric Paths, Shared Segments, Live `#path_id` Refs & Deformers (`codlustrator schema path` / `deform`):**
  - `path` supports 4 mutually exclusive geometry modes (`E212` if mixed): `d:`, `commands:`, `points[N]{id,x,y,in_x,in_y,out_x,out_y}:` (`curve: smooth|polyline`, `closed: true|false`, relative handle offsets `in_*`/`out_*` where `0px, 0px` gives a sharp cusp, animatable via `points.<pid>.*`), and `segments:` (`[{ ref: #path_id|$var, reverse: true|false, range: [start, end] }]`, `closed: true|false`) for watertight shared curved borders.
  - **Live `#path_id` references:** `pattern.path`, `text.path`, `path.segments[].ref`, and `deform[].guide` accept `#<node_path>` (including `visible: false` guides and forward references), evaluated dynamically at `time_sec` with `E404` cycle detection.
  - **Time variables:** read-only `$time` (seconds) and `$progress` (`0..1` timeline phase) are available in all expressions.
  - **`deform:` stack** (on `path`, `rect`, `circle`, `ellipse`, `line`, `polygon`, `polymesh`, `group`, `use`): `sway`, `wave`, `bend`, `bulge`, `taper`, `twist`, `skew`, `roughen`, `lattice` (`rows`, `cols`, `interpolation: smooth|linear`, `points[R*C]{id,x,y}:`), `pins` (MLS Puppet Warp `pins[N]{id,rest_x,rest_y,x,y,radius,weight,rotate}:`), and `spine` (`guide: #path_id`, `rest_axis: x|y`, `stretch: true|false`). All parameters & control points/pins are animatable via `deform[i].*`.
  - **Non-destructive baking:** `codlustrator bake [entry] [--node <qualified_id>] [--time <t>] -o <out.toon>` writes a standalone `kind: scene` or `kind: component` with deformed/parametric shapes flattened to compact cubic `type: path` (`d:`) and `deform:` stripped (never mutates source files).
- Fonts (`fonts/*.toon`): `source: file` (`path:` relative to project root, e.g. `fonts/MyFont.ttf`, fully portable) or `source: system` (`family`, `weight`, emits `W310` warning, error under `--strict`).

## Composition, Templates & Named Anchors

- Declare typed parameters under `params:` (see `ParamType`s in `SCHEMA_REFERENCE` below) with optional `default:`, and private sequential constants under `vars:` (scalars, `[x, y]` points usable via `$pt`/`$pt.x`/`$pt.y`, and quoted static or interpolated strings such as reusable SVG paths `"M 0 ${$y0} ..."` usable via `$var` in `path.d`, `pattern.path`, `text.path`, `text.content`, `image.src`, `fill.src`, `stroke.brush`, `clip:`, `path.segments[].ref`, and `deform[].guide`).
- Instantiate with `use:` / `with:` / `slots:` (top-level scene delegating to a template, or `type: use` node with `ref:`). On `use` nodes, `(x, y)` is the unscaled bounding-box top-left and `origin: center` sets only the `rotate`/`scale` pivot (use `pin:` to center at a point).
- Built-in anchors on every node and `artboard`: `origin`, `top-left`, `top-center`, `top-right`, `center-left`, `center`, `center-right`, `bottom-left`, `bottom-center`, `bottom-right`, plus custom `anchors: { socket_name: [x, y] }` (on `component`, `bounds: auto` derives local bounds tightly from child geometry; `[x, y]` resolves relative to `local_bounds` top-left — use `[50%, 50%]` for center). Avoid `_` vs `-` collisions with built-ins (`W416`/`E416`) and remove unused `params:` (`W415`/`E415`).
- **Global cross-subtree anchors:** `artboard.<anchor>` works at any depth; targets resolve lexically upward (`backdrop.floor_center`) or via qualified paths (`cat.body.neck_socket`).
- **`pin`** (position-only layout): aligns `self` anchor to `<target>.<anchor>` + optional `offset: [dx, dy]` without inheriting target rotation/scale.
- **`attach`** (rigid joint): inherits target's full translation, rotation, and scale at `<target>.<anchor>`.
- Circular anchor dependencies are rejected (`E404`).

## Timelines & Keyframe Animation

Add a `timeline:` block to any `kind: scene` or `kind: template` file to animate properties over time (automatically driving `attach` rigs):

```toon
timeline:
  duration: 2.0s
  loop: true
  tracks:
    - target: upper_arm.rotate
      keyframes[3]{time,value,ease}:
        0.0s,-20deg,"cubic(0.42, 0, 0.58, 1)"
        1.0s,-65deg,"cubic(0.42, 0, 0.58, 1)"
        2.0s,-20deg,linear
```

<!-- BEGIN GENERATED: ANIMATABLE_REFERENCE -->
| Category | Target Properties (Timeline Tracks) | Interpolation |
| --- | --- | --- |
| Transform & Opacity | `x`, `y`, `rotate`, `scale`, `scale_x`, `scale_y`, `opacity` | Linear in resolved `px` / degrees / scalar after easing |
| Geometry | `width`, `height`, `rx`, `ry`, `r` | Linear in resolved `px` after easing |
| Stroke | `stroke.color`, `stroke.width`, `stroke.dash_offset`, `stroke.trim_start`, `stroke.trim_end` | RGBA color / resolved `px` or `%` after easing |
| Text | `line_height`, `letter_spacing`, `start_offset`, `baseline_offset` | Resolved `px` / scalar after easing |
| Solid & Gradient Paint | `fill`, `fill.angle`, `fill.from.x/y`, `fill.to.x/y`, `fill.center.x/y`, `fill.r`, `fill.rx`, `fill.ry`, `fill.fr`, `fill.focal.x/y`, `fill.stops[i].offset`, `fill.stops[i].color`, `fill.points[i].x`, `fill.points[i].y`, `fill.points[i].color`, `fill.points[i].weight`, `stroke.color.<angle/from/to/center/r/rx/ry/focal/fr/stops[i].*>` | RGBA color / resolved `px` / degrees / scalar |
| Image Fill | `fill.offset_x`, `fill.offset_y`, `fill.scale`, `fill.rotate` (offset sub-targets for static `offset: [dx, dy]`) | Resolved `px` / scalar / degrees |
| Procedural Fills (`halftone`, `hatch`) | `fill.color`, `fill.background`, `fill.spacing`, `fill.angle`, `fill.radius`, `fill.radius_from`, `fill.radius_to`, `fill.fade_angle`, `fill.line_width`, `fill.cross_angle` | Resolved `px` / `%` (of `spacing`) / degrees / RGBA |
| Effects | `effects[i].color`, `effects[i].opacity`, `effects[i].angle`, `effects[i].distance`, `effects[i].blur`, `effects[i].sigma`, `effects[i].offset_x`, `effects[i].offset_y`, `effects[i].amount`, `effects[i].scale`, `effects[i].seed` (offset sub-targets for static `offset: [dx, dy]`) | Resolved `px` / scalar / RGBA / degrees / int |
| Patterns (`pattern`) | `radius`, `start_angle`, `sweep`, `start_offset`, `end_offset`, `step_x`, `step_y`, `<pattern_id>.<index>.<prop>` (step sub-targets for static `step: [dx, dy]`) | Resolved `px` / degrees / per-instance property |
| PolyMesh (`polymesh`) | `vertices.<vid>.x`, `vertices.<vid>.y` | Watertight shared vertex `px` coordinates |
| Path Points (`path`) | `points.<pid>.x`, `points.<pid>.y`, `points.<pid>.in_x`, `points.<pid>.in_y`, `points.<pid>.out_x`, `points.<pid>.out_y` | Control point & relative handle `px` coordinates |
| Deformers (`deform`) | `deform[i].amplitude`, `deform[i].power`, `deform[i].frequency`, `deform[i].phase`, `deform[i].angle`, `deform[i].amount`, `deform[i].center`, `deform[i].detail`, `deform[i].points.<pid>.x`, `deform[i].points.<pid>.y`, `deform[i].pins.<pid>.x`, `deform[i].pins.<pid>.y`, `deform[i].pins.<pid>.rotate` | Resolved `px` / degrees / scalar after easing |
<!-- END GENERATED: ANIMATABLE_REFERENCE -->

- **Additive keyframes (`$base`):** Keyframe `value` expressions may reference `$base` for the property's statically evaluated (pre-timeline) value — preserving `pattern` loop math and `overrides` (e.g., `"$base + 8deg"`, `"$base * 1.2"`, `"lighten($base, 0.2)"`).
- **Easings:** `linear`, `step`, `ease-in`, `ease-out`, `ease-in-out`, `"cubic(x1, y1, x2, y2)"` (quote cells with commas in tabular keyframes).
- **Render & inspect:** `codlustrator inspect --time 0.5s --anchors --details --check-bounds`, `render --time 0.5s -o pose.png`, `render --storyboard 4x2 -o sheet.png`, `render --fps 15 -o anim.gif`, or `render --fps 24 --frames-dir frames/`.

## Authoritative Schema Reference (Auto-Generated)

Run `codlustrator schema [topic]` on any installed binary for live field tables.

<!-- BEGIN GENERATED: SCHEMA_REFERENCE -->
- **Entity `kind`s:** `palette`, `style`, `style_collection`, `brush`, `brush_collection`, `brush_group`, `font`, `font_collection`, `scene`, `template`, `component`
- **`ParamType`s:** `Length`, `Number`, `String`, `Color`, `Bool`, `Palette`, `Font`, `Style`, `Brush`
- **Node `type`s:** `rect`, `circle`, `ellipse`, `line`, `polygon`, `path`, `text`, `image`, `group`, `use`, `slot`, `pattern`, `polymesh`
- **Gradient types:** `linear`, `radial`, `conic`, `freeform`, `mesh`
- **Procedural fill types:** `image`, `halftone`, `hatch`
- **Effect types:** `drop_shadow`, `inner_shadow`, `outer_glow`, `inner_glow`, `blur`, `grain`
- **Deformer types:** `sway`, `wave`, `bend`, `bulge`, `taper`, `twist`, `skew`, `roughen`, `lattice`, `pins`, `spine`
- **Mask methods:** `alpha`, `inv-alpha`, `luma`, `inv-luma`, `add`, `subtract`, `intersect`, `difference`, `lighten`, `darken`
- **Blend modes:** `normal`, `multiply`, `screen`, `overlay`, `darken`, `lighten`, `color-dodge`, `color-burn`, `hard-light`, `soft-light`, `difference`, `exclusion`, `hue`, `saturation`, `color`, `luminosity`, `add`
- **Brush `medium`s:** `ink`, `pen`, `marker`, `pencil`, `charcoal`, `paint`, `pastel`, `geometric`
- **Brush `tags`:** `anime`, `manga`, `comic`, `cartoon`, `painterly`, `sketch`, `editorial`, `calligraphy`, `tapered`, `organic`, `textured`, `clean`, `bold`, `fine`, `line-boil`
- **Built-in `@std/brushes/*`:** `taper`, `taper_in`, `taper_out`, `gpen`, `marupen`, `monoline_soft`, `brush_pen`, `ink_rough`, `dry_brush`, `calligraphy_45`, `calligraphy_30`, `marker`, `cartoon_boil`, `charcoal_fine`, `charcoal_broad`, `flat_bristle`, `soft_pastel`
- **Expression functions:** `abs`, `round`, `floor`, `ceil`, `min`, `max`, `clamp`, `lerp`, `sin`, `cos`, `tan`, `sqrt`, `pow`, `atan2`, `if`, `choose`, `rgb`, `rgba`, `hsl`, `alpha`, `darken`, `lighten`, `mix`

| Node Type | Fields |
| --- | --- |
| `rect` | `id`, `type`, `x`, `y`, `origin`, `rotate`, `scale`, `scale_x`, `scale_y`, `opacity`, `visible`, `style`, `clip`, `mask`, `effects`, `blend`, `anchors`, `pin`, `attach`, `width`, `height`, `rx`, `ry`, `fill`, `stroke`, `deform` |
| `circle` | `id`, `type`, `x`, `y`, `origin`, `rotate`, `scale`, `scale_x`, `scale_y`, `opacity`, `visible`, `style`, `clip`, `mask`, `effects`, `blend`, `anchors`, `pin`, `attach`, `r`, `fill`, `stroke`, `deform` |
| `ellipse` | `id`, `type`, `x`, `y`, `origin`, `rotate`, `scale`, `scale_x`, `scale_y`, `opacity`, `visible`, `style`, `clip`, `mask`, `effects`, `blend`, `anchors`, `pin`, `attach`, `rx`, `ry`, `fill`, `stroke`, `deform` |
| `line` | `id`, `type`, `x`, `y`, `origin`, `rotate`, `scale`, `scale_x`, `scale_y`, `opacity`, `visible`, `style`, `clip`, `mask`, `effects`, `blend`, `anchors`, `pin`, `attach`, `x1`, `y1`, `x2`, `y2`, `stroke`, `deform` |
| `polygon` | `id`, `type`, `x`, `y`, `origin`, `rotate`, `scale`, `scale_x`, `scale_y`, `opacity`, `visible`, `style`, `clip`, `mask`, `effects`, `blend`, `anchors`, `pin`, `attach`, `points`, `fill`, `stroke`, `deform` |
| `path` | `id`, `type`, `x`, `y`, `origin`, `rotate`, `scale`, `scale_x`, `scale_y`, `opacity`, `visible`, `style`, `clip`, `mask`, `effects`, `blend`, `anchors`, `pin`, `attach`, `d`, `commands`, `points`, `curve`, `closed`, `segments`, `fill_rule`, `fill`, `stroke`, `deform` |
| `text` | `id`, `type`, `x`, `y`, `origin`, `rotate`, `scale`, `scale_x`, `scale_y`, `opacity`, `visible`, `style`, `clip`, `mask`, `effects`, `blend`, `anchors`, `pin`, `attach`, `content`, `font`, `size`, `fill`, `stroke`, `text_align`, `max_width`, `max_height`, `wrap`, `line_height`, `letter_spacing`, `italic`, `path`, `start_offset`, `side`, `path_overflow`, `text_baseline`, `baseline_offset`, `text_box` |
| `image` | `id`, `type`, `x`, `y`, `origin`, `rotate`, `scale`, `scale_x`, `scale_y`, `opacity`, `visible`, `style`, `clip`, `mask`, `effects`, `blend`, `anchors`, `pin`, `attach`, `src`, `width`, `height`, `fit`, `align`, `filter` |
| `group` | `id`, `type`, `x`, `y`, `origin`, `rotate`, `scale`, `scale_x`, `scale_y`, `opacity`, `visible`, `style`, `clip`, `mask`, `effects`, `blend`, `anchors`, `pin`, `attach`, `width`, `height`, `rx`, `ry`, `nodes`, `deform` |
| `use` | `id`, `type`, `x`, `y`, `origin`, `rotate`, `scale`, `scale_x`, `scale_y`, `opacity`, `visible`, `style`, `clip`, `mask`, `effects`, `blend`, `anchors`, `pin`, `attach`, `ref`, `with`, `slots`, `deform` |
| `slot` | `id`, `type`, `x`, `y`, `origin`, `rotate`, `scale`, `scale_x`, `scale_y`, `opacity`, `visible`, `style`, `clip`, `mask`, `effects`, `blend`, `anchors`, `pin`, `attach`, `name`, `nodes` |
| `pattern` | `id`, `type`, `x`, `y`, `origin`, `rotate`, `scale`, `scale_x`, `scale_y`, `opacity`, `visible`, `style`, `clip`, `mask`, `effects`, `blend`, `anchors`, `pin`, `attach`, `mode`, `count`, `step`, `offsets`, `spacing_ease`, `radius`, `start_angle`, `sweep`, `rows`, `cols`, `path`, `start_offset`, `end_offset`, `align_rotation`, `align_origin`, `anchor`, `items`, `skip`, `overrides`, `jitter_x`, `jitter_y`, `jitter_rotate`, `jitter_scale`, `seed`, `node` |
| `polymesh` | `id`, `type`, `x`, `y`, `origin`, `rotate`, `scale`, `scale_x`, `scale_y`, `opacity`, `visible`, `style`, `clip`, `mask`, `effects`, `blend`, `anchors`, `pin`, `attach`, `vertices`, `faces`, `deform` |
<!-- END GENERATED: SCHEMA_REFERENCE -->
