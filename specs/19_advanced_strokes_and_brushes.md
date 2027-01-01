# Stage 19 — Advanced Strokes, Alignment & Brush Libraries (`brushes/`, `@std/brushes/*`)

**Status:** `planned`  
**Milestone:** 4  
**Motivation:** Expressive character illustration (anime/manga, comic, cartoon, painterly) requires more than uniform-width centered strokes: authors need inner/outer stroke alignment, miter limits, stroke-behind-fill ordering, animatable trim paths, variable-width & textured vector brushes, built-in per-brush organic shape variation, and discoverable style/medium tags for AI agents — all without adding third-party dependencies.

---

## 1. Scope & Goals

### 1.1 Native & Extended Stroke Controls (`stroke:` & `styles/`)
Extend `StrokeIR` / `EvaluatedStroke` (inheritable via `styles/`):
- `miter_limit: <Number>` (default `4.0`) — maps directly to native ThorVG `Shape::strokeMiterlimit()`.
- `order: over | under` (default `over`) — maps directly to native ThorVG `Shape::order(strokeFirst)`.
- `trim_start: <Length|Percent>` (default `0%`, animatable) & `trim_end: <Length|Percent>` (default `100%`, animatable) — maps to native ThorVG `Shape::trimpath()` for standard strokes and arc-length slicing `[s0, s1]` for expanded brush strokes (enables animated draw-on/wipe-off and styling distinct sub-sections of a shared `#path_id`).
- `align: center | inside | outside | left | right` (default `center`):
  - **Standard constant-width closed shapes** (`rect`, `circle`, `ellipse`, `polygon`, closed `path`):
    - `inside`: `2 × width` stroke clipped to the shape interior (`Paint::clip`).
    - `outside`: `2 × width` stroke masked by `InvAlpha` of the shape interior (or `order: under` when fill is fully opaque).
  - **Open paths (`left` / `right`) & all variable-width / brush strokes:** unified normal-offset expansion (`center`: `±w/2`; `left`: `+w / 0`; `right`: `0 / -w`).

### 1.2 First-Party Variable-Width & Vector Art-Brush Expander (`core/eval/`)
Implement pure C++20 stroke expansion in `core/eval/` (zero new `thirdparty/` dependencies), emitting closed filled `EvaluatedPath` geometry so brush strokes automatically inherit solid fills, gradients, `clip`, `mask`, `blend`, `effects`, and animation:
- **`type: width_profile`:** normalized arc-length profile `profile[N]{t,width}` (or asymmetric `{t,left,right}` with `interpolation: smooth|linear`) scaled by `stroke.width` along `ArcLengthPath` with smooth cap/join handling.
- **`type: calligraphic`:** elliptical/chisel nib (`nib_angle`, `roundness`) whose effective stroke width varies smoothly with path tangent angle relative to `nib_angle`.
- **`type: art_brush`:** normalized 2D vector silhouette (`u ∈ [0, 1]` along spine, `v ∈ [-1, 1]` across half-width) warped smoothly onto the spine normal, with:
  - `body_mode: stretch | repeat` (in `repeat`, start/end caps preserve proportions while the textured middle tiles seamlessly along arc length so long paths and varying `stroke.width` keep consistent texture grain without ugly stretching).
  - Optional `cap_start` / `cap_end` ratio and `grain_scale`.

### 1.3 Brush Resource Model (`brushes/`), Integrated `variants:`, & Optional `brush_group`
Add optional project resource directory `paths.brushes: brushes` in `project.toon` (shareable across projects via `deps:` Git packages, referenced as `@brushes/<id>` or `@<dep>/brushes/<id>`):
- **`kind: brush` & `kind: brush_collection`:**
  - Thickness is always controlled via the node's scalar `stroke.width` (never duplicating brushes per pixel size); distinct physical tools/calibers (e.g. `charcoal_fine` vs `charcoal_broad`, `marupen` vs `brush_pen`) are separate brushes with `recommended_width: [min, max]` metadata.
  - **Integrated `variants:` inside a single `brush`:** a brush may define 1 shape (pure geometric profiles) or multiple subtle organic variations (`variants: [...]`) of the same brush type and caliber, avoiding `_1`/`_2`/`_3` naming clutter.
- **Optional `kind: brush_group`:** explicitly mixes multiple *distinct* brush refs (`brushes: [@std/brushes/ink_rough, @std/brushes/dry_brush]`) when intentional cross-brush variety is desired.
- **Deterministic Selection & Explicit Expression Selector:**
  - On `stroke:`:
    - `brush: <BrushRef>` (points to `@std/brushes/<id>`, `@brushes/<id>`, or a `brush_group`).
    - `brush_seed: <Int>` (optional, default `0`) — combined with a deterministic hash of the node's qualified ID (`hash(qualified_node_id, brush_seed) % count`) to pick a variant/member pseudo-randomly with **zero animation flicker** and full Git reproducibility.
    - `brush_variant: <Expr>` / `brush_index: <Expr>` (optional explicit expression selector, supporting `$i`, `$t`, `$time`, `params:`, modulo wrapping) — enables progressive `$t` transitions in `pattern`, rhythmic `"$i % 2"` hatching, and animated cartoon *line boil* (`"floor($time * 8)"`).

### 1.4 Canonical Brush Taxonomy & Built-in Standard Library (`@std/brushes/*`)
To prevent tag typos/fragmentation and let AI agents query brushes reliably without colliding with existing `styles/`:
- **Canonical `medium:` enum** (single value per brush, validated by `SchemaRegistry`):
  `ink`, `pen`, `marker`, `pencil`, `charcoal`, `paint`, `pastel`, `geometric`.
- **Canonical `tags:` registry** (multi-value list per brush, validated by `SchemaRegistry`, with optional custom local tag declarations):
  - Style tags: `anime`, `manga`, `comic`, `cartoon`, `painterly`, `sketch`, `editorial`, `calligraphy`.
  - Trait tags: `tapered`, `organic`, `textured`, `clean`, `bold`, `fine`, `line-boil`.
- **`recommended_width: [min, max]`** metadata hint.
- **Built-in Standard Library (`@std/brushes/*`):** curated parametric brushes compiled directly into the binary (with subtle multi-variant pools on organic tools):
  - Taper & pen: `taper`, `taper_in`, `taper_out`, `gpen` *(variants)*, `marupen` *(variants)*, `monoline_soft` *(variants)*.
  - Ink & calligraphy: `brush_pen` *(variants)*, `ink_rough` *(variants)*, `dry_brush` *(variants)*, `calligraphy_45`, `calligraphy_30`, `marker`, `cartoon_boil` *(3 boil variants)*.
  - Painterly & sketch: `charcoal_fine` *(variants)*, `charcoal_broad` *(variants)*, `flat_bristle` *(variants)*, `soft_pastel` *(variants)*.

### 1.5 CLI Discovery (`codlustrator brushes`) & Bake Extension
- Add `codlustrator brushes [--tag <tag>] [--medium <medium>] [--project <dir>] [--format toon|json]` (registered in `CliRegistry`):
  - Lists canonical mediums/tags and all matching `@std/brushes/*`, local `brushes/`, and `deps:` brushes with variant count and `recommended_width`.
- Extend `codlustrator bake` (Stage 18) with `--bake-strokes` to materialize expanded brush ribbons as concrete filled `type: path` nodes.

---

## 2. Module Impact

- `core/ir/resources.h`, `core/ir/schema_registry.{h,cpp}`, `core/ir/project.h` — `BrushIR`, `BrushGroupIR`, `paths.brushes`, extended `StrokeIR` fields, canonical `medium`/`tags` enums, `@std/brushes/*` registry.
- `libs/pkg/import_resolver.{h,cpp}` — Support `@brushes/...`, `@<dep>/brushes/...`, and `@std/brushes/...` references.
- `core/loader/project_loader.cpp` — Load `brushes/` files, validate brush/group schemas and canonical mediums/tags.
- `core/eval/brush_expander.{h,cpp}` & `core/eval/evaluator.cpp` — Built-in `@std/brushes/*` catalog, deterministic hash + expression variant selection, `width_profile`/`calligraphic`/`art_brush` (`stretch|repeat`) ribbon expansion, and `trim_start`/`trim_end` slicing.
- `core/render/renderer.cpp` — Wire `strokeMiterlimit`, `order(strokeFirst)`, `trimpath`, closed-shape `inside`/`outside` alignment, and expanded brush path rendering.
- `cli/cli_registry.{h,cpp}` & `cli/app.cpp` — Register `brushes` subcommand and `bake --bake-strokes`.
- `skills/codlustrator/SKILL.md`, `docs/language.md`, `cli/docs/cli.md`, `core/docs/` — Sync via `scripts/sync_docs.py`.

---

## 3. Acceptance Criteria

1. `stroke.miter_limit`, `stroke.order` (`over|under`), animatable `stroke.trim_start`/`stroke.trim_end`, and `stroke.align` (`center|inside|outside|left|right`) render accurately across closed shapes and open paths.
2. `width_profile`, `calligraphic`, and `art_brush` (`stretch` & `repeat`) expand cleanly in `core/eval/` with zero new third-party dependencies and support gradient fills, effects, and animated/deformed Stage 18 curves.
3. Built-in `@std/brushes/*` and local `brushes/` (`kind: brush`, `brush_collection`, `brush_group`) load cleanly, select `variants:` deterministically via node-ID hash by default, and respect explicit `brush_variant` / `brush_index` expressions (including `$i`, `$t`, `$time`).
4. `codlustrator brushes --tag manga` / `--medium ink` outputs canonical tags and matching built-in + project brushes in TOON/JSON.
5. `scons && python3 scripts/sync_docs.py && scons test` passes cleanly under Clang + ASan + UBSan with unit and pixel tests in `tests/`.
