# Stage 12 — Typography Layout, Text-on-Path, Transform Origin & Global Anchor Solver

## Purpose

Unlock ThorVG 1.2's full multi-line typography layout engine and add curved text-on-path (with animation and overflow policies), add per-node `origin` (transform pivot) and uniform `scale:` shorthand, upgrade anchor resolution to a global cross-subtree topological solver, and add clean composition ergonomics (`vars:` with point values and `stroke.color: fill`).

---

## 1. Advanced Typography in `text` (ThorVG 1.2 Layout Engine)

Extend `TextIR`, `StyleIR`, `EvaluatedText`, `ThorvgTextMeasurer`, and `core/render/renderer.cpp` with:
- **`text_align:`** `left` (default) | `center` | `right` → `tvg::Text::align(0.0f | 0.5f | 1.0f, 0.0f)`.
- **`max_width:`** `<Length>` (and optional `max_height: <Length>`) → `tvg::Text::layout(w, h)`.
- **`wrap:`** `none` (default when `max_width` omitted) | `word` (default when `max_width` set) | `character` | `smart` | `ellipsis` → `tvg::Text::wrap(tvg::TextWrap)`.
- **`line_height:`** `<Number>` multiplier (default `1.0`, must be `>= 0`) and **`letter_spacing:`** `<Number>` multiplier (default `1.0`, must be `>= 0`) → `tvg::Text::spacing(letter, line)`.
- **`italic:`** `<Bool>` (`true` → `0.18f` shear) or `<Number>` in `[0.0, 0.5]` → `tvg::Text::italic(shear)`.

### Exact Measurement Parity (`inspect` == `render`)
- Update `ITextMeasurer` and `ThorvgTextMeasurer` in `core/eval/text_measurer.h` and `core/render/session.cpp` to accept full layout options (`max_width`, `max_height`, `wrap`, `text_align`, `letter_spacing`, `line_height`, `italic`) so `codlustrator inspect` returns exact multi-line wrapped bounding boxes matching the rendered pixels.
- Allow `text_align`, `line_height`, `letter_spacing`, `wrap`, and `italic` inside `kind: style` / `style_collection` so typography styles remain reusable and DRY.

### Text Along Arbitrary Paths (`text_path`)
Because ThorVG 1.2 renders `tvg::Text` on straight baselines only, implement arc-length curved text placement in `core/eval/` + `core/render/` using ThorVG's per-glyph `Text::metrics(ch, GlyphMetrics, &next)` API and `codlustrator`'s normalized cubic Bézier paths (`M`/`L`/`C`/`Z`):
```toon
- id: badge_title
  type: text
  content: "SUMMER FESTIVAL 2026"
  font: @fonts/play-bold
  size: 28px
  fill: $palette.accent
  path: "M 60 220 A 140 140 0 0 1 340 220"   // SVG path `d` string (with arc `A`/`a` support)
  start_offset: 50%                           // 0%..100% of path length or px (default: 0%, parameterizable & animatable!)
  text_align: center                          // aligns text around start_offset along the curve
  side: left                                  // left (default, normal upright) | right (flipped)
  path_overflow: clip                         // clip (default for open paths) | wrap (default for closed Z paths) | extend
```
- **SVG arc support:** upgrade `parse_svg_path_d` in `core/eval/evaluator.cpp` to support SVG elliptical arc commands (`A`/`a`, converted to cubic Bézier segments) so circular seals and curved ribbons are effortless to author.
- **Animation (`<node>.start_offset`):** `start_offset` accepts length/percentage expressions (`$param`, negative offsets like `-20%`, or values `> 100%`) and is animatable in `timeline.tracks`, enabling text sliding smoothly along any curve or orbiting a circle!
- **Explicit overflow behavior (`path_overflow:`):**
  - `clip` *(default for open paths)*: glyphs whose sampled arc-length center falls outside `[0, path_length]` are omitted cleanly — allowing text to slide smoothly into and out of an open curve.
  - `wrap` *(default for closed paths ending in `Z`)*: wraps arc-length positions modulo `path_length`, allowing continuous seamless circular/closed-loop text rotation.
  - `extend`: extrapolates linearly along the start/end tangent vectors of the path so overflowing characters remain visible without clipping.
- Each visible UTF-8 glyph is positioned at its sampled arc-length midpoint `(x, y)` on the curve and rotated by the local tangent angle (`atan2(dy, dx)`), computing accurate `local_bounds` for `inspect` and anchors.
- *Documented limitation:* Per-glyph placement works cleanly for Latin, accented scripts, digits, Cyrillic, and CJK curved titles/badges, without cross-glyph ligature or RTL complex shaping.

---

## 2. Node Transform Origin (`origin:`) & Uniform `scale:` Shorthand

- **Uniform `scale:` shorthand:** Any node may specify `scale: <Number>` (also animatable in `timeline.tracks`) as a clean shorthand setting both `scale_x` and `scale_y` proportionally (specifying explicit `scale_x` / `scale_y` overrides that axis).
- **Transform origin (`origin:`):** Add an optional `origin:` property on every node controlling the local pivot point for `rotate`, `scale`, `scale_x`, and `scale_y`:
```toon
- id: impact_ring
  type: ellipse
  x: 400px
  y: 470px
  rx: 20px
  ry: 8px
  origin: center             // built-in anchor name OR [x, y] in % / px (default: origin = [0, 0])
  scale: 2.5
```
- **Accepted values:**
  - Any built-in anchor keyword (`origin`, `top-left`, `top-center`, `top-right`, `center-left`, `center`, `center-right`, `bottom-left`, `bottom-center`, `bottom-right`), OR
  - A 2-element coordinate array `[ox, oy]` resolved against the node's own `local_bounds` (e.g., `[50%, 50%]`, `[10px, 100%]`).
- **Transform math (non-anchored nodes):**
  `local_transform = T(x, y) * T(pivot) * R(rotate) * S(scale_x, scale_y) * T(-pivot)`
  - When `origin` is omitted (`pivot = (0, 0)`), behavior is identical to existing top-left transforms.
  - When `origin: center` is set, scaling or rotating an `ellipse`, `rect`, `polygon`, or `group` expands/rotates cleanly around its visual center while keeping its bounding-box anchor position stable.
  - When `pin` or `attach` is present, `pin.self` / `attach.self` continues to define the attachment pivot explicitly (no ambiguity).

---

## 3. Global Cross-Subtree Anchor Solver (`pin` & `attach`)

Upgrade `core/eval/evaluator.cpp` from per-sibling anchor solving to a **two-phase global topological anchor solver**:
- **Phase 1 (Local Geometry & Tree Construction):** Evaluate local geometry, `local_bounds`, and custom local `anchors` across the scene tree, assigning every node its qualified path (e.g., `backdrop`, `cat`, `cat.body`, `cat.head`).
- **Phase 2 (Global Topological Resolution):**
  - **Target lookup order:**
    1. `artboard.<anchor>` — valid from **any** nesting depth (root, `group`, or component).
    2. **Lexical upward visibility:** check current sibling scope first, then walk up through enclosing parent/ancestor sibling scopes (so `cat.body` can target `backdrop.floor_center` directly).
    3. **Explicit qualified paths:** `<group>.<child>.<anchor>` (e.g., `cat.body.neck_socket`, `card_when.box.bottom-center`) resolving downward from root or an ancestor scope!
  - **Cross-subtree coordinate projection:** When a node inside parent `P` targets node `T` in another subtree, compute `T`'s resolved world anchor (position for `pin`; full affine transform for `attach`) and project it cleanly into `P`'s local space (`inverse(P.world_transform)`).
  - **Global cycle detection (`E404`):** Track parent-child and implicit auto-sized-group bounds dependencies in the same DFS graph so cross-subtree cycles report the exact cycle path cleanly.

---

## 4. Composition & Illustration Ergonomics

- **Local `vars:` block in `scene`, `template`, and `component`:**
  - Declare private computed constants (lengths, numbers, colors, strings, and 2D points `[x, y]`) evaluated sequentially in the graphic's scope without exposing them as public `params:`:
    ```toon
    vars:
      margin: 48px
      content_w: $artboard.w - $margin * 2
      accent_soft: alpha($palette.accent, 0.25)
      v_neck: [400px, 412px]
    ```
  - Point variables (`$v_neck`) can be referenced directly in `polygon.points`, `anchors:`, and `offset:`.
- **Self-fill stroke keyword (`stroke.color: fill`):**
  - On shapes with a solid `fill`, setting `stroke.color: fill` (either inline or inside a shared `@styles/facet` style) automatically inherits the node's resolved solid `fill` color — eliminating anti-aliasing seams on adjacent polygons without repeating colors on every node.

---

## Acceptance Criteria

- [ ] `text` supports `text_align`, `max_width`, `max_height`, `wrap`, `line_height`, `letter_spacing`, and `italic`, both inline and via `style:`.
- [ ] `text` supports curved `path:` placement (`start_offset`, `side`, `text_align`, `path_overflow: clip|wrap|extend`), SVG arc `A`/`a` path commands, and `timeline` animation of `start_offset`.
- [ ] `inspect` bounding boxes accurately reflect wrapped multi-line and curved path text and match rendered output.
- [ ] `origin:` and uniform `scale:` pivot/scale nodes accurately (including animated `rotate`/`scale`/`scale_x`/`scale_y` tracks).
- [ ] Global anchor solver resolves `artboard.<anchor>` at any depth, lexical ancestor-sibling targets (e.g., `cat.body` → `backdrop.floor_center`), and qualified paths (`cat.body.neck_socket`), rejecting global cycles with `E404`.
- [ ] `vars:` resolves sequential local constants (including `[x, y]` points) and `stroke.color: fill` inherits solid fills cleanly.
- [ ] `scons test` passes all new unit and rendering tests under ASan + UBSan.
- [ ] Documented in `core/docs/evaluator.md`, `core/docs/renderer.md`, `docs/language.md`, and `skills/codlustrator/SKILL.md`.
