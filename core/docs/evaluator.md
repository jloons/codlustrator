# Scene Evaluator & Named Anchor Solver (`core/eval/`)

## Overview

`core/eval/` evaluates an immutable `ir::ProjectIR` into a concrete, renderer-independent `EvaluatedScene` containing resolved `px` geometry, RGBA colors, resolved `.ttf`/`.otf` font paths, normalized cubic Bézier path commands (`M`, `L`, `C`, `Z`), row-major `3x3` affine world transforms, and axis-aligned `WorldBounds` per node.

`core/eval/` never includes `<thorvg.h>`. Accurate text metrics and intrinsic image dimensions are injected via pure interfaces (`ITextMeasurer` and `IImageProber`, with a lightweight built-in `HeaderImageProber` for PNG/JPEG/SVG headers and ThorVG-backed implementations in `core/render/`).

## Evaluation Pipeline (`core/eval/evaluator.{h,cpp}`)

1. **Dependency & Entry Resolution (`libs/pkg/`):** Loads local `deps:` projects from `project.toon` (rejecting package cycles `E322`) and resolves the entry scene (`options.entry` or `entries.default`).
2. **Theming & Parameter Binding:** Applies CLI overrides (`--dpi`, `--palette`, `--param k=v`), evaluates `with:` arguments in the **caller's scope** before binding into the callee (`E401` missing required param, `E402` type mismatch, `E406` unknown parameter in `with:`), and evaluates root artboard bounds with `allow_percent = false` (`E305` on `%`).
3. **Recursive `use:` & `slot:` Expansion:** Expands top-level template delegation, `use:` component instances (with recursion-cycle guard `E403`), and `slot` placeholders (wrapping injected slot nodes in a container group carrying the slot's anchor constraint).
4. **Property, Paint, Image, Style, Clip, Mask, Effects & Path Evaluation:** Resolves `style:` references strictly (`E311` on unknown style) and applies `fill`, `stroke` (field-merged, including `dash` and `dash_offset`), `opacity`, `blend`, `effects`, and text defaults uniformly across all primitives; evaluates `PaintIR` into `EvaluatedPaint` (solid color, `linear`/`radial`/`conic`/`freeform`/`mesh` gradient, or `EvaluatedImageFill` with `%` resolved relative to each node's `local_bounds`); resolves `@assets/` and `@<dep>/assets/` paths with containment checks (`E321`) and existence/probing checks (`E315`), deriving aspect-safe single-axis dimensions for `image` nodes (`width`-only, `height`-only, or natural size); evaluates `group` `rx`/`ry`/`clip`, structured `clip:` shape nodes, `mask:` nodes, and ordered `effects:` stacks; evaluates dynamic `visible:` boolean expressions, expressions via `libs/expr/`, and timeline tracks (including gradient sub-targets, `fill.offset_x/y/scale/rotate`, `stroke.dash_offset`, and `effects[i].*`); resolves fonts via `libs/fonts/`, normalizes SVG `d` strings and TOON `commands` tables into concrete `EvaluatedPathCommand`s, and computes local bounding boxes + 10 built-in anchors plus custom `anchors:`.
5. **Topological Named Anchor Solver (`pin` vs. `attach`):**
   - Resolves sibling/artboard anchor dependencies topologically, rejecting missing targets (`E405`) and cycles (`E404`, reporting full cycle path).
   - **`pin` (position-only):** aligns `self_anchor` to target anchor's world position `+ offset` with local rotation/scale around `self_anchor` — does **not** inherit target rotation/scale.
   - **`attach` (rigid joint):** composes `target_transform * T(target_anchor + offset) * R(local) * S(local) * T(-self_anchor)` — inherits full parent translation, rotation, and scale.
6. **World Propagation & Timeline Validation:** Recursively propagates parent world transforms to all nested children, then validates every `timeline.tracks` target against the evaluated scene and `SchemaRegistry` (`E218` on missing target node or unsupported property for that node type).

## Error Codes (`E218`, `E311`, `E400`–`E406`)

| Code | Condition |
| --- | --- |
| `E218` | Timeline track targets a non-existent node or a property unsupported by that node type |
| `E311` | Unknown `style:` reference |
| `E315` | Missing or unreadable image asset file |
| `E321` | Asset path escapes owning project root |
| `E400` | Missing entry scene or unknown graphic reference |
| `E401` | Missing required parameter on scene/template/component |
| `E402` | Parameter value does not match declared `ParamType` |
| `E403` | Circular component instantiation or max recursion depth exceeded |
| `E404` | Circular `pin`/`attach` anchor dependency (lists full cycle) |
| `E405` | Unknown anchor target node or anchor name |
| `E406` | Unknown parameter key passed in `with:` |
