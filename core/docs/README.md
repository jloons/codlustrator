# Core Engine Documentation

This directory holds implementation documentation for `core/` (project loader, declarative TOON-to-IR schema bridge, IR, anchor & expression evaluator, scene graph, animation runtime, and ThorVG render bridge).

- [schema.md](schema.md) — Declarative TOON ↔ Core schema bridge (`core/schema/`), mandatory extension workflow, guarantees, and known limitations.
- [ir.md](ir.md) — Intermediate Representation (`core/ir/`), project loader (`core/loader/`), and entity/node/paint/effect types.
- [evaluator.md](evaluator.md) — Expression, layout, anchor (`pin`/`attach`), brush expansion, deformer, and baking evaluation (`core/eval/`, `core/bake/`).
- [animation.md](animation.md) — Timelines, keyframes, easings, `$base` additive expressions, and auto-generated animatable target reference.
- [renderer.md](renderer.md) — ThorVG render bridge (`core/render/`), gradients, procedural fills, effects, GIF export, and storyboards.
