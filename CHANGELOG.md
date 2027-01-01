# Changelog

All notable changes to **codlustrator** are documented in this file.

The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html) (pre-1.0: `0.MINOR.PATCH`).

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
