# Scene Evaluator & Named Anchor Solver (`core/eval/`)

## Overview

`core/eval/` evaluates an immutable `ir::ProjectIR` into a concrete, renderer-independent `EvaluatedScene` containing resolved `px` geometry, RGBA colors, resolved `.ttf`/`.otf` font paths, normalized cubic Bézier path commands (`M`, `L`, `C`, `Z`), row-major `3x3` affine world transforms, and axis-aligned `WorldBounds` per node.

`core/eval/` never includes `<thorvg.h>`. Accurate text metrics are injected via the pure `ITextMeasurer` interface (defaulting to `FallbackTextMeasurer` in headless mode and backed by ThorVG in Stage 05).

## Evaluation Pipeline (`core/eval/evaluator.{h,cpp}`)

1. **Dependency & Entry Resolution (`libs/pkg/`):** Loads local `deps:` projects from `project.toon` (rejecting package cycles `E322`) and resolves the entry scene (`options.entry` or `entries.default`).
2. **Theming & Parameter Binding:** Applies CLI overrides (`--dpi`, `--palette`, `--param k=v`), binds template/component `with:` parameters and defaults (`E401` missing required param, `E402` type mismatch), and evaluates root artboard bounds with `allow_percent = false` (`E305` on `%`).
3. **Recursive `use:` & `slot:` Expansion:** Expands top-level template delegation, `use:` component instances (with recursion-cycle guard `E403`), and `slot` placeholders (wrapping injected slot nodes in a container group carrying the slot's anchor constraint).
4. **Property, Style & Path Evaluation:** Applies `style:` defaults, evaluates expressions via `libs/expr/`, resolves fonts via `libs/fonts/`, normalizes SVG `d` strings and TOON `commands` tables into concrete `EvaluatedPathCommand`s, and computes local bounding boxes + 10 built-in anchors (`origin`, `top-left`, `top-center`, `top-right`, `center-left`, `center`, `center-right`, `bottom-left`, `bottom-center`, `bottom-right`) plus custom `anchors:` (where `%` is relative to the node's own local bounds).
5. **Topological Named Anchor Solver (`pin` vs. `attach`):**
   - Resolves sibling/artboard anchor dependencies topologically, rejecting missing targets (`E405`) and cycles (`E404`, reporting full cycle path).
   - **`pin` (position-only):** aligns `self_anchor` to target anchor's world position `+ offset` with local rotation/scale around `self_anchor` — does **not** inherit target rotation/scale.
   - **`attach` (rigid joint):** composes `target_transform * T(target_anchor + offset) * R(local) * S(local) * T(-self_anchor)` — inherits full parent translation, rotation, and scale (ready for Stage 08 articulated animation).
6. **World Propagation:** Recursively propagates parent world transforms to all nested children, computing final `world_transform`, `world_bounds`, and anchor `world_pos`.

## Error Codes (`E400`–`E405`)

| Code | Condition |
| --- | --- |
| `E400` | Missing entry scene or unknown graphic reference |
| `E401` | Missing required parameter on scene/template/component |
| `E402` | Parameter value does not match declared `ParamType` |
| `E403` | Circular component instantiation or max recursion depth exceeded |
| `E404` | Circular `pin`/`attach` anchor dependency (lists full cycle) |
| `E405` | Unknown anchor target node or anchor name |
