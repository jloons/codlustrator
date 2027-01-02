# Changelog

All notable changes to **codlustrator** are documented in this file.

The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html) (pre-1.0: `0.MINOR.PATCH`).

---

## [0.3.1] — 2027-01-02

Patch release addressing bugs, diagnostic gaps, and documentation frictions discovered during standalone `v0.3.0` AI agent evaluations, alongside the Milestone 6 (`v0.4.0`) specification roadmap.

### Added

- **Empirical `v0.3.0` Friction Log & Milestone 6 Roadmap (`specs/` Stages 24–27):**
  - Recorded the 5-project `v0.3.0` standalone evaluation round (`anime-girl-eye`, `concentric-hexagons`, `elec-flyer`, `flag-waving`, `heartbeat`; `FR-027`–`FR-040`, promoting `FR-009` and `FR-013`) in [feedback/friction-log.md](feedback/friction-log.md).
  - Drafted generalized Milestone 6 specifications (`24`–`27`) in [specs/README.md](specs/README.md): parametric N-gon/star `polygon`, universal `#shape_id` refs, `segments[].offset`, per-corner radii, generalized 2D pattern lattices + `skip_if` + `align_rotation: none|tangent|radial`, `deform.mode: curve|vertices|rigid` + `wave.along`/`foreshorten` + `explode`, and separated debug overlays / scoped `--check-overlaps` / smart `bake`.
- **Actionable Diagnostics & Schema Clarifications:**
  - Added `${...}` expression-wrapper hint (`E300`), non-zero `Length`/`Angle` vs `Number` unit hints (`E302`), `font_collection` member suggestions (`E310`), unique qualified `#group.child` suggestions (`E405`), `@art/...` hints on `.toon` file paths (`E400`, clearing the misleading `project.toon:2:1` span), and per-family `W310` deduplication.
  - Accepted `px`-suffixed `[min px, max px]` values in `brush.recommended_width` and clarified `brush` `variants:` mutual exclusion, asymmetric `left`/`right` width convention, `linear` gradient angle vs CSS, static font requirement, dynamic `anchors:` expressions, and `em` `line_height` in `schema` and `SKILL.md`.

### Fixed

- **Smooth `lattice` Boundary Identity:** Replaced edge clamping with natural linear phantom-point reflection in `core/eval/deformer.cpp` so uniform rest grids (`2×2`, `3×3`, `N×M`) evaluate strictly as the identity transform without edge compression.
- **Deformed `use`/`group` Bounds & Custom Anchors:** Propagated deformed `local_bounds` (including components with explicit `bounds:`) and transformed custom `anchors:` through `deform:` stacks so downstream `pin:`/`attach:` links track deformed components accurately.
- **Vector Brush Expander (`dry_brush`, Closed Seams & Corners):** Subdivided detached secondary subpaths in `art_brush` `repeat` mode (eliminating stray straight chords on S-curves and zigzags), closed `art_brush` `repeat` loops seamlessly without end caps (forcing even `k_tiles >= 2`), remapped tapered `width_profile` brushes periodically across closed contours (fixing pinches on circles and `align: inside`/`outside` rounded rects), wrapped `SpinePolyline::sample_at` cleanly across closed perimeters, and smoothed corner normals.
- **Stroke & Path Ref Semantics:** Emitted `W414` (`E414` under `--strict`) when `stroke.dash` is combined with `stroke.brush`, and preserved closing `Z` automatically on single un-ranged closed `path.segments[].ref` references unless `closed: false` is explicitly set (without redundant closing `L` commands).
- **Consistent `bake` Pattern Child IDs:** Prefixed purely numeric pattern child IDs consistently with `parent_hint + "_"` in both `--flat` and modular `codlustrator bake`.
- **Brush `custom_tags` Discovery:** Included project and dependency `custom_tags` in `codlustrator brushes --tag` filtering, row tags, and header `tags:` in TOON and JSON outputs.
- **Blend + Effects Scene Isolation:** Wrapped effect `tvg::Scene` paints in an outer blend `tvg::Scene` when a node combines `effects:` with non-normal `blend:`, with pixel regression coverage.

---

## [0.3.0] — 2027-01-02

Major pre-1.0 release spanning Milestones 3–5 (Stages 15–23), the unified declarative TOON↔IR schema bridge (`core/schema/`), direct deformers on `pattern` nodes, and modular deduplicated `codlustrator bake`.

### Added

- **Parametric Paths, Live `#path_id` Curves & Composable Vector Deformers (Stage 18 + Direct `pattern` Deform):**
  - Added `path.points:` (centripetal Catmull-Rom smooth splines and polylines with animatable relative handle overrides `in_x`/`in_y`/`out_x`/`out_y`) and `path.segments:` (watertight shared curved contours with `ref`, `reverse`, `range`, and `closed`).
  - Added demand-driven live `#<node_path>` curve references in `pattern.path`, `text.path`, `path.segments[].ref`, and `deform[].guide` with `E404` cycle detection, plus read-only `$time` and `$progress` expression variables.
  - Added composable `deform:` stacks (`sway`, `wave`, `bend`, `bulge`, `taper`, `twist`, `skew`, seeded `roughen`, 2D FFD `lattice`, Similarity MLS `pins`, and curve-guided `spine`) on vector primitives, `polymesh`, `group`, `use`, and directly on `pattern` (supporting nested patterns and nested deformers evaluated bottom-up).
- **Non-Destructive Modular `codlustrator bake`:**
  - Added `codlustrator bake [entry] -o <out.toon>` (plus `--node <qualified_id>`, `--bake-strokes`, `--time`, `--flat`, and `--keep-refs`) writing atomic standalone `.toon` output without mutating sources or flooding `stdout`.
  - Preserves modular component boundaries (`use:` and multi-instance `pattern:` items) by default as content-deduplicated `kind: component` files under `<out_stem>/` linked via relative `./` imports, with exact `EvaluatedNode::provenance` tracking for opt-in `--keep-refs` and per-file unique ID allocation (`E216`-safe).
- **Advanced Strokes & Vector Brushes (Stage 19):**
  - Added `stroke.miter_limit`, `stroke.order` (`over|under`), `stroke.align` (`center|inside|outside|left|right`), animatable `stroke.trim_start`/`trim_end`, and first-party vector brush expansion (`width_profile`, `calligraphic`, `art_brush`) with `@std/brushes/*`, local `brushes/`, dependency brushes, `brush_seed`/`brush_variant`/`brush_index`, and `codlustrator brushes` discovery CLI.
- **Character Shading, Procedural Textures & Live Reference Clipping (Stage 20):**
  - Added live `clip: #<node_path>` silhouette clipping, `fill_rule: nonzero | evenodd`, procedural `halftone` and `hatch` fills, and deterministic alpha-masked `grain` effect.
- **Expressions, Organic Pattern Jitter & Elliptical Radial Gradients (Stages 15, 16 & 21):**
  - Added quoted static/interpolated string `vars:`, custom named anchors in `origin:`, additive `$base` timeline keyframes, modulo `%`, comparison operators, `if()`/`choose()`, and literal-`0` additive identity with `Length`/`Angle`.
  - Added advanced `pattern` ergonomics (`offsets`, `spacing_ease`, `step` on `mode: path`, hybrid `items` + `path`/`polar`, `align_origin`/`anchor`, `$kept_i`, `overrides`, and deterministic `jitter_x`/`jitter_y`/`jitter_rotate`/`jitter_scale`/`seed`).
  - Added elliptical `radial` gradients (`rx`, `ry`, `angle`).
- **Typography, SFNT Checks & Component Ergonomics (Stages 16 & 22):**
  - Added curved `text_baseline`/`baseline_offset`, `W412`/`E412` wrapped text overflow detection, `line_height` in explicit `Length`/`em` units, `text_box: cap | ascent | tight`, SFNT `OS/2` `sCapHeight` & `cmap` Format 4/12 missing-glyph diagnostics (`W311`/`E311`), `bounds: auto` on `kind: component`, and `W415`/`W416` unused-param / shadowed-anchor checks.
- **CLI Inspection, Formatting & Debug Overlays (Stages 17 & 23):**
  - Added `codlustrator info` (compact project/entry/params summary) and `codlustrator fmt [--check] [--fix-counts]` (comment-preserving canonical formatter).
  - Added `inspect --depth`, `--filter`, `--summary`, and `path_sample`/`line_advance_px`/`path_length`/`path_overflow` details; full-timeline exit-of-bounds sampling in `--check-bounds`; `artboard.clip`; `polymesh` `W413` checks; and `render --debug-grid`, `--debug-mesh`, `--debug-anchors` overlays.

### Changed

- **Unified Declarative TOON↔IR Schema Bridge (`libs/toon/codec.{h,cpp}` & `core/schema/`):** Consolidated all `.toon` enums, `ObjectCodec` field bindings, and `SchemaRegistry` metadata into a single source of truth with `-Wswitch` enum coverage checks, compact `SUBSCHEMA_REFERENCE` generation, and deep `load_project()` validation of all `.toon` doc fences in `tests/test_schema_sync.cpp`.
- `codlustrator init` now also scaffolds `brushes/`.
- Graduated and retired Milestone 3–5 specs (`15`–`23`) into permanent module documentation.

### Fixed

- Fixed ThorVG text point-size scaling (`72/96`), warped mesh edge clamping, GIF centisecond delay diffusion, `px` stripping in path strings, CLI `--param` validation (`E406`), `null` cells in tabular collections, duplicate timeline track rejection, and `E301` error cascades.

---

## [0.2.1] — 2027-01-01

Patch release fixing rendering, evaluation, and validation bugs uncovered during standalone `v0.2.0` agent evaluations, alongside richer live schema documentation and cleaner diagnostics.

### Added

- **Empirical Friction Tracking & Milestone 3 Roadmap:**
  - Added [feedback/friction-log.md](feedback/friction-log.md) to track recurring agent/user misunderstandings, undiscovered features, and deferred suggestions across release rounds.
  - Added Milestone 3 specifications (`15`–`17`) in [specs/README.md](specs/README.md) and ignored local scratch workspace `tmp/`.
- **Richer `codlustrator schema` & Actionable Hints:**
  - Added a semantic `Notes` column to `SchemaRegistry` tables (`circle`/`ellipse` top-left origin, `letter_spacing` advance multiplier `1.0`, `line_height` native `hhea` multiplier, `radial.r` normalized diagonal `%`, `pattern.end_offset` absolute/`%` semantics & `align_rotation` axis, `polymesh` inherited `style:` seam-fix & space-separated `vertices` with a minimal example).
  - Added `"did you mean '<topic>'?"` suggestions to `codlustrator schema <unknown>` (including singular/plural hints like `fonts` -> `font`).
  - Added contextual hints for unquoted comma expressions in TOON tables (`E106`) and comma-separated vertex lists in `polymesh` faces (`E222`).

### Fixed

- **Translucent Blend Modes (`blend` + `opacity < 1.0` / `alpha()`):** Isolated non-`Scene` blended paints inside a `tvg::Scene` in `core/render/renderer.cpp` so ThorVG's CPU compositor interpolates alpha and opacity accurately (fixing dark/black artifacts with `multiply`, `screen`, and `overlay`, including inside groups with `effects`) without modifying vendored `thirdparty/thorvg/`.
- **Unified `StringProp` `$var` Resolution & Strict SVG Path Validation:** `path.d`, `pattern.path`, `text.path`, `text.content`, and `image.src` now consistently resolve both direct `$var` references and `"${expr}"` interpolation (leaving non-identifier text like `"$50"` literal), and empty or malformed SVG path strings now fail `check` with `E222` instead of silently rendering nothing.
- **Two-Pass `vars:` Evaluation:** Parameter-derived `vars:` now evaluate before `artboard:` and component `bounds:` (so `bounds: { width: $d }` works), while `%`- and `$artboard.*`-dependent `vars:` defer and evaluate cleanly afterward.
- **Strict `timeline.tracks` Target Parity (`E218`):** Aligned `EvaluatedScene::find_by_id()` with runtime `find_track()` so unqualified nested dotted paths (e.g., `leaves.1.rotate` inside a `group`) properly fail `check` with `E218` and a `"did you mean '<full_qualified_id>'?"` suggestion.
- **Strict `pattern` Mode Validation (`E222` / `W411`):** Mode-incompatible fields on `pattern` (e.g., `step:` on `mode: path` or `path:` on `mode: items`) are now rejected with `E222`, and `mode: path` with `count > 1` and `end_offset <= start_offset` emits `W411`.
- **Clipped Visible Bounds:** Intersected `world_bounds` with structured `clip:` geometry so `inspect` and `--check-bounds` report accurate clipped visible bounds without disturbing internal `local_bounds` or anchors.
- **Diagnostic Deduplication:** `Diagnostics::format_all()` now collapses identical repeated diagnostics across `use`/`pattern` expansions with a `(repeated Nx)` counter.

---

## [0.2.0] — 2026-12-31

Milestone 2 release delivering strict schema enforcement, rich painting and compositing, advanced typography and curved text, global cross-subtree anchors, procedural patterns, indexed polygon meshes, storyboard exports, and an automated anti-drift CLI/schema documentation pipeline.

### Added

- **Strict Schema Validation & `SchemaRegistry` (`E220` / `E218`):**
  - Canonical `core/ir/schema_registry.{h,cpp}` validating every `.toon` object key with actionable *"did you mean?"* suggestions (`E220`) and strict timeline track target/property validation (`E218`).
  - Inline object syntax `{ key: value, ... }` in `libs/toon/` (supporting nested arrays, nested objects, and function calls with commas).
  - Trigonometric and math functions in `libs/expr/`: `sin`, `cos`, `tan`, `sqrt`, `pow`, `atan2`, and constant `pi`.
  - Tabular flat `stroke.*` columns (`stroke.color`, `stroke.width`, `stroke.cap`, `stroke.join`, `stroke.dash_offset`) in `style_collection` and `polymesh` faces.
- **Multi-Stop & 2D Node Gradients:**
  - Native ThorVG `linear`, `radial` (including `focal` and `fr`), and `conic` multi-stop gradients on `fill`, `artboard.background`, `styles/`, and `stroke.color` (with `spread: pad|reflect|repeat`).
  - CPU-rasterized 2D node gradients (`freeform` arbitrary weighted color nodes and `mesh` `rows × cols` Catmull-Rom smooth / bilinear deformable grids) clipped cleanly to shapes and masked to text.
  - Keyframe animation for gradient angles, endpoints, centers, radii, stop colors/offsets, and freeform/mesh point positions/colors/weights.
- **Images, Vector Shape Frames, Clipping, Masking, Blend Modes & Visual Effects:**
  - `@assets/<path>` and `@<dep>/assets/<path>` media resolution for PNG, JPEG, and SVG with strict project-root containment (`E315`/`E321`).
  - Standalone `type: image` with automatic aspect-ratio preservation when only `width` or `height` is given, plus `fit`, `align` (anchor keywords or `[x, y]`), and `filter` (`bilinear|nearest`).
  - Image-filled vector frames (`fill: { type: image, ... }`) with `offset`, `scale`, `rotate`, and animatable pan/zoom/rotate on any shape or `text`.
  - Dashed strokes (`stroke.dash`, animatable `stroke.dash_offset`).
  - Group rounded-rectangle clipping (`group` with `rx`/`ry` + `clip: true`), structured animatable vector `clip: { type: ... }`, 10-method `mask:` (`alpha`, `inv-alpha`, `luma`, `inv-luma`, `add`, `subtract`, `intersect`, `difference`, `lighten`, `darken`), 17 `blend:` modes, and 5 ordered, animatable `effects:` (`drop_shadow`, `inner_shadow`, `outer_glow` incl. `color: self`, `inner_glow`, `blur`).
- **Typography, Curved Text-on-Path & Layout Ergonomics:**
  - Multi-line wrapped typography (`text_align`, `max_width`, `max_height`, `wrap: none|word|character|smart|ellipsis`, `line_height`, `letter_spacing`, `italic`) inline and via `styles/`.
  - SVG elliptical arc commands (`A`/`a`) in `path.d` and curved `text.path` (`start_offset`, `side: left|right`, `path_overflow: clip|wrap|extend`) with animatable `start_offset`.
  - Local transform pivot `origin:` (anchor keywords, `[x, y]`, or `$point_var`), uniform animatable `scale:`, sequential graphic-local `vars:` (scalars and `[x, y]` points usable via `$pt`, `$pt.x`, `$pt.y`), and `stroke.color: fill` solid-fill inheritance (`E316`).
  - Two-phase global cross-subtree anchor solver supporting `artboard.<anchor>` at any nesting depth, lexical upward lookup, and qualified `<group>.<child>.<anchor>` paths with full cycle detection (`E404`).
- **Procedural Patterns & Compound Geometry:**
  - CAD-style `type: pattern` with 5 modes (`linear`, `polar`, `grid`, `path`, `items`), per-instance variables (`$i`, `$count`, `$t`, `$step_x`, `$step_y`, `$angle`, `$row`, `$col`, `$item.*`), `skip`, `overrides`, `4096` safety cap (`E407`), real inspectable children (`<id>.0`, ...), and both pattern-level and per-instance timeline animation.
  - Indexed `type: polymesh` with shared `vertices[M]{id,x,y}:` and watertight N-gon `faces[N]{vertices,...}:` (`E222`), style inheritance, and watertight vertex animation (`<id>.vertices.<vid>.x/y`).
- **CLI Tooling, Storyboards & Anti-Drift Infrastructure:**
  - `codlustrator schema [topic]` outputting live parent and child schema tables directly from `SchemaRegistry` and `CliRegistry`.
  - `codlustrator check --all` and `--check-bounds` (`W410`, promoted to `E410` under `--strict`).
  - `codlustrator inspect` dot-qualified hierarchical IDs, `--details` (local transform & paint summaries), and `--check-bounds`.
  - `codlustrator render --storyboard <cols>x<rows>` contact-sheet PNG exporter with built-in 5×7 bitmap timestamp badges.
  - `scripts/sync_docs.py` and mandatory anti-drift `tests/test_schema_sync.cpp` verifying byte-for-byte generated Markdown tables (`CLI_REFERENCE`, `SCHEMA_REFERENCE`, `ANIMATABLE_REFERENCE`), bidirectional `CliRegistry` ↔ `cli/app.cpp` parity, sub-schema coverage, and schema-checked `.toon` doc fences on every `scons test` and CI run.

### Changed

- `cli/app.cpp` now gates all command options through `CliRegistry::is_flag_allowed()` so unregistered flags cannot exist.
- `codlustrator init` now scaffolds `assets/` alongside `fonts/` and `styles/` and embeds updated `AGENTS.md` and `SKILL.md`.
- `timeline:` is documented and supported on both `kind: scene` and `kind: template`.
- Graduated and retired Milestone 2 specs (`09`–`14`) into permanent module documentation.

### Fixed

- Fixed style inheritance across all primitives, dynamic `visible:` evaluation, caller-scoped `with:` expression evaluation, unknown `with:` param rejection (`E406`), unknown `style:` rejection (`E311`), and `ellipse` `rx`/`ry` timeline animation.
- Fixed `render --all` conflict detection when combined with `--fps` or `--frames-dir` (now exits `2` as documented).
- Removed dead duplicate `cmd_deps` function in `cli/app.cpp` and fixed `kCheckFlags` `--time` metadata in `cli/cli_registry.cpp`.

### Breaking Changes (Pre-1.0 Clean Evolution)

- **Strict unknown-key validation (`E220`):** Unknown property keys on any `.toon` object are now errors instead of being silently ignored.
- **Removed legacy `clip_path`:** Replaced cleanly by structured `clip: { type: path, d: "..." }`; using `clip_path:` now emits `E220` with a migration hint.

---

## [0.1.1] — 2026-12-31

### Added

- Native portable Linux release binaries (`scons mode=release portable=yes`) for `x86_64` and `arm64` with `scripts/install.sh` (native default + `--container` fallback) and `scripts/uninstall.sh`.
- Centralized root `VERSION` file injected into C++ at build time and enforced against Git release tags in `.github/workflows/release.yml`.
- Native Linux installation guide ([docs/install.md](docs/install.md)).

### Fixed

- Removed hardcoded version strings from installer/uninstaller scripts and made `uninstall.sh` purge all container image tags cleanly.
- Tightened ThorVG header isolation check in CI and installed `libclang-rt-dev` for ASan builds.

---

## [0.1.0] — 2026-12-31

Initial Milestone 1 release of **codlustrator**:

- Multi-file `.toon` vector project architecture (`project.toon`, `palettes/`, `styles/`, `fonts/`, `art/`) with custom C++20 TOON parser (`libs/toon/`), pure typed expression engine (`libs/expr/`), SFNT font scanner (`libs/fonts/`), and local + remote Git dependency resolver with `codlustrator.lock` (`libs/pkg/`).
- Declarative scene evaluator with typed `params:`, `use:`/`with:`/`slots:`, named `pin`/`attach` anchors, and keyframe animation (`timeline:`).
- Isolated ThorVG 1.2.0 CPU renderer supporting atomic PNG, streaming animated GIF, and PNG frame-sequence exports, plus TOON/JSON scene `inspect`.
- CLI (`init`, `check`, `render`, `inspect`, `deps`, `guide`), embedded cross-agent skill (`skills/codlustrator/SKILL.md`), and multi-arch Podman/Docker OCI image (`Containerfile`).
