# Specification Roadmap (`specs/`)

This directory is a **temporary, numbered specification roadmap** for upcoming work in **codelustrator**.

## Completed Stages (00–08 — All Graduated & Retired)

All planned stages `00`–`08` (Build & Third-Party, Language Schema & Flyer MVP, Custom C++20 TOON Parser & IR, Expression/Font/Import/Anchor Evaluator, Isolated ThorVG Renderer & Inspector, CLI MVP, Remote Git Packages & Lockfiles, and Animation Foundation) have been implemented, verified under ASan + UBSan + LSan and Release (`-O3`), graduated into permanent documentation, and retired from `specs/`:
- [docs/architecture.md](../docs/architecture.md) (Stage 00)
- [docs/build.md](../docs/build.md) & [thirdparty/README.md](../thirdparty/README.md) (Stage 01)
- [docs/language.md](../docs/language.md) (Stage 02)
- [libs/docs/toon.md](../libs/docs/toon.md) & [core/docs/ir.md](../core/docs/ir.md) (Stage 03)
- [libs/docs/expr.md](../libs/docs/expr.md), [libs/docs/fonts.md](../libs/docs/fonts.md) & [core/docs/evaluator.md](../core/docs/evaluator.md) (Stage 04)
- [core/docs/renderer.md](../core/docs/renderer.md) (Stage 05)
- [cli/docs/cli.md](../cli/docs/cli.md) (Stage 06)
- [libs/docs/pkg.md](../libs/docs/pkg.md) (Stage 07)
- [core/docs/animation.md](../core/docs/animation.md) (Stage 08)

## Upcoming Stages

None currently queued. New numbered spec files can be added here for future milestones (e.g., interactive live preview editor, SVG/Lottie export, or boolean path ops).

## Completion Checklist per Stage

A stage can only move to `done` when:
1. All acceptance criteria listed in its spec file are implemented.
2. First-party code builds cleanly with Clang (`-Wall -Wextra`, zero warnings) via SCons.
3. `scons test` passes all unit/integration tests under ASan + UBSan with zero leaks.
4. Implementation-accurate documentation has been written in the target `docs/` file(s).
