# AGENTS.md — codelustrator Illustration Project

This repository is a declarative vector illustration project built with **codelustrator**.

## Project Structure

- `project.toon` — Project manifest (paths, default DPI/palette, dependencies, and named `entries`).
- `palettes/` — Reusable color palettes (`.toon` tables).
- `styles/` — Reusable visual/text styles.
- `fonts/` — Bundled `.ttf`/`.otf` or system font declarations.
- `art/` — Scenes, templates, and reusable components (free folder hierarchy).
- `renders/` — Generated PNG outputs (gitignored; recreate anytime via `codelustrator render`).

## Workflow for AI Agents

1. Read `.agents/skills/codelustrator/SKILL.md` (or run `codelustrator guide`) for the full `.toon` syntax, units, expressions, and anchor reference.
2. Make targeted edits to `.toon` files (spaces only, `//` line comments).
3. Run `codelustrator check` to verify schemas, imports, parameters, and anchor graphs.
4. Run `codelustrator inspect --anchors` to check computed bounding boxes and catch text overflow or misalignment.
5. Run `codelustrator render` (or `codelustrator render --all`) to generate updated PNGs in `renders/`.
