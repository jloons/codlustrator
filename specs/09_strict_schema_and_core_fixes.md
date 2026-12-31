# Stage 09 — Strict Schema Validation, TOON Inline Objects & Core Fixes

## Purpose

Eliminate silent property-dropping across the entire `.toon` loading and evaluation pipeline so invalid or hallucinated fields fail loudly with actionable compiler-style diagnostics, harmonize TOON inline object syntax with documentation, and fix all confirmed v0.1.1 evaluator bugs surfaced during real-world agent testing.

---

## 1. Canonical Schema Registry & Strict Validation (Zero Silent Ignores)

Introduce a single declarative **Schema Registry** (`core/ir/schema_registry.h/.cpp`) that defines every valid `kind`, node `type`, sub-object, field name/type/requirement, and animatable property in **codlustrator**.

Every `.toon` loader pass in `core/loader/project_loader.cpp` must validate **every key** present in an object directly against `SchemaRegistry`. Unknown keys emit a hard error (`E220`) — never a silent ignore — and fail `codlustrator check` immediately.

### Validated Contexts
- **`project.toon`:** root (`name`, `version`, `paths`, `defaults`, `deps`, `entries`), `paths` (`art`, `palettes`, `styles`, `fonts`, `assets`, `renders`), `defaults` (`dpi`, `palette`).
- **`palettes/*.toon`:** root (`kind`, `colors`), tabular color rows (`id`, `value`).
- **`styles/*.toon`:**
  - `kind: style` root (`kind`, `fill`, `stroke`, `opacity`, `font`, `size`, `text_align`, `line_height`, `letter_spacing`, `wrap`, `italic`, `effects`, `blend`).
  - `kind: style_collection` root (`kind`, `styles`), plus allowed columns/keys per style entry (including dotted stroke columns `stroke.color`, `stroke.width`, `stroke.cap`, `stroke.join`, `stroke.dash`, `stroke.dash_offset`).
  - `stroke` object (`color`, `width`, `cap`, `join`, `dash`, `dash_offset`).
- **`fonts/*.toon`:** `kind: font` and `kind: font_collection` (`kind`, `source`, `path`, `family`, `weight`, `italic`, `fonts`, `id`).
- **`art/*.toon`:**
  - Root keys per `kind`:
    - `scene`: `kind`, `params`, `vars`, `artboard`, `use`, `with`, `slots`, `nodes`, `timeline`.
    - `template`: `kind`, `params`, `vars`, `artboard`, `bounds`, `anchors`, `nodes`, `timeline`.
    - `component`: `kind`, `params`, `vars`, `bounds`, `anchors`, `nodes`.
  - `artboard` (`width`, `height`, `background`), `bounds` (`width`, `height`), `params.<name>` (`type`, `default`).
  - Per-node keys: common node properties (`id`, `type`, `x`, `y`, `rotate`, `scale`, `scale_x`, `scale_y`, `origin`, `opacity`, `visible`, `style`, `clip_path`, `clip`, `mask`, `effects`, `blend`, `anchors`, `pin`, `attach`) plus the exact payload keys allowed for that node's `type`.
  - `pin` / `attach` (`self`, `target`, `offset`).
  - `timeline` (`duration`, `loop`, `tracks`), track entries (`target`, `keyframes`), keyframe rows (`time`, `value`, `ease`).

### Actionable "Did You Mean?" Suggestions
- Provide targeted hints on common SVG/CSS/schema mistakes, e.g.:
  - `children` on `group` → `unknown property 'children' on group node (did you mean 'nodes'?)`
  - `cx` / `cy` on `circle` or `ellipse` → `did you mean 'x' / 'y' or 'pin'?`
  - `align` on `text` → `did you mean 'text_align'?`
  - `width` / `height` at top-level of `kind: component` → `use 'bounds: { width: ..., height: ... }'`
  - `styles` under `kind: style` → `did you mean 'kind: style_collection'?`
- Fall back to small Levenshtein edit-distance matching against valid keys in the current schema object.

---

## 2. Semantic Validation (Zero Silent Eval Ignores)

- **Style references (`E311`):** referencing an unknown `style: @styles/...` must emit an error instead of silently falling back to defaults.
- **Parameter bindings (`E406`):** passing an undeclared parameter key in `with:` must emit an error listing valid parameter names.
- **Timeline track targets (`E218`):** after evaluating the scene tree, validate that every track target `<node_path>.<property>` (supporting both simple `node.prop` and qualified/nested paths such as `group.child.prop`, `pattern.0.opacity`, or sub-property paths introduced in Stages 10–12 like `node.fill.stops[0].color`, `node.start_offset`):
  1. Resolves to an existing node in the evaluated scene, and
  2. Targets a property supported by that node's `type` (e.g., `r` only on `circle`, `rx`/`ry` only on `rect`/`ellipse`, `width`/`height` only on `rect`/`image`/`group`).

---

## 3. TOON Inline Objects (`libs/toon/`)

- Extend `libs/toon/parser.cpp` so inline objects `{ key: value, key2: value2 }` are parsed uniformly anywhere an object value is valid:
  ```toon
  stroke: { color: $palette.accent, width: 1.5px, cap: round }
  anchors: { neck: [50%, 10%], tail: [90%, 85%] }
  ```
- Support nested inline arrays (`[x, y]`), quoted strings, numbers, booleans, expressions, and nested inline objects with accurate `SourceSpan` (`line:col`) tracking and strict syntax error reporting (`E104`) on missing colons, trailing garbage, or unterminated `}`.

---

## 4. Core Evaluator & Expression Fixes

- **Uniform `style:` inheritance:** apply `base_style` (`fill`, `stroke`, `opacity`, and text properties) consistently across `rect`, `circle`, `ellipse`, `line`, `polygon`, `path`, and `text`.
- **Tabular dotted stroke columns in `style_collection`:** parse `stroke.color`, `stroke.width`, `stroke.cap`, `stroke.join` directly from tabular rows into `StyleIR::stroke`.
- **Dynamic `visible:` evaluation:** evaluate `BoolProp` expressions (including `$param`, `true`/`false`, and boolean refs) rather than checking only literals.
- **Caller-scope `with:` evaluation:** evaluate `with:` argument expressions in the **caller's `ScopeFrame`** (for `Length`, `Number`, `Color`, `Bool`, `String`, `Palette`, `Font`, `Style`) before binding them into the callee's scope, enabling parameter forwarding between scenes and nested components.
- **Complete timeline property animation:** wire `find_track` for `rx`, `ry`, `fill`, `stroke.color`, and `stroke.width` across `ellipse`, `line`, `polygon`, `path`, and `text` (matching `rect` and `circle`).
- **Trigonometric & math functions (`libs/expr/`):** add `sin(x)`, `cos(x)`, `tan(x)`, `sqrt(x)`, `pow(a, b)`, `atan2(y, x)`, and constant `pi` (accepting `deg`/`rad` angles or unitless radians).

---

## Acceptance Criteria

- [ ] `core/ir/schema_registry` is the single source of truth for allowed keys and animatable properties across loader and evaluator.
- [ ] Unknown keys in any `.toon` file emit `E220` with exact `file:line:col` and helpful suggestions; `codlustrator check` exits `1`.
- [ ] Unknown `style:`, unknown `with:` keys, and invalid `timeline.tracks` targets fail `check` with clear diagnostics.
- [ ] `libs/toon/` parses inline `{ k: v }` objects cleanly everywhere with full `doctest` coverage.
- [ ] `style:` applies `stroke`/`fill`/`opacity` on `line`, `circle`, `ellipse`, `polygon`, `path`, `rect`, and `text`; `style_collection` supports dotted `stroke.*` columns.
- [ ] `visible: $bool_param`, `with: { x: $parent_param }`, and `ellipse.rx`/`ellipse.ry` timeline animation all work and have regression + animatable-property parity tests.
- [ ] `sin`, `cos`, `tan`, `sqrt`, `pow`, `atan2`, and `pi` work in `libs/expr/` with unit tests.
- [ ] `scons test` passes cleanly under ASan + UBSan with zero warnings.
- [ ] Documentation updated in `libs/docs/toon.md`, `libs/docs/expr.md`, `core/docs/evaluator.md`, and `docs/language.md`.
