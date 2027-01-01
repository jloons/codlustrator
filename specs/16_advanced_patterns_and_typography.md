# Stage 16 — Advanced Parametric Patterns & Typography Ergonomics

**Status:** `planned`  
**Milestone:** 3  
**Motivation:** Evaluation projects (`hanging-vine`, `gothic-clock`, `wave-msg`, `hx-flyer`) highlighted recurring ergonomic gaps in `pattern` placement (non-uniform spacing along paths, combining `items` with `path`/`polar` geometry, aligning child pivots to curve points, post-`skip` alternation, and limited `overrides` fields) as well as curved-text vertical alignment (`text_baseline`) and multi-line text `max_height` overflow detection.

---

## 1. Scope & Goals

### 1.1 Flexible & Variable Spacing in `pattern`
- **`mode: path` enhancements:**
  - Support `step: <Length>` as an alternative to `count:` to automatically compute instance count along `[start_offset, end_offset]` based on arc length.
  - Support explicit non-uniform placements via `offsets: [<Length|Percent>, ...]` (e.g. `[8%, 19%, 24%, 55%, 88%]`), placing one instance per offset while still exposing `$i`, `$count`, `$t` (normalized along path), and `align_rotation`.
  - Support optional `spacing_ease:` (reusing `EasingIR`: `linear`, `ease-in`, `ease-out`, `ease-in-out`, `cubic(...)`) when distributing `count` instances along `[start_offset, end_offset]`.
- **Data-driven `items` combined with `path:` or `polar` geometry:**
  - Allow `mode: items` to optionally accept `path:` + `align_rotation:` when each row provides a `t` (ratio `0..1` / `%`) or `offset` (`Length` / `%`) column, sampling `(px, py)` and tangent angle directly along the curve.
  - Allow `mode: polar` to optionally accept an `items` table (deriving `count` from `items.size()` and binding both `$angle`/`$step_x`/`$step_y` and `$item.*` simultaneously — ideal for clock dials, gauges, and compass roses without manual `cos`/`sin`).

### 1.2 Pattern Child Alignment, Compact Index (`$kept_i`), and Richer `overrides`
- **`align_origin: true` / `anchor:` on `pattern`:**
  - Allow `pattern` to place each child's `origin` (or a specified `anchor: <anchor_name>`, built-in or custom) directly onto the computed pattern point `(layout_x, layout_y)` instead of always offsetting the child's top-left `(0, 0)`.
- **Compact post-`skip` index (`$kept_i`):**
  - Expose `$kept_i` (0, 1, 2, ... incrementing only for non-skipped instances) alongside `$i` (original index) so alternating expressions like `pow(-1, $kept_i)` remain strictly alternating even when `skip: [...]` creates gaps.
- **Extended `pattern.overrides`:**
  - Add `scale_x`, `scale_y`, `origin`, and `ref` (for `use` prototypes, allowing a specific slot to swap to an alternate component) to `kPatternOverrideFields` in `SchemaRegistry` and the evaluator.

### 1.3 Curved Text Baseline Control (`text_path`)
- Add `text_baseline: alphabetic | middle | top | bottom` (default `alphabetic`) and/or `baseline_offset: <Length>` on `type: text` (and inheritable via `styles/`) for curved `text_path` placement.
- Uses measured `TextFontMetrics` (`ascent`, `descent`) so `text_baseline: middle` visually centers glyphs along the curve without requiring the author to shift the path geometry manually.

### 1.4 Text `max_height` Overflow Warnings in `--check-bounds`
- During text layout measurement in `core/eval` + `core/render/session.cpp`, detect when wrapped text with an explicit `max_height` exceeds that height (measured unconstrained height > `max_height` or truncated by ThorVG layout).
- Emit a dedicated warning (`W412`, promoted to error `E412` under `--strict`) during `check --check-bounds` / `inspect --check-bounds` reporting the text node ID, required height, and `max_height`.

---

## 2. Module Impact

- `core/ir/node.h`, `core/ir/schema_registry.{h,cpp}` — Register new `pattern` fields (`offsets`, `spacing_ease`, `anchor`/`align_origin`, extended `overrides`), `text_baseline` / `baseline_offset`, and updated mode-specific field rules.
- `core/loader/project_loader.cpp` — Parse and strictly validate mode-compatible field combinations on `pattern` and new `text` typography fields.
- `core/eval/evaluator.cpp` & `core/eval/text_measurer.h` — Implement variable path sampling, `items`+`path`/`polar` hybrids, `align_origin`/`anchor`, `$kept_i`, extended `overrides`, `text_baseline`/`baseline_offset`, and text overflow tracking.
- `core/inspect/inspector.cpp` — Report `W412`/`E412` text `max_height` overflows under `--check-bounds`.
- `skills/codlustrator/SKILL.md` & `docs/language.md` — Sync schema tables and document new capabilities.

---

## 3. Acceptance Criteria

1. `pattern` (`mode: path`) supports `count`, `step`, `offsets`, and `spacing_ease` with strict validation against conflicting/invalid combinations (`E222`).
2. `pattern` supports data-driven `items` on both `path` curves (`$item.offset` / `$item.t`) and `polar` rings (automatic `$angle` + `$item.*`).
3. `pattern` supports `align_origin` / `anchor`, `$kept_i`, and `overrides` with `scale_x`, `scale_y`, `origin`, and `ref`.
4. Curved `text_path` supports `text_baseline` (`alphabetic`, `middle`, `top`, `bottom`) and `baseline_offset` (animatable).
5. `codlustrator check --check-bounds` flags wrapped `text` nodes that overflow `max_height` (`W412` / `E412` under `--strict`).
6. `scons && python3 scripts/sync_docs.py && scons test` passes cleanly under Clang + ASan + UBSan with unit and visual/pixel tests in `tests/`.
