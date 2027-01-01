# Specification Roadmap (`specs/`)

This directory is a **temporary, numbered specification roadmap** for upcoming work in **codlustrator**.

## Completed Stages — Milestone 1 (`00`–`08`, Graduated & Retired)

All Milestone 1 stages `00`–`08` (Build & Third-Party, Language Schema & Flyer MVP, Custom C++20 TOON Parser & IR, Expression/Font/Import/Anchor Evaluator, Isolated ThorVG Renderer & Inspector, CLI MVP, Remote Git Packages & Lockfiles, and Animation Foundation) have been implemented, verified under ASan + UBSan + LSan and Release (`-O3`), graduated into permanent documentation, and retired from `specs/`:
- [docs/architecture.md](../docs/architecture.md) (Stage 00)
- [docs/build.md](../docs/build.md) & [thirdparty/README.md](../thirdparty/README.md) (Stage 01)
- [docs/language.md](../docs/language.md) (Stage 02)
- [libs/docs/toon.md](../libs/docs/toon.md) & [core/docs/ir.md](../core/docs/ir.md) (Stage 03)
- [libs/docs/expr.md](../libs/docs/expr.md), [libs/docs/fonts.md](../libs/docs/fonts.md) & [core/docs/evaluator.md](../core/docs/evaluator.md) (Stage 04)
- [core/docs/renderer.md](../core/docs/renderer.md) (Stage 05)
- [cli/docs/cli.md](../cli/docs/cli.md) (Stage 06)
- [libs/docs/pkg.md](../libs/docs/pkg.md) (Stage 07)
- [core/docs/animation.md](../core/docs/animation.md) (Stage 08)

## Completed Stages — Milestone 2 (`09`–`14`, Graduated & Retired in `v0.2.0`)

All Milestone 2 stages `09`–`14` have been implemented, verified under ASan + UBSan and Release (`-O3`), synchronized with `SchemaRegistry` / `CliRegistry` / `skills/codlustrator/SKILL.md`, graduated into permanent documentation, and retired from `specs/`:
- **Stage 09 (Strict Schema & Core Fixes):** [libs/docs/toon.md](../libs/docs/toon.md), [libs/docs/expr.md](../libs/docs/expr.md), [core/docs/ir.md](../core/docs/ir.md), [core/docs/evaluator.md](../core/docs/evaluator.md), [docs/language.md](../docs/language.md)
- **Stage 10 (Gradients & 2D Mesh/Freeform Fills):** [core/docs/ir.md](../core/docs/ir.md), [core/docs/evaluator.md](../core/docs/evaluator.md), [core/docs/renderer.md](../core/docs/renderer.md), [docs/language.md](../docs/language.md)
- **Stage 11 (Images, Clipping, Masking, Blend Modes & Effects):** [core/docs/ir.md](../core/docs/ir.md), [core/docs/evaluator.md](../core/docs/evaluator.md), [core/docs/renderer.md](../core/docs/renderer.md), [docs/language.md](../docs/language.md)
- **Stage 12 (Typography, Curved Text-on-Path, `origin`/`scale`, Global Anchors, `vars:` & `stroke.color: fill`):** [core/docs/evaluator.md](../core/docs/evaluator.md), [core/docs/renderer.md](../core/docs/renderer.md), [docs/language.md](../docs/language.md)
- **Stage 13 (`check --all`, Rich `inspect`, `--storyboard`, `CliRegistry`, `codlustrator schema` & Anti-Drift CI):** [cli/docs/cli.md](../cli/docs/cli.md), [skills/codlustrator/SKILL.md](../skills/codlustrator/SKILL.md), [docs/language.md](../docs/language.md)
- **Stage 14 (Parametric `pattern` & Indexed `polymesh`):** [core/docs/ir.md](../core/docs/ir.md), [core/docs/evaluator.md](../core/docs/evaluator.md), [docs/language.md](../docs/language.md), [skills/codlustrator/SKILL.md](../skills/codlustrator/SKILL.md)

## Completed Stages — Milestone 3 (`15`–`18`, Graduated & Retired)

All Milestone 3 stages `15`–`18` (derived from empirical `v0.2.0` standalone agent evaluation rounds; see [feedback/friction-log.md](../feedback/friction-log.md)) have been implemented, verified under ASan + UBSan and Release (`-O3`), synchronized with `SchemaRegistry` / `CliRegistry` / `skills/codlustrator/SKILL.md`, graduated into permanent documentation, and retired from `specs/`:
- **Stage 15 (String `vars:`, Custom-Anchor `origin:`, and Additive `$base` Keyframes):** [core/docs/evaluator.md](../core/docs/evaluator.md), [core/docs/animation.md](../core/docs/animation.md), [docs/language.md](../docs/language.md), [skills/codlustrator/SKILL.md](../skills/codlustrator/SKILL.md)
- **Stage 16 (Advanced Parametric Patterns & Typography Ergonomics):** [core/docs/ir.md](../core/docs/ir.md), [core/docs/evaluator.md](../core/docs/evaluator.md), [cli/docs/cli.md](../cli/docs/cli.md), [docs/language.md](../docs/language.md), [skills/codlustrator/SKILL.md](../skills/codlustrator/SKILL.md)
- **Stage 17 (Scalable `inspect`, Mode-Grouped `schema pattern`, `polymesh` Checks, `artboard.clip` & Debug Overlays):** [cli/docs/cli.md](../cli/docs/cli.md), [core/docs/evaluator.md](../core/docs/evaluator.md), [core/docs/renderer.md](../core/docs/renderer.md), [skills/codlustrator/SKILL.md](../skills/codlustrator/SKILL.md)
- **Stage 18 (Parametric Paths, Live `#path_id` Refs, Deformers & `codlustrator bake`):** [core/docs/ir.md](../core/docs/ir.md), [core/docs/evaluator.md](../core/docs/evaluator.md), [cli/docs/cli.md](../cli/docs/cli.md), [docs/language.md](../docs/language.md), [skills/codlustrator/SKILL.md](../skills/codlustrator/SKILL.md)

## Completed Stages — Milestone 4 (`19`–`20`, Graduated & Retired)

All Milestone 4 stages `19`–`20` (Character Illustration Roadmap: advanced stroke controls, vector brushes, live reference clipping, `evenodd` fill rules, procedural manga/comic fills, and paper/canvas grain) have been implemented, verified under ASan + UBSan and Release (`-O3`), synchronized with `SchemaRegistry` / `CliRegistry` / `skills/codlustrator/SKILL.md`, graduated into permanent documentation, and retired from `specs/`:
- **Stage 19 (Advanced Strokes & Vector Brushes):** [core/docs/ir.md](../core/docs/ir.md), [core/docs/evaluator.md](../core/docs/evaluator.md), [core/docs/renderer.md](../core/docs/renderer.md), [docs/language.md](../docs/language.md), [skills/codlustrator/SKILL.md](../skills/codlustrator/SKILL.md)
- **Stage 20 (Character Shading, Procedural Textures & Reference Clipping):** [core/docs/ir.md](../core/docs/ir.md), [core/docs/evaluator.md](../core/docs/evaluator.md), [core/docs/renderer.md](../core/docs/renderer.md), [docs/language.md](../docs/language.md), [skills/codlustrator/SKILL.md](../skills/codlustrator/SKILL.md)

## Completed Stages — Milestone 5 (`21`–`23`, Graduated & Retired)

All Milestone 5 stages `21`–`23` (derived from empirical `v0.2.1` standalone agent evaluation rounds; see [feedback/friction-log.md](../feedback/friction-log.md)) have been implemented, verified under ASan + UBSan and Release (`-O3`), synchronized with `SchemaRegistry` / `CliRegistry` / `skills/codlustrator/SKILL.md`, graduated into permanent documentation, and retired from `specs/`:
- **Stage 21 (Expressions, Deterministic Pattern Jitter & Elliptical Radial Gradients):** [libs/docs/expr.md](../libs/docs/expr.md), [core/docs/evaluator.md](../core/docs/evaluator.md), [core/docs/renderer.md](../core/docs/renderer.md), [docs/language.md](../docs/language.md), [skills/codlustrator/SKILL.md](../skills/codlustrator/SKILL.md)
- **Stage 22 (Typography Units, `text_box`, SFNT `cmap` Checks & Component Ergonomics):** [libs/docs/fonts.md](../libs/docs/fonts.md), [core/docs/evaluator.md](../core/docs/evaluator.md), [core/docs/renderer.md](../core/docs/renderer.md), [docs/language.md](../docs/language.md), [skills/codlustrator/SKILL.md](../skills/codlustrator/SKILL.md)
- **Stage 23 (`codlustrator info`, `codlustrator fmt --fix-counts` & Full-Timeline Exit-Bounds Sampling):** [libs/docs/toon.md](../libs/docs/toon.md), [core/docs/renderer.md](../core/docs/renderer.md), [cli/docs/cli.md](../cli/docs/cli.md), [skills/codlustrator/SKILL.md](../skills/codlustrator/SKILL.md)

There are currently no pending specification drafts in `specs/`.

## Completion Checklist per Stage

A stage can only move to `done` when:
1. All acceptance criteria listed in its spec file are implemented.
2. First-party code builds cleanly with Clang (`-Wall -Wextra`, zero warnings) via SCons.
3. `scons test` passes all unit/integration tests under ASan + UBSan with zero leaks.
4. Implementation-accurate documentation has been written in the target `docs/` file(s) and `skills/codlustrator/SKILL.md` is synced via `scripts/sync_docs.py`.
