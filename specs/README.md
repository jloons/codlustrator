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

## Upcoming Stages — Milestone 3 & 4 (`15`–`20`, Planned)

Derived from empirical `v0.2.0` standalone agent evaluation rounds (see [feedback/friction-log.md](../feedback/friction-log.md) for tracked non-bug frictions and deferred items) and character-illustration roadmap planning.

**Recommended execution order (dependency-optimal):** `15` → `17` → `18` → `16` → `19` → `20`
*(Building Stage 17 early speeds up AI visual debugging; building Stage 18 before Stage 16 and Stage 19 lets both advanced `pattern` modes and variable-width `brushes` build directly on live animated `#path_id` curves and deformers.)*

| Stage | Spec | Milestone | Status | Focus |
| --- | --- | --- | --- | --- |
| 15 | [15_vars_anchors_and_additive_animation.md](15_vars_anchors_and_additive_animation.md) | 3 | `planned` | String `vars:` (reusable paths), custom-anchor `origin:`, and additive `$base` keyframes |
| 16 | [16_advanced_patterns_and_typography.md](16_advanced_patterns_and_typography.md) | 3 | `planned` | Variable path spacing, `items`+`path`/`polar` hybrids, `align_origin`/`$kept_i`/richer `overrides`, `text_baseline`, and `max_height` overflow checks |
| 17 | [17_agent_cli_inspect_and_debug_overlays.md](17_agent_cli_inspect_and_debug_overlays.md) | 3 | `planned` | Scalable `inspect` (`--depth`, `--filter`, `--summary`), mode-grouped `schema pattern`, `polymesh` geometry checks, `artboard.clip`, and `render --debug-*` overlays |
| 18 | [18_parametric_paths_and_deformers.md](18_parametric_paths_and_deformers.md) | 3 | `planned` | Named `path.points` & smooth `spline`, composed `segments:`, live `#path_id` refs, `$time`/`$progress`, 1D/2D/`lattice`/`pins`/`spine` deformers, and `codlustrator bake` |
| 19 | [19_advanced_strokes_and_brushes.md](19_advanced_strokes_and_brushes.md) | 4 | `planned` | `stroke.align`/`miter_limit`/`order`/`trim_start`/`trim_end`, first-party `width_profile`/`calligraphic`/`art_brush` expander, `brushes/` with `variants:`, `@std/brushes/*`, canonical taxonomy, `brush_variant`/`brush_index` expressions, and `codlustrator brushes` |
| 20 | [20_character_shading_textures_and_clipping.md](20_character_shading_textures_and_clipping.md) | 4 | `planned` | Live `clip: #node_id` clipping masks, `fill_rule: evenodd\|nonzero`, `halftone`/`hatch` manga & comic fills, and procedural `grain` paper effect |

## Completion Checklist per Stage

A stage can only move to `done` when:
1. All acceptance criteria listed in its spec file are implemented.
2. First-party code builds cleanly with Clang (`-Wall -Wextra`, zero warnings) via SCons.
3. `scons test` passes all unit/integration tests under ASan + UBSan with zero leaks.
4. Implementation-accurate documentation has been written in the target `docs/` file(s) and `skills/codlustrator/SKILL.md` is synced via `scripts/sync_docs.py`.
