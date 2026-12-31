# Stage 14 — Parametric Patterns (`pattern`) & Compound Indexed Geometry (`polymesh`)

## Purpose

Introduce a dedicated **Compound / Generative Nodes** tier alongside basic vector primitives — enabling CAD-style parametric patterns (`linear`, `polar`, `grid`, `path`, and data-driven tabular `items` with real inspectable/animatable instances) and generalized indexed polygon meshes (`polymesh`) with shared vertices for watertight geometric art, stained glass, isometric illustrations, maps, and low-poly meshes.

---

## 1. Node Taxonomy (Clean Separation in Schema & Docs)

To keep the language cohesive and easy to navigate for both humans and AI agents:
- **Basic Primitives:** `rect`, `circle`, `ellipse`, `line`, `polygon`, `path`, `text`, `image`.
- **Structural / Composition Nodes:** `group`, `use`, `slot`.
- **Compound / Generative Nodes (Stage 14):** `pattern`, `polymesh` — both expand cleanly in `core/eval/` into standard `EvaluatedGroup` / `EvaluatedNode` trees with **zero changes required in ThorVG**.

---

## 2. CAD-Style Parametric Patterns (`type: pattern`)

Generates deterministic, real child nodes (`<pattern_id>.0`, `<pattern_id>.1`, ...) inside an `EvaluatedGroup`. Every generated instance is a real evaluated node:
- Appears in `codlustrator inspect --anchors` with exact world bounds and resolved anchors (`ticks.0.tip`, `ticks.1.tip`, ...).
- Can be targeted by global `pin` / `attach` constraints (`ticks.3.center`) and `timeline.tracks` (`ticks.3.opacity`, `shards.2.rotate`).
- Exposes per-instance loop variables inside any expression (geometry, colors, `with:` parameters, transforms):
  - `$i` (`0 .. count-1`), `$count`, `$t` (`0.0 .. 1.0`, normalized `i / max(1, count - 1)`),
  - Layout-computed variables: `$step_x`, `$step_y`, `$angle` (polar/path tangent), plus `$item.<col>` in `items` mode.

### Supported Pattern Modes

1. **Linear (`mode: linear`):**
   ```toon
   - id: bars
     type: pattern
     mode: linear
     count: 8
     step: [36px, 0px]             // constant step OR expression using $i / $t for variable spacing!
     node:
       type: rect
       width: 20px
       height: "24px + $i * 14px"
       fill: "mix($palette.primary, $palette.accent, $t)"
   ```
2. **Polar / Radial (`mode: polar`):**
   ```toon
   - id: clock_ticks
     type: pattern
     mode: polar
     count: 12
     radius: 140px                 // expression allowed (e.g. "40px + pow($t, 1.5) * 100px" for spirals!)
     start_angle: -90deg
     sweep: 360deg                 // default: 360deg (or custom arc like 180deg)
     align_rotation: true          // optional: auto-rotate each instance to match its radial angle
     node:
       type: rect
       width: 4px
       height: 18px
       origin: center
       fill: $palette.text
   ```
3. **Grid (`mode: grid`):**
   - `rows`, `cols`, `step: [dx, dy]` (exposes `$row`, `$col`, `$i`, `$t`).
4. **Along a Path (`mode: path`):**
   - `path: "M ... C ..."` (reuses Stage 12's arc-length sampler!), `count`, optional `start_offset`, `end_offset`, `align_rotation: true` (rotates each instance to match path tangent — ideal for foliage, stitches, beads, or motion trails!).
5. **Data-Driven Sequence (`mode: items`):**
   - Iterates a TOON table `items[N]{...}:` and binds every column as `$item.<col>` (ideal for feeding varied parameters into `type: use` components or variable-step sequences):
     ```toon
     - id: info_cards
       type: pattern
       mode: items
       items[3]{title,color,y}:
         "When",$palette.primary,120px
         "Where",$palette.accent,260px
         "Format",$palette.secondary,400px
       node:
         type: use
         ref: ./components/info_card.toon
         y: $item.y
         with:
           heading: $item.title
           accent: $item.color
     ```

### Per-Instance Overrides & Skip (`overrides:` / `skip:`)
- Optional `skip: [2, 5]` omits specific indices (CAD *Skip Instance*).
- Optional `overrides:` map (`index -> { x, y, rotate, scale, opacity, visible, fill, with }`) tweaks individual generated instances without losing parametricity.
- *(Optional future CLI helper: `codlustrator explode <id>` can materialize a `pattern` node into explicit `.toon` nodes if manual editing is ever desired — deferred until needed.)*

### Safety & Animation
- Cap maximum generated instances per pattern (e.g., `4096`, emitting `E407` if exceeded) to prevent runaway memory usage.
- Pattern parameters (`radius`, `sweep`, `start_angle`, `step`, `start_offset`) accept `$param` / `$vars` and can be animated via `timeline.tracks` (e.g., `shards.radius` exploding outward from `0px` to `220px`, or `clock_ticks.start_angle` spinning!).

---

## 3. Generalized Indexed Polygon Mesh (`type: polymesh`)

Defines a shared vertex table and N-gon face table (`>= 3` vertices per face) — guaranteeing watertight shared edges with zero duplicated coordinates for low-poly art, stained glass, gems, origami, isometric architecture, and map regions:
```toon
- id: cat_body_mesh
  type: polymesh
  style: @styles/facet             // e.g. stroke: { color: fill, width: 0.6px }
  vertices[5]{id,x,y}:
    top,200px,40px
    left,90px,180px
    center,200px,190px
    right,310px,180px
    base,200px,320px
  faces[4]{vertices,fill}:
    "top left center",$palette.fur_light
    "top right center",$palette.fur_mid
    "left center base",$palette.fur_dark
    "right center base",$palette.fur_shadow
```
- **Vertex expressions:** every `x` / `y` in `vertices` supports full expressions (`%`, `px`, `$param`, `$vars`, `sin`/`cos`).
- **Flexible face columns:** `faces` requires `vertices` (space-separated vertex IDs, 3 or more per face) and optional `fill`, `stroke.color`, `stroke.width`, `opacity`, `style`, `id` (defaults to `<mesh_id>.face_<index>`).
- **Strict validation (`E222`):** reject duplicate vertex IDs, unknown vertex references in any face, or faces with fewer than 3 vertices during `check`.
- **Optional vertex animation:** `timeline.tracks` can animate `<mesh_id>.vertices.<vid>.x` and `.y` so all faces sharing that vertex deform smoothly together while staying 100% watertight!

---

## Acceptance Criteria

- [ ] `type: pattern` supports `linear`, `polar`, `grid`, `path`, and `items` modes with `$i`, `$t`, `$count`, `$angle`, `$row`/`$col`, and `$item.*` variables.
- [ ] Generated pattern instances have deterministic IDs (`<id>.0`, ...), appear in `inspect --anchors`, support `skip`/`overrides`, and allow animating pattern parameters and per-instance properties in `timeline.tracks`.
- [ ] `type: polymesh` parses `vertices[M]{id,x,y}` and N-gon `faces[N]{...}`, validates vertex references strictly (`E222`), inherits `style:` (including `stroke.color: fill`), and supports vertex animation.
- [ ] Pattern/polymesh limits and malformed schemas fail cleanly during `check`.
- [ ] `scons test` passes all unit, animation, and rendering tests under ASan + UBSan.
- [ ] Documented in `core/docs/evaluator.md`, `docs/language.md`, and `skills/codlustrator/SKILL.md`.
