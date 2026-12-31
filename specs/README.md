# Specification Roadmap (`specs/`)

This directory is a **temporary, numbered specification roadmap** for upcoming work in **codelustrator**.

## Completed Milestone 1 (Graduated & Retired)

Stages `00`–`06` (Build & Third-Party, Language Schema & Flyer MVP, Custom C++20 TOON Parser & IR, Expression/Font/Import/Anchor Evaluator, Isolated ThorVG Renderer & Inspector, and CLI MVP) have been implemented, verified under ASan + UBSan + LSan, graduated into permanent documentation, and retired from `specs/`:
- [docs/architecture.md](../docs/architecture.md) (Stage 00)
- [docs/build.md](../docs/build.md) & [thirdparty/README.md](../thirdparty/README.md) (Stage 01)
- [docs/language.md](../docs/language.md) (Stage 02)
- [libs/docs/toon.md](../libs/docs/toon.md) & [core/docs/ir.md](../core/docs/ir.md) (Stage 03)
- [libs/docs/expr.md](../libs/docs/expr.md), [libs/docs/fonts.md](../libs/docs/fonts.md) & [core/docs/evaluator.md](../core/docs/evaluator.md) (Stage 04)
- [core/docs/renderer.md](../core/docs/renderer.md) (Stage 05)
- [cli/docs/cli.md](../cli/docs/cli.md) (Stage 06)

## Upcoming Stages

| Stage | Spec File | Scope | Target `docs/` Graduation | Status |
| --- | --- | --- | --- | --- |
| 07 | [07_remote_packages.md](07_remote_packages.md) | Go-style Git tag imports, local cache, and `codelustrator.lock` | `libs/docs/pkg.md` | `pending` |
| 08 | [08_animation_foundation.md](08_animation_foundation.md) | Timelines, keyframes, cubic Bezier easing, articulated rigs, GIF/sequence export | `core/docs/animation.md` | `pending` |

## Completion Checklist per Stage

A stage can only move to `done` when:
1. All acceptance criteria listed in its spec file are implemented.
2. First-party code builds cleanly with Clang (`-Wall -Wextra`, zero warnings) via SCons.
3. `scons test` passes all unit/integration tests under ASan + UBSan with zero leaks.
4. Implementation-accurate documentation has been written in the target `docs/` file(s).
