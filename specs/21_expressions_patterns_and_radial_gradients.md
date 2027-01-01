# Stage 21 — Expression Logic, Organic Patterns & Elliptical Radial Gradients

**Status:** `planned`  
**Milestone:** 5  
**Motivation:** Standalone `v0.2.1` evaluation projects (`flag-garland`, `water-lily-b`, `apple`) exposed three high-value expressiveness gaps: (1) alternating/cyclic styles inside `pattern` required verbose per-index `overrides:` due to missing `%` modulo, comparison, and `if()`/`choose()` expression helpers, and mixing literal `0` with `Length` failed with `E302` (`FR-017`); (2) organic scatter patterns required fragile manual 40-index `skip:` lists without deterministic `jitter_*` + `seed`; and (3) scalar-only `radial.r` caused clipped capsule/pill shadows on flat ellipses, forcing a `circle + scale_y` workaround.

---

## 1. Scope & Goals

### 1.1 Expression Operator `%`, Comparisons, `if()` / `choose()` & Unitless `0` (`FR-017`)
- **Modulo operator (`%`):** Support binary `%` on `Number` operands (`std::fmod`, returning `E303` on modulo by zero).
- **Comparisons:** Support `==`, `!=`, `<`, `<=`, `>`, `>=` on matching operand types (`Number`, `Length` in resolved `px`, `Angle`, `Bool`, `String`), returning `Bool`.
- **Conditional & cyclic functions:**
  - `if(cond, then_val, else_val)` — evaluates to `then_val` when `cond` is truthy (`Bool` true or non-zero `Number`), otherwise `else_val` (both branches must resolve cleanly).
  - `choose(index, v0, v1, ...)` — variadic selector (at least 2 value arguments) that wraps `floor(index)` modulo the number of value arguments (handling negative indices cleanly), enabling concise cyclic alternation such as `color: "choose($i % 4, $palette.coral, $palette.amber, $palette.teal, $palette.indigo)"`.
- **Dimensionless literal `0` identity (`FR-017`):** Treat an exact numeric literal `0` (not arbitrary `Number` variables) as compatible with `+`/`-` against `Length` (`0 - $rx` == `0px - $rx`) and `Angle` (`0 - $ang` == `0deg - $ang`).

### 1.2 Deterministic Organic Jitter in `pattern`
- Add optional deterministic jitter fields across all `pattern` modes (`linear`, `polar`, `grid`, `path`, `items`):
  - `jitter_x: <Length>` (uniform offset in `[-jitter_x, +jitter_x]`, default `0px`)
  - `jitter_y: <Length>` (uniform offset in `[-jitter_y, +jitter_y]`, default `0px`)
  - `jitter_rotate: <Angle>` (uniform rotation delta in `[-jitter_rotate, +jitter_rotate]`, default `0deg`)
  - `jitter_scale: <Number>` (uniform multiplicative delta in `[1 - jitter_scale, 1 + jitter_scale]`, clamped `>= 0`, default `0`)
  - `seed: <Int>` (default `0`, deterministic PRNG keyed by `(seed, $i)` across runs and platforms)
- Guarantees reproducible organic scatter without manual `skip:` tables or external generator scripts.

### 1.3 Elliptical `radial` Gradients (`rx`, `ry` & `angle`)
- Extend `type: radial` gradients (`fill`, `artboard.background`, `styles/`, and `stroke.color`) with optional animatable:
  - `rx: <Length>` (`%` resolves against horizontal axis / local width; `50%` = center-to-edge X radius)
  - `ry: <Length>` (`%` resolves against vertical axis / local height; `50%` = center-to-edge Y radius)
  - `angle: <Angle>` (optional ellipse rotation around `center`, default `0deg`)
- Validation: `rx` and `ry` must be provided together and are mutually exclusive with scalar `r` (`E221`).
- Rendering: implement via ThorVG `Fill::transform()` around `center` (zero CPU rasterization overhead, full vector quality at any `--scale`).

---

## 2. Module Impact

- `libs/expr/evaluator.{h,cpp}` — Tokenize/parse `%` and comparison operators, register `if()`/`choose()`, and handle literal-`0` additive identity with `Length`/`Angle`.
- `core/ir/node.h`, `core/ir/paint.h`, `core/ir/schema_registry.{h,cpp}` — Register `jitter_x`, `jitter_y`, `jitter_rotate`, `jitter_scale`, `seed` on `pattern`; register `rx`, `ry`, `angle` on `radial`; update `all_expression_functions()` and `schema expr`.
- `core/loader/project_loader.cpp` — Parse and strictly validate new `pattern` jitter fields and `radial` `rx`/`ry`/`angle` mutual-exclusion rules (`E221`).
- `core/eval/evaluator.cpp` & `core/eval/evaluated_scene.h` — Apply deterministic `(seed, $i)` jitter in pattern expansion; evaluate `radial` `rx`/`ry`/`angle` (including timeline animation sub-targets `fill.rx`, `fill.ry`, `fill.angle`).
- `core/render/renderer.cpp` — Apply elliptical `Fill::transform()` on `tvg::RadialGradient`.
- `tests/` — Add unit and pixel tests in `test_expr.cpp`, `test_loader.cpp`, `test_eval.cpp`, and `test_render.cpp`.
- `skills/codlustrator/SKILL.md` & `docs/language.md` — Sync via `scripts/sync_docs.py`.

---

## 3. Acceptance Criteria

1. `%`, `==`, `!=`, `<`, `<=`, `>`, `>=`, `if()`, `choose()`, and literal-`0` identity with `Length`/`Angle` evaluate accurately with full `E302`/`E303`/`E304` diagnostics and unit tests.
2. `pattern` with `jitter_x`/`jitter_y`/`jitter_rotate`/`jitter_scale` and `seed` produces identical positions across repeated evaluations and distinct layouts for different seeds.
3. `radial` gradients accept either `r` or `rx`+`ry` (with optional `angle`), reject conflicting mixes (`E221`), animate cleanly, and render true elliptical gradients on flat ellipses without capsule clipping.
4. `scons && python3 scripts/sync_docs.py && scons test` passes cleanly under Clang + ASan + UBSan.
