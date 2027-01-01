# AGENTS.md — codlustrator Illustration Project

This repository is a declarative vector illustration project built with **codlustrator**.

## Project Structure

- `project.toon` — Project manifest (paths, default DPI/palette, dependencies, and named `entries`).
- `palettes/` — Reusable color palettes (`.toon` tables).
- `styles/` — Reusable visual, typography, stroke, brush, blend, and effect styles.
- `brushes/` — Custom vector brushes (`width_profile`, `calligraphic`, `art_brush`) and `brush_group` pools (`codlustrator brushes` lists `@std/brushes/*` and project brushes).
- `fonts/` — Bundled `.ttf`/`.otf` or system font declarations.
- `assets/` — PNG, JPEG, and SVG media referenced via `@assets/<path>`.
- `art/` — Scenes, templates, and reusable components (free folder hierarchy).
- `renders/` — Generated PNG/GIF/storyboard outputs (gitignored; recreate anytime via `codlustrator render`).

## Workflow for AI Agents

1. Read `.agents/skills/codlustrator/SKILL.md` (or run `codlustrator info` to inspect entries/palettes/params, `codlustrator schema` with no args to list all topics, `codlustrator schema <topic>` for exact field tables, `codlustrator brushes`, or `codlustrator guide`) for `.toon` syntax, fields, units, expressions, and CLI flags.
2. Make targeted edits to `.toon` files (spaces only, `//` line comments); run `codlustrator fmt --fix-counts` to normalize 2-space indent and recalculate `[N]` table row counts after row edits.
3. Run `codlustrator check --all --check-bounds` to verify strict schemas (`E220`), imports, parameters, bounds, and anchor graphs.
4. Run `codlustrator inspect --summary --anchors --details` (or `--depth <N>` / `--filter <glob>`) to check computed bounding boxes, transforms, and catch text overflow or misalignment without flooding context on large `pattern`/`polymesh` scenes.
5. Run `codlustrator render` (or `--storyboard 4x2` for animations, or `--debug-grid 50 --debug-anchors --debug-mesh` for visual coordinate/anchor/wireframe debugging) to generate updated outputs in `renders/`.
