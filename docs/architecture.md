# Architecture Overview

**codlustrator** is a declarative, multi-file 2D vector illustration and animation engine structured like a modular C++20 software stack.

## Layered Modules

```text
+-----------------------------------------------------------------------+
| cli/            Thin executable & testable app layer (cli/app.cpp)    |
|                 Exposes: init, info, fmt, check, render, inspect,     |
|                 bake, brushes, deps, guide, schema (cli_registry.cpp) |
+-----------------------------------+-----------------------------------+
                                    |
                                    v
+-----------------------------------------------------------------------+
| core/           Non-executable, UI-agnostic, non-locking engine       |
|   core/ir/      Immutable ProjectIR data model & brush catalog      |
|   core/schema/  Declarative TOON<->IR enums, codecs & registry      |
|   core/loader/  Multi-file .toon snapshot loader & schema validator   |
|   core/eval/    Evaluator, pattern/polymesh, splines, deformers       |
|   core/bake/    Non-destructive evaluated scene/node TOON baker       |
|   core/inspect/ Renderer-independent TOON / JSON scene inspector      |
|   core/render/  SOLE ThorVG boundary (PNG, GIF, frames, storyboard)   |
+-----------------+-------------------------------------+---------------+
                  |                                     |
                  v                                     v
+-----------------------------------+   +-------------------------------+
| libs/           First-party C++20 |   | thirdparty/                   |
|   libs/common/  Diagnostics,Result|   |   thorvg/  (pruned 1.2.0 MIT) |
|   libs/toon/    TOON parser, fmt & ObjectCodec/EnumSpec             |   |   doctest/ (2.5.3 MIT)        |
|   libs/expr/    Typed expressions |   +-------------------------------+
|   libs/fonts/   SFNT font scanner |
|   libs/pkg/     Import resolver   |
+-----------------------------------+
```

## Key Architectural Guarantees

1. **Strict `thirdparty/` isolation:** Only `core/render/` compiles with `thirdparty/thorvg/inc` and `-DTVG_STATIC`. `libs/`, `core/ir/`, `core/loader/`, `core/eval/`, `core/inspect/`, `cli/`, and `tests/` never include `<thorvg.h>`.
2. **Non-locking, VS Code-compatible `core/`:** Every file read (`libs/toon`, `libs/fonts`, `core/render` font cache) loads into memory and closes the file handle immediately. PNG exports write to a sibling temp `.png` and atomically rename. External editors, Git, AI agents, and future visual editors can modify project files concurrently without locks.
3. **Exception-free diagnostics (`-fno-exceptions`):** All first-party code returns `Result<T>` carrying `Diagnostics` with exact 1-based `file:line:col` spans and multi-error accumulation.
4. **Unified evaluation & animation pipeline:**
   ```text
   .toon files -> libs/toon (DocNode AST) -> core/loader (ProjectIR + TimelineIR)
               -> core/eval (EvalOptions{params, palette, dpi, time_sec} -> EvaluatedScene)
               -> core/inspect (TOON/JSON) | core/render (ImageBuffer / PNG / GIF / PNG sequence)
   ```
   Track evaluation runs prior to `pin`/`attach` solving, so animated transforms drive articulated rigs deterministically at any timestamp.

## Module Documentation Index

- Build & sanitizers: [docs/build.md](build.md)
- Engineering rules: [docs/rules.md](rules.md)
- `.toon` language & schema: [docs/language.md](language.md)
- `libs/common` & `libs/toon`: [libs/docs/toon.md](../libs/docs/toon.md)
- `libs/expr`: [libs/docs/expr.md](../libs/docs/expr.md)
- `libs/fonts`: [libs/docs/fonts.md](../libs/docs/fonts.md)
- `libs/pkg`: [libs/docs/pkg.md](../libs/docs/pkg.md)
- `core/ir` & `core/loader`: [core/docs/ir.md](../core/docs/ir.md)
- `core/eval`: [core/docs/evaluator.md](../core/docs/evaluator.md)
- `core/render` & `core/inspect`: [core/docs/renderer.md](../core/docs/renderer.md)
- Animation & rigging: [core/docs/animation.md](../core/docs/animation.md)
- `cli/`: [cli/docs/cli.md](../cli/docs/cli.md)
