# Stage 20 — Character Shading, Procedural Textures & Reference Clipping

**Status:** `planned`  
**Milestone:** 4  
**Motivation:** Modern character illustration across anime/manga, comic, cartoon, and painterly styles relies on four recurring techniques that are currently verbose or unavailable in `codlustrator`: clipping cel-shading layers directly to a base silhouette (*alpha-lock / clipping mask*), compound path holes (`fill_rule: evenodd`), manga/comic screentone and cross-hatch fills, and subtle paper/canvas grain for painterly warmth.

---

## 1. Scope & Goals

### 1.1 Live Reference Clipping (`clip: #node_id` — Clipping Mask / Alpha-Lock)
- Extend `clip:` on any node or `group` to accept a live `#<node_path>` reference pointing to another evaluated vector shape node (e.g., `clip: #hair_base`, `clip: #character.skin_base`):
  ```toon
  - id: hair_base
    type: path
    points[6]{id,x,y}: ...
    fill: $palette.hair_mid
    stroke: { brush: @std/brushes/gpen, width: 3px, color: $palette.ink }
  - id: hair_shading
    type: group
    clip: #hair_base
    nodes:
      - id: cel_shadow
        type: path
        d: "..."
        fill: $palette.hair_shadow
      - id: rim_light
        type: path
        d: "..."
        fill: $palette.hair_rim
        blend: screen
  ```
- **Semantics:**
  - Clips the node/group strictly to the referenced shape's **evaluated world-space fill silhouette** (projected into the clipped node's frame), automatically tracking any Stage 18 animation or deformation (`sway`, `lattice`, `pins`, `spine`) on `#hair_base` with zero duplicated Bézier data.
  - Supports an optional `clip_mode` or natural layering so the base silhouette's stroke can sit cleanly above shading layers (or via `stroke` node referencing `#hair_base`).
  - Rejects unknown targets (`E405`) and circular clip dependencies (`E404`).

### 1.2 Compound Path Fill Rule (`fill_rule: nonzero | evenodd`)
- Add `fill_rule: nonzero | evenodd` (default `nonzero`) to `type: path` (and inheritable via `styles/`), mapping directly to native ThorVG `Shape::fillRule(FillRule::NonZero | FillRule::EvenOdd)`.
- Enables clean cutouts and holes (glasses frames, irises/pupils, hair gaps, garments, badges) inside a single multi-subpath `path` node.

### 1.3 Manga & Comic Procedural Pattern Fills (`fill: { type: halftone | hatch, ... }`)
Extend `PaintIR` / `EvaluatedPaint` (supported on shapes, `text`, `artboard.background`, and `styles/`, using the proven CPU rasterizer + vector-clip pipeline in `core/render/gradient_rasterizer.{h,cpp}`):
- **`type: halftone`** (manga screentones & Ben-Day comic dots):
  - `spacing: <Length>` (dot grid pitch, e.g. `6px`).
  - `angle: <Angle>` (screen angle, default `45deg`).
  - `shape: circle | diamond | square` (default `circle`).
  - `radius: <Length|Percent>` (uniform dot radius) **OR** linear/radial fade (`radius_from`, `radius_to`, `fade_angle` / `from`+`to`) for classic manga gradient screentones!
  - `color: <Color>` (dot ink color) and optional `background: <Color>` (default transparent).
- **`type: hatch`** (comic & ink parallel / cross-hatching):
  - `spacing: <Length>`, `line_width: <Length>`, `angle: <Angle>`, optional `cross_angle: <Angle>` (enables cross-hatching), `color: <Color>`, optional `background: <Color>`, and optional deterministic `jitter: <Number>` + `seed: <Int>` for hand-drawn ink hatching.
- Animatable sub-properties (`fill.angle`, `fill.spacing`, `fill.radius`, `fill.color`) registered in `SchemaRegistry`.

### 1.4 Procedural Paper / Canvas Grain Effect (`effects:` -> `grain`)
Add a deterministic, zero-dependency `grain` effect to `effects:` (inheritable via `styles/`, usable on individual shapes, groups, or the whole character):
- `type: grain`
- `amount: <Number>` (`0.0..1.0`, intensity of grain modulation, animatable).
- `scale: <Number>` (default `1.0`, grain texel size in `px`).
- `monochrome: true | false` (default `true`; `false` adds subtle RGB film/risograph grain).
- `blend: overlay | soft-light | multiply` (default `overlay`).
- `seed: <Int>` (default `0`, deterministic across runs; animatable/changeable for animated film grain).
- Implemented cleanly in `core/render/` as a bounded CPU post-pass composited inside the target node's alpha mask so transparent backgrounds remain completely clean.

---

## 2. Module Impact

- `core/ir/node.h`, `core/ir/paint.h`, `core/ir/effects.h`, `core/ir/schema_registry.{h,cpp}` — Add `clip_ref` (`#node_id`), `FillRule`, `HalftoneFillIR`, `HatchFillIR`, `GrainEffectIR`, and animatable properties.
- `core/loader/project_loader.cpp` — Parse and strictly validate `clip: #node_id`, `fill_rule`, `halftone`, `hatch`, and `grain`.
- `core/eval/evaluator.cpp` — Resolve `#node_id` clip geometry after transforms/deformers with cycle guard (`E404`), intersect visible `world_bounds`, and evaluate `halftone`/`hatch`/`grain` parameters.
- `core/render/gradient_rasterizer.{h,cpp}` & `core/render/renderer.cpp` — Wire `Shape::fillRule`, world-projected `#node_id` clip shape, CPU `halftone`/`hatch` rasterizers, and deterministic alpha-masked `grain` post-pass.
- `skills/codlustrator/SKILL.md`, `docs/language.md`, `core/docs/` — Sync via `scripts/sync_docs.py`.

---

## 3. Acceptance Criteria

1. `clip: #node_id` clips any node or `group` accurately to the referenced shape's live evaluated silhouette (including deformed/animated shapes), updates `inspect` clipped bounds, and rejects missing targets (`E405`) or cycles (`E404`).
2. `path` `fill_rule: evenodd` cleanly punches holes in multi-subpath shapes while `nonzero` remains the default.
3. `fill: { type: halftone, ... }` (uniform and gradient-faded screentones) and `fill: { type: hatch, ... }` (parallel and cross-hatched) rasterize cleanly inside arbitrary shapes and `text` at any `--scale`.
4. `effects: [{ type: grain, ... }]` applies deterministic, alpha-masked paper/canvas grain without affecting transparent regions outside the node.
5. `scons && python3 scripts/sync_docs.py && scons test` passes cleanly under Clang + ASan + UBSan with unit and pixel tests in `tests/`.
