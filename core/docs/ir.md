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
  - `ManifestIR`: project name, version, configurable directory paths (`art` default, `palettes`, `styles`, `fonts`), defaults (`dpi`, `palette`), `deps`, and `entries`.
  - `PaletteIR`, `StyleIR`, `StrokeIR`, and `FontDeclIR` (`FontSource::File` or `FontSource::System`).
- **Nodes (`core/ir/node.h`):**
  - `NodeIR`: common metadata (`id`, `span`, transforms `x`/`y`/`rotate`/`scale_x`/`scale_y`, `opacity`, `visible`, `style_ref`, `clip_path`, `anchors`, optional `anchor_link`) plus typed `std::variant` payload: `RectIR`, `CircleIR`, `EllipseIR`, `LineIR`, `PolygonIR`, `PathIR` (dual `PathDataIR`: SVG `d` string OR TOON command table), `TextIR`, `ImageIR`, `GroupIR`, `UseIR`, `SlotIR`.
- **Generalized Paint Model (`core/ir/paint.h`):** `PaintIR` represents either a solid `ColorProp` or a typed gradient (`LinearGradientIR`, `RadialGradientIR`, `ConicGradientIR`, `FreeformGradientIR`, `MeshGradientIR`), used on shape/text `fill`, `stroke.color` (`linear`/`radial`/`conic`), `artboard.background`, and `StyleIR::fill`.
- **Canonical Schema Registry (`core/ir/schema_registry.{h,cpp}`):** Single source of truth declaring every allowed key per `.toon` context (`project.toon`, `palette`, `style`, `style_collection`, `stroke`, `font`, `font_collection`, `scene`, `template`, `component`, every node `type`, gradients, `pin`/`attach`, `timeline`) and every per-node animatable property (including gradient sub-targets `fill.angle`, `fill.stops[i].color/offset`, `fill.points[i].color/x/y/weight`, etc.). Drives strict `E220` validation with contextual *"did you mean?"* hints and `E218` timeline validation.
- **Graphics & Project (`core/ir/graphic.h`, `core/ir/project.h`):**
  - `GraphicIR`: represents `scene`, `template`, or `component` files with `params`, optional `artboard`/`bounds`, component-level `anchors`, optional top-level `use`/`with`/`slots`, and `nodes`.
  - `ProjectIR`: aggregates `root_dir`, `ManifestIR`, and deterministic registries for `palettes`, `styles`, `fonts`, and `graphics` with `find_*` lookup helpers.

---

## 2. Project Loader (`core/loader/`)

### Entry Point
```cpp
Result<ir::ProjectIR> codlustrator::loader::load_project(const std::filesystem::path& project_dir);
```

### Loading & Non-Locking Guarantees
1. Reads `project.toon` into memory via `toon::parse_file` (closing every file immediately after reading).
2. Deterministically scans sorted `.toon` files in `palettes/`, `styles/`, and `fonts/` (skipping missing optional directories cleanly).
3. Recursively scans sorted `.toon` files in the configured graphic directory (default `art/`), deriving canonical IDs relative to that root (e.g., `art/components/badge.toon` -> `components/badge`).
4. Accumulates multiple schema errors across files in a single pass.

### Loader Error Codes (`E200`–`E220`)

| Code | Condition |
| --- | --- |
| `E200` | Missing `project.toon` manifest |
| `E201` | Invalid manifest schema (missing `name`, non-positive `dpi`, wrong field types) |
| `E202` | Duplicate resource/graphic ID (includes `note` pointing to original definition) |
| `E203` | Invalid resource or graphic schema (missing/unknown `kind`, malformed block, or mixing `stroke:` with flat `stroke.*`) |
| `E210` | Missing or unknown node `type` |
| `E211` | Missing required fields for a node type |
| `E212` | `path` node specifies both `d` and `commands`, or neither, or malformed commands |
| `E213` | Node specifies both `pin` and `attach` |
| `E214` | Malformed anchor definition (`[x, y]`) or invalid `target` (must be `<node_id>.<anchor>`) |
| `E215` | Unknown or missing `ParamType` in `params:` |
| `E216` | Duplicate node `id` within the same graphic (includes `note` pointing to original definition) |
| `E217` | Malformed `timeline`, `tracks`, `keyframes`, or easing specification |
| `E220` | Unknown property key on any `.toon` object (validated against `SchemaRegistry` with suggestions) |
| `E221` | Invalid gradient schema (unknown type, `< 2` stops/points, conflicting `angle` + `from`/`to`, out-of-range/non-monotonic offsets, `rows * cols != points.size()`, or `mesh`/`freeform` on `stroke.color`) |
