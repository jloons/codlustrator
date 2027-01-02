# Core Project IR & Non-Locking Loader (`core/ir/`, `core/loader/`)

## Overview

`core/ir/` defines the immutable, UI-agnostic, renderer-independent Intermediate Representation (IR) of a **codlustrator** project, and `core/loader/` parses multi-file `.toon` projects into `ProjectIR` while accumulating structural schema diagnostics across all files.

Neither `core/ir/` nor `core/loader/` includes `<thorvg.h>`; ThorVG remains strictly isolated in `core/render/`.

---

## 1. IR Data Model (`core/ir/`)

- **`EvaluableProp<T>` (`core/ir/prop.h`):** Wraps authorable visual properties (`LengthProp`, `NumberProp`, `AngleProp`, `ColorProp`, `StringProp`, `BoolProp`) as either a typed literal `T` or a `RawExpr { text, span }`. Designed so Stage 08 can extend the variant with `KeyframeTrack<T>` without rewriting the IR.
- **`AnchorDeclIR` & `AnchorLinkIR` (`core/ir/anchor.h`):**
  - `AnchorDeclIR`: named local anchor socket `{ name, x, y, span }`.
  - `AnchorLinkIR`: connects a node's `self_anchor` to `<target_node_id>.<target_anchor>` in either `AnchorMode::Pin` (position-only) or `AnchorMode::Attach` (rigid transform joint) with optional `[offset_x, offset_y]`.
- **Resources (`core/ir/resources.h`):**
  - `ManifestIR`: project name, version, configurable directory paths (`art`, `palettes`, `styles`, `brushes`, `fonts`, `assets`, `renders`), defaults (`dpi`, `palette`), `deps`, and `entries`.
  - `PaletteIR`, `StyleIR` (including optional `fill_rule`, `effects`, `blend`, and typography defaults `text_align`/`wrap`/`line_height`/`letter_spacing`/`italic`/`text_baseline`/`baseline_offset`/`text_box`), `StrokeIR` (including `color_from_fill`, `dash`, `dash_offset`, `miter_limit`, `order`, `align`, `trim_start`, `trim_end`, `brush`, `brush_seed`, `brush_variant`, `brush_index`), `BrushIR`/`BrushGroupIR` (with `variants:`, `medium`, `tags`, `custom_tags`, `recommended_width`), and `FontDeclIR` (`FontSource::File` or `FontSource::System`).
  - **Built-in Brush Catalog (`core/ir/brush_catalog.{h,cpp}`):** Single source of truth for canonical `medium` (8 values) and `tags` (15 values) plus the 17 compiled `@std/brushes/*` parametric brushes.
- **Effects & Compositing (`core/ir/effects.h`):**
  - `BlendMode` (17 ThorVG blend modes), `MaskMethod` (`alpha`, `inv-alpha`, `luma`, `inv-luma`, `add`, `subtract`, `intersect`, `difference`, `lighten`, `darken`), `GrainBlend` (`overlay`, `soft-light`, `multiply`), and the 6 standard `EffectIR` types (`DropShadowEffectIR`, `InnerShadowEffectIR`, `OuterGlowEffectIR`, `InnerGlowEffectIR`, `BlurEffectIR`, `GrainEffectIR`).
- **Nodes (`core/ir/node.h`):**
  - `NodeIR`: common metadata (`id`, `span`, transforms `x`/`y`/`origin`/`rotate`/`scale`/`scale_x`/`scale_y`, `opacity`, `visible`, `style_ref`, structured `clip_node`, live reference `clip_ref` (`#<node_path>`), `mask`, `effects`, `blend`, `anchors`, optional `anchor_link` with qualified target paths) plus typed `std::variant` payload across 3 tiers:
    - Basic Primitives: `RectIR`, `CircleIR`, `EllipseIR`, `LineIR`, `PolygonIR` (supporting `$point_var` vertices), `PathIR` (dual `PathDataIR`: SVG `d` string with `A`/`a` arcs, TOON command table, parametric `points:`, or `segments:`, plus optional `fill_rule: nonzero | evenodd`), `TextIR` (multi-line layout with `Number|Length|em` `line_height` and `text_box: cap | ascent | tight`, default `cap` + curved `path`/`start_offset`/`side`/`path_overflow`/`text_baseline`/`baseline_offset`), `ImageIR` (`src`, `width`, `height`, `fit`, `align`, `filter`).
    - Structural Nodes: `GroupIR` (`width`, `height`, `rx`, `ry`, `clip`, `children`), `UseIR`, `SlotIR`.
    - Compound / Generative Nodes: `PatternIR` (`linear`/`polar`/`grid`/`path`/`items`, `path_step`/`offsets`/`spacing_ease`, `items`+`path`/`polar`+`items` hybrids, `align_origin`/`anchor`, `skip`, extended `overrides` with `origin`/`scale_x`/`scale_y`/`ref`, deterministic `jitter_x`/`jitter_y`/`jitter_rotate`/`jitter_scale`/`seed`, prototype `node`), `PolyMeshIR` (`vertices` table + N-gon `faces` table validated strictly with `E222`).
- **Generalized Paint Model (`core/ir/paint.h`):** `PaintIR` represents a solid `ColorProp`, a typed gradient (`LinearGradientIR`, `RadialGradientIR` with scalar `r` or mutually exclusive elliptical `rx`/`ry` + `angle`, `ConicGradientIR`, `FreeformGradientIR`, `MeshGradientIR`), an `ImageFillIR` (`type: image`), or a procedural pattern fill (`HalftoneFillIR` with `circle|diamond|square` and uniform or linear/radial fade; `HatchFillIR` with optional `cross_angle` and deterministic `jitter`/`seed`), used on shape/text `fill`, `stroke.color` (`linear`/`radial`/`conic`), `artboard.background`, and `StyleIR::fill`.
- **Declarative TOON↔IR Schema Module (`core/schema/{enums.h,codecs.{h,cpp},registry.{h,cpp}}`):** Single source of truth built on `libs/toon/codec.{h,cpp}` binding every IR enum (`EnumSpec` with exhaustive `-Wswitch` compile-time coverage) and every `.toon` object schema (`project.toon`, `palette`, `style`, `style_collection`, `stroke`, `brush`, `brush_collection`, `brush_group`, `font`, `font_collection`, `scene`, `template`, `component`, all 13 node types, `point`, gradients, `image_fill`, `halftone`, `hatch`, `mask`, all 6 `effects`, all 11 `deform` deformers, `path` command/point/segment rows, `pattern_override`, `polymesh` vertex/face rows, `pin`/`attach`, `timeline`). Shared field sets (`make_common_node_fields`, `make_flat_stroke_bindings`, `make_shadow_bindings`, `make_brush_entry_bindings`) guarantee that both `style*` and `polymesh.faces` accept the exact same flat `stroke.*` columns. Drives decoding, `E220` hints, `E218` timeline validation, `codlustrator schema [topic]`, and auto-generated `SCHEMA_REFERENCE` / `ANIMATABLE_REFERENCE` tables.
- **Graphics & Project (`core/ir/graphic.h`, `core/ir/project.h`):**
  - `GraphicIR`: represents `scene`, `template`, or `component` files with `params`, sequential local `vars:` (scalars and `[x, y]` points), optional `artboard`/`bounds` (`BoundsIR::is_auto` supports `bounds: auto` on `kind: component`), component-level `anchors`, optional top-level `use`/`with`/`slots`, and `nodes`.
  - `ProjectIR`: aggregates `root_dir`, `ManifestIR`, and deterministic registries for `palettes`, `styles`, `brushes`, `brush_groups`, `fonts`, and `graphics` with `find_*` lookup helpers.

---

## 2. Project Loader (`core/loader/`)

### Entry Point
```cpp
Result<ir::ProjectIR> codlustrator::loader::load_project(const std::filesystem::path& project_dir);
```

### Loading & Non-Locking Guarantees
1. Reads `project.toon` into memory via `toon::parse_file` (closing every file immediately after reading).
2. Deterministically scans sorted `.toon` files in `palettes/`, `styles/`, `brushes/`, and `fonts/` (skipping missing optional directories cleanly).
3. Recursively scans sorted `.toon` files in the configured graphic directory (default `art/`), deriving canonical IDs relative to that root (e.g., `art/components/badge.toon` -> `components/badge`).
4. Accumulates multiple schema errors across files in a single pass.

### Loader Error Codes (`E200`–`E222`)

| Code | Condition |
| --- | --- |
| `E200` | Missing `project.toon` manifest |
| `E201` | Invalid manifest schema (missing `name`, non-positive `dpi`, wrong field types) |
| `E202` | Duplicate resource/graphic ID (includes `note` pointing to original definition) |
| `E203` | Invalid resource or graphic schema (missing/unknown `kind`, malformed block, or mixing `stroke:` with flat `stroke.*`) |
| `E210` | Missing or unknown node `type` |
| `E211` | Missing required fields for a node type |
| `E212` | `path` node mixes or omits geometry modes (`d`, `commands`, `points`, `segments`), misuses `curve`/`closed`, or has malformed command/point/segment entries |
| `E213` | Node specifies both `pin` and `attach` |
| `E214` | Malformed anchor definition (`[x, y]`), invalid `origin`, or invalid `target` (`<node_path>.<anchor>`) |
| `E215` | Unknown or missing `ParamType` in `params:` |
| `E216` | Duplicate node `id` within the same graphic (includes `note` pointing to original definition) |
| `E217` | Malformed `timeline`, `tracks`, `keyframes`, or easing specification |
| `E220` | Unknown property key on any `.toon` object (validated against `SchemaRegistry` with suggestions) |
| `E221` | Invalid paint, gradient, image fill, stroke dash, `clip:`, `mask:`, `blend:`, or `effects:` schema (e.g., unknown type/mode, `< 2` stops/points, `rows * cols != points.size()`, non-shape `clip:`, or raster fill on `stroke.color`) |
| `E222` | Invalid typography enum (`text_align`, `wrap`, `side`, `path_overflow`, `text_baseline`, `text_box`), `pattern` schema (`mode`, missing/conflicting or mode-incompatible fields, `step`/`offsets`/`spacing_ease`, `items`+`path` `t`/`offset` columns, `align_origin`/`anchor`, `skip`, `overrides` including `ref` on non-`use` prototypes), `polymesh` schema (duplicate/unknown vertex IDs with space-separator hint, `< 3` face vertices), or invalid/empty SVG path strings |
