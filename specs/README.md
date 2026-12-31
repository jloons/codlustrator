# Specification Roadmap (`specs/`)

This directory is a **temporary, numbered specification roadmap** for **codelustrator**.

Each file describes a concrete implementation stage before and during development. Once a stage is implemented, verified (`scons test` passing cleanly under ASan + UBSan), and documented in the real module `docs/` directory, its status is updated to `done`. After a milestone's stages are fully absorbed into `docs/`, the corresponding spec files will be removed to maintain a single source of truth.

## Stages

| Stage | Spec File | Scope | Target `docs/` Graduation | Status |
| --- | --- | --- | --- | --- |
| 00 | [00_vision_and_architecture.md](00_vision_and_architecture.md) | Vision, module boundaries, non-locking core, unified eval model | `docs/architecture.md` | `pending` |
| 01 | [01_build_and_thirdparty.md](01_build_and_thirdparty.md) | SCons + Clang C++20 build, ASan/UBSan split, vendored ThorVG & doctest | `docs/build.md`, `thirdparty/README.md` | `pending` |
| 02 | [02_toon_schema_and_flyer.md](02_toon_schema_and_flyer.md) | User project schema, units, anchors, theming, and concrete Flyer spec | `docs/language.md` | `pending` |
| 03 | [03_toon_parser_and_ir.md](03_toon_parser_and_ir.md) | Custom C++20 TOON parser (`libs/toon/`) and `core/` IR + diagnostics | `libs/docs/toon.md`, `core/docs/ir.md` | `pending` |
| 04 | [04_resolver_and_expressions.md](04_resolver_and_expressions.md) | Expression engine (`libs/expr/`), fonts (`libs/fonts/`), imports, anchors | `libs/docs/expr.md`, `libs/docs/fonts.md`, `core/docs/evaluator.md` | `pending` |
| 05 | [05_thorvg_renderer.md](05_thorvg_renderer.md) | Isolated ThorVG render bridge, PNG export, and bounding-box inspection | `core/docs/renderer.md` | `pending` |
| 06 | [06_cli_and_flyer_mvp.md](06_cli_and_flyer_mvp.md) | CLI (`init`, `check`, `render`, `inspect`) + end-to-end `examples/flyer/` | `cli/docs/cli.md` | `pending` |
| 07 | [07_remote_packages.md](07_remote_packages.md) | Go-style Git tag imports, local cache, and `codelustrator.lock` | `libs/docs/pkg.md` | `pending` |
| 08 | [08_animation_foundation.md](08_animation_foundation.md) | Timelines, keyframes, cubic Bezier easing, articulated rigs, GIF/sequence export | `core/docs/animation.md` | `pending` |

## Completion Checklist per Stage

A stage can only move to `done` when:
1. All acceptance criteria listed in its spec file are implemented.
2. First-party code builds cleanly with Clang (`-Wall -Wextra`, zero warnings) via SCons.
3. `scons test` passes all unit/integration tests under ASan + UBSan with zero leaks.
4. Implementation-accurate documentation has been written in the target `docs/` file(s).
