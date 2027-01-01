# Stage 15 — String `vars:`, Custom-Anchor `origin:`, and Additive Keyframe Animation (`$base`)

**Status:** `planned`  
**Milestone:** 3  
**Motivation:** Real-world `v0.2.0` evaluation rounds (`hanging-vine`, `wave-msg`) exposed three high-impact authoring bottlenecks: duplicating long SVG path strings across multiple nodes because `vars:` only evaluates math expressions, inability to pivot a `use` instance around a component's custom anchor via `origin:`, and timeline tracks overwriting computed/overridden `pattern` properties instead of animating relative to them.

---

## 1. Scope & Goals

### 1.1 String Values in `vars:` (Reusable Paths & Strings)
- Extend `vars:` declarations in `scene`, `template`, and `component` graphics so string values (such as SVG path data `"M 100 50 C ..."` or reusable text labels) can be stored and referenced via `$var_name` or `"${var_name}"`.
- **Disambiguation rules:**
  - Point literals `[x, y]` continue resolving into `point_vars` (`$pt`, `$pt.x`, `$pt.y`).
  - Scalar expressions (`Length`, `Number`, `Angle`, `Color`, `Bool`, color/math functions) continue evaluating through `libs/expr`.
  - Quoted string values that represent plain strings or interpolated strings (not valid numeric/color expressions, or explicitly marked/typed as strings — e.g. SVG path commands `"M ..."`, arbitrary labels) evaluate into `expr::ExprValue::string(...)` instead of failing with `E300: unexpected identifier`.
  - Support string interpolation inside string `vars:` (e.g. `d_curve: "M 0 ${$y0} Q 200 ${$ymid} 400 ${$y1}"`) so parametric paths can be authored once and shared across `path.d`, `pattern.path`, and `text.path`.
- **Strictness:** Ensure genuine typos in math expressions (e.g., unquoted `foo + 1` or `$unknown_var`) still emit clear `E300`/`E301` diagnostics and are never silently swallowed as literal strings.

### 1.2 Custom Named Anchors in `origin:`
- Extend `origin:` on any node (including `use` instances of `component`s and nodes defining `anchors:`) to accept custom named anchors in addition to built-in keywords (`center`, `center-left`, etc.), `[x, y]`, and `$point_var`.
- Example:
  ```toon
  - id: leaf
    type: use
    ref: @art/components/leaf_heart
    origin: petiole_base   // custom anchor defined in leaf_heart.toon
    rotate: -28deg
  ```
- **Evaluation order:** Resolve the node's own `local_bounds` and custom anchors (both component-level and node-level `anchors:`) before evaluating `origin:` pivot.
- **Diagnostics:** If `origin:` references an identifier that is neither a built-in anchor keyword nor a defined custom anchor on that node/component, emit `E214` (or `E405`) listing available anchors or suggesting the closest match.

### 1.3 Additive / Relative Keyframe Animation (`$base`)
- Expose a read-only contextual variable **`$base`** inside `timeline.tracks[].keyframes` value expressions representing the node's statically evaluated (pre-timeline) value for that property — including values computed from `pattern` loop expressions (`$i`, `$t`, `$angle`) and `pattern.overrides.<index>`.
- Example:
  ```toon
  timeline:
    duration: 4.0s
    loop: true
    tracks:
      - target: vine_main_group.main_heart_leaves.1.rotate
        keyframes[3]{time,value,ease}:
          0.0s,"$base",ease-in-out
          2.0s,"$base + 8deg",ease-in-out
          4.0s,"$base",ease-in-out
  ```
- **Supported types for `$base`:**
  - `Length` tracks (`x`, `y`, `width`, `height`, `r`, `rx`, `ry`, `stroke.width`, `stroke.dash_offset`, `start_offset`, `end_offset`, `radius`, `step_x`, `step_y`, `vertices.<vid>.x/y`, etc.) -> `ExprValue::length(base_px, Px)`.
  - `Angle` tracks (`rotate`, `fill.angle`, `start_angle`, `sweep`, etc.) -> `ExprValue::angle(base_deg)`.
  - `Number` tracks (`opacity`, `scale`, `scale_x`, `scale_y`, `line_height`, `letter_spacing`, etc.) -> `ExprValue::number(base_val)`.
  - `Color` tracks (`fill`, `stroke.color`, gradient stop/point colors, effect color) -> `ExprValue::color(base_rgba)` (enabling `"lighten($base, 0.15)"`, `"alpha($base, 0.5)"`).
- **Backwards-clean semantics:** Keyframes that do not reference `$base` retain exact absolute keyframe evaluation; keyframes referencing `$base` evaluate cleanly against the node's pre-track base value without duplicating pattern math.

---

## 2. Module Impact

- `libs/toon/` — Preserve quote metadata on scalar `DocNode` if needed to distinguish quoted string literals cleanly from unquoted expressions in `vars:`.
- `core/loader/` — Allow arbitrary identifier strings in `parse_origin` (deferring custom-anchor validation to evaluation when component anchors are known).
- `core/eval/` — String `vars:` evaluation & interpolation; custom-anchor lookup in `eval_origin_pivot`; pre-track base value evaluation and `$base` binding in keyframe `ExprContext`.
- `core/ir/schema_registry.cpp` & `skills/codlustrator/SKILL.md` — Document string `vars:`, custom-anchor `origin:`, and `$base` in `timeline` schema/guides.

---

## 3. Acceptance Criteria

1. A `scene` or `component` can declare a reusable SVG path string (static or interpolated) in `vars:` and pass `$my_path` to `path.d`, `pattern.path`, and `text.path` with zero duplication.
2. Invalid math expressions in `vars:` still produce `E300`/`E301` diagnostics (no silent string fallback for broken unquoted expressions).
3. `origin: <custom_anchor>` works on both primitive nodes with `anchors:` and `use` nodes referencing a component's `anchors:`, and emits a clear diagnostic on unknown anchor names.
4. Timeline keyframes using `$base` (e.g., `"$base + 10deg"`, `"$base * 1.2"`, `"lighten($base, 0.2)"`) animate relative to the evaluated base value across standard nodes, `pattern` instances (preserving `overrides`), and `polymesh` vertices.
5. `scons && python3 scripts/sync_docs.py && scons test` passes cleanly under Clang + ASan + UBSan with comprehensive `doctest` unit tests in `tests/`.
