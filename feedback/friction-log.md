# Friction & Deferred-Suggestion Log

Empirical cross-version tracker of undiscovered features, semantic misunderstandings, and deferred/reframed suggestions from standalone evaluation rounds.

> **Evaluation Rounds Recorded**
> - **`v0.2.0`** (6 independent AI evaluation projects: `dragon-head`, `gothic-clock`, `grapes`, `hanging-vine`, `hx-flyer`, `wave-msg`)

---

## Summary Table

| ID | Category | Topic | Current Mitigation / Solution | `v0.2.0` | Total | Status |
| --- | --- | --- | --- | ---: | ---: | --- |
| `FR-001` | `misunderstood` | `circle` & `ellipse` `(x, y)` is bounding-box top-left, not center | Document explicitly in `schema circle`/`ellipse` & `guide` (`pin` / `x: cx - r`); re-evaluate optional `cx`/`cy` if hits persist | 4 | 4 | `monitoring` |
| `FR-002` | `misunderstood` | `letter_spacing` is an advance multiplier (`1.0` = normal), not additive (`0.0`) | Document `multiplier, default 1.0` in `schema text` & `guide`; re-evaluate unit semantics if hits persist | 2 | 2 | `monitoring` |
| `FR-003` | `undiscovered` | `polymesh` inherits node-level `style:` onto all faces (including `stroke.color: fill`) | Document `style:` seam-fix pattern in `schema polymesh` & `guide` (replaces requested `seam_fix:` / `face_stroke:` / `face_style:`) | 1 | 1 | `monitoring` |
| `FR-004` | `misunderstood` | `polymesh` `faces.vertices` uses space-separated IDs (`"v1 v2 v3"`), not commas | Add example in `schema polymesh`/`guide` + comma-detection hint in `E222` | 1 | 1 | `monitoring` |
| `FR-005` | `misunderstood` | `pattern` (`mode: path`) `end_offset` is absolute from start (and already supports `%`) | Document absolute semantics & `%` support in `schema pattern`; add `W411` when `end_offset <= start_offset` | 1 | 1 | `monitoring` |
| `FR-006` | `misunderstood` | `ANIMATABLE_REFERENCE` scalar sub-targets (`effects[i].offset_x/y`, `step_x/y`) vs static `Vec2` fields | Clarify in `SKILL.md` / `ANIMATABLE_REFERENCE` that `_x`/`_y` suffixes are timeline track targets for `Vec2` fields | 1 | 1 | `monitoring` |
| `FR-007` | `misunderstood` | `radial` gradient `r: 100%` resolves against normalized diagonal (`50%` = radius to edge) | Document `%` basis in `schema radial` / `schema gradients` | 1 | 1 | `monitoring` |
| `FR-008` | `misunderstood` | `line_height` multiplies font's native `hhea` advance (appears tall on fonts like `Saira`) | Document `hhea` base metric in `schema text` | 1 | 1 | `monitoring` |
| `FR-009` | `misunderstood` | `pattern` `align_rotation` `0deg` reference axis (`+X`; `polar` adds `+90deg` tangent) | Document axis and `polar`/`path` tangent convention in `schema pattern` | 1 | 1 | `monitoring` |
| `FR-010` | `misunderstood` | Unquoted expressions with commas inside TOON tabular rows (`E106`) | Add hint `"wrap expressions containing commas in double quotes"` to `E106` | 1 | 1 | `monitoring` |
| `FR-011` | `deferred` | Uncounted TOON tables (`faces[]{...}:`) to avoid manual `[N]` edits | Keep strict `[N]` per core TOON spec; consider `check --fix` / `fmt` if demand recurs | 1 | 1 | `monitoring` |
| `FR-012` | `deferred` | Silent plural aliases in `codlustrator schema` (`fonts` -> `font`) | Keep canonical singular topics (no redundant aliases pre-1.0); add `did you mean '...'?` suggestion | 1 | 1 | `monitoring` |
| `FR-013` | `deferred` | Generic `inspect --overlaps` visual collision detector | Deferred due to high false-positive rate in layered vector art; invest in clipped bounds, `--filter`/`--depth`, and `--debug-anchors` instead | 1 | 1 | `monitoring` |

---

## Detailed Entries

### `FR-001` — `circle` & `ellipse` `(x, y)` coordinate origin (`top-left` vs `center`)
- **Category:** `misunderstood`
- **Observed in:** `v0.2.0` (`dragon-head`, `gothic-clock`, `grapes`, `hx-flyer`) — **4/6 projects**
- **What happened:** Evaluators assumed `(x, y)` on `circle` (and sometimes `ellipse`) specified the center (SVG `cx`/`cy` intuition). One evaluator (`grapes`) additionally misread its unclipped component and believed `circle` was centered while `ellipse` was top-left, even though both `circle` and `ellipse` consistently place `(x, y)` at the top-left of `[0, 0, 2r, 2r]` / `[0, 0, 2rx, 2ry]`.
- **Current Mitigation:** Add explicit top-left notes to `schema circle`, `schema ellipse`, and `SKILL.md`/`guide` (including the `pin: { self: center, ... }` and `x: cx - r` centering patterns).
- **Escalation Trigger:** Highest-frequency friction in `v0.2.0`. If evaluators still misplace circles after clear `schema`/`guide` notes in the next round, promote optional `cx`/`cy` (or center-origin semantics) to a Milestone 3 spec.

### `FR-002` — `letter_spacing` multiplier (`1.0`) vs additive offset (`0.0`)
- **Category:** `misunderstood`
- **Observed in:** `v0.2.0` (`hx-flyer`, `wave-msg`) — **2/6 projects**
- **What happened:** Evaluators passed `letter_spacing: 0.0`, `0.03`, or `0.2` assuming CSS-style additive tracking (`0` = normal). Because `codlustrator` forwards `letter_spacing` directly to ThorVG's glyph advance multiplier (`1.0` = normal), small values collapsed all glyphs onto the same spot in both regular `text` and curved `text_path`.
- **Current Mitigation:** Document `Number (advance multiplier, default 1.0)` explicitly in `schema text` and `SKILL.md`.
- **Escalation Trigger:** If evaluators still collapse glyphs in the next round despite documentation, promote redesigning `letter_spacing` (e.g., additive `Length` or `em` offset) to a spec.

### `FR-003` — Undiscovered `style:` inheritance on `polymesh` faces (and deferred `seam_fix:` / `face_stroke:` / `face_style:`)
- **Category:** `undiscovered`
- **Observed in:** `v0.2.0` (`dragon-head`) — **1/6 projects**
- **What happened:** To seal ThorVG anti-aliasing seams between adjacent triangles, the evaluator repeated `stroke.color: fill` and `stroke.width: 0.4px` on every row of `faces`, then requested a new `face_stroke:`, `seam_fix:`, or `face_style:` property. In fact, `polymesh` already passes its own node-level `style:` down to every face (`core/eval/evaluator.cpp`), so a single `style:` with `stroke: { color: fill, width: 0.4px }` already solves this cleanly.
- **Current Mitigation:** Document `style:` inheritance and the anti-aliasing seam-fix pattern in `schema polymesh` and `SKILL.md`. Defer dedicated `seam_fix:`/`face_stroke:` fields.

### `FR-004` — Space-separated vertex IDs in `polymesh.faces.vertices`
- **Category:** `misunderstood`
- **Observed in:** `v0.2.0` (`dragon-head`) — **1/6 projects**
- **What happened:** Evaluator wrote comma-separated vertex IDs (`"tl,tc1,m1"`) inside the `vertices` cell of a `polymesh` face table and hit `E222: unknown vertex 'tl,tc1,m1'`.
- **Current Mitigation:** Document `"v1 v2 v3"` space-separated syntax with a minimal example in `schema polymesh`/`guide`, and emit a specific hint in `E222` whenever a face vertex token contains a comma.

### `FR-005` — `pattern` (`mode: path`) `end_offset` semantics & `%` support
- **Category:** `misunderstood`
- **Observed in:** `v0.2.0` (`gothic-clock`) — **1/6 projects**
- **What happened:** Evaluator set `start_offset: 24px` and `end_offset: 24px` expecting symmetric margins from both ends of the path, and also requested `%` support for `end_offset`. In reality, `end_offset` is an absolute distance from the start of the path (`0`..`total_length`), and `%` (e.g., `end_offset: 90%` or `"100% - 24px"`) already works.
- **Current Mitigation:** Document absolute semantics and `%` support in `schema pattern`, and emit a warning (`W411`) when `count > 1` and `end_offset <= start_offset`.

### `FR-006` — `ANIMATABLE_REFERENCE` scalar sub-targets vs static `Vec2` schema fields
- **Category:** `misunderstood`
- **Observed in:** `v0.2.0` (`gothic-clock`) — **1/6 projects**
- **What happened:** Seeing `effects[i].offset_x` and `effects[i].offset_y` in `SKILL.md`'s `ANIMATABLE_REFERENCE` table, the evaluator wrote `offset_x: 0px` directly on a `drop_shadow` effect instead of `offset: [0px, 8px]`, triggering `E220`.
- **Current Mitigation:** Clarify in `ANIMATABLE_REFERENCE` / `SKILL.md` that `effects[i].offset_x/y`, `fill.offset_x/y`, and `step_x/y` are timeline track sub-targets for static `Vec2` fields (`offset`, `step`).

### `FR-007` — `radial` gradient `r: 100%` percentage basis
- **Category:** `misunderstood`
- **Observed in:** `v0.2.0` (`grapes`) — **1/6 projects**
- **What happened:** Using `center: [50%, 50%]` and `r: 100%` on an `ellipse`, the evaluator expected the gradient to fade to `0%` at the ellipse edge, but `r` resolves `%` against the normalized diagonal (full diameter), so `50%` is the center-to-edge radius.
- **Current Mitigation:** Document `r` `%` reference basis (`100%` = normalized box diagonal; `50%` = center-to-edge radius) in `schema radial` / `schema gradients`.

### `FR-008` — `line_height` scaling against font `hhea` metrics
- **Category:** `misunderstood`
- **Observed in:** `v0.2.0` (`hx-flyer`) — **1/6 projects**
- **What happened:** With `Saira` (a font whose `hhea` ascender/descender/linegap is unusually tall relative to em-size), `line_height: 1.25` produced lines taller than `2x` nominal font size, overflowing cards until lowered to `0.78`.
- **Current Mitigation:** Document in `schema text` that `line_height` (`default 1.0`) multiplies the font's native `hhea` line advance rather than raw `size`.

### `FR-009` — `pattern` `align_rotation` `0deg` reference axis
- **Category:** `misunderstood`
- **Observed in:** `v0.2.0` (`gothic-clock`) — **1/6 projects**
- **What happened:** Evaluator had to experiment to determine which direction `0deg` points when `align_rotation: true` is enabled in `polar` and `path` modes.
- **Current Mitigation:** Document in `schema pattern` that `0deg` points along `+X`, `mode: path` aligns to the path tangent (`angle`), and `mode: polar` aligns tangentially (`angle + 90deg`).

### `FR-010` — Unquoted comma expressions in TOON tables (`E106`)
- **Category:** `misunderstood`
- **Observed in:** `v0.2.0` (`hx-flyer`) — **1/6 projects**
- **What happened:** Writing `0%,alpha($palette.gold, 0.35)` unquoted inside a TOON table produced `E106: expects 2 columns, found 3` followed by `E105` row count mismatch without hinting that commas inside cells must be quoted.
- **Current Mitigation:** Add a contextual hint to `E106` when `found > expected` (`wrap expressions containing commas in double quotes`).

### `FR-011` — Uncounted TOON tables (`faces[]{...}:`)
- **Category:** `deferred`
- **Observed in:** `v0.2.0` (`dragon-head`) — **1/6 projects**
- **What happened:** Editing a 55-row `polymesh` table required manually updating `faces[56]` -> `faces[55]` on each insertion/deletion (`E105`).
- **Rationale & Current Mitigation:** Strict `[N]` row counts are part of the core TOON specification and catch truncated LLM edits early. Deferred in favor of keeping TOON spec-compliant; if this friction repeats frequently across rounds, consider an opt-in formatter/fixer (`codlustrator fmt` or `check --fix`) that recalculates `[N]` cleanly.

### `FR-012` — Plural aliases in `codlustrator schema` (`fonts`, `palettes`, `styles`)
- **Category:** `deferred`
- **Observed in:** `v0.2.0` (`wave-msg`) — **1/6 projects**
- **What happened:** Evaluator ran `codlustrator schema fonts` (matching the `fonts/` directory name) instead of `codlustrator schema font`.
- **Rationale & Current Mitigation:** Per our pre-1.0 clean-evolution rule (avoid redundant aliases), keep canonical singular topic names and add Levenshtein `"did you mean 'font'?"` suggestions to `codlustrator schema <unknown>`.

### `FR-013` — Generic `inspect --overlaps` visual collision detector
- **Category:** `deferred`
- **Observed in:** `v0.2.0` (`hx-flyer`) — **1/6 projects**
- **What happened:** Evaluator suggested an `inspect --overlaps` mode to detect overlapping text/shape nodes before rendering.
- **Rationale & Current Mitigation:** Vector artwork intentionally overlaps most nodes (backgrounds, badges, ribbons, shadows, frames), making generic bounding-box overlap detection noisy. Better addressed via clipped bounds (`B7`), targeted `inspect --filter`/`--depth` (Spec 17), and visual `--debug-anchors` overlays (Spec 17).
