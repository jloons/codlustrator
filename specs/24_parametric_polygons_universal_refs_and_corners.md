# Stage 24 — Parametric Polygons, Universal `#shape_id` Refs, Path Offsets & Per-Corner Radii

**Status:** `planned`  
**Milestone:** 6  
**Motivation:** Standalone `v0.3.0` evaluation projects (`concentric-hexagons`, `anime-girl-eye`, `elec-flyer`, `heartbeat`) surfaced repeated boilerplate and narrow geometry limits: (1) regular N-gons required hand-computed SVG path coordinates; (2) `path.segments[].ref` rejected primitive shapes (`ellipse`, `circle`, `rect`, `polygon`) even though `clip: #id` accepted them; (3) top-rounded card headers and parallel curved bands required multi-node cover hacks or duplicated Bézier paths; (4) centering curved `text.path` labels required manual `start_offset` trial-and-error; and (5) `stroke.trim_end` on multi-subpath paths only trimmed subpaths in parallel, revealing disconnected branches prematurely.

---

## 1. Scope & Goals

### 1.1 Parametric `polygon` (`sides`, `r`, `inner_r`, `start_angle`, `corner_radius`)
- Extend `type: polygon` to accept parametric N-gon fields as a mutually exclusive alternative to explicit `points:` (`E212` if both or neither are supplied):
  - `sides: <Int>` (`>= 3`) — vertex count (covers triangles `3`, squares `4`, pentagons `5`, hexagons `6`, octagons `8`, and arbitrary regular N-gons with zero redundant shape node types).
  - `r: <Length>` (`> 0`) — outer circumradius.
  - `inner_r: <Length>` (`> 0`, optional) — alternating inner radius for regular star polygons.
  - `start_angle: <Angle>` (optional, default `-90deg` pointing straight up).
  - `corner_radius: <Length>` (`>= 0`, optional) — rounds every vertex smoothly (clamped per edge half-length so sharp vertices never invert).
- `corner_radius:` also works with explicit `points:` polygons using the same clamping rule.
- Node `(x, y)` follows the unified top-left bounding-box convention matching `circle`/`ellipse`; document explicitly in `schema polygon` and `SKILL.md`.

### 1.2 Per-Corner Radii on `rect` & Clipped `group`
- Extend `rx` on `rect` and clipped `group` to accept either:
  - A scalar `Length` (uniform corner radius, existing behavior), OR
  - A 4-element `[tl, tr, br, bl]` `Length` array (e.g., `rx: [12px, 12px, 0px, 0px]` for top-rounded card headers).
- When `rx` is a 4-tuple, `ry` may be omitted (circular corners) or supplied as a matching 4-tuple; reject invalid lengths or mismatched scalar/array combinations with `E221`.
- Expand per-corner rounded rectangles into exact cubic Bézier path commands via a shared helper in `core/eval/path_utils.{h,cpp}` so bounds, clipping, deformers, brushes, and `bake` all work seamlessly.

### 1.3 Universal Live `#shape_id` References Across All Path Consumers
- Unify `#<node_path>` resolution in `core/eval/evaluator.cpp` through `extract_primitive_path()` so `rect`, `circle`, `ellipse`, `line`, `polygon`, and `path` (including deformed shapes) are all valid live targets for:
  - `path.segments[].ref`
  - `text.path`
  - `pattern` (`mode: path`, `path:`)
  - `deform: spine` (`path:`)
  - `clip:` (already supported)
- Reject non-shape nodes (`group`, `image`, `text`, `use`, etc.) with a clear `E222` diagnostic.

### 1.4 Parallel Path Offsets (`path.segments[].offset`)
- Add optional `offset: <Length>` (expression-capable, default `0px`) on `path.segments[]` entries:
  - Positive values shift along the screen-space left normal (`+Y` down: left of `+X` is up).
  - Negative values shift along the right normal.
  - Uses adaptive subdivision with clean corner joins (`miter`/`round` fallback) and cubic approximation.
- Replaces the need for a dedicated `ribbon` primitive:
  - Parallel guide curve: `segments: [{ ref: "#guide", offset: 24px }]`
  - Constant-width closed ribbon/band: `closed: true, segments: [{ ref: "#guide", offset: -24px }, { ref: "#guide", offset: 24px, reverse: true }]`
  - Parallel inset/outset contour around any `#shape_id` (including parametric N-gons).

### 1.5 Stroke `trim_mode: parallel | sequential` & Curved `text.path` Alignment
- Add `trim_mode` enum (`parallel` default | `sequential`) to `StrokeIR` / `StyleIR` (registered in `core/schema/enums.h`):
  - `parallel`: trims each subpath independently by its own percentage (`tvg::Shape::trimpath(..., true)` and per-subpath slicing in `brush_expander.cpp`).
  - `sequential`: trims by cumulative arc length across subpaths (`tvg::Shape::trimpath(..., false)` and cumulative slicing in `brush_expander.cpp`).
- Honor `text_align: left | center | right` on curved `text.path` relative to `start_offset`:
  - `left` (default): begins at `start_offset`.
  - `center`: centers total glyph advance around `start_offset` (e.g., `start_offset: 50%` centers cleanly along the curve).
  - `right`: ends at `start_offset`.

---

## 2. Module Impact

- `core/schema/{enums.h,codecs.{h,cpp},registry.{h,cpp}}` — Declare `TrimMode` enum; bind parametric `polygon` fields (`sides`, `r`, `inner_r`, `start_angle`, `corner_radius`), 4-tuple `rx`/`ry` on `rect` & clipped `group`, `path.segments[].offset`, and `stroke.trim_mode` / `style.trim_mode`.
- `core/ir/{node.h,paint.h,resources.h}` — Extend `PolygonIR`, `RectIR`/`GroupIR` corner radii, `PathSegmentRefIR`, `StrokeIR`, and `StyleIR`.
- `core/eval/{path_utils.{h,cpp},brush_expander.cpp,evaluator.cpp}` — Build parametric N-gon/star paths with corner rounding, 4-corner rounded-rect paths, parallel curve offsetting, universal `#shape_id` path extraction, cumulative `sequential` stroke trimming, and curved `text.path` `text_align` offset math.
- `core/render/renderer.cpp` — Pass `simultaneous = (trim_mode == TrimMode::Parallel)` to `tvg::Shape::trimpath()` and render per-corner rounded `group` clip shapes via the path helper.
- `tests/` — Add unit and pixel tests in `test_loader.cpp`, `test_eval.cpp`, `test_render.cpp`, and `test_schema_sync.cpp`.
- `skills/codlustrator/SKILL.md` & `docs/language.md` — Sync via `scripts/sync_docs.py`.

---

## 3. Acceptance Criteria

1. Parametric `polygon` renders triangles, squares, pentagons, hexagons, octagons, stars (`inner_r`), and `corner_radius` cleanly; mixing `sides`/`r` with `points:` emits `E212`.
2. `rect` and clipped `group` accept both scalar and `[tl, tr, br, bl]` `rx`/`ry` arrays (`E221` on invalid tuples) and render pixel-accurate asymmetric corners.
3. `#polygon`, `#circle`, `#ellipse`, `#rect`, and `#line` resolve live (including post-`deform`) across `path.segments[].ref`, `text.path`, `pattern mode: path`, `deform: spine`, and `clip:`; non-shapes emit `E222`.
4. `path.segments[].offset` produces clean parallel curves and closed constant-width ribbons with `reverse: true`.
5. `stroke.trim_mode: sequential` draws multi-subpath paths continuously in both native ThorVG strokes and expanded vector brushes.
6. `text.path` with `text_align: center` and `start_offset: 50%` centers the phrase along the curve accurately (and `right` ends at `start_offset`).
7. `scons && python3 scripts/sync_docs.py && scons && scons test` passes cleanly with zero warnings under ASan + UBSan.
