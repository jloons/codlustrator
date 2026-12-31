# Stage 00 — Vision & High-Level Architecture

## Purpose

Define the foundational mental model, architectural layers, and non-functional guarantees that govern every subsequent stage of **codelustrator**.

## Core Vision

**codelustrator** treats vector illustration and 2D animation projects like modular software repositories:
- **Multi-file source tree over monolithic files:** Non-graphic resources (palettes, styles, fonts) live in schema-organized directories (`<id>.toon` or tabular TOON collections), while graphical elements (artboards, components, templates, scenes) live in a flexible, user-structured hierarchy (defaulting to `art/`).
- **Composable like libraries:** One project can import components, palettes, styles, or templates from another project—locally from disk (MVP) or remotely from Git repositories by tag (Stage 07).
- **Parameterized & themeable:** Components and templates expose typed parameters, named child slots, pure expressions, and swappable palettes.
- **Unified layout & rigging via Named Anchors:** Elements expose named anchor sockets supporting both `pin` (position-only layout alignment) and `attach` (rigid transform inheritance for components and articulated animation).
- **AI-friendly by construction:** Compact TOON files, compiler-grade `file:line:col` diagnostics, sub-second PNG renders, and machine-readable bounding-box inspection (`inspect`) allow humans and AI agents to iterate without MCP tooling.

## Layered Module Architecture

```text
+---------------------------------------------------------------+
| cli/            Thin CLI executable (init, check, render,     |
|                 inspect). Parses args, formats output.        |
+-------------------------------+-------------------------------+
                                |
                                v
+---------------------------------------------------------------+
| core/           Non-executable core engine library.           |
|                 - Project loader & schema validator           |
|                 - IR (scenes, templates, anchors, eval props) |
|                 - Evaluator (params, slots, anchors, time)    |
|                 - Isolated ThorVG render bridge (core/render) |
+---------------+-------------------------------+---------------+
                |                               |
                v                               v
+-------------------------------+   +---------------------------+
| libs/           First-party   |   | thirdparty/               |
| - toon/         C++20 parser  |   | - thorvg/  (pruned MIT)   |
| - expr/         Pure exprs    |   | - doctest/ (header MIT)   |
| - fonts/        SFNT scanner  |   +---------------------------+
| - pkg/          Pkg resolver  |
+-------------------------------+
```

### Dependency Rules
- `libs/*` may depend only on the C++20 standard library (and optionally each other in a strict DAG, e.g., `libs/common/` for `Diagnostic`/`Result`). Never on `core/`, `cli/`, or `thirdparty/`.
- `core/` depends on `libs/*` and isolates `thirdparty/thorvg/` strictly inside `core/render/`.
- `cli/` depends on `core/` and `libs/` public headers only—never `thirdparty/`.

## UI-Agnostic, Non-Locking Core (Future Visual Editor Contract)

`codelustrator` will not include a live preview or GUI editor in early milestones, but `core/` must be designed from day 1 so a future VS Code-style visual editor can embed it cleanly:
- **No file locks or persistent handles:** `core/` reads source files into immutable in-memory snapshots per load/evaluation pass and closes file handles immediately. External processes (text editors, Git, AI agents) can freely modify files at any time.
- **Deterministic pure evaluation:** Given `(ProjectSnapshot, EntryScene, ParamOverrides, EvalOptions{dpi, time_sec})`, evaluation produces a deterministic `EvaluatedScene` with resolved transforms, styles, paths, and bounding boxes.
- **Zero UI/TTY coupling:** `core/` returns structured data (`Result<T, Diagnostics>`, RGBA pixel buffers, `SceneInspection`), never printing directly to `stdout`/`stderr`.
- **Atomic writes (future):** When save/format commands or a GUI write files back to disk, they must write to a sibling temporary file and atomically rename.

## Unified Evaluation Pipeline (Parameterization -> Animation)

```text
.toon files
   |  (libs/toon)
   v
DocValue AST (with exact file:line:col SourceSpan)
   |  (core/loader + libs/pkg)
   v
Project IR (schemas, components, templates, EvaluableProp<T>, Anchors)
   |  (core/eval + libs/expr + libs/fonts, given EvalContext{params, palette, dpi, time_sec})
   v
EvaluatedScene (resolved geometry, transforms, colors, fonts, world bounding boxes)
   |
   +--> core/inspect  --> TOON / JSON inspection output
   +--> core/render   --> ThorVG bridge --> RGBA buffer / PNG / (Stage 08: GIF / frame sequence)
```

Because `EvalContext` carries `time_sec` (continuous `double` in seconds) from Stage 03 onward and visual properties are represented as evaluable expressions, Stage 08 animation plugs into the pipeline without rewriting the IR or renderer.

## Error & Diagnostics Contract

- No C++ exceptions in `core/` and `libs/` (`-fno-exceptions`).
- Common types in `libs/common/`:
  - `SourceSpan { std::string file; uint32_t line; uint32_t col; uint32_t length; }`
  - `Diagnostic { Severity severity; std::string code; std::string message; SourceSpan span; std::vector<Note> notes; }`
  - `Diagnostics` (ordered collection with `has_errors()`, `add_error()`, `add_warning()`)
  - `Result<T>` carrying either `T` or accumulated `Diagnostics` (or value + non-fatal warnings).

## Acceptance Criteria

- [ ] Architecture boundaries reflected in `docs/rules.md` and `GEMINI.md`.
- [ ] All subsequent specs (`01`–`08`) align with the layering, error contract, and non-locking core rules above.
- [ ] Graduated into `docs/architecture.md` once Stages 01–06 establish the concrete module layout.
