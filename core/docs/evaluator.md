# Scene Evaluator & Named Anchor Solver (`core/eval/`)

## Overview

`core/eval/` evaluates an immutable `ir::ProjectIR` into a concrete, renderer-independent `EvaluatedScene` containing resolved `px` geometry, RGBA colors, resolved `.ttf`/`.otf` font paths, normalized cubic Bézier path commands (`M`, `L`, `C`, `Z`), row-major `3x3` affine world transforms, and axis-aligned `WorldBounds` per node.

`core/eval/` never includes `<thorvg.h>`. Accurate text metrics and intrinsic image dimensions are injected via pure interfaces (`ITextMeasurer` and `IImageProber`, with a lightweight built-in `HeaderImageProber` for PNG/JPEG/SVG headers and ThorVG-backed implementations in `core/render/`).

## Evaluation Pipeline (`core/eval/evaluator.{h,cpp}`)

1. **Dependency & Entry Resolution (`libs/pkg/`):** Loads local `deps:` projects from `project.toon` (rejecting package cycles `E322`) and resolves the entry scene (`options.entry` or `entries.default`).
2. **Theming, Parameter Binding & Two-Pass Local `vars:`:** Applies CLI overrides (`--dpi`, `--palette`, `--param k=v`), evaluates `with:` arguments in the **caller's scope** before binding into the callee (`E401` missing required param, `E402` type mismatch, `E406` unknown parameter in `with:`), evaluates parameter-derived graphic-local `vars:` (scalars, `[x, y]` points, and quoted static/interpolated strings such as reusable SVG paths) prior to `artboard:`/`bounds:` so `bounds:` can reference them, evaluates root artboard bounds with `allow_percent = false` (`E305` on `%`), and finishes deferred `%`/`$artboard.*`-dependent `vars:`.
3. **Recursive `use:`, `slot:`, `pattern` & `polymesh` Expansion:** Expands top-level template delegation, `use:` component instances (with recursion-cycle guard `E403`), `slot` placeholders, `pattern` nodes (`linear`/`polar`/`grid`/`path`/`items`, variable path spacing via `step`/`offsets`/`spacing_ease`, `items`+`path` and `polar`+`items` hybrids, shared inline/`#path_id` helper, loop variables `$i`/`$kept_i`/`$count`/`$t`/`$step_x`/`$step_y`/`$angle`/`$row`/`$col`/`$item.*`, `align_origin`/`anchor` pivot placement, `skip`, extended `overrides` with `origin`/`scale_x`/`scale_y`/`ref`, deterministic SplitMix64 organic jitter `jitter_x`/`jitter_y`/`jitter_rotate`/`jitter_scale` keyed independently by `(seed, $i, channel)`, `4096` cap `E407`, deterministic child IDs `<pattern_id>.0`, ...), and `polymesh` nodes (shared vertex table + watertight N-gon `EvaluatedPolygon` child faces with `style:` / `stroke.color: fill` inheritance and `<mesh_id>.vertices.<vid>.x/y` animation) — all expanding cleanly into standard `EvaluatedGroup` trees requiring zero ThorVG changes.
4. **Property, Paint, Image, Typography, Style, Clip, Mask, Effects & Path Evaluation:** Resolves `style:` references strictly (`E311` on unknown style) and applies `fill`, `stroke` (field-merged, including `stroke.color: fill` solid-fill inheritance with `E316` when missing, `dash`, `dash_offset`, `miter_limit`, `order`, `align`, `trim_start`/`trim_end`, `brush`/`brush_seed`/`brush_variant`/`brush_index`), `opacity`, `blend`, `effects`, and typography defaults (`text_align`, `wrap`, `line_height`, `letter_spacing`, `italic`, `text_baseline`, `baseline_offset`) uniformly across all primitives; evaluates `PaintIR` into `EvaluatedPaint` (solid color, `linear`/`radial` including elliptical `rx`/`ry`/`angle` animated via `fill.rx`/`fill.ry`/`fill.angle` with `E218` mode checks/`conic`/`freeform`/`mesh` gradient, or `EvaluatedImageFill`); resolves `@assets/` paths (`E315`/`E321`) and aspect-safe single-axis image dimensions; parses SVG `d` strings (including W3C elliptical arcs `A`/`a` via `core/eval/path_utils.{h,cpp}`) and TOON `commands` tables into normalized cubic Bézier `EvaluatedPathCommand`s; measures wrapped multi-line text via `ITextMeasurer::measure(..., TextLayoutOptions)` (plus unconstrained `measured_height` when `max_height > 0` for `W412`/`E412` overflow detection) and places curved `text.path` glyphs via the shared `layout_text_on_path` helper along `ArcLengthPath` (`start_offset`, `side`, `path_overflow: clip|wrap|extend`, `text_baseline: alphabetic|middle|top|bottom`, animatable `baseline_offset`); evaluates `origin:` pivots (supporting built-in keywords, custom node/component `anchors:` with `E214` suggestions, `[x, y]`, and `$point_var`), uniform `scale:`, dynamic `visible:`, and timeline tracks with additive `$base` support across all animatable properties.
4b. **Post-Geometry Stroke & First-Party Brush Expansion (`core/eval/brush_expander.{h,cpp}`):** Runs immediately after `resolve_geometry` (so Stage 18 deformers, `#path_id` curves, and `pattern` children are finalized). Evaluates `trim_start`/`trim_end` against actual `ArcLengthPath` length, resolves `@std/brushes/*`, `@brushes/*`, and `@<dep>/brushes/*` (including `brush_group` cycle checks `E317`), selects variants via deterministic FNV-1a/SplitMix64 qualified-node-ID hash (`brush_seed`) or explicit `brush_variant`/`brush_index` expressions, and expands `width_profile` (Fritsch–Carlson monotone smooth or linear), `calligraphic` (chisel nib anisotropy), and `art_brush` (`stretch` or 3-band seamless ping-pong `repeat`) ribbons — plus `align: left|right` constant strokes — into closed filled `EvaluatedPathCommand` loops suitable for ThorVG `FillRule::NonZero`. Emits `W414` (`E414` under `--strict`) when unsupported stroke features (`brush`/`align`/`trim`) are used on `text`.
5. **Two-Phase Global Cross-Subtree Anchor Solver (`pin` vs. `attach`):**
   - **Phase 1:** Builds an arena representing the full expanded scene tree (root nodes, nested groups, `use:` components, and `slot:` expansions) with per-node `parent_idx` and `child_by_id`.
   - **Phase 2:** Resolves `Local`, `World`, and `Bounds` via 3-state DFS across the entire tree, supporting `artboard.<anchor>` at any nesting depth, lexical upward target resolution, and qualified `<group>.<child>.<anchor>` paths, projecting cross-subtree world targets into the parent's local space via `Matrix3x3::inverse()`. Rejects missing targets (`E405`) and global cycles (`E404`, reporting full cycle path).
   - **`pin` (position-only):** aligns `self_anchor` to target anchor's world position `+ offset` with local rotation/scale around `self_anchor` — does **not** inherit target rotation/scale.
   - **`attach` (rigid joint):** composes `target_world_transform * T(target_anchor + offset) * R(local) * S(local) * T(-self_anchor)` projected into the parent's frame — inherits full parent/target translation, rotation, and scale.
6. **World Propagation, Live Reference Clipping (`clip: #node_id`) & Timeline Validation:** Inside `solve_global_anchors()`, after geometry, stroke expansion, bounds, and world transforms converge, `resolve_clip()` resolves live `clip: #<node_path>` references via 3-state DFS with cycle detection (`E404`), missing-target rejection (`E405`), and shape-only validation (`E222`), copying the target's geometry (including `EvaluatedPath::fill_rule`) and projecting `consumer_world.inverse() * target_world` into `node.clip_node`. `propagate_world_transforms()` then propagates parent world transforms to all nested children and intersects visible `world_bounds` with `node.clip_node` while preserving unclipped `local_bounds` and anchors. `fill_rule` inherits from `styles/` and survives `deform:` passes via `extract_primitive_path()`. Finally, `timeline.tracks` targets (including `halftone`/`hatch` `fill.*` and `grain` `effects[i].{amount,scale,seed}`) are validated strictly against `SchemaRegistry` (`E218`).

## Error & Warning Codes (`E218`, `E222`, `E311`–`E321`, `E400`–`E407`, `W411`–`W413`)

| Code | Condition |
| --- | --- |
| `E218` | Timeline track targets a non-existent/unqualified node (with qualified suggestion when matched) or a property unsupported by that node type |
| `E222` | Empty or invalid SVG path string in `path.d`, `pattern.path`, or `text.path` |
| `W411` | `pattern` (`mode: path`) `end_offset <= start_offset` with `count > 1` or `step` (instances collapse to `start_offset`) |
| `W412` | Wrapped `text` node overflows `max_height` during `--check-bounds` (promoted to `E412` under `--strict`, even when `artboard.clip: true`) |
| `W413` | `polymesh` face contains duplicate vertex IDs or is degenerate/collinear (polygon area `< 1e-3 px²`) |
| `W414` | `text` node specifies unsupported stroke features (`brush`, non-center `align`, or `trim_start`/`trim_end`; promoted to `E414` under `--strict`) |
| `E317` | Unknown brush / package reference or cyclic `brush_group` |
| `E311` | Unknown `style:` reference |
| `E315` | Missing or unreadable image asset file |
| `E316` | `stroke.color: fill` used on a node without a solid `fill` |
| `E321` | Asset path escapes owning project root |
| `E400` | Missing entry scene or unknown graphic reference |
| `E401` | Missing required parameter on scene/template/component |
| `E402` | Parameter value does not match declared `ParamType` |
| `E403` | Circular component instantiation or max recursion depth exceeded |
| `E404` | Circular `pin`/`attach` anchor dependency (lists full cycle) |
| `E405` | Unknown anchor target node or anchor name |
| `E406` | Unknown parameter key passed in `with:` |
| `E407` | Pattern instance count negative or exceeds safety cap (`4096`), or negative `jitter_*` magnitude |

## Parametric Curves, Live `#path_id` Graph & Vector Deformers (`Stage 18`)

- **Spline & segment utilities (`core/eval/path_utils.{h,cpp}`):**
  - Centripetal Catmull-Rom ($\alpha = 0.5$) spline builder with natural open-endpoint reflection, cyclic closure, and local relative handle overrides (`in_x`/`in_y`/`out_x`/`out_y`).
  - Exact cubic Bézier reversal (`reverse_path_commands`), arc-length De Casteljau slicing (`slice_path_commands`), watertight segment stitching (`stitch_path_segments`), primitive-to-cubic normalization (`rect`, `circle`, `ellipse`, `line`, `polygon`), and compact SVG `d` serialization (`format_svg_path_d`).
- **Demand-driven `#path_id` resolution:**
  - `SceneEvaluator` resolves `#<node_path>` references on demand inside `solve_global_anchors()` with a shared DFS cycle guard (`E404`) and missing-target diagnostics (`E405`), projecting referenced curves into the consumer's parent space (`consumer_parent_world.inverse() * target_world`).
  - Supports forward references, `visible: false` construction guides, chained `segments:` → `deform:` → `pattern`/`text.path`/`spine` pipelines, and read-only `$time`/`$progress` expression context variables.
- **Composable vector deformers (`core/eval/deformer.{h,cpp}`):**
  - Pure C++20 adaptive cubic subdivision (`<= 0.25px` error tolerance via 4-point cubic interpolation and De Casteljau splitting) implementing `sway`, `wave`, `bend`, `bulge`, `taper`, `twist`, `skew`, deterministic 2D gradient-noise `roughen`, bicubic/bilinear `lattice`, Similarity MLS `pins`, and curve-guided `spine` on vector primitives, `polymesh`, and `group`/`use` subtrees.
- **Non-destructive baking (`core/bake/baker.{h,cpp}`):**
  - Serializes an evaluated scene (`kind: scene`) or subtree (`--node <qualified_id>` → `kind: component`) into standalone TOON parseable by `libs/toon/` with `deform:` stripped and geometry flattened to compact `type: path` commands.
