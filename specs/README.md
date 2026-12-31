# Specification Roadmap (`specs/`)

This directory is a **temporary, numbered specification roadmap** for upcoming work in **codlustrator**.

## Completed Stages (00–08 — All Graduated & Retired)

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

## Upcoming Stages (Milestone 2 — Agent Feedback, Rich Painting & Authoring Ergonomics)

| Stage | Spec | Status | Target Docs |
| --- | --- | --- | --- |
| 09 | [09_strict_schema_and_core_fixes.md](09_strict_schema_and_core_fixes.md) — Canonical `SchemaRegistry`, strict validation, TOON inline objects, core bug fixes & trig math | `done` | `libs/docs/toon.md`, `libs/docs/expr.md`, `core/docs/ir.md`, `core/docs/evaluator.md`, `docs/language.md` |
| 10 | [10_gradients_and_mesh_fills.md](10_gradients_and_mesh_fills.md) — Multi-stop gradients (linear, radial, conic), 2D mesh/freeform node gradients & gradient animation | `done` | `core/docs/renderer.md`, `core/docs/ir.md`, `core/docs/evaluator.md`, `docs/language.md` |
| 11 | [11_images_clipping_and_effects.md](11_images_clipping_and_effects.md) — `@assets/` images, aspect-safe sizing, shape image frames, clipping, masking, `blend` & `effects:` (`drop_shadow`, `inner_shadow`, `outer_glow`, `inner_glow`, `blur`) | `planned` | `core/docs/renderer.md`, `core/docs/evaluator.md`, `docs/language.md` |
| 12 | [12_typography_and_layout_ergonomics.md](12_typography_and_layout_ergonomics.md) — Advanced typography, animatable text-on-path, `origin:`/`scale:`, global cross-subtree anchor solver, `vars:` & `stroke.color: fill` | `planned` | `core/docs/evaluator.md`, `core/docs/renderer.md`, `docs/language.md` |
| 13 | [13_cli_inspect_storyboard_and_docs.md](13_cli_inspect_storyboard_and_docs.md) — `check --all`, rich hierarchical `inspect`, `render --storyboard`, `CliRegistry`, `codlustrator schema`, & anti-drift CI tests | `planned` | `cli/docs/cli.md`, `skills/codlustrator/SKILL.md`, `docs/language.md` |
| 14 | [14_patterns_and_compound_geometry.md](14_patterns_and_compound_geometry.md) — CAD-style parametric `pattern` (linear/polar/grid/path/items) & indexed `polymesh` | `planned` | `core/docs/evaluator.md`, `docs/language.md`, `skills/codlustrator/SKILL.md` |

## Completion Checklist per Stage

A stage can only move to `done` when:
1. All acceptance criteria listed in its spec file are implemented.
2. First-party code builds cleanly with Clang (`-Wall -Wextra`, zero warnings) via SCons.
3. `scons test` passes all unit/integration tests under ASan + UBSan with zero leaks.
4. Implementation-accurate documentation has been written in the target `docs/` file(s) and `skills/codlustrator/SKILL.md` is synced.
