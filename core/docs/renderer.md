# ThorVG Render Bridge & Scene Inspection (`core/render/`, `core/inspect/`)

## Overview

- **`core/render/`** is the **sole** first-party module permitted to `#include <thorvg.h>`. It translates renderer-independent `eval::EvaluatedScene` graphs into ThorVG 1.2.0 CPU paints, measures real glyph bounding boxes for `core/eval/`, rasterizes RGBA pixel buffers, and saves PNG files atomically.
- **`core/inspect/`** is renderer-independent (zero `<thorvg.h>` includes) and serializes evaluated scenes (artboard metadata, node world bounding boxes, and resolved named anchor coordinates) to **TOON** or **JSON**.

---

## 1. Render Session & Font Cache (`core/render/session.{h,cpp}`)

- `RenderSession` manages `tvg::Initializer::init(0)` / `term()` via RAII and PIMPL (zero ThorVG headers in `session.h`).
- **Non-locking, collision-free font cache:** `ensure_font_loaded(font_path, out_key)` reads `.ttf`/`.otf` bytes into memory, closes the file handle immediately, registers the font in ThorVG keyed by canonical path (`tvg::Text::load(key, bytes, size, mime, /*copy=*/true)`), and unloads all cached keys cleanly in `~RenderSession()`.
- **`text_measurer()` & `image_prober()`:** Expose `const eval::ITextMeasurer&` (backed by `tvg::Text::bounds()` with full `layout`/`wrap`/`align`/`spacing`/`italic` parity and per-glyph `tvg::Text::metrics()` for curved text-on-path) and `const eval::IImageProber&` (backed by `tvg::Picture::load()` + `size()`) so `core/eval/` computes exact text and image dimensions without coupling to ThorVG.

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
- `EvaluatedRect`, `EvaluatedCircle`, `EvaluatedEllipse`, `EvaluatedLine`, `EvaluatedPolygon`, `EvaluatedPath` (`M`/`L`/`C`/`Z`, with `Shape::fillRule(FillRule::NonZero | EvenOdd)`) -> `tvg::Shape` with solid or native ThorVG gradient (`LinearGradient`, `RadialGradient` with focal point/radius and elliptical `Fill::transform()` for `rx`/`ry`/`angle` around `center`, `ConicGradient`) fills and strokes (`strokeDash`, `strokeMiterlimit`, `order(strokeFirst)`, `trimpath`). When a shape combines `fill` with trimmed stroke (since ThorVG trims fills too), uses closed `align: inside` (`Paint::clip` at `2× width`) / `align: outside` (`order: under` at `2× width` for opaque solid fills, else `MaskMethod::InvAlpha`), or carries expanded `brush` / `align: left|right` ribbons (`EvaluatedStroke::has_expanded_path`), `build_vector_shape_paint` splits fill and stroke inside a `tvg::Scene` ordered by `stroke.order`. Zero-length trims (`trim_end <= trim_start`) omit stroke emission cleanly.
- **CPU 2D Node Gradients & Procedural Pattern Fills (`core/render/gradient_rasterizer.{h,cpp}`):** `EvaluatedFreeformGradient` (Shepard/Gaussian weighted color nodes), `EvaluatedMeshGradient` (`rows × cols` deformable quad grid with `smooth` Catmull-Rom bicubic or `linear` bilinear interpolation), `EvaluatedHalftoneFill` (anti-aliased SDF `circle`/`diamond`/`square` screentones with uniform or linear/radial fade and optional 3×3 neighborhood overlap), and `EvaluatedHatchFill` (analytic SDF parallel/cross-hatched lines with deterministic smooth value-noise `jitter` + `seed`) synthesize premultiplied `ABGR8888` pixel buffers (capped safely at `4096px` per axis, RAII-owned for the canvas lifetime), wrapped in `tvg::Picture` and clipped to the exact vector shape via `Paint::clip(Shape*)` (respecting `FillRule`, with strokes rendered cleanly on top) or masked to `EvaluatedText` via `MaskMethod::Alpha`.
- **Images & Shape Image Frames:** `EvaluatedImage` and `EvaluatedImageFill` (`fill: { type: image }`) load PNG, JPEG, and SVG assets via `tvg::Picture` with `fit` (`contain`/`cover`/`stretch`), `align`, `offset`, `scale`, `rotate`, and `Picture::filter(Bilinear|Nearest)`. On vector shapes, `EvaluatedImageFill` clips the fitted picture to the shape geometry and renders strokes on top; on `EvaluatedText`, it masks via `MaskMethod::Alpha`.
- `EvaluatedText` -> `tvg::Text` (loaded via `RenderSession` memory cache, solid/gradient/image fill, optional outline, full ThorVG 1.2 `layout`/`wrap`/`align`/`spacing`/`italic` multi-line typography; applies `text_box` vertical shift `text_offset_y` inside a composed transform wrapper and compensates vector gradient Y coordinates so rendered pixels match `local_bounds` and anchors exactly; or a `tvg::Scene` of per-glyph transformed `tvg::Text` paints when `on_path` is enabled).
- `EvaluatedGroup` -> `tvg::Scene` preserving hierarchical transforms, group opacity, and optional rounded-rectangle `clip: true` bounds clipping (`rx`/`ry`).
- **Clipping, Masking, Blend Modes & Visual Effects:** Every node supports structured inline or resolved live `#node_id` `clip:` shapes (`Paint::clip`, preserving `FillRule::EvenOdd`), `mask:` (`Paint::mask` with all 10 `MaskMethod` modes), `blend:` (`Paint::blend` with 17 blend modes — non-`Scene` blended nodes are automatically isolated in a `tvg::Scene` so ThorVG composites translucent fill alpha and `opacity < 1.0` accurately), and ordered `effects:` stacks:
  - `drop_shadow` -> `tvg::SceneEffect::DropShadow` (converting codlustrator screen-space `offset_x`/`offset_y` to ThorVG's 0°-up angle via `atan2(dx, -dy)`).
  - `outer_glow` -> centered colored `DropShadow(dist=0)` or blurred duplicate behind-copy when `color: self`.
  - `blur` -> `tvg::SceneEffect::GaussianBlur` (`both`/`horizontal`/`vertical`).
  - `inner_shadow` & `inner_glow` -> padded solid rect masked by `InvAlpha` duplicate (shifted by `offset` for `inner_shadow`) -> `GaussianBlur` -> masked back to `Alpha` duplicate wrapped in a `Scene` and composited on top.
  - `grain` -> bounded temporary `tvg::SwCanvas` offscreen sub-render (padded for strokes and prior effects) followed by deterministic SplitMix32 triangular noise compositing (`overlay`, `soft-light`, or `multiply`, monochrome or RGB) strictly on non-transparent pixels (`alpha > 0`), leaving transparent backgrounds untouched.
- Output dimensions match `round(artboard_w * scale)` x `round(artboard_h * scale)`.

### Atomic PNG Export
`save_image_png` wraps `ImageBuffer::pixels` via `tvg::Picture::load(pixels, w, w, h, ColorSpace::ABGR8888, /*userOwned=*/true)`, writes to a sibling temporary file ending in `.png` (required for ThorVG's extension-based `PngSaver` dispatch), syncs, and atomically renames to `output_path`.

### Error Codes (`E500`–`E505`)

| Code | Condition |
| --- | --- |
| `E500` | Uninitialized `RenderSession` or invalid artboard/scale |
| `E501` | ThorVG `SwCanvas` allocation or draw/sync failure |
| `E502` | Failed to load `.ttf`/`.otf` font in ThorVG |
| `E503` | Failed to load image asset in ThorVG |
| `E504` | PNG saver or atomic rename failure |
| `E505` | GIF/frame-sequence/storyboard export or encoder failure |

---

## 3. Visual Debug Overlays, Storyboard & Scene Inspection (`core/render/debug_overlay.{h,cpp}`, `core/render/storyboard.cpp`, `core/inspect/`)

- **Visual Debug Overlays (`core/render/debug_overlay.{h,cpp}`):** Strictly isolated inside `core/render/`, opt-in via `RenderOptions::debug` (`--debug-anchors`, `--debug-mesh`, `--debug-grid [step]`) and forwarded through `render_scene`, `render_animation_storyboard`, `render_animation_to_gif`, and `render_animation_to_frames`. Draws vector overlays (grid hairlines, `polymesh` wireframes & vertex markers, dashed node bounding boxes, anchor crosshairs) via an overlay `tvg::Scene` and crisp, font-independent 5×7 ASCII bitmap pill labels (ruler ticks, vertex IDs, `id.anchor` tags) onto `ImageBuffer`.
- **`render_animation_storyboard` (`core/render/storyboard.cpp`):** Samples `cols * rows` evenly spaced timestamps across `[0, duration]`, auto-scales cells to fit comfortably within `1920×1920px` unless `--scale` is explicitly given, composites onto a dark contact-sheet grid with 1px cell borders and self-contained 5×7 bitmap timestamp badges (`0.00s`, ...), and saves atomically to PNG.
- **`inspect_project_info`, `inspect_scene`, `check_scene_glyphs`, `check_scene_bounds` & `check_project_bounds` (`core/inspect/inspector.{h,cpp}`):**
  - **`inspect_project_info` (`codlustrator info`):** Read-only summary of project metadata (`name`, `version`, `dpi`, `active_palette`, `palettes`), declared entries (or a single selected entry), resolved `use:` template `artboard` dimensions, `timeline` (`duration`, `loop`), top-level `node_count` (without expanding child trees), and declared `params:` (`name`, `type`, `required`, `default`) in TOON or JSON without initializing ThorVG.
  - Emits unambiguous dot-qualified hierarchical node IDs (`card_when.box`, `cat.head.left_eye`) in both `nodes` and `anchors`, with optional `--depth <N>`, `--filter <glob|prefix>`, and `--summary` (collapsing `pattern`/`polymesh`/`use` children into parent rows with `children` counts).
  - **TOON (`InspectFormat::Toon`, default):** Compact output with `artboard:` (including `clip`), `nodes[N]{id,type,x,y,w,h,opacity,visible[,children][,rotate,scale_x,scale_y,fill,stroke[,sample_x,sample_y,tangent_deg][,line_advance_px][,path_length,path_overflow,clipped]]}:`, and optional `anchors[M]{node,anchor,x,y}:` — guaranteed valid TOON round-trip parseable by `libs/toon/`.
  - **JSON (`InspectFormat::Json`):** Structured JSON object with `artboard`, `nodes` (including optional `children`, details, `path_sample`, text `line_advance_px`, and curved `path_length`/`path_overflow`), and optional `anchors`.
  - **`check_scene_glyphs` (`check` and `--check-bounds`):** Validates non-whitespace UTF-8 codepoints in evaluated `text.content` against each assigned font's SFNT `cmap` table (cached per font path), emitting `W311` (`E311` under `--strict`) naming the character, `U+XXXX`, qualified node ID, and font ref.
  - **`check_scene_bounds` & `check_project_bounds` (`--check-bounds`):** Suppresses `W410` when `artboard.clip: true`; on animated scenes, samples evenly spaced timeline timestamps (`0%`, `25%`, `50%`, `75%`, `100%`) to emit informational `N410` notes for nodes that start outside and animate into view, `W410` (`E410` under `--strict`) for static or persistently out-of-bounds nodes, and `W410` (`E410` under `--strict`) annotated with exit timestamp(s) when in-view animated or anchor-attached nodes leave artboard bounds during the timeline.
