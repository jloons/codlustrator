# Friction & Deferred-Suggestion Log

Empirical cross-version tracker of undiscovered features, semantic misunderstandings, and deferred/reframed suggestions from standalone evaluation rounds.

> **Evaluation Rounds Recorded**
> - **`v0.2.0`** (6 independent AI evaluation projects: `dragon-head`, `gothic-clock`, `grapes`, `hanging-vine`, `hx-flyer`, `wave-msg`)
> - **`v0.2.1`** (7 independent AI evaluation projects across 5 models: `apple`, `cfd-flyer`, `flag-garland`, `frog-top`, `water-lily`, `water-lily-a`, `water-lily-b`)

---

## Summary Table

| ID | Category | Topic | Current Mitigation / Solution | `v0.2.0` | `v0.2.1` | Total | Status |
| --- | --- | --- | --- | ---: | ---: | ---: | --- |
| `FR-001` | `misunderstood` | `circle` & `ellipse` `(x, y)` is bounding-box top-left, not center | Documented explicitly in `schema circle`/`ellipse` & `guide` (`pin` / `x: cx - r`); dropped to 0 hits in `v0.2.1` | 4 | 0 | 4 | `mitigated` |
| `FR-002` | `misunderstood` | `letter_spacing` is an advance multiplier (`1.0` = normal), not additive (`0.0`) | Documented `multiplier, default 1.0` in `schema text` & `guide`; dropped to 0 hits in `v0.2.1` | 2 | 0 | 2 | `mitigated` |
| `FR-003` | `undiscovered` | `polymesh` inherits node-level `style:` onto all faces (including `stroke.color: fill`) | Documented `style:` seam-fix pattern in `schema polymesh` & `guide` (`frog-top` found it but hit dark-bg bleed at `0.75px` vs documented `0.4px` and asked for `seam_fix: true`) | 1 | 1 | 2 | `monitoring` |
| `FR-004` | `misunderstood` | `polymesh` `faces.vertices` uses space-separated IDs (`"v1 v2 v3"`), not commas | Documented example in `schema polymesh`/`guide` + comma-detection hint in `E222`; 0 hits in `v0.2.1` | 1 | 0 | 1 | `mitigated` |
| `FR-005` | `misunderstood` | `pattern` (`mode: path`) `end_offset` is absolute from start (and already supports `%`) | Documented absolute semantics & `%` support in `schema pattern` + `W411`; 0 hits in `v0.2.1` | 1 | 0 | 1 | `mitigated` |
| `FR-006` | `misunderstood` | `ANIMATABLE_REFERENCE` scalar sub-targets (`effects[i].offset_x/y`, `step_x/y`) vs static `Vec2` fields | Clarified in `SKILL.md` / `ANIMATABLE_REFERENCE` that `_x`/`_y` suffixes are timeline track targets; 0 hits in `v0.2.1` | 1 | 0 | 1 | `mitigated` |
| `FR-007` | `misunderstood` | `radial` gradient `r: 100%` resolves against normalized diagonal (`50%` = radius to edge) | Documented `%` basis in `schema radial` / `schema gradients`; 0 hits in `v0.2.1` | 1 | 0 | 1 | `mitigated` |
| `FR-008` | `misunderstood` | `line_height` multiplies font's native `hhea` advance (appears tall on fonts like `Saira`) | Recurred with `Saira` in `v0.2.1` (`cfd-flyer`); promoted to Stage 22 (explicit `Length` / `em` units in `line_height`) | 1 | 1 | 2 | `promoted-to-spec` |
| `FR-009` | `misunderstood` | `pattern` `align_rotation` `0deg` reference axis (`+X`; `polar` adds `+90deg` tangent) | Documented axis and `polar`/`path` tangent convention in `schema pattern`; 0 hits in `v0.2.1` | 1 | 0 | 1 | `mitigated` |
| `FR-010` | `misunderstood` | Unquoted expressions with commas inside TOON tabular rows (`E106`) | Hint `"wrap expressions containing commas in double quotes"` in `E106`; 0 hits in `v0.2.1` | 1 | 0 | 1 | `mitigated` |
| `FR-011` | `deferred` | Uncounted TOON tables (`faces[]{...}:`) to avoid manual `[N]` edits | Hit 3 times across 2 rounds (`dragon-head`, `frog-top`, `water-lily`); promoted to Stage 23 (`codlustrator fmt --fix-counts`, keeping strict `[N]` in parser) | 1 | 2 | 3 | `promoted-to-spec` |
| `FR-012` | `deferred` | Silent plural aliases in `codlustrator schema` (`fonts` -> `font`) | Canonical singular topics + `did you mean '...'?` suggestion; 0 hits in `v0.2.1` | 1 | 0 | 1 | `mitigated` |
| `FR-013` | `deferred` | Generic `inspect --overlaps` visual collision detector | Deferred due to high false-positive rate in layered vector art; `cfd-flyer` requested text-only/group bounds overlap checks | 1 | 1 | 2 | `monitoring` |
| `FR-014` | `misunderstood` | `use` `(x, y)` is unscaled bounding-box top-left; `rotate` pivots around local `(0, 0)` unless `origin: center` | Document explicitly in `schema use` & `SKILL.md` (same pattern as `FR-001`) | 0 | 2 | 2 | `monitoring` |
| `FR-015` | `misunderstood` | `inspect --anchors` lists only custom `anchors:` declarations (empty `anchors[0]` for built-in only) | Clarify `custom named anchors` in `cli_registry.cpp`; evaluate `--anchors=all` if friction persists | 0 | 2 | 2 | `monitoring` |
| `FR-016` | `misunderstood` | `component` custom `anchors:` resolve `[x, y]` relative to `local_bounds` top-left, not local `(0, 0)` | Document explicitly in `schema component` & `SKILL.md` (`[50%, 50%]` for center) | 0 | 1 | 1 | `monitoring` |
| `FR-017` | `misunderstood` | Mixing dimensionless literal `0` with `Length` (`"0 - $rx"` -> `E302`, vs `"0px - $rx"` / `"-$rx"`) | Resolved in Stage 21 (literal `0` is additive identity with `Length`/`Angle`; `Number` vars still emit `E302` + `0px` hint) | 0 | 1 | 1 | `mitigated` |
| `FR-018` | `misunderstood` | Compound expressions inside `${...}` require `$` on variables (`"${$w * 2}"`), only `${w}` omits `$` | Clarify explicitly in `schema expr` & `SKILL.md` | 0 | 1 | 1 | `monitoring` |
| `FR-019` | `misunderstood` | TOON block lists (`- ...`) under a key (e.g. `effects:`) must be indented deeper than the key | Add block-list example & clarify indentation rule in `SKILL.md` + `E102` hint | 0 | 1 | 1 | `monitoring` |
| `FR-020` | `misunderstood` | `#` line comments are rejected (`E102`); TOON only supports `//` comments (`#RRGGBB` are hex colors) | Keep `//`-only comments to avoid ambiguity with hex colors; add hint `"use // for comments, not #"` in `E102` | 0 | 1 | 1 | `monitoring` |
| `FR-021` | `misunderstood` | `pattern.overrides` `x`/`y` replaces prototype `x`/`y` before adding `$step_x`/`$step_y`; curved path AABBs use control-point hulls | Document override composition order and bbox behavior in `schema pattern` | 0 | 1 | 1 | `monitoring` |
| `FR-022` | `misunderstood` | `pattern mode: polar` defaults to origin `(0, 0)` rather than `[50%, 50%]` | Add canonical centered `polar` example (`x: 50%, y: 50%`) in `schema pattern` | 0 | 1 | 1 | `monitoring` |
| `FR-023` | `undiscovered` | `codlustrator schema` without arguments already prints the topic overview | Highlight no-args `codlustrator schema` overview in `AGENTS.template.md` and `--help` | 0 | 1 | 1 | `monitoring` |
| `FR-024` | `deferred` | Syntactic sugar `r:` on `ellipse` (`rx = ry = r`) | Deferred to avoid redundant pre-1.0 aliases (`circle` already exists); add contextual `E220` hint | 0 | 1 | 1 | `monitoring` |
| `FR-025` | `deferred` | Live `--watch` / hot-reload preview mode | Outside current batch CLI scope; continue monitoring demand | 0 | 2 | 2 | `monitoring` |
| `FR-026` | `deferred` | Deep-merging/appending node `effects:` onto inherited `style.effects:` instead of replacing | Replacement matches `fill`/`stroke` override semantics and allows clearing inherited effects | 0 | 1 | 1 | `monitoring` |

---

## Detailed Entries

### `FR-001` — `circle` & `ellipse` `(x, y)` coordinate origin (`top-left` vs `center`)
- **Category:** `misunderstood`
- **Observed in:** `v0.2.0` (`dragon-head`, `gothic-clock`, `grapes`, `hx-flyer`) — **4/6 projects**; `v0.2.1` — **0/7 projects**
- **What happened:** Evaluators assumed `(x, y)` on `circle` (and sometimes `ellipse`) specified the center (SVG `cx`/`cy` intuition). One evaluator (`grapes`) additionally misread its unclipped component and believed `circle` was centered while `ellipse` was top-left, even though both `circle` and `ellipse` consistently place `(x, y)` at the top-left of `[0, 0, 2r, 2r]` / `[0, 0, 2rx, 2ry]`.
- **Current Mitigation:** Explicit top-left notes in `schema circle`, `schema ellipse`, and `SKILL.md`/`guide` (including the `pin: { self: center, ... }` and `x: cx - r` centering patterns).
- **Outcome (`v0.2.1`):** Zero recurrences across 7 projects; marked **`mitigated`**.

### `FR-002` — `letter_spacing` multiplier (`1.0`) vs additive offset (`0.0`)
- **Category:** `misunderstood`
- **Observed in:** `v0.2.0` (`hx-flyer`, `wave-msg`) — **2/6 projects**; `v0.2.1` — **0/7 projects**
- **What happened:** Evaluators passed `letter_spacing: 0.0`, `0.03`, or `0.2` assuming CSS-style additive tracking (`0` = normal). Because `codlustrator` forwards `letter_spacing` directly to ThorVG's glyph advance multiplier (`1.0` = normal), small values collapsed all glyphs onto the same spot in both regular `text` and curved `text_path`.
- **Current Mitigation:** Documented `Number (advance multiplier, default 1.0)` explicitly in `schema text` and `SKILL.md`.
- **Outcome (`v0.2.1`):** Zero recurrences across 7 projects; marked **`mitigated`**.

### `FR-003` — Undiscovered `style:` inheritance on `polymesh` faces (and deferred `seam_fix:` / `face_stroke:` / `face_style:`)
- **Category:** `undiscovered`
- **Observed in:** `v0.2.0` (`dragon-head`) — **1/6 projects**; `v0.2.1` (`frog-top`) — **1/7 projects**
- **What happened:** In `v0.2.0`, the evaluator repeated `stroke.color: fill` and `stroke.width: 0.4px` on every row of `faces`, then requested a new `face_stroke:`, `seam_fix:`, or `face_style:` property. In `v0.2.1`, `frog-top` successfully discovered and used node-level `style:` inheritance, but hit dark-background anti-aliasing bleed at `0.75px` (needing `1.1px` vs the documented `0.4px` example) and still requested a native `seam_fix: true` / `bleed:` shorthand to avoid creating an extra `styles/*.toon` file.
- **Current Mitigation:** Update the documented seam-fix stroke width example from `0.4px` to `1.0px` (`schema polymesh` and `SKILL.md`) with a note on dark-background bleed. Keep dedicated `seam_fix:`/`face_stroke:` fields deferred while monitoring recurrence.

### `FR-004` — Space-separated vertex IDs in `polymesh.faces.vertices`
- **Category:** `misunderstood`
- **Observed in:** `v0.2.0` (`dragon-head`) — **1/6 projects**; `v0.2.1` — **0/7 projects**
- **What happened:** Evaluator wrote comma-separated vertex IDs (`"tl,tc1,m1"`) inside the `vertices` cell of a `polymesh` face table and hit `E222: unknown vertex 'tl,tc1,m1'`.
- **Current Mitigation:** Documented `"v1 v2 v3"` space-separated syntax with a minimal example in `schema polymesh`/`guide`, plus a comma-detection hint in `E222`.
- **Outcome (`v0.2.1`):** Zero recurrences across 7 projects; marked **`mitigated`**.

### `FR-005` — `pattern` (`mode: path`) `end_offset` semantics & `%` support
- **Category:** `misunderstood`
- **Observed in:** `v0.2.0` (`gothic-clock`) — **1/6 projects**; `v0.2.1` — **0/7 projects**
- **What happened:** Evaluator set `start_offset: 24px` and `end_offset: 24px` expecting symmetric margins from both ends of the path, and also requested `%` support for `end_offset`. In reality, `end_offset` is an absolute distance from the start of the path (`0`..`total_length`), and `%` (e.g., `end_offset: 90%` or `"100% - 24px"`) already works.
- **Current Mitigation:** Documented absolute semantics and `%` support in `schema pattern`, plus warning `W411` when `count > 1` and `end_offset <= start_offset`.
- **Outcome (`v0.2.1`):** Zero recurrences across 7 projects (`flag-garland` directly used `end_offset: "100% - 46px"`); marked **`mitigated`**.

### `FR-006` — `ANIMATABLE_REFERENCE` scalar sub-targets vs static `Vec2` schema fields
- **Category:** `misunderstood`
- **Observed in:** `v0.2.0` (`gothic-clock`) — **1/6 projects**; `v0.2.1` — **0/7 projects**
- **What happened:** Seeing `effects[i].offset_x` and `effects[i].offset_y` in `SKILL.md`'s `ANIMATABLE_REFERENCE` table, the evaluator wrote `offset_x: 0px` directly on a `drop_shadow` effect instead of `offset: [0px, 8px]`, triggering `E220`.
- **Current Mitigation:** Clarified in `ANIMATABLE_REFERENCE` / `SKILL.md` that `effects[i].offset_x/y`, `fill.offset_x/y`, and `step_x/y` are timeline track sub-targets for static `Vec2` fields (`offset`, `step`).
- **Outcome (`v0.2.1`):** Zero recurrences across 7 projects; marked **`mitigated`**.

### `FR-007` — `radial` gradient `r: 100%` percentage basis
- **Category:** `misunderstood`
- **Observed in:** `v0.2.0` (`grapes`) — **1/6 projects**; `v0.2.1` — **0/7 projects**
- **What happened:** Using `center: [50%, 50%]` and `r: 100%` on an `ellipse`, the evaluator expected the gradient to fade to `0%` at the ellipse edge, but `r` resolves `%` against the normalized diagonal (full diameter), so `50%` is the center-to-edge radius.
- **Current Mitigation:** Documented `r` `%` reference basis (`100%` = normalized box diagonal; `50%` = center-to-edge radius) in `schema radial` / `schema gradients`.
- **Outcome (`v0.2.1`):** Zero recurrences across 7 projects; marked **`mitigated`**. (Note: flat-ellipse clipping caused by scalar `r` is separately promoted to Stage 21 elliptical `radial` `rx`/`ry`.)

### `FR-008` — `line_height` scaling against font `hhea` metrics
- **Category:** `misunderstood`
- **Observed in:** `v0.2.0` (`hx-flyer`) — **1/6 projects**; `v0.2.1` (`cfd-flyer`) — **1/7 projects**
- **What happened:** With `Saira` (a font whose native `hhea` ratio is `1.574` relative to em-size), CSS-like values such as `line_height: 1.25`–`1.35` produced effective line advances exceeding `2x` the font size and overflowed cards, forcing authors to tune values down to `0.78`–`0.80`.
- **Outcome (`v0.2.1`):** Recurred despite explicit `hhea` documentation in `schema text` and `SKILL.md`. **Promoted to Stage 22** ([specs/22_typography_cmap_and_component_ergonomics.md](../specs/22_typography_cmap_and_component_ergonomics.md)) to support explicit `Length` (`px`/`mm`/`pt`) and `em` units in `line_height`.

### `FR-009` — `pattern` `align_rotation` `0deg` reference axis
- **Category:** `misunderstood`
- **Observed in:** `v0.2.0` (`gothic-clock`) — **1/6 projects**; `v0.2.1` — **0/7 projects**
- **What happened:** Evaluator had to experiment to determine which direction `0deg` points when `align_rotation: true` is enabled in `polar` and `path` modes.
- **Current Mitigation:** Documented in `schema pattern` that `0deg` points along `+X`, `mode: path` aligns to the path tangent (`angle`), and `mode: polar` aligns tangentially (`angle + 90deg`).
- **Outcome (`v0.2.1`):** Zero recurrences across 7 projects; marked **`mitigated`**.

### `FR-010` — Unquoted comma expressions in TOON tables (`E106`)
- **Category:** `misunderstood`
- **Observed in:** `v0.2.0` (`hx-flyer`) — **1/6 projects**; `v0.2.1` — **0/7 projects**
- **What happened:** Writing `0%,alpha($palette.gold, 0.35)` unquoted inside a TOON table produced `E106: expects 2 columns, found 3` followed by `E105` row count mismatch without hinting that commas inside cells must be quoted.
- **Current Mitigation:** Added contextual hint to `E106` when `found > expected` (`wrap expressions containing commas in double quotes`).
- **Outcome (`v0.2.1`):** Zero recurrences across 7 projects; marked **`mitigated`**.

### `FR-011` — Uncounted TOON tables (`faces[]{...}:`) / manual `[N]` row-count maintenance
- **Category:** `deferred`
- **Observed in:** `v0.2.0` (`dragon-head`) — **1/6 projects**; `v0.2.1` (`frog-top`, `water-lily`) — **2/7 projects**
- **What happened:** Editing `polymesh` (`faces[N]`) and gradient (`stops[N]`) tables iteratively required repeatedly updating `[N]` to avoid `E105` mismatches.
- **Outcome (`v0.2.1`):** Hit 3 times across 2 rounds. Strict `[N]` row counts remain mandatory in `libs/toon` per core TOON spec compliance (to catch truncated LLM edits early), and the ergonomics request is **promoted to Stage 23** ([specs/23_cli_discovery_and_toon_formatter.md](../specs/23_cli_discovery_and_toon_formatter.md)) as an opt-in `codlustrator fmt --fix-counts` formatter.

### `FR-012` — Plural aliases in `codlustrator schema` (`fonts`, `palettes`, `styles`)
- **Category:** `deferred`
- **Observed in:** `v0.2.0` (`wave-msg`) — **1/6 projects**; `v0.2.1` — **0/7 projects**
- **What happened:** Evaluator ran `codlustrator schema fonts` (matching the `fonts/` directory name) instead of `codlustrator schema font`.
- **Current Mitigation:** Kept canonical singular topic names with Levenshtein `"did you mean 'font'?"` suggestions in `codlustrator schema <unknown>`.
- **Outcome (`v0.2.1`):** Zero recurrences across 7 projects; marked **`mitigated`**.

### `FR-013` — Generic `inspect --overlaps` visual collision detector
- **Category:** `deferred`
- **Observed in:** `v0.2.0` (`hx-flyer`) — **1/6 projects**; `v0.2.1` (`cfd-flyer`) — **1/7 projects**
- **What happened:** Evaluators suggested `--overlaps` (and in `v0.2.1`, `--check-group-bounds` / text-node-only overlap checks) to catch overflowing labels inside cards or colliding text boxes before rendering.
- **Rationale & Current Mitigation:** Vector artwork intentionally overlaps most shapes, so generic collision checks remain noisy. Mitigations shipped in Stage 17 (`--filter`, `--depth`, `--summary`, `--debug-anchors`, `artboard.clip`) address layout inspection cleanly; keep targeted text/group-bounds checking under `monitoring`.

### `FR-014` — `use` node `(x, y)` origin and `rotate` pivot
- **Category:** `misunderstood`
- **Observed in:** `v0.2.1` (`frog-top`, `water-lily-b`) — **2/7 projects**
- **What happened:** Evaluators placing scaled or rotated `use` instances expected `(x, y)` with `origin: center` to center the component at `(x, y)` (in reality, `(x, y)` places the unscaled top-left corner and `origin` only sets the rotation/scale pivot), or expected rotation to orbit the bounding-box center by default rather than local `(0, 0)`.
- **Current Mitigation:** Document explicitly in `schema use` and `SKILL.md` (mirroring the successful `FR-001` mitigation on `circle`/`ellipse`).

### `FR-015` — `inspect --anchors` scope (custom anchors only vs built-in anchors)
- **Category:** `misunderstood`
- **Observed in:** `v0.2.1` (`apple`, `water-lily`) — **2/7 projects**
- **What happened:** Running `inspect --anchors` printed `anchors[0]{node,anchor,x,y}:` on scenes that only used built-in anchors (`center`, `top-left`, etc.), causing confusion over whether anchors were resolved at all.
- **Current Mitigation:** Clarify in `cli/cli_registry.cpp` that `--anchors` emits resolved **custom named anchors** declared via `anchors:`. Consider `--anchors=all` if hits persist.

### `FR-016` — `component` custom `anchors:` coordinate basis (`local_bounds` top-left vs local `(0, 0)`)
- **Category:** `misunderstood`
- **Observed in:** `v0.2.1` (`water-lily-b`) — **1/7 projects**
- **What happened:** On a component whose children were centered around `(0, 0)` (extending into negative coordinates), declaring `anchors: { heart: [0px, 0px] }` resolved to the top-left corner of `local_bounds` instead of `(0, 0)`. Using `[50%, 50%]` produced the intended center.
- **Current Mitigation:** Document explicitly in `schema component` and `SKILL.md` that custom `anchors:` coordinates are relative to `local_bounds` top-left (`[50%, 50%]` for center).

### `FR-017` — Mixing dimensionless literal `0` with `Length` (`E302`)
- **Category:** `misunderstood`
- **Observed in:** `v0.2.1` (`water-lily-b`) — **1/7 projects**
- **What happened:** Writing `"0 - $rx"` or `"${0 - $L * 0.22}"` failed with `E302: incompatible types for '+'/'-' operator` because `0` is `Number` while `$rx` is `Length` (`"0px - $rx"` and `"-$rx"` both succeed).
- **Current Mitigation:** Resolved in **Stage 21** ([specs/21_expressions_patterns_and_radial_gradients.md](../specs/21_expressions_patterns_and_radial_gradients.md)): exact numeric literal `0` now acts as an additive identity with `Length` and `Angle` (`0 - $rx` == `0px - $rx`, `0 - $ang` == `0deg - $ang`), while non-literal `Number` variables continue to emit `E302` with a `0px`/`0deg` hint. Marked **`mitigated`**.

### `FR-018` — `$` prefix required inside compound `${...}` expressions
- **Category:** `misunderstood`
- **Observed in:** `v0.2.1` (`water-lily-b`) — **1/7 projects**
- **What happened:** Single-variable shorthand `"${width}"` works without `$`, leading the evaluator to write `"${width * 2}"`, which fails with `E300: unexpected identifier 'width'` (requires `"${$width * 2}"`).
- **Current Mitigation:** State this rule explicitly in `schema expr` and `SKILL.md`.

### `FR-019` — Block list indentation under keys (e.g. `effects:`)
- **Category:** `misunderstood`
- **Observed in:** `v0.2.1` (`water-lily`) — **1/7 projects**
- **What happened:** Writing `- type: outer_glow` at the same indent level as `effects:` (YAML-style zero-indent sequence) failed with `E102: unexpected list item '-' inside object block`. TOON requires block list items to be indented strictly deeper than their parent key.
- **Current Mitigation:** Show indented block-list syntax clearly in `SKILL.md` and improve the `E102` hint when encountering `-` inside an object block.

### `FR-020` — `#` line comments rejected in favor of `//`
- **Category:** `misunderstood`
- **Observed in:** `v0.2.1` (`water-lily`) — **1/7 projects**
- **What happened:** Evaluator wrote shell/Markdown-style `# -----` section dividers and received `E102: expected 'key: value' entry` without mentioning that only `//` starts a comment.
- **Current Mitigation:** Keep `//` as the sole comment syntax (avoiding ambiguity with `#RRGGBB` hex colors) and add hint `(use '//' for comments, not '#')` in `E102` when a logical line begins with `#`.

### `FR-021` — `pattern.overrides` `x`/`y` composition order & rotated curve AABBs
- **Category:** `misunderstood`
- **Observed in:** `v0.2.1` (`water-lily-a`) — **1/7 projects**
- **What happened:** `overrides.<i>.x` replaces the prototype's `x` before adding `$step_x`, surprising an evaluator expecting a relative delta. Separately, rotated curved shapes appeared larger in `inspect` bounds due to transformed cubic Bézier control-point hulls (which the evaluator misattributed to `drop_shadow` expansion).
- **Current Mitigation:** Document `overrides` replacement-before-step semantics and bounding-box conventions in `schema pattern`.

### `FR-022` — `pattern mode: polar` default origin `(0, 0)`
- **Category:** `misunderstood`
- **Observed in:** `v0.2.1` (`water-lily-b`) — **1/7 projects**
- **What happened:** Omitting `x`/`y` on a `pattern mode: polar` placed the ring centered around the artboard's top-left `(0, 0)` instead of `[50%, 50%]`, pushing most instances off-canvas.
- **Current Mitigation:** Include a canonical centered `polar` example (`x: 50%, y: 50%`) in `schema pattern`.

### `FR-023` — Undiscovered no-arg `codlustrator schema` overview
- **Category:** `undiscovered`
- **Observed in:** `v0.2.1` (`flag-garland`) — **1/7 projects**
- **What happened:** Because `codlustrator guide` was ~20 KB and truncated in tool output, the evaluator requested a no-argument `codlustrator schema` topic listing — a capability that already exists.
- **Current Mitigation:** Highlight `codlustrator schema` (no args) more prominently in `AGENTS.template.md` and `--help`.

### `FR-024` — Syntactic sugar `r:` on `ellipse` (`rx = ry = r`)
- **Category:** `deferred`
- **Observed in:** `v0.2.1` (`water-lily`) — **1/7 projects**
- **What happened:** Evaluator wrote `r:` on an `ellipse` node and suggested allowing `r` as shorthand for `rx = ry = r`.
- **Rationale & Current Mitigation:** Pre-1.0 clean-evolution policy avoids redundant aliases (`type: circle` already provides `r`). Add a contextual `E220` hint on `ellipse` for `r` pointing to `rx`/`ry` or `type: circle`.

### `FR-025` — Live `--watch` / preview mode
- **Category:** `deferred`
- **Observed in:** `v0.2.1` (`water-lily`, `water-lily-b`) — **2/7 projects**
- **What happened:** Evaluators suggested a `codlustrator watch` mode that re-renders automatically when `.toon` files change.
- **Rationale & Current Mitigation:** Out of scope for the stateless batch compiler architecture; continue monitoring demand in future rounds.

### `FR-026` — Deep-merging node `effects:` onto inherited `style.effects:`
- **Category:** `deferred`
- **Observed in:** `v0.2.1` (`water-lily-b`) — **1/7 projects**
- **What happened:** Adding an `effects:` list directly on a node that references a `style:` replaces the style's `effects:` list rather than appending to it.
- **Rationale & Current Mitigation:** Replacement matches `fill`/`stroke` override semantics and preserves the ability to suppress or clear inherited effects cleanly. Document explicitly in `schema style` and monitor demand.
