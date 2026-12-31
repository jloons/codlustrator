# ThorVG Render Bridge & Scene Inspection (`core/render/`, `core/inspect/`)

## Overview

- **`core/render/`** is the **sole** first-party module permitted to `#include <thorvg.h>`. It translates renderer-independent `eval::EvaluatedScene` graphs into ThorVG 1.2.0 CPU paints, measures real glyph bounding boxes for `core/eval/`, rasterizes RGBA pixel buffers, and saves PNG files atomically.
- **`core/inspect/`** is renderer-independent (zero `<thorvg.h>` includes) and serializes evaluated scenes (artboard metadata, node world bounding boxes, and resolved named anchor coordinates) to **TOON** or **JSON**.

---

## 1. Render Session & Font Cache (`core/render/session.{h,cpp}`)

- `RenderSession` manages `tvg::Initializer::init(0)` / `term()` via RAII and PIMPL (zero ThorVG headers in `session.h`).
- **Non-locking, collision-free font cache:** `ensure_font_loaded(font_path, out_key)` reads `.ttf`/`.otf` bytes into memory, closes the file handle immediately, registers the font in ThorVG keyed by canonical path (`tvg::Text::load(key, bytes, size, mime, /*copy=*/true)`), and unloads all cached keys cleanly in `~RenderSession()`.
- **`text_measurer()`:** Exposes a `const eval::ITextMeasurer&` backed by `tvg::Text::bounds()` so `core/eval/` aligns text nodes using real rendered glyph dimensions without coupling to ThorVG.

---

## 2. Scene Rasterizer & Atomic PNG Saver (`core/render/renderer.{h,cpp}`)

### Public API
```cpp
Result<ImageBuffer> render_scene(const RenderSession& session,
                                 const eval::EvaluatedScene& scene,
                                 const RenderOptions& options = {});

Result<bool> save_image_png(const RenderSession& session,
                            const ImageBuffer& image,
                            const std::filesystem::path& output_path,
                            uint32_t quality = 100);

Result<bool> render_scene_to_png(const RenderSession& session,
                                 const eval::EvaluatedScene& scene,
                                 const std::filesystem::path& output_path,
                                 const RenderOptions& options = {});
```

### Node & Paint Mapping
- `EvaluatedRect`, `EvaluatedCircle`, `EvaluatedEllipse`, `EvaluatedLine`, `EvaluatedPolygon`, `EvaluatedPath` (`M`/`L`/`C`/`Z`) -> `tvg::Shape` with solid or native ThorVG gradient (`LinearGradient`, `RadialGradient` with focal point/radius, `ConicGradient`) fills and strokes.
- **CPU 2D Node Gradients (`core/render/gradient_rasterizer.{h,cpp}`):** `EvaluatedFreeformGradient` (Shepard/Gaussian weighted color nodes) and `EvaluatedMeshGradient` (`rows × cols` deformable quad grid with `smooth` Catmull-Rom bicubic or `linear` bilinear interpolation) synthesize premultiplied `ABGR8888` pixel buffers (capped safely at `4096px` per axis, RAII-owned for the canvas lifetime), wrapped in `tvg::Picture` and clipped to the exact vector shape via `Paint::clip(Shape*)` (with strokes rendered cleanly on top) or masked to `EvaluatedText` via `MaskMethod::Alpha`.
- `EvaluatedText` -> `tvg::Text` (loaded via `RenderSession` memory cache, solid or gradient fill, optional outline).
- `EvaluatedImage` -> `tvg::Picture` (PNG/JPG/SVG static loaders).
- `EvaluatedGroup` -> `tvg::Scene` preserving hierarchical transforms and group opacity.
- Output dimensions match `round(artboard_w * scale)` x `round(artboard_h * scale)`.

### Atomic PNG Export
`save_image_png` wraps `ImageBuffer::pixels` via `tvg::Picture::load(pixels, w, w, h, ColorSpace::ABGR8888, /*userOwned=*/true)`, writes to a sibling temporary file ending in `.png` (required for ThorVG's extension-based `PngSaver` dispatch), syncs, and atomically renames to `output_path`.

### Error Codes (`E500`–`E504`)

| Code | Condition |
| --- | --- |
| `E500` | Uninitialized `RenderSession` or invalid artboard/scale |
| `E501` | ThorVG `SwCanvas` allocation or draw/sync failure |
| `E502` | Failed to load `.ttf`/`.otf` font in ThorVG |
| `E503` | Failed to load image asset in ThorVG |
| `E504` | PNG saver or atomic rename failure |

---

## 3. Scene Inspection (`core/inspect/inspector.{h,cpp}`)

```cpp
std::string inspect_scene(const eval::EvaluatedScene& scene,
                          const InspectOptions& options = {});
```
- **TOON (`InspectFormat::Toon`, default):** Compact output with `artboard:`, `nodes[N]{id,type,x,y,w,h,opacity,visible}:`, and optional `anchors[M]{node,anchor,x,y}:` — guaranteed valid TOON round-trip parseable by `libs/toon/`.
- **JSON (`InspectFormat::Json`):** Structured JSON object with `artboard`, `nodes`, and optional `anchors`.
