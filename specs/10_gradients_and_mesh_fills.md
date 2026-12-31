# Stage 10 — Multi-Stop Gradients & Mesh / Freeform Node Gradients

## Purpose

Add rich declarative gradient painting to **codlustrator** — covering ThorVG-native multi-stop **linear**, **radial** (with focal point/circle), and **conic** gradients, plus **mesh** (2D grid) and **freeform** (arbitrary scattered color nodes, Adobe Illustrator style) gradients synthesized cleanly inside the isolated render bridge.

---

## 1. Generalized Paint Model (`core/ir/` & `core/eval/`)

Replace solid-color-only `fill` and `stroke.color` with a generalized `PaintProp` / `EvaluatedPaint` variant supporting:
1. **Solid color** (`#RRGGBB`, `$palette.primary`, `alpha(...)`, `mix(...)`) — unchanged ergonomics.
2. **Gradient paint** (`linear`, `radial`, `conic`, `mesh`, `freeform`).
3. *(Extended in Stage 11 with **image** fills on closed shapes.)*

### Where Gradients Are Supported
- `fill:` on `rect`, `circle`, `ellipse`, `polygon`, `path`, `text`, and `artboard.background`.
- `stroke.color:` (or `stroke.fill:`) on `rect`, `circle`, `ellipse`, `line`, `polygon`, `path` (linear, radial, conic via ThorVG `Shape::strokeFill(Fill*)`).
- Reusable inside `styles/*.toon` (`kind: style` and `style_collection` objects), so themes and `--palette` swaps update all gradient stops and mesh node colors automatically.

---

## 2. Native Multi-Stop Gradients (Linear, Radial, Conic)

All stop offsets accept `[0..1]` numbers or `%` (`0%`..`100%`), and stop colors accept full color expressions (`$palette.*`, `alpha(...)`, `lighten(...)`, `mix(...)`). Coordinates inside gradients resolve relative to the target node's local bounding box (`%` of shape width/height, or explicit `px`).

### Linear Gradient
```toon
fill:
  type: linear
  angle: 135deg              // shorthand (default: 0deg left-to-right), OR explicit from/to:
  // from: [0%, 0%]
  // to: [100%, 100%]
  spread: pad                // pad (default) | reflect | repeat
  stops[3]{offset,color}:
    0%,$palette.primary
    55%,$palette.accent
    100%,"alpha($palette.bg, 0.0)"
```
- Maps directly to `tvg::LinearGradient` (`linear(x1, y1, x2, y2)`, `colorStops`, `spread`).

### Radial Gradient (with Optional Focal Point / Circle)
```toon
fill:
  type: radial
  center: [50%, 50%]         // default: [50%, 50%]
  r: 50%                     // default: 50% (diagonal or max axis)
  focal: [35%, 35%]          // optional focal point (defaults to center)
  fr: 0px                    // optional start/focal circle radius (default: 0)
  spread: pad                // pad | reflect | repeat
  stops[3]{offset,color}:
    0%,$palette.highlight
    60%,$palette.primary
    100%,$palette.shadow
```
- Maps directly to `tvg::RadialGradient` (`radial(cx, cy, r, fx, fy, fr)`, `colorStops`, `spread`).

### Conic Gradient
```toon
fill:
  type: conic
  center: [50%, 50%]         // default: [50%, 50%]
  angle: 0deg                // start angle clockwise from 3 o'clock (default: 0deg)
  stops[4]{offset,color}:
    0%,$palette.primary
    33%,$palette.accent
    66%,$palette.secondary
    100%,$palette.primary
```
- Maps directly to ThorVG 1.2's `tvg::ConicGradient` (`conic(cx, cy, angle)`, `colorStops`).

---

## 3. Complex 2D Node Gradients (`mesh` & `freeform`)

Because ThorVG 1.2 does not provide a native 2D mesh/freeform gradient primitive, `core/render/` synthesizes a high-precision premultiplied `ABGR8888` pixel surface in pure C++20 (zero external dependencies) sized to the node's rendered pixel bounds (respecting `--scale`), wraps it in a `tvg::Picture`, clips it to the exact vector shape via `Paint::clip(tvg::Shape*)`, and paints any shape `stroke` cleanly on top.

### A. Freeform Node Gradient (`type: freeform`) — Arbitrary Color Points
Allows placing arbitrary color control nodes anywhere inside or around a shape (equivalent to Adobe Illustrator's Freeform Gradient — Points mode / Aurora gradients):
```toon
fill:
  type: freeform
  power: 2.0                 // optional falloff exponent (default: 2.0)
  background: $palette.bg    // optional base color for subtle edge blending
  points[4]{x,y,color,weight}:
    15%,20%,$palette.primary,1.0
    85%,25%,$palette.accent,1.2
    30%,85%,#ff6b9d,0.9
    80%,80%,$palette.surface,1.0
```
- Each point has `(x, y)` (in `%` or `px` relative to shape bounds), `color` (full color expression), and optional `weight` (default `1.0`) / `radius` (optional influence radius).
- Evaluated using smooth Shepard / radial-basis interpolation in premultiplied RGBA (or linear-light RGB with smooth gamma conversion) so transitions are silky without banding or harsh Voronoi seams.

### B. Grid Mesh Gradient (`type: mesh`) — Structured 2D Patch Mesh
Allows defining an `R x C` grid of deformable control vertices with per-vertex colors (equivalent to Adobe Illustrator's Mesh Gradient grid):
```toon
fill:
  type: mesh
  rows: 2
  cols: 2
  interpolation: smooth      // smooth (bicubic/Hermite, default) | linear (bilinear)
  points[4]{x,y,color}:
    0%,0%,#ff4d8d
    100%,0%,#38e8ff
    0%,100%,#101426
    100%,100%,#ffd166
```
- Validates `points.size() == rows * cols` with `rows >= 2` and `cols >= 2` (`E221`).
- Supports non-uniform / warped internal mesh vertex positions `(x, y)` via bilinear/Coons-patch parameterization across each `(row, col)` cell, enabling organic folds and irregular multi-color shading.

---

## 4. Parameterization, Animation & Validation

- **Full parameter & expression support:** Every numeric, length, angle, and color field inside `linear`, `radial`, `conic`, `freeform`, and `mesh` gradients uses typed evaluable properties (`LengthProp`, `NumberProp`, `AngleProp`, `ColorProp`) — so `$param`, `$vars`, `$palette.*`, and color/math expressions work uniformly across stops, angles, centers, radii, focal points, and mesh/freeform control nodes.
- **Timeline animation of gradients:** `timeline.tracks` supports animating gradient sub-properties over continuous time:
  - Linear/Conic: `<node>.fill.angle`, `<node>.fill.from.x`, `<node>.fill.from.y`, `<node>.fill.to.x`, `<node>.fill.to.y`, `<node>.fill.center.x`, `<node>.fill.center.y`.
  - Radial: `<node>.fill.center.x`, `<node>.fill.center.y`, `<node>.fill.r`, `<node>.fill.focal.x`, `<node>.fill.focal.y`, `<node>.fill.fr`.
  - Stops (linear/radial/conic): `<node>.fill.stops[i].color`, `<node>.fill.stops[i].offset` (and `<node>.stroke.color.stops[i].color` / `.offset` for gradient strokes).
  - Mesh & Freeform control nodes: `<node>.fill.points[i].color`, `<node>.fill.points[i].x`, `<node>.fill.points[i].y`, `<node>.fill.points[i].weight` — enabling smooth animated color transitions and drifting aurora/mesh gradients.
  - Out-of-range stop/point indices emit `E218` during `check`.
- **Schema validation (`E221`):**
  - Require at least 2 `stops` for `linear`/`radial`/`conic`, monotonic offsets in `[0, 1]` (or `[0%, 100%]`), and valid `spread` values.
  - Require at least 2 `points` for `freeform` and `rows * cols` points (`rows >= 2, cols >= 2`) for `mesh`.
- **Safety:** Ensure `core/render/` mesh/freeform rasterization caps maximum temporary buffer allocation safely and handles degenerate zero-size bounds without division by zero or UB.

---

## Acceptance Criteria

- [ ] `linear`, `radial` (with focal), and `conic` multi-stop gradients render cleanly on shapes, strokes, text, and `artboard.background`.
- [ ] `freeform` and `mesh` gradients rasterize deterministically in `core/render/`, clip cleanly to arbitrary vector shapes (`rect`, `circle`, `ellipse`, `polygon`, `path`), respect `--scale`, and render strokes cleanly on top.
- [ ] Gradient stops, angles, centers, and mesh/freeform points resolve `$param`, `$vars`, `$palette.*`, and color expressions dynamically, and can be animated via `timeline.tracks` (`fill.stops[i].color`, `fill.points[i].color/x/y`, `fill.angle`, etc.).
- [ ] Invalid gradient schemas (missing stops, out-of-range offsets, mismatched `rows * cols`) fail `check` with `E221`.
- [ ] Unit and pixel-verification tests in `tests/test_render.cpp` and `tests/test_eval.cpp` pass cleanly under ASan + UBSan.
- [ ] Documented in `core/docs/renderer.md`, `docs/language.md`, and `skills/codlustrator/SKILL.md`.
