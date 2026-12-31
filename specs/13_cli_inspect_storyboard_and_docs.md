# Stage 13 — CLI Tooling, Live `schema` Introspection, Anti-Drift Verification & Docs Sync

## Purpose

Supercharge the AI-agent and developer feedback loop (`check` → `inspect` → `render` → `schema`) with full-project validation, unambiguous hierarchical `inspect` output, bounds-overflow detection, single-image animation storyboard sheets, and **deterministic, compiler-and-CI-enforced synchronization** across the `.toon` schema, CLI `--help`, `codlustrator schema`, `SKILL.md`, and `docs/`.

---

## 1. Full-Project Validation (`codlustrator check --all`)

- Currently `codlustrator check` validates only `entries.default` (or one named `[entry]`).
- Add `--all` to `codlustrator check`:
  - Validates every entry declared in `project.toon`'s `entries:`,
  - Validates every `.toon` file discovered under `palettes/`, `styles/`, `fonts/`, and `art/` (catching syntax, schema, or broken-import errors in unused or secondary components/templates/scenes), and
  - Reports all accumulated diagnostics in a single pass with exit code `1` on any error.

---

## 2. Upgraded `codlustrator inspect`

### Hierarchical / Qualified Node IDs
- Qualify child node IDs with their enclosing `group` / `use` instance path (e.g., `card_when.box`, `card_where.box`, `cat.head.left_eye`) instead of emitting ambiguous flat IDs (`box` repeated three times).
- Apply the same qualified `node` identifiers in the `anchors` table (`card_when.box,heading_pin`).
- Include a `parent` field/column (or dot-qualified `id`) cleanly in both `--format toon` and `--format json`.

### Optional Detailed Inspection (`--details`)
- Add `--details` flag to `codlustrator inspect` extending output with:
  - Resolved local transforms (`rotate`, `scale_x`, `scale_y`),
  - Evaluated `fill` summary (e.g., `#ff4d8d`, `linear(3 stops)`, `freeform(4 pts)`, `image(assets/photo.jpg)`), and
  - Evaluated `stroke` summary (e.g., `2px #38e8ff` or `none`).
- Keep default `inspect` output compact for token efficiency; opt in with `--details` when debugging styles, animations, or gradients.

### Optional Bounds Overflow Check (`--check-bounds`)
- Add `--check-bounds` to `codlustrator inspect` (and optionally `check`):
  - Emits warnings (`W410`) for visible leaf nodes whose `world_bounds` extend outside `[0, 0, artboard_w, artboard_h]` (excluding nodes intentionally clipped inside a `clip: true` ancestor or background layers if cleanly within bounds).
  - Under `--strict`, promotes `W410` to an error.

---

## 3. Animation Storyboard Sheet (`codlustrator render --storyboard WxH`)

Add `--storyboard <cols>x<rows>` (e.g., `--storyboard 4x2`) to `codlustrator render`:
- Samples `N = cols * rows` evenly spaced timestamps across `[0, timeline.duration]` (e.g., `t_i = duration * i / (N - 1)` for `N > 1`).
- Renders each frame at the requested `--scale` (or auto-scaled thumbnail cell size so a 4×2 sheet stays crisp and lightweight), composites all cells onto a clean dark/neutral contact-sheet grid with 1px cell borders and timestamp badges (`0.00s`, `0.36s`, ..., `2.50s`), and saves a single PNG to `-o <path>` (or `<renders>/<entry>_storyboard.png`).
- Enables multimodal AI agents and developers to inspect an entire animation's pacing, motion arcs, and transitions in **one image and one CLI call**.

---

## 4. Deterministic Single-Source-of-Truth (`CliRegistry`, `codlustrator schema` & Anti-Drift CI Tests)

Make documentation, CLI help, and agent-skill drift **structurally impossible** rather than relying on manual memory:

1. **Canonical CLI Registry (`cli/cli_registry.h/.cpp`):**
   - Declare every subcommand (`init`, `check`, `inspect`, `render`, `deps`, `guide`, `schema`), its flags, value types, and descriptions in one canonical C++ registry.
   - Generate `codlustrator --help` and `codlustrator <cmd> --help` directly from `CliRegistry`, and validate parsed flags against the same registry.
2. **Live Binary Introspection (`codlustrator schema [topic]`):**
   - Print the exact, live schema compiled into the binary directly from `core/ir/schema_registry` and `cli/cli_registry`:
     - `codlustrator schema` — overview of all `kind`s, node types, effects, gradients, expression functions, and CLI commands.
     - `codlustrator schema <topic>` (e.g., `text`, `rect`, `effects`, `gradients`, `pattern`, `polymesh`, `style`, `cli`) — exact field table (name, type, required/optional, default, animatable).
   - Guarantees AI agents in binary-only environments can always query the 100% authoritative schema of the installed binary.
3. **Delimited Auto-Generated Reference Blocks in `SKILL.md` & `docs/language.md`:**
   - Maintain clear narrative prose and examples in `skills/codlustrator/SKILL.md` and `docs/language.md`, while generating the exhaustive reference tables (Basic Primitives, Structural Nodes, Compound/Generative Nodes, Entity `kind`s, `effects:`, gradients, expression functions, and CLI flags) inside delimited `<!-- BEGIN GENERATED: ... --> ... <!-- END GENERATED -->` markers deterministically from the binary's `schema` output (via a small repo sync script).
4. **Mandatory Anti-Drift & Executable-Doc Tests (`tests/test_schema_sync.cpp`):**
   Run automatically on every `scons test` and CI build:
   - **Schema-to-Docs Coverage Gate:** verifies every `kind`, node `type`, field, gradient type, effect type (`drop_shadow`, `inner_shadow`, `outer_glow`, `inner_glow`, `blur`), expression function, and CLI flag registered in `SchemaRegistry` / `CliRegistry` is present in `skills/codlustrator/SKILL.md` (and therefore `codlustrator guide`) and `--help`.
   - **Executable `.toon` Doc-Block Gate:** automatically extracts every ```` ```toon ```` fenced block from `skills/codlustrator/SKILL.md` and `docs/language.md` and parses it with `toon::parse` (rejecting syntax mismatches like undocumented inline syntax immediately!).
   - **Animatable-Property Parity Gate:** iterates every `(node_type, property)` marked animatable in `SchemaRegistry` and verifies that evaluating a `timeline` track on that property actually modifies the evaluated scene/output.

> **Release Note:** Do **not** bump `VERSION`, create a `CHANGELOG.md`, or tag a release as part of Stage 13; release packaging will be performed explicitly once all stages are reviewed and approved for the next release cycle.

---

## Acceptance Criteria

- [ ] `codlustrator check --all` validates all entries and all project `.toon` files and catches broken unreferenced files.
- [ ] `codlustrator inspect` emits qualified hierarchical IDs (including in `--anchors`), supports `--details` and `--check-bounds` in both TOON and JSON formats.
- [ ] `codlustrator render --storyboard 4x2 -o sheet.png` generates a valid contact-sheet PNG across the timeline duration.
- [ ] `CliRegistry` drives `--help` and flag validation; `codlustrator schema [topic]` outputs live schema tables from `SchemaRegistry` and `CliRegistry`.
- [ ] `tests/test_schema_sync.cpp` enforces 100% schema/CLI-to-docs coverage, parses all `.toon` blocks in `SKILL.md` and `docs/language.md`, and verifies animatable-property parity under `scons test`.
- [ ] `skills/codlustrator/SKILL.md`, `codlustrator guide`, `cli/docs/cli.md`, `docs/language.md`, and module `docs/` are completely synchronized with Stages 09–14.
- [ ] `scons test` passes all CLI/inspector/renderer/sync tests under ASan + UBSan with zero warnings.
