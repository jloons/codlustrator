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
| `bake` | `codlustrator bake [entry] -o <out.toon> [options]` | `--out`, `--node`, `--bake-strokes`, `--flat`, `--keep-refs`, `--time`, `--project`, `--param`, `--palette`, `--dpi`, `--strict`, `--offline` | Bake deformed/parametric scene or subtree to modular .toon |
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
- **Expressions:** `+`, `-`, `*`, `/`, `%`, `==`, `!=`, `<`, `<=`, `>`, `>=`, literal-`0` identity (`0 - $rx`, `0 - $ang`), `pi`, `$param`, `$palette.<color>`, `$artboard.w`, `$artboard.h`, `$parent.w`, `$parent.h`, `$time` (seconds), `$progress` (`0..1` timeline phase), `@palettes/<id>.<color>` (see `Expression functions` in `SCHEMA_REFERENCE` below). Use bare `$var` as a full-value ref (e.g. `d: $my_path`); inside strings (`text.content`, `path.d`, `pattern.path`, `text.path`, `image.src`, `fill.src`, `stroke.brush`, `clip:`, `path.segments[].ref`, `deform[].guide`), embed expressions with `"${expr}"` (single-variable `"${var}"` omits `$`, compound expressions require `$` like `"${$w * 2}"`; `Length` values automatically strip `px` inside SVG path strings).

## Primitives & Paths

Node `type` values and all per-node / sub-object / enum field lists live in the auto-generated `SCHEMA_REFERENCE` and `SUBSCHEMA_REFERENCE` tables below (run `codlustrator schema <topic>` for full `Required` / `Animatable` / `Notes` details). Key semantic rules:

- **Patterns (`type: pattern`):** CAD-style modes (`linear`/`polar`/`grid`/`path`/`items`, plus hybrids `items`+`path` with `t`/`offset` columns and `polar`+`items`) generating real children (`<id>.0`, ...), capped at `4096` (`E407`). Loop variables: `$i`, `$kept_i`, `$count`, `$t`, `$step_x`, `$step_y`, `$angle`, `$row`, `$col`, `$item.*`. Supports `skip`, `overrides` (including `origin`/`scale_x`/`scale_y`/`ref`), deterministic organic jitter (`jitter_x`/`jitter_y`/`jitter_rotate`/`jitter_scale`/`seed`), and `align_origin`/`anchor`. In `mode: path`, specify **exactly one** of `count`, scalar `step: <Length>`, or explicit `offsets: [...]` (optional `spacing_ease:` for `count`/`step`); `end_offset` is absolute from path start and supports `%` (e.g. `90%` or `"100% - 24px"`); `align_rotation` uses `0deg = +X`, path tangent, or polar `angle + 90deg`.
- **PolyMesh (`type: polymesh`):** Watertight N-gon `faces` with **space-separated** vertex IDs (`"v1 v2 v3"`, `E222`), inheriting node-level `style:` onto all faces (e.g. `stroke: { color: fill, width: 1.0px }` to seal AA seams — increase slightly on dark backgrounds), animatable via `vertices.<vid>.x/y`.
- **Typography & Curved Text (`type: text` & `styles/`):** `line_height` bare `Number` multiplies native `hhea` advance (default `1.0` — can appear tall on fonts like `Saira`), whereas explicit `em`/`px`/`mm`/`pt` (recommended, e.g. `1.3em` or `24px`) sets predictable advance independent of `hhea` (animates across compatible units). `text_box` defaults to `cap` (trimming `hhea.ascent - capHeight` dead space while keeping bounds/anchors synced). `letter_spacing` is an **advance multiplier (default `1.0` = normal, NOT additive)**. `italic` accepts `true`/`false` or `0.0..0.5`. `--check-bounds` flags `max_height` overflows (`W412` / `E412` under `--strict`), and missing glyphs in a font's SFNT `cmap` emit `W311` (`E311` under `--strict`). On curved `text` (`path:` SVG string or live `#path_id`), `baseline_offset` shifts upward above the path when positive (`%` resolves to font size; inheritable via `styles/`).
- **Transforms & Strokes:** `origin: center | <custom_anchor> | [50%, 50%] | $pt` sets the local pivot for `rotate`/`scale` (accepts built-in keywords and custom node/component `anchors:`); `scale:` sets uniform scaling (animatable); `stroke.color: fill` inherits the node's solid `fill` color. Stroke defaults (inheritable via `styles/`): `miter_limit: 4.0`, `order: over`, `align: center`; animatable `trim_start`/`trim_end` (`0%`–`100%` or `px`) warn `W414` on `text`.
- **Brushes & Brush Libraries (`brushes/`, `@std/brushes/*`, `codlustrator brushes`):** Reference built-in (`@std/brushes/<id>`), local `brushes/` (`@brushes/<id>`, `kind: brush | brush_collection | brush_group`), or dependency packs (`@<dep>/brushes/<id>`) via `stroke.brush`. `recommended_width` accepts `[min, max]` numbers or `px` values; top-level `profile`/`silhouette` cannot be mixed with `variants:`; asymmetric `profile[N]{t,left,right}` resolves total width as `(left + right) * stroke.width` (`left` = screen-space left normal). Use `brush_seed` for deterministic flicker-free variation across organic `variants:` or `brush_variant`/`brush_index` expressions (`$i`, `$t`, `$time`, `params:`; e.g., `"floor($time * 8)"` for line boil). Discover brushes via `codlustrator brushes [--tag <tag>] [--medium <medium>] [--project <dir>] [--format toon|json]`, and materialize expanded ribbons into filled `path` nodes via `codlustrator bake --bake-strokes`.
- **Gradients (`fill`, `artboard.background`, `styles/`, and `linear`/`radial`/`conic` on `stroke.color`):** `linear` takes `angle` (`0deg = +X`, `90deg = +Y` top-to-bottom, differs from CSS `180deg`) **or** `from` + `to`; `radial` scalar `r` is mutually exclusive with elliptical `rx` + `ry` (optional `angle`, `%` of width/height).
- **Images & Shape Frames (`@assets/<path>` or `@<dep>/assets/<path>` for PNG/JPEG/SVG):** On standalone `type: image`, giving only one of `width`/`height` preserves aspect ratio automatically. Using `fill: { type: image, ... }` on any shape (`rect`, `circle`, `ellipse`, `polygon`, `path`) or `text` clips to the shape and draws `stroke` (including `dash`/`dash_offset`) on top.
- **Clipping, Masking, Blend Modes & Effects:** Group clip uses `type: group` with `width`, `height`, optional `rx`/`ry`, `clip: true`. Vector `clip:` accepts an inline shape in node-local space (animatable if given an `id:`) **or live reference `clip: #<node_path>`** (e.g., `clip: #hair_base`, `clip: #character.skin_base`) clipping to the target shape's evaluated world-space fill silhouette (tracks transforms, animations, and deformers; rejects unknown targets `E405`, non-shape targets `E222`, cycles `E404`). Compound `path` `fill_rule` defaults to `nonzero` (inheritable via `styles/`, preserved across `deform:` and `clip: #node_id`). On `halftone`, `%` radii resolve against `spacing` (default `25%`), and uniform `radius` is mutually exclusive with `radius_from`/`radius_to` fade; on `hatch`, `cross_angle` is optional with deterministic `jitter`/`seed`. `effects:` run in declaration order (inheritable via `styles/`); `outer_glow` accepts `color: self`.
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
- **Parametric Paths, Shared Segments, Live `#path_id` Refs & Deformers (`codlustrator schema path` / `deform`):** `path` supports 4 mutually exclusive geometry modes (`E212` if mixed): `d:`, `commands:`, `points:` (relative handle offsets `in_*`/`out_*` where `0px, 0px` gives a sharp cusp, animatable via `points.<pid>.*`), and `segments:` (for watertight shared curved borders). **Live `#<node_path>` references** work in `pattern.path`, `text.path`, `path.segments[].ref`, and `deform[].guide` (including `visible: false` guides and forward references), evaluated dynamically at `time_sec` with `E404` cycle detection. `deform:` works on vector primitives, `polymesh`, `group`, `use`, and directly on `pattern` (including nested patterns and nested deformers evaluated bottom-up); all `deform:` parameters and `lattice`/`pins` control points are animatable via `deform[i].*`. Use `codlustrator bake [entry] [--node <qualified_id>] [--time <t>] [--flat|--keep-refs] -o <out.toon>` to materialize deformed/parametric shapes non-destructively into compact modular `.toon` files (deduplicated `kind: component` files under `<out_stem>/` by default, `--flat` for one file, `--keep-refs` to preserve unmodified original `use:` refs).
- **Fonts (`fonts/*.toon`):** `source: file` (`path:` relative to project root, e.g. `fonts/MyFont.ttf`, static `.ttf`/`.otf` recommended since variable fonts are not instanced, fully portable) or `source: system` (`family`, `weight`, emits `W310` warning, error under `--strict`).

## Composition, Templates & Named Anchors

- Declare typed parameters under `params:` (see `ParamType`s in `SCHEMA_REFERENCE` below) with optional `default:`, and private sequential constants under `vars:` (scalars, `[x, y]` points usable via `$pt`/`$pt.x`/`$pt.y`, and quoted static or interpolated strings such as reusable SVG paths `"M 0 ${$y0} ..."` usable via `$var` in `path.d`, `pattern.path`, `text.path`, `text.content`, `image.src`, `fill.src`, `stroke.brush`, `clip:`, `path.segments[].ref`, and `deform[].guide`).
- Instantiate with `use:` / `with:` / `slots:` (top-level scene delegating to a template, or `type: use` node with `ref:`). On `use` nodes, `(x, y)` is the unscaled bounding-box top-left and `origin: center` sets only the `rotate`/`scale` pivot (use `pin:` to center at a point).
- Built-in anchors on every node and `artboard`: `origin`, `top-left`, `top-center`, `top-right`, `center-left`, `center`, `center-right`, `bottom-left`, `bottom-center`, `bottom-right`, plus custom `anchors: { socket_name: [x, y] }` (supports dynamic expressions like `[$peak_x, $peak_y]` and `$point_var`; on `component`, `bounds: auto` derives local bounds tightly from child geometry; `[x, y]` resolves relative to `local_bounds` top-left — use `[50%, 50%]` for center). Avoid `_` vs `-` collisions with built-ins (`W416`/`E416`) and remove unused `params:` (`W415`/`E415`).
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
| `pattern` | `id`, `type`, `x`, `y`, `origin`, `rotate`, `scale`, `scale_x`, `scale_y`, `opacity`, `visible`, `style`, `clip`, `mask`, `effects`, `blend`, `anchors`, `pin`, `attach`, `mode`, `count`, `step`, `offsets`, `spacing_ease`, `radius`, `start_angle`, `sweep`, `rows`, `cols`, `path`, `start_offset`, `end_offset`, `align_rotation`, `align_origin`, `anchor`, `items`, `skip`, `overrides`, `jitter_x`, `jitter_y`, `jitter_rotate`, `jitter_scale`, `seed`, `node`, `deform` |
| `polymesh` | `id`, `type`, `x`, `y`, `origin`, `rotate`, `scale`, `scale_x`, `scale_y`, `opacity`, `visible`, `style`, `clip`, `mask`, `effects`, `blend`, `anchors`, `pin`, `attach`, `vertices`, `faces`, `deform` |
<!-- END GENERATED: SCHEMA_REFERENCE -->

### Sub-Objects & Enums (Auto-Generated)

<!-- BEGIN GENERATED: SUBSCHEMA_REFERENCE -->
| Sub-Object | Fields |
| --- | --- |
| `project.toon` | `name`, `version`, `paths`, `defaults`, `deps`, `entries` |
| `project.paths` | `art`, `palettes`, `styles`, `brushes`, `fonts`, `assets`, `renders` |
| `project.defaults` | `dpi`, `palette` |
| `artboard` | `width`, `height`, `background`, `clip` |
| `bounds` | `width`, `height` |
| `param` | `type`, `default` |
| `pin / attach` | `self`, `target`, `offset` |
| `style` | `kind`, `fill`, `fill_rule`, `stroke`, `stroke.color`, `stroke.width`, `stroke.cap`, `stroke.join`, `stroke.dash_offset`, `stroke.miter_limit`, `stroke.order`, `stroke.align`, `stroke.trim_start`, `stroke.trim_end`, `stroke.brush`, `stroke.brush_seed`, `stroke.brush_variant`, `stroke.brush_index`, `opacity`, `font`, `size`, `text_align`, `wrap`, `line_height`, `letter_spacing`, `italic`, `text_baseline`, `baseline_offset`, `text_box`, `effects`, `blend` |
| `stroke` | `color`, `width`, `cap`, `join`, `dash`, `dash_offset`, `miter_limit`, `order`, `align`, `trim_start`, `trim_end`, `brush`, `brush_seed`, `brush_variant`, `brush_index` |
| `brush` | `kind`, `type`, `medium`, `tags`, `custom_tags`, `recommended_width`, `description`, `variants`, `profile`, `interpolation`, `nib_angle`, `roundness`, `silhouette`, `body_mode`, `cap_start`, `cap_end`, `grain_scale` |
| `brush.variants[]` | `profile`, `interpolation`, `nib_angle`, `roundness`, `silhouette`, `body_mode`, `cap_start`, `cap_end`, `grain_scale` |
| `brush_group` | `kind`, `brushes`, `medium`, `tags`, `custom_tags`, `recommended_width`, `description` |
| `font` | `kind`, `source`, `path`, `family`, `weight`, `italic` |
| `fill: linear` | `type`, `angle`, `from`, `to`, `spread`, `stops` |
| `fill: radial` | `type`, `center`, `r`, `rx`, `ry`, `angle`, `focal`, `fr`, `spread`, `stops` |
| `fill: conic` | `type`, `center`, `angle`, `stops` |
| `stops[]` | `offset`, `color` |
| `fill: freeform` | `type`, `power`, `background`, `points` |
| `freeform.points[]` | `x`, `y`, `color`, `weight`, `radius` |
| `fill: mesh` | `type`, `rows`, `cols`, `interpolation`, `points` |
| `mesh.points[]` | `x`, `y`, `color` |
| `fill: image` | `type`, `src`, `fit`, `align`, `offset`, `scale`, `rotate`, `filter` |
| `fill: halftone` | `type`, `color`, `background`, `spacing`, `angle`, `shape`, `radius`, `radius_from`, `radius_to`, `fade`, `fade_angle`, `from`, `to`, `center`, `fade_r` |
| `fill: hatch` | `type`, `color`, `background`, `spacing`, `line_width`, `angle`, `cross_angle`, `jitter`, `seed` |
| `mask` | `method`, `node` |
| `effect: drop_shadow` | `type`, `color`, `opacity`, `offset`, `angle`, `distance`, `blur`, `quality` |
| `effect: inner_shadow` | `type`, `color`, `opacity`, `offset`, `angle`, `distance`, `blur`, `quality` |
| `effect: outer_glow` | `type`, `color`, `opacity`, `blur`, `quality` |
| `effect: inner_glow` | `type`, `color`, `opacity`, `blur`, `quality` |
| `effect: blur` | `type`, `sigma`, `direction`, `quality` |
| `effect: grain` | `type`, `amount`, `scale`, `monochrome`, `blend`, `seed` |
| `deform: sway` | `type`, `amplitude`, `anchor`, `axis`, `power` |
| `deform: wave` | `type`, `amplitude`, `frequency`, `phase`, `fade`, `axis` |
| `deform: bend` | `type`, `angle`, `axis`, `anchor` |
| `deform: bulge` | `type`, `amount`, `axis`, `center` |
| `deform: taper` | `type`, `amount`, `axis`, `anchor`, `center` |
| `deform: twist` | `type`, `angle`, `axis`, `anchor` |
| `deform: skew` | `type`, `angle`, `axis`, `anchor` |
| `deform: roughen` | `type`, `amount`, `detail`, `seed` |
| `deform: lattice` | `type`, `rows`, `cols`, `interpolation`, `points` |
| `lattice.points[]` | `id`, `x`, `y` |
| `deform: pins` | `type`, `pins` |
| `pins.pins[]` | `id`, `rest_x`, `rest_y`, `x`, `y`, `radius`, `weight`, `rotate` |
| `deform: spine` | `type`, `guide`, `rest_axis`, `stretch` |
| `path.commands[]` | `op`, `x1`, `y1`, `x2`, `y2`, `x`, `y` |
| `path.points[]` | `id`, `x`, `y`, `point`, `in_x`, `in_y`, `out_x`, `out_y` |
| `path.segments[]` | `ref`, `reverse`, `range` |
| `pattern.overrides` | `x`, `y`, `origin`, `rotate`, `scale`, `scale_x`, `scale_y`, `opacity`, `visible`, `fill`, `ref`, `with` |
| `polymesh.vertices[]` | `id`, `x`, `y` |
| `polymesh.faces[]` | `vertices`, `fill`, `stroke`, `stroke.color`, `stroke.width`, `stroke.cap`, `stroke.join`, `stroke.dash_offset`, `stroke.miter_limit`, `stroke.order`, `stroke.align`, `stroke.trim_start`, `stroke.trim_end`, `stroke.brush`, `stroke.brush_seed`, `stroke.brush_variant`, `stroke.brush_index`, `opacity`, `style`, `id` |
| `timeline` | `duration`, `loop`, `tracks` |
| `timeline.tracks[]` | `target`, `keyframes` |
| `keyframes[]` | `time`, `value`, `ease` |

| Enum / Field | Values |
| --- | --- |
| `text_align` | `left`, `center`, `right` |
| `text.wrap` | `none`, `word`, `character`, `smart`, `ellipsis` |
| `text.text_box` | `cap`, `ascent`, `tight` |
| `text.side` | `left`, `right` |
| `text.path_overflow` | `clip`, `wrap`, `extend` |
| `text.text_baseline` | `alphabetic`, `middle`, `top`, `bottom` |
| `stroke.order` | `over`, `under` |
| `stroke.align` | `center`, `inside`, `outside`, `left`, `right` |
| `path.fill_rule` | `nonzero`, `evenodd` |
| `path.curve` | `smooth`, `polyline` |
| `gradient.spread` | `pad`, `reflect`, `repeat` |
| `mesh.interpolation` | `smooth`, `linear` |
| `image.fit` | `contain`, `cover`, `stretch` |
| `image.filter` | `bilinear`, `nearest` |
| `halftone.shape` | `circle`, `diamond`, `square` |
| `halftone.fade` | `linear`, `radial` |
| `blur.direction` | `both`, `horizontal`, `vertical` |
| `grain.blend` | `overlay`, `soft-light`, `multiply` |
| `brush.type` | `width_profile`, `calligraphic`, `art_brush` |
| `brush.interpolation` | `smooth`, `linear` |
| `art_brush.body_mode` | `stretch`, `repeat` |
| `pattern.mode` | `linear`, `polar`, `grid`, `path`, `items` |
| `deform.anchor` | `start`, `center`, `end` |
| `deform.axis` | `x`, `y`, `normal` |
| `deform.rest_axis` | `x`, `y` |
| `deform.fade` | `none`, `start`, `end`, `both` |
| `deform.interpolation` | `smooth`, `linear` |
| `font.source` | `file`, `system` |
<!-- END GENERATED: SUBSCHEMA_REFERENCE -->
