# Stage 25 — Generalized Pattern Lattices, `skip_if`, Alignment Modes, Overrides & Typed Params

**Status:** `planned`  
**Milestone:** 6  
**Motivation:** Standalone `v0.3.0` evaluation projects (`concentric-hexagons`, `anime-girl-eye`, `flag-waving`) exposed ergonomic gaps across `pattern`, `params:`, and resource collections: (1) staggered/hexagonal tilings required manual `$row % 2` modulo offsets and brittle flat `skip:` index lists; (2) `pattern` `polar` `align_rotation` only supported tangential alignment (`FR-009`), complicating radial fibers/rays/petals; (3) `pattern.overrides` could not override `stroke` sub-properties, `effects`, `deform`, `clip`, or index ranges, forcing premature `bake`; (4) `ParamType` lacked `Angle` and `Vec2`, requiring `Number * 1deg` workarounds; and (5) `font_collection` rejected keyed `Object` maps unlike `style_collection`.

---

## 1. Scope & Goals

### 1.1 Generalized 2D Lattices in `pattern` (`mode: grid`)
- Add optional `stagger: [dx, dy]` (`Length` or `%` of `step_x`/`step_y`, default `[0px, 0px]`):
  - Shifts odd rows (`$row % 2 == 1`) by `dx` and odd columns (`$col % 2 == 1`) by `dy`.
  - Combined with `$row`/`$col` expressions and Stage 24 parametric `polygon` (`sides: 3|4|5|6|N`), covers square, brick, honeycomb/hexagonal, isometric diamond, staggered dot, and alternating-triangle tilings cleanly without a hex-only mode.
- Add optional oblique 2D basis vectors `col_step: [dx, dy]` and `row_step: [dx, dy]` (mutually exclusive with scalar `step:` / `stagger:`, emitting `E221` if mixed) for arbitrary 2D Bravais lattices: `pos = $col * col_step + $row * row_step`.

### 1.2 Universal Predicate Filtering (`skip_if`)
- Add `skip_if: <Bool expr>` across **all** `pattern` modes (`linear`, `grid`, `polar`, `path`, `items`).
- Evaluated per candidate instance with `$i`, `$t`, `$row`, `$col`, `$angle`, `$x`, `$y`, and `$item.*` (when `mode: items`).
- Composes cleanly with the existing explicit `skip:` index list (an instance is omitted if matched by either).

### 1.3 Generalized `align_rotation` (`FR-009`)
- Extend `align_rotation` (`polar` and `path` modes) to accept either:
  - Existing `Bool` (`false` = `none`, `true` = `tangent`), OR
  - Enum `PatternAlignRotation`: `none | tangent | radial` (registered in `core/schema/enums.h`).
- Axis semantics (`0deg` points along `+X`):
  - `mode: polar`: `tangent` = `angle + 90deg`, `radial` = `angle` (outward ray from center).
  - `mode: path`: `tangent` = path tangent angle, `radial` = outward normal (`tangent - 90deg`).

### 1.4 Expanded `pattern.overrides` (Sub-Blocks & Ranges)
- Allow `overrides:` keys to match:
  - Single indices (`"0"`),
  - Inclusive ranges (`"0..3"`), or
  - Parity keywords (`"even"`, `"odd"`),
  applied in declaration order so later keys cleanly refine earlier ranges.
- Allow overriding partial node properties and sub-blocks beyond scalars:
  - Transforms & visibility: `x`, `y`, `rotate`, `scale`, `scale_x`, `scale_y`, `opacity`, `visible`.
  - Paint & geometry modifiers: `fill`, `stroke` (including `dash`, `brush`, `brush_seed`, `brush_index`, `trim_start`, `trim_end`, `trim_mode`), `effects`, `deform`, and `clip`.

### 1.5 Expanded `ParamType` (`Angle`, `Vec2`) & Uniform `font_collection`
- Add `Angle` and `Vec2` (`[Length, Length]`) to `ParamType` in `core/schema/enums.h`:
  - Validated at `with:` binding time (`E319` on type mismatch).
  - Directly usable in expressions (`Angle` supports `+`, `-`, `* Number`, trig functions), `origin`, `anchors`, `offset`, `step`, and `pin.offset`.
- Allow `font_collection` `fonts:` to accept either a tabular/array list OR a keyed `Object` map (matching `style_collection`).

---

## 2. Module Impact

- `core/schema/{enums.h,codecs.{h,cpp},registry.{h,cpp}}` — Add `PatternAlignRotation` and extend `ParamType` (`Angle`, `Vec2`); bind `stagger`, `col_step`, `row_step`, `skip_if`, generalized `align_rotation`, and expanded `pattern.overrides` decoding.
- `core/ir/{node.h,graphic.h,resources.h}` — Update `PatternIR`, `PatternOverrideIR`, and `ParamValueIR`.
- `core/loader/project_loader.cpp` — Accept `Table | Object` for `font_collection.fonts`.
- `core/eval/evaluator.cpp` — Compute staggered and oblique-basis grid positions, evaluate `skip_if`, apply `none | tangent | radial` rotation, merge range/parity/sub-block `overrides`, and bind/validate `Angle` & `Vec2` component parameters.
- `tests/` — Add tests in `test_loader.cpp`, `test_eval.cpp`, `test_render.cpp`, and `test_schema_sync.cpp`.
- `skills/codlustrator/SKILL.md` & `docs/language.md` — Sync via `scripts/sync_docs.py`.

---

## 3. Acceptance Criteria

1. `pattern mode: grid` with `stagger:` and with `col_step:`/`row_step:` produces exact honeycomb/hex, brick, and isometric positions (`E221` when mixing `step`/`stagger` with `col_step`/`row_step`).
2. `skip_if:` filters instances accurately across `linear`, `grid`, `polar`, `path`, and `items` modes alongside `skip:`.
3. `align_rotation: radial` points prototypes along outward rays in `polar` and outward normals in `path`, while `true`/`tangent` preserves existing behavior.
4. `pattern.overrides` supports `"0"`, `"0..3"`, `"even"`, `"odd"` keys and applies `stroke`, `effects`, `deform`, and `clip` sub-block overrides cleanly.
5. `params:` accepts `type: Angle` and `type: Vec2`, validates `with:` bindings with `E319`, and passes typed values cleanly into expressions and layout fields.
6. `font_collection` loads both tabular arrays and keyed `Object` maps identically.
7. `scons && python3 scripts/sync_docs.py && scons && scons test` passes cleanly with zero warnings under ASan + UBSan.
