# Stage 17 — Agent-Focused CLI: Scalable `inspect`, Rich `schema`, `artboard.clip`, and Visual Debug Overlays

**Status:** `planned`  
**Milestone:** 3  
**Motivation:** Five of six `v0.2.0` evaluation projects (`dragon-head`, `gothic-clock`, `grapes`, `hanging-vine`, `hx-flyer`) reported severe context-window bloat in `codlustrator inspect` on scenes with `pattern`/`polymesh`/`use` expansion (250–380+ rows), requested visual debug overlays (`--debug-anchors`, `--debug-mesh`, `--debug-grid`) to cut multimodal render iterations, and asked for cleaner handling of intentional artboard bleed and off-screen animations in `--check-bounds`.

---

## 1. Scope & Goals

### 1.1 Scalable & Targeted `codlustrator inspect`
Add filtering and hierarchy controls to `inspect` (registered in `CliRegistry` and gated through `CliRegistry::is_flag_allowed()`):
- `--depth <N>`: limit tree traversal depth (`1` = top-level scene nodes only).
- `--filter <pattern>`: glob/prefix filter on qualified node IDs (e.g., `--filter dragon_head.skull_layer*` or `--filter "*.eye*"`).
- `--summary` (or `--collapse`): collapse generated/expanded children of `pattern`, `polymesh`, and `use` nodes into their parent bounding-box row (displaying child count metadata, e.g., `children: 55`), dramatically reducing output tokens while preserving exact layout bounds.
- **Path-pattern sampling details:** When `--details` is used on `pattern` (`mode: path`) children, include evaluated curve metadata (sampled point & tangent angle) where relevant.

### 1.2 Mode-Grouped `codlustrator schema` & `polymesh` Geometric Diagnostics
- Upgrade `codlustrator schema pattern` output to visually group fields by `mode` (`linear`, `polar`, `grid`, `path`, `items`) and include a compact table of loop variables (`$i`, `$kept_i`, `$count`, `$t`, `$step_x`, `$step_y`, `$angle`, `$row`, `$col`, `$item.*`).
- Add lightweight geometric quality warnings in `check` for `polymesh`:
  - Duplicate vertex IDs within the same face (e.g., `"a a b"` -> warning `W413`).
  - Degenerate / near-zero-area collinear faces (signed polygon area `< 1e-3 px²` -> warning `W413`).

### 1.3 `artboard.clip` & Animation-Aware `--check-bounds`
- Add optional `clip: true | false` (default `false`) on `artboard:` in `scene` / `template` files:
  - When `artboard.clip: true`, intentional bleed elements extending past the canvas edge are treated as clipped by the artboard during `--check-bounds` (suppressing noisy `W410` bleed warnings without forcing an extra root wrapper `group`).
- Make `--check-bounds` optionally animation-aware when a `timeline:` is present:
  - Distinguish nodes that are intentionally off-screen at `t=0` because they animate into view later from static out-of-bounds accidents (e.g., by sampling timeline endpoints/midpoints or flagging with an explicit note when a node is animated along `x`/`y`/`start_offset`).

### 1.4 Visual Debug Overlays in `codlustrator render`
Add opt-in diagnostic overlay flags to `render` (drawn cleanly on top of the rendered scene in `core/render/` using ThorVG shapes/text, strictly non-invasive to `.toon` files):
- `--debug-anchors`: draw node bounding boxes, anchor crosshairs, and anchor labels (`id.anchor`).
- `--debug-mesh`: draw `polymesh` triangle/N-gon wireframes and vertex ID labels directly over the rendered image.
- `--debug-grid [step]`: draw a light coordinate ruler/grid overlay (e.g. every `50px` / `100px` with axis ticks) to help multimodal agents verify exact pixel alignment in one visual pass.
- Works cleanly with `--scale`, `--time`, and `--storyboard`.

---

## 2. Module Impact

- `cli/cli_registry.{h,cpp}` & `cli/app.cpp` — Register and parse `--depth`, `--filter`, `--summary` on `inspect`, and `--debug-anchors`, `--debug-mesh`, `--debug-grid` on `render`.
- `core/inspect/inspector.{h,cpp}` — Implement depth/filter/summary traversal and `artboard.clip` / animation-aware bounds checking.
- `core/ir/schema_registry.{h,cpp}` & `core/ir/graphic.h` — Add `artboard.clip` field and mode-grouped `schema pattern` formatter.
- `core/eval/evaluator.cpp` — Emit `polymesh` geometric warnings (`W413`) and carry `artboard_clip` + path-sample debug metadata on `EvaluatedScene`/`EvaluatedNode`.
- `core/render/renderer.{h,cpp}` — Implement composable post-pass debug overlay rendering (`--debug-anchors`, `--debug-mesh`, `--debug-grid`) isolated inside `core/render/`.
- `skills/codlustrator/SKILL.md`, `cli/docs/cli.md`, `docs/language.md` — Sync CLI & schema tables via `scripts/sync_docs.py`.

---

## 3. Acceptance Criteria

1. `codlustrator inspect --depth 1`, `--filter <glob>`, and `--summary` work in both TOON and JSON output formats and cut output size cleanly on large `pattern`/`polymesh` scenes.
2. `codlustrator schema pattern` clearly groups fields by `mode` and lists all available loop variables.
3. `codlustrator check` emits geometric warnings (`W413`) for duplicate-vertex or zero-area degenerate `polymesh` faces.
4. `artboard.clip: true` suppresses `W410` for intentional bleed elements cleanly, and animated off-screen nodes are handled sensibly under `--check-bounds`.
5. `codlustrator render --debug-anchors`, `--debug-mesh`, and `--debug-grid` render crisp, legible visual overlays without modifying `.toon` source files.
6. `scons && python3 scripts/sync_docs.py && scons test` passes cleanly under Clang + ASan + UBSan with `doctest` coverage in `tests/`.
