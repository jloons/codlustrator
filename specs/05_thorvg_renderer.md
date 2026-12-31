# Stage 05 — ThorVG Render Bridge & Scene Inspection

## Purpose

Implement the isolated **ThorVG rendering bridge** (`core/render/`) that translates a renderer-independent `EvaluatedScene` into ThorVG paints, rasterizes to RGBA/PNG via ThorVG's CPU engine, and provides accurate bounding-box measurement (especially for rendered text) to power `codelustrator inspect`.

---

## 1. Strict Isolation Boundary (`core/render/`)

- `core/render/` is the **only** first-party module permitted to `#include <thorvg.h>`.
- Public header `core/render/renderer.h` exposes only `codelustrator` types (`EvaluatedScene`, `RenderOptions`, `ImageBuffer`, `TextMetrics`, `Result<T>`).
- ThorVG lifecycle (`tvg::Initializer::init()` / `term()`) is managed via a scoped RAII `RenderSession` object owned by the caller (no leaky global state).

---

## 2. Node-to-ThorVG Mapping

| `EvaluatedScene` Node | ThorVG Paint | Notes |
| --- | --- | --- |
| `rect` | `tvg::Shape::appendRect(x, y, w, h, rx, ry)` | Solid fill or linear/radial gradient + stroke (width, cap, join, dash) |
| `circle` / `ellipse` | `tvg::Shape::appendCircle(cx, cy, rx, ry)` | Fill + stroke |
| `line` | `tvg::Shape` (`moveTo` + `lineTo`) | Stroke properties |
| `polygon` | `tvg::Shape` (`moveTo` + `lineTo...` + `close`) | Fill + stroke |
| `path` | `tvg::Shape` (`moveTo`, `lineTo`, `cubicTo`, `close`) | Normalized from either SVG `d` string or TOON command table (quadratic `Q` promoted to cubic, arcs `A` converted to cubics) |
| `text` | `tvg::Text` (`font`, `size`, `text`, `fill`) | Loads resolved `.ttf`/`.otf` file via `tvg::Text::load(...)` (cached per font path within `RenderSession`) |
| `image` | `tvg::Picture` (`load(path)`) | Supports PNG, JPG, and embedded SVG via ThorVG static loaders |
| `group` | `tvg::Scene` | Applies group opacity, blend mode, optional clip/mask (`CompositeMethod::ClipPath`) |

### Transforms & Gradients
- Each node's resolved `3x3` world (or hierarchical local) affine matrix maps directly to `tvg::Paint::transform(tvg::Matrix)`.
- `LinearGradient` and `RadialGradient` map to `tvg::LinearGradient` / `tvg::RadialGradient` with color stops converted from `0..1` + RGBA.
- Artboard background renders as a base rectangle filling `[0, 0, artboard_w, artboard_h]` (or transparent if background is `none` / `transparent`).

---

## 3. Text Bounding-Box Feedback (for Anchors & `inspect`)

Unlike rectangles and circles, text dimensions depend on font metrics and glyph outlines:
- `core/render/` exposes a lightweight `TextMeasurer` interface (backed by ThorVG `tvg::Text::bounds()`) that `core/eval/` can query via dependency injection **without** `core/eval/` depending on ThorVG headers.
- This ensures `pin: { self: center, target: hero_card.title_anchor }` centers text accurately by its true rendered glyph bounds, and `inspect` reports exact pixel bounding boxes for every text element.

---

## 4. Outputs

- **In-memory RGBA buffer (`ImageBuffer { uint32_t width, height; std::vector<uint8_t> rgba; }`):** Ideal for tests, future GUI editors, and programmatic embedding.
- **PNG export (`render_to_png`):** Writes rendered RGBA image to disk using ThorVG's built-in static PNG saver (zero external `libpng` dependency). Uses atomic write (temp file + rename) when writing to disk.

---

## 5. Scene Inspection (`core/inspect/`)

Generates a structured `SceneInspection` from an `EvaluatedScene`:
- Artboard dimensions (`px` + effective `dpi`), active palette, evaluated parameters, and `time_sec`.
- Flat or hierarchical node table containing: `id`, `type`, `x`, `y`, `w`, `h` (world bounding box), `opacity`, `visible`, and resolved named anchor world positions.
- Serializable cleanly to **TOON** (compact default for AI agents) and **JSON** (for external tooling).

## Acceptance Criteria

- [ ] `core/render/` isolates `<thorvg.h>` completely; no other module includes ThorVG headers.
- [ ] Renders all MVP node types (`rect`, `circle`, `ellipse`, `line`, `polygon`, `path`, `text`, `image`, `group`), gradients, strokes, opacity, transforms, and clip paths to both `ImageBuffer` and PNG.
- [ ] `TextMeasurer` provides real glyph bounding boxes to `core/eval/` for accurate text anchoring.
- [ ] `core/inspect/` emits accurate world bounding boxes and resolved anchor positions in both TOON and JSON formats.
- [ ] Automated tests verify pixel output (e.g., expected RGBA colors at key coordinates for shapes, transforms, gradients, text, and clipping) under ASan + UBSan with zero leaks.
- [ ] Documented in `core/docs/renderer.md`.
