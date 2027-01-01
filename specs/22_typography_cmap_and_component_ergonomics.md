# Stage 22 — Typography Metrics, Glyph Validation & Component Ergonomics

**Status:** `planned`  
**Milestone:** 5  
**Motivation:** Across `v0.2.0` and `v0.2.1` evaluation rounds (`hx-flyer`, `cfd-flyer`, `apple`), three recurring ergonomics gaps caused silent visual defects or repeated rework: (1) `line_height` multiplied native font `hhea` metrics, causing `Saira` to overflow cards (`FR-008`, 2 rounds); (2) Unicode symbols missing from a font's `cmap` rendered silently as tofu boxes (`▯`) even under `check --strict`; and (3) components lacked `bounds: auto`, unused-parameter diagnostics, and collision warnings for custom anchors differing from built-ins only by `_` vs `-`.

---

## 1. Scope & Goals

### 1.1 Explicit Length & `em` Units in `line_height` (`FR-008`)
- Keep bare `Number` as the existing multiplier on the font's native `hhea` line advance (`default 1.0`).
- Extend `line_height` (on `type: text` and `styles/`) to also accept:
  - **Absolute `Length`** (`px`, `mm`, `cm`, `in`, `pt`), e.g. `line_height: 24px`.
  - **`em` unit** relative to the resolved font `size`, e.g. `line_height: 1.25em` (independent of `hhea` lineGap quirks).
- Support `line_height` animation across compatible units in `timeline.tracks`.
- Expose effective `line_advance_px` in `inspect --details` for `text` nodes.

### 1.2 Missing-Glyph (`cmap`) Validation (`W311`) & Curved Text Overflow Reporting
- Extend `libs/fonts/sfnt_reader.{h,cpp}` to parse OpenType/SFNT `cmap` tables (Format 4 BMP and Format 12 full Unicode) with strict bounds checking and zero new third-party dependencies.
- During `check` and `inspect --check-bounds`, check non-whitespace Unicode codepoints in evaluated `text.content` against the assigned font's `cmap` coverage; emit warning `W311` (promoted to error `E311` under `--strict`) naming the offending character, `U+XXXX` codepoint, text node ID, and font reference.
- On curved `text.path` nodes, expose `path_length` and `path_overflow` status (`clipped: true|false`) in `inspect --details`.

### 1.3 Component Ergonomics (`bounds: auto`, `W415`, `W416`)
- **`bounds: auto` on `kind: component`:** Allow `bounds: auto` (in addition to explicit `{ width, height }`) to derive a component's local bounds automatically from the union of its evaluated child geometry so `pin: { self: bottom-center, ... }` aligns tightly without hidden padding.
- **Unused parameter diagnostic (`W415`):** During `check` (promoted to `E415` under `--strict`), warn when a parameter declared under `params:` is never referenced anywhere in that graphic (neither in `vars:`, `artboard:`, `bounds:`, `anchors:`, `nodes:`, nor `timeline:`).
- **Shadowed anchor name diagnostic (`W416`):** During `check` (promoted to `E416` under `--strict`), warn when a custom `anchors:` entry differs from a built-in anchor name solely by `_` vs `-` (e.g. `bottom_center` vs `bottom-center`, `top_left` vs `top-left`).

---

## 2. Module Impact

- `libs/fonts/sfnt_reader.{h,cpp}` — Add bounds-checked `cmap` Format 4 & Format 12 reader returning glyph presence / codepoint coverage helper.
- `core/ir/node.h`, `core/ir/graphic.h`, `core/ir/schema_registry.{h,cpp}` — Support `Length`/`em` in `line_height`, `bounds: auto` on `component`, and document new fields/diagnostics.
- `core/loader/project_loader.cpp` — Parse `line_height` with optional `Length`/`em` and `bounds: auto` on `component`.
- `core/eval/evaluator.cpp` & `core/eval/text_measurer.h` — Resolve `line_height` to effective advance, compute `auto` component bounds, track referenced `params:`, detect `_` vs `-` anchor shadowing (`W416`), and report curved `text.path` length/clipping.
- `core/inspect/inspector.cpp` — Emit `W311`/`E311` missing-glyph checks, `line_advance_px`, and curved-text overflow metadata in TOON/JSON details.
- `tests/` — Add unit tests in `test_fonts.cpp`, `test_loader.cpp`, `test_eval.cpp`, and `test_inspect.cpp`.
- `skills/codlustrator/SKILL.md` & `docs/language.md` — Sync via `scripts/sync_docs.py`.

---

## 3. Acceptance Criteria

1. `line_height` accepts bare `Number` (`hhea` multiplier), `px`/`mm`/`pt` absolute lengths, and `em` (relative to `size`), yielding consistent spacing even on tall-metric fonts like `Saira`.
2. `codlustrator check` detects codepoints absent from a font's `cmap` (both BMP and non-BMP Format 12) and emits `W311` (`E311` under `--strict`).
3. `kind: component` accepts `bounds: auto` and aligns `pin` anchors against the actual child geometry bounds.
4. Unused `params:` emit `W415` and `_`-vs-`-` built-in anchor collisions emit `W416` (both promoted under `--strict`).
5. `scons && python3 scripts/sync_docs.py && scons test` passes cleanly under Clang + ASan + UBSan.
