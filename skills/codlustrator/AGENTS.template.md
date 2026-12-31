# AGENTS.md — codlustrator Illustration Project

This repository is a declarative vector illustration project built with **codlustrator**.

## Project Structure

- `project.toon` — Project manifest (paths, default DPI/palette, dependencies, and named `entries`).
- `palettes/` — Reusable color palettes (`.toon` tables).
- `styles/` — Reusable visual/text styles.
- `fonts/` — Bundled `.ttf`/`.otf` or system font declarations.
- `art/` — Scenes, templates, and reusable components (free folder hierarchy).
- `renders/` — Generated PNG outputs (gitignored; recreate anytime via `codlustrator render`).

## Workflow for AI Agents

1. Read `.agents/skills/codlustrator/SKILL.md` (or run `codlustrator guide`) for the full `.toon` syntax, units, expressions, and anchor reference.
2. Make targeted edits to `.toon` files (spaces only, `//` line comments).
3. Run `codlustrator check` to verify schemas, imports, parameters, and anchor graphs.
4. Run `codlustrator inspect --anchors` to check computed bounding boxes and catch text overflow or misalignment.
5. Run `codlustrator render` (or `codlustrator render --all`) to generate updated PNGs in `renders/`.
