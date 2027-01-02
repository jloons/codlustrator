# Stage 26 — Orthogonal Deformer Sampling Modes, Decoupled `wave` & `explode`

**Status:** `planned`  
**Milestone:** 6  
**Motivation:** Standalone `v0.3.0` evaluation projects (`heartbeat`, `flag-waving`) exposed two structural limitations in `deform:`: (1) every deformer subdivided and curved straight edges, preventing crisp low-poly / crystalline motion and undistorted rigid-body placement (forcing `heartbeat` to manually duplicate 30 facets into `pattern mode: items` to shatter the heart); and (2) `wave` coupled propagation and displacement onto perpendicular axes with no arc-length foreshortening for cloth/flags.

---

## 1. Scope & Goals

### 1.1 Common Deformer Sampling Mode (`mode: curve | vertices | rigid`)
- Add `DeformMode` enum (`curve` default | `vertices` | `rigid`, registered in `core/schema/enums.h`) as an optional field across all deformers (`sway`, `wave`, `bend`, `bulge`, `taper`, `twist`, `skew`, `roughen`, `lattice`, `pins`, `spine`):
  - `curve` (default): existing adaptive cubic Bézier subdivision and warping.
  - `vertices`: transforms only command endpoints and polygon vertices without subdividing straight `L` segments (preserves crisp straight edges for low-poly, crystal, faceted, and origami aesthetics).
  - `rigid`: evaluates displacement and local finite-difference Jacobian rotation at each child node's pivot/centroid, translating and rotating each child (`group` child, `pattern` instance, or `polymesh` face) as an undistorted rigid body (e.g., boats bobbing on waves, sparks drifting along a `spine`, or rigid tiles warping over a `bulge`).
- Expose a clean single-point evaluation helper (`eval_deform_point()`) in `core/eval/deformer.{h,cpp}` shared by `vertices`, `rigid`, anchor propagation, and future debug overlays.

### 1.2 Decoupled `wave` Axes & Cloth Foreshortening
- Add optional `along: x | y` to `deform: wave` controlling wave propagation and `fade` anchor direction independently from `axis: x | y | normal` (displacement direction).
  - Default when omitted: perpendicular to `axis` (`axis: y` -> `along: x`, `axis: x` -> `along: y`), preserving existing scenes.
- Add optional animatable `foreshorten: <Number>` (`0.0..1.0`, default `0.0`) applying arc-length-preserving contraction along `along` proportional to integrated wave slope, enabling realistic flag/cloth shortening while remaining anchored at `fade: start` or `fade: end`.

### 1.3 Radial Fragmentation Deformer (`deform: explode`)
- Add animatable `type: explode` deformer operating directly on `polymesh` faces, `group` children, and `pattern` instances (detaching shared `polymesh` face polygons cleanly into independent rigid shards without duplicating geometry into `pattern mode: items`):
  - `amount: <Length>` (animatable, default `0px`) — radial travel distance from `center`.
  - `center: [x, y]` (default `[50%, 50%]`) — expansion origin in deformer-space bounds.
  - `spin: <Angle>` (animatable, default `0deg`) — deterministic max per-piece rotation.
  - `scale_end: <Number>` (animatable, default `1.0`) — target piece scale factor at non-zero expansion.
  - `falloff: uniform | linear | quadratic` (default `uniform`) — distance weighting relative to `center`.
  - `jitter: <Number>` (`0.0..1.0`, default `0.0`) — deterministic radial/angle/spin variation.
  - `seed: <Int>` (default `0`) — deterministic PRNG seed.

---

## 2. Module Impact

- `core/schema/{enums.h,codecs.{h,cpp},registry.{h,cpp}}` — Declare `DeformMode` and `ExplodeFalloff` enums; bind `mode` across deformers, `along`/`foreshorten` on `wave`, and `explode` deformer fields + animatable track sub-targets (`deform[i].amount`, `deform[i].spin`, `deform[i].scale_end`, `deform[i].foreshorten`).
- `core/ir/deform.h` — Extend deformer IR structs and add `ExplodeDeformIR`.
- `core/eval/{deformer.{h,cpp},evaluator.cpp}` — Implement `eval_deform_point()`, `curve | vertices | rigid` dispatch, decoupled `wave.along` + `foreshorten`, and `explode` rigid shard detachment on `polymesh`/`group`/`pattern`.
- `tests/` — Add unit, animation, and render tests in `test_loader.cpp`, `test_eval.cpp`, `test_animation.cpp`, `test_render.cpp`, and `test_schema_sync.cpp`.
- `skills/codlustrator/SKILL.md` & `docs/language.md` — Sync via `scripts/sync_docs.py`.

---

## 3. Acceptance Criteria

1. `mode: vertices` keeps straight `L` segments strictly collinear (no midpoint subdivision) under `bulge`, `pins`, `wave`, and `roughen` on low-poly polygons and `polymesh`.
2. `mode: rigid` translates and rotates child nodes / `pattern` instances without warping their internal geometry under `wave`, `bulge`, and `spine`.
3. `wave` with explicit `along: x` + `axis: x` + `fade: start` anchors `x = 0` cleanly; `foreshorten > 0` contracts horizontal extent as amplitude increases and animates smoothly via `timeline`.
4. `deform: explode` detaches `polymesh` faces (and translates/spins `group` children and `pattern` instances) deterministically across runs with identical `seed`.
5. `scons && python3 scripts/sync_docs.py && scons && scons test` passes cleanly with zero warnings under ASan + UBSan.
