# Stage 18 — Parametric Paths, Smooth Splines, Composed Segments, Deformers & `codlustrator bake`

**Status:** `planned`  
**Milestone:** 3  
**Motivation:** Authoring and animating organic shapes (vines, character hair, capes, tails, limbs, shared curved borders) in `v0.2.x` is blocked by three gaps: SVG `d` strings have no addressable/animatable control points, paths cannot be composed from shared curved segments (unlike straight-edged `polymesh`), and animating organic sway/stretch requires rewriting dozens of Bézier handles per keyframe.

---

## 1. Scope & Goals

### 1.1 Parametric Path `points:` & Smooth Splines
- Extend `type: path` with a third geometry mode (mutually exclusive with `d:` and `commands:` — `E212` if mixed):
  - `points[N]{id,x,y,in_x,in_y,out_x,out_y}:` (`in_*` / `out_*` optional; supports full expressions and `$point_var`).
  - `curve: smooth | polyline` (default `smooth`):
    - `smooth`: automatically computes smooth C1 Catmull-Rom cubic Bézier handles whenever explicit `in_*`/`out_*` handles are omitted (explicit handles override locally for sharp cusps).
    - `polyline`: straight `L` segments between named points.
  - `closed: true | false` (default `false`).
- **Per-point animation:** Register `<path_id>.points.<pid>.x`, `<path_id>.points.<pid>.y` (and optional `.in_x`/`.in_y`/`.out_x`/`.out_y`) in `SchemaRegistry` as animatable `timeline.tracks` targets (strictly validated with `E218`, matching `polymesh` `vertices.<vid>.x/y`).

### 1.2 Composed Multi-Segment Paths (`segments:`)
- Extend `type: path` with an optional `segments:` geometry mode (mutually exclusive with `d:`, `commands:`, and `points:`):
  ```toon
  - id: leaf_left_half
    type: path
    segments:
      - ref: #leaf_outer_left
      - ref: #leaf_midrib
        reverse: true
        range: [0%, 100%]
    close: true
    fill: $palette.leaf_light
  ```
- Each segment accepts:
  - `ref`: live `#path_id` reference (lexical/qualified node path) or `$string_var` SVG path.
  - `reverse: true | false` (default `false`) — reverses normalized `M/L/C` cubic commands cleanly in `core/eval/path_utils.cpp`.
  - `range: [start, end]` (optional `Length` or `%` of arc length) — slices a sub-section of the referenced curve.
- Enables **shared watertight curved boundaries** between adjacent filled regions (the curved Bézier counterpart to `polymesh`) and styling individual sub-sections of one master curve without geometry duplication.

### 1.3 Live Curve References (`#path_id`) & Time Variables (`$time`, `$progress`)
- Support `#<node_path>` live curve references in `pattern.path`, `text.path`, `path.segments[].ref`, and `deform[].guide` (referencing any evaluated `path` node, including `visible: false` construction guides).
- Evaluate referenced curve geometry **at `time_sec`** (including point animations and deformers) before consumers sample it, so animating a stem (`#vine_spine`) automatically moves and rotates every leaf, tendril, and blossom attached via `pattern` (`mode: path`) or curved `text.path`.
- Detect reference cycles across `#path_id` dependencies and emit `E404`.
- Expose read-only `$time` (seconds, `Number`) and `$progress` (`0..1` normalized timeline phase, `Number`) in `expr::ExprContext` for clean procedural motion.

### 1.4 Composable Vector Deformers (`deform:`)
Add an ordered `deform:` list property on vector primitives (`path`, `rect`, `circle`, `ellipse`, `polygon`, `polymesh`) and `group` nodes (normalizing vector geometry to cubic Bézier commands in `core/eval/` and applying each deformer sequentially in node-local space):

1. **1D Spine / Axis Deformers** (parameterized by arc-length `t ∈ [0, 1]` on open curves or axis ratio on bounded shapes):
   - `sway`: progressive pendulum/wind bend (`amplitude`, `anchor: start|end|center`, `axis: x|y|normal`, `power: 2.0`).
   - `wave`: sinusoidal ripple (`amplitude`, `frequency`, `phase`, `fade: none|start|end|both`, `axis`).
   - `bend`: circular arc warp (`angle`, `axis: x|y`, `anchor: start|center|end`).
   - `bulge` / `taper`: perpendicular width scaling along an axis (`amount`, `axis`, `center`).
   - `twist` / `skew`: progressive rotation/shear from an anchor (`angle`, `axis`, `anchor`).
2. **2D Spatial Deformers** (work on any closed shape, `polymesh`, or vector `group`):
   - `roughen`: deterministic seeded micro-displacement along normals (`amount`, `detail`, `seed`) for organic hand-drawn edges.
   - `lattice`: 2D FFD control grid (`rows`, `cols`, `interpolation: smooth|linear`, `points[R*C]{id,x,y}:`) — equivalent to Illustrator *Envelope Distort → Mesh*; supports animatable `deform[i].points.<pid>.x/y`.
   - `pins`: weighted free-position control pins (`pins[N]{id,rest_x,rest_y,x,y,radius,weight,rotate}:`) — equivalent to Illustrator *Puppet Warp*, solved cleanly in vector space via RBF / Moving Least Squares without fragile triangulation; supports animatable `deform[i].pins.<pid>.x/y/rotate`.
3. **Curve-Guided 2D Deformer (`spine`):**
   - `spine`: warps an entire 2D shape or vector `group` smoothly along a live guide curve (`guide: #path_id`, optional `rest_axis: x|y`, `stretch: false|true`), enabling rubber-hose limbs, flowing hair locks, capes, ribbons, and tails without a heavy skeletal skinning engine.

All scalar deformer parameters (`amplitude`, `phase`, `angle`, `amount`, etc.) and control points/pins are registered in `SchemaRegistry` and animatable via `deform[i].*` in `timeline.tracks`.

### 1.5 Non-Destructive Baking CLI (`codlustrator bake`)
Add a `bake` subcommand registered in `CliRegistry` (always writing to a new output copy — never mutating source `.toon` files in-place):
```bash
codlustrator bake [entry] [--node <qualified_id>] [--time <t>] -o <out.toon> [--project <dir>] [--param k=v] [--palette <ref>] [--dpi <n>]
```
- Evaluates the target scene (or subtree `--node <id>`) at `time_sec`, converts deformed shapes, splines, composed segments, and expanded patterns into compact normalized cubic Bézier `type: path` nodes (`d: "M ... C ... Z"`, using adaptive curve subdivision with `<= 0.25px` error tolerance so output stays concise), strips `deform:`, and writes a valid standalone `kind: component` (with `--node`) or `kind: scene` `.toon` file atomically.

---

## 2. Module Impact

- `core/ir/node.h`, `core/ir/schema_registry.{h,cpp}` — Add `PathPointsIR`, `PathSegmentsIR`, `DeformIR` variants, `#path_id` refs, and `points.<pid>.*` / `deform[i].*` animatable tracks.
- `core/loader/project_loader.cpp` — Parse and strictly validate `points:`, `segments:`, `deform:`, and `$time`/`$progress`.
- `core/eval/path_utils.{h,cpp}` & `core/eval/deformer.{h,cpp}` — Catmull-Rom spline builder, cubic command reversal & arc-length slicing, adaptive subdivision, 1D/2D/`spine`/`lattice`/`pins` vector deformers.
- `core/eval/evaluator.cpp` — Live `#path_id` dependency graph + cycle detection (`E404`), `$time`/`$progress` context binding, deformer execution, and evaluation-order wiring before `pattern` / `text.path`.
- `core/bake/baker.{h,cpp}` & `cli/cli_registry.cpp` / `cli/app.cpp` — TOON serializer for `codlustrator bake` (round-trip parseable by `libs/toon/`).
- `skills/codlustrator/SKILL.md`, `docs/language.md`, `cli/docs/cli.md`, `core/docs/` — Sync via `scripts/sync_docs.py`.

---

## 3. Acceptance Criteria

1. `path` supports named `points:` (`curve: smooth|polyline`, `closed`) with animatable `points.<pid>.x/y` and strict `E218` validation.
2. `path` supports `segments:` chaining (`ref`, `reverse`, `range`, `close`) producing watertight shared curved boundaries.
3. Live `#path_id` references drive `pattern` (`mode: path`), `text.path`, `segments:`, and `deform: spine` dynamically at every `time_sec`, rejecting cycles with `E404`.
4. All 1D (`sway`, `wave`, `bend`, `bulge`, `taper`, `twist`/`skew`), 2D (`roughen`, `lattice`, `pins`), and curve-guided (`spine`) deformers evaluate deterministically on curves, closed shapes, and vector groups, with animatable parameters in `timeline.tracks`.
5. `codlustrator bake --node <id> [--time <t>] -o out.toon` outputs a valid, round-trip parseable `.toon` file whose rendered pixels match the live deformed node within anti-aliasing tolerance.
6. `scons && python3 scripts/sync_docs.py && scons test` passes cleanly under Clang + ASan + UBSan with unit, animation, and pixel tests in `tests/`.
