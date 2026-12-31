# Stage 11 — Images, Shape Containers, Clipping, Masking & Visual Effects

## Purpose

Make raster and vector images (`PNG`, `JPEG`, `SVG`) first-class citizens in **codlustrator** — both as standalone `type: image` nodes (with effortless aspect-ratio-preserving single-axis sizing and `@assets/` imports) and as clipped `fill` sources inside any closed vector shape (enabling arbitrary container frames with animated internal pan/zoom/rotation and styled borders) — alongside general container clipping, alpha/luminance masking (including text-masked images and bitmap texturing), dashed strokes, blend modes, and an ordered standard `effects:` stack (`drop_shadow`, `inner_shadow`, `outer_glow`, `inner_glow`, `blur`).

---

## 1. Image Asset Resolution & First-Class `type: image` Primitive

### Asset Path Resolution (`project.toon` `paths.assets`)
- Add optional `paths.assets` in `project.toon` (default: `assets`).
- Image `src:` accepts full string expressions/parameters (`$photo`, `"assets/${hero}.jpg"`) and resolves deterministically:
  1. **`@assets/<rel>` or `@<dep>/assets/<rel>`** → `<project_or_dep>/<paths.assets>/<rel>` (works seamlessly across shared local & remote Git dependencies!).
  2. **`./<rel>` or `../<rel>`** → resolved relative to the current `.toon` file's directory.
  3. **Plain relative path (`assets/concert.jpg`)** → resolved relative to the current project/package root (matching `fonts/*.toon`).
- Any path escaping its owning project/package root is rejected with `E321`.

### Standalone `type: image` Node
```toon
- id: hero_photo
  type: image
  src: @assets/concert.jpg
  x: 40px
  y: 40px
  width: 720px              // specify ONLY width OR ONLY height to preserve aspect ratio automatically!
  // height: 420px          // when both are provided, `fit` controls aspect-ratio behavior
  fit: cover                // contain (default) | cover | stretch
  align: center             // center (default) | top-left | [50%, 25%] | ...
  filter: bilinear          // bilinear (default) | nearest
```

### Key Behaviors
- **Supported formats:** `.png`, `.jpg`, `.jpeg`, `.svg` (all compiled statically in vendored ThorVG 1.2).
- **Early validation in `check` (`E315`):** verify that the resolved image file exists, is readable, stays within project/package boundaries (`E321`), and has a supported format.
- **Aspect-ratio-safe intrinsic sizing:** probe natural dimensions (fast PNG/JPEG header reader + ThorVG `Picture::size()` fallback via `RenderSession`) during evaluation:
  - **Neither `width` nor `height` specified:** uses natural pixel dimensions `(nat_w, nat_h)`.
  - **Only `width` specified:** computes `height = width * (nat_h / nat_w)` automatically (zero distortion).
  - **Only `height` specified:** computes `width = height * (nat_w / nat_h)` automatically (zero distortion).
  - **Both `width` and `height` specified:** `fit: contain` (default) or `fit: cover` preserve natural aspect ratio; distortion only occurs when explicitly requesting `fit: stretch`.
  - Uniform `scale:` (from Stage 12) also scales the image proportionally around its `origin`.
- **Fit & alignment math:**
  - `contain`: uniform scale to fit entirely inside `(width, height)`, positioned by `align`.
  - `cover`: uniform scale to cover `(width, height)` completely, positioned by `align`, and clipped to `(0, 0, width, height)` via `Paint::clip(Shape*)`.
  - `stretch`: non-uniform scale (`Matrix3x3::scale(w / nat_w, h / nat_h)`) filling `(width, height)`.
- **Filtering:** map `filter: bilinear | nearest` to `tvg::Picture::filter(tvg::FilterMethod)`.

---

## 2. Image Fills Inside Any Closed Shape (Arbitrary Frames & Animated Pan/Zoom)

Allow any closed shape (`rect` with optional `rx`/`ry`, `circle`, `ellipse`, `polygon`, `path`) to reference an image directly in `fill:`:
```toon
- id: speaker_avatar
  type: circle
  r: 72px
  fill:
    type: image
    src: @assets/speaker.png
    fit: cover              // cover (default for shape image fills) | contain | stretch
    align: [50%, 25%]       // keep face centered near top
    offset: [0px, 0px]      // optional pan inside the frame (parameterizable & animatable)
    scale: 1.0              // optional zoom multiplier on top of `fit` (parameterizable & animatable)
    rotate: 0deg            // optional rotation of the image inside the fixed frame (animatable)
    filter: bilinear
  stroke:
    color: $palette.accent  // solid color OR gradient!
    width: 4px
    dash: [8px, 4px]        // optional dashed frame border
```
- **Independent frame vs. image animation:**
  - Animating the node itself (`speaker_avatar.x`, `.y`, `.rotate`, `.scale`, `.scale_x`, `.scale_y`, `.r`) moves/transforms the entire frame and border.
  - Animating `<node>.fill.offset_x`, `<node>.fill.offset_y`, `<node>.fill.scale`, and `<node>.fill.rotate` moves, zooms (Ken Burns effect), or rotates the image **inside** the fixed shape clip!
- **Rendering pipeline in `core/render/renderer.cpp`:**
  1. Construct the shape's exact local vector geometry as a `tvg::Shape*` clipper.
  2. Load the image into `tvg::Picture*`, apply its `fit` + `align` + internal `(offset, rotate, scale)` transform relative to the shape's `local_bounds`, and call `pic->clip(clip_shape)`.
  3. If the shape also declares a `stroke`, build a stroke-only `tvg::Shape*` on top of the clipped picture inside a composite `tvg::Scene*` so borders never get clipped away and sit crisply over the image frame.
- Works seamlessly with rounded rectangles (`rect` + `rx`/`ry`), circles, ellipses, stars/polygons, and arbitrary Bezier `path` masks.

---

## 3. General Clipping & Pixel Masking (`clip: true`, `clip_path`, `mask:`)

- **Container clipping (`clip: true` on `group`):**
  - When a `group` specifies explicit `width` and `height` (and optional `rx`/`ry` corner radii) with `clip: true`, clip the group's `tvg::Scene*` to that rounded rectangle via `scene->clip(clip_shape)`.
  - Children inside a clipped `group` can be freely moved, rotated, and scaled (including via `timeline.tracks`) while staying clipped inside the container!
- **Explicit shape clipping (`clip_path:` and `clip:` node):**
  - Activate `clip_path:` (accepting an SVG path `d` string) AND allow an optional `clip:` object containing a vector shape node (with its own `id`, `x`, `y`, `rotate`, `scale`, `origin`) so the clip shape itself can be independently parameterized and animated via `timeline.tracks`!
- **Alpha & Luminance Masking (`mask:`):**
  - Support a `mask:` block on any node mapping to ThorVG's `Paint::mask(Paint* target, MaskMethod method)`:
    ```toon
    - id: faded_photo
      type: image
      src: @assets/concert.jpg
      width: 600px
      height: 400px
      fit: cover
      mask:
        method: alpha           // alpha (default) | inv-alpha | luma | inv-luma | add | subtract | intersect | difference | lighten | darken
        node:                   // any Paint node (shape with gradient, text, image texture, blurred group) — animatable if given an `id`!
          id: photo_mask
          type: rect
          width: 600px
          height: 400px
          fill:
            type: linear
            angle: 90deg
            stops[2]{offset,color}:
              0%,#ffffffff
              100%,#ffffff00
    ```
  - Enables soft gradient fade-outs/vignettes, inverted knockout holes (`inv-alpha`/`inv-luma`), photo-filled typography (`text` node as an `alpha` mask over an `image`), and organic bitmap texturing (grayscale texture `image` as a `luma` mask).

---

## 4. Dashed Strokes, Blend Modes & Ordered `effects:` Stack

Expose high-value ThorVG 1.2 capabilities declaratively on nodes and styles (all numeric, length, angle, and color fields accept expressions and can be animated via `timeline.tracks`):
- **Dashed strokes:** `stroke.dash: [10px, 6px]` (array of length expressions) and `stroke.dash_offset: 0px` (animatable via `<node>.stroke.dash_offset`) → `tvg::Shape::strokeDash(...)`.
- **Blend modes (`blend:`):** `normal`, `multiply`, `screen`, `overlay`, `darken`, `lighten`, `color-dodge`, `color-burn`, `hard-light`, `soft-light`, `difference`, `exclusion`, `hue`, `saturation`, `color`, `luminosity`, `add` → `tvg::Paint::blend(tvg::BlendMethod)`.
- **Ordered `effects:` stack (standard design-tool names):**
  Any node (or `kind: style`) may declare an ordered `effects:` list, allowing multiple effects to be stacked cleanly (e.g., `inner_glow` + `drop_shadow`, or layered `outer_glow` halos):
  ```toon
  effects:
    - type: drop_shadow
      color: #000000
      opacity: 0.35          // [0..1], default: 0.5
      offset: [0px, 8px]     // or angle: 90deg + distance: 8px
      blur: 12px
      quality: 50            // optional [0..100], default: 50
    - type: inner_shadow
      color: #000000
      opacity: 0.35
      offset: [0px, 4px]     // or angle + distance
      blur: 10px
      quality: 50
    - type: outer_glow
      color: $palette.accent // explicit color OR `self` (default: self-colored bloom)
      opacity: 0.85
      blur: 16px
      quality: 50
    - type: inner_glow
      color: $palette.accent
      opacity: 0.55
      blur: 14px
      quality: 50
    - type: blur
      sigma: 8px
      direction: both        // both (default) | horizontal | vertical
      quality: 50
  ```
  - **`drop_shadow`:** wraps paint in `tvg::Scene` and applies `tvg::SceneEffect::DropShadow`.
  - **`outer_glow`:** when `color` is an explicit color, applies `tvg::SceneEffect::DropShadow` with `distance = 0`; when `color: self` (or omitted), renders a blurred duplicate behind the original paint via `tvg::SceneEffect::GaussianBlur` so gradient/multi-color shapes and images emit a true self-colored bloom.
  - **`inner_glow` & `inner_shadow`:** synthesized accurately in `core/render/` using ThorVG's `MaskMethod::InvAlpha` (inverted silhouette on a padded rect, shifted by `offset` for `inner_shadow`) → `tvg::SceneEffect::GaussianBlur` → clipped/masked back to the original paint (`Paint::clip` / `MaskMethod::Alpha`) and composited on top with `opacity`. Works cleanly on shapes, paths, groups, and `text`!
  - **`blur`:** applies `tvg::SceneEffect::GaussianBlur` to any node (`rect`, `circle`, `group`, `image`, `text`, etc.).
  - **Animation:** `<node>.effects[i].blur`, `.sigma`, `.opacity`, `.color`, `.offset_x`, `.offset_y`, `.distance`, `.angle`.

---

## Acceptance Criteria

- [ ] `paths.assets`, `@assets/...`, `@<dep>/assets/...`, and relative image paths resolve cleanly and validate missing/escaping paths during `check`.
- [ ] `type: image` loads PNG, JPEG, and SVG, preserves aspect ratio automatically when only `width` or only `height` is provided, and supports `fit`, `align`, and `filter`.
- [ ] `fill: { type: image, ... }` renders clipped images inside `rect` (with `rx`/`ry`), `circle`, `ellipse`, `polygon`, and `path` with full `stroke` borders on top and animatable internal `offset`/`scale`/`rotate`.
- [ ] `group` supports optional `rx`/`ry` and `clip: true`; `clip_path`, animatable `clip:` shapes, and `mask:` (`alpha`, `inv-alpha`, `luma`, `inv-luma`, etc.) render accurately via ThorVG.
- [ ] `stroke.dash`, `stroke.dash_offset`, `blend`, and the ordered `effects:` stack (`drop_shadow`, `inner_shadow`, `outer_glow`, `inner_glow`, `blur`) parse, validate strictly against `SchemaRegistry`, support parameters/animation, and render accurately via ThorVG.
- [ ] All new image/clip/mask/effect tests (using small fixture PNG/JPG/SVG assets in `tests/fixtures/`) pass under ASan + UBSan.
- [ ] Documented in `core/docs/renderer.md`, `docs/language.md`, and `skills/codlustrator/SKILL.md`.
