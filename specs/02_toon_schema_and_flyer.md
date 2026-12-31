# Stage 02 — Project Schema, TOON Language Rules & Flyer MVP Spec

## Purpose

Specify the exact file structure, schema conventions, units, expressions, theming, named anchors, and composition model of a **codelustrator** illustration project—anchored by a concrete **Flyer** example that exercises both section composition and template reuse.

---

## 1. User Project Layout (Hybrid Manifest-Guided)

A `codelustrator` project is a directory containing a root `project.toon` manifest:

```text
examples/flyer/
├── project.toon              # Manifest: metadata, paths, defaults, deps, entries
├── palettes/                 # Schema dir: color palettes (tables or per-id files)
│   ├── neon-night.toon
│   └── warm-paper.toon
├── styles/                   # Schema dir: reusable fill/stroke/typography styles
│   └── flyer-styles.toon
├── fonts/                    # Schema dir: declared font aliases (bundled or OS)
│   └── typography.toon
├── assets/                   # Optional raw assets (bundled .ttf/.otf, images, svgs)
│   └── ...
└── art/                      # Free-hierarchy graphic directory (default; configurable in project.toon)
    ├── components/
    │   ├── header.toon       # Reusable flyer header section
    │   ├── badge.toon        # Reusable corner badge component
    │   └── footer.toon       # Reusable CTA footer section
    ├── templates/
    │   └── event-flyer.toon  # Parameterized flyer template with named slots & anchors
    └── concert-flyer.toon    # Concrete flyer instantiating the template with overrides
```

### Schema Directory Rules
- **Manifest-configured paths (`project.toon`):** All directory names are defaults and can be overridden under `paths:`:
  - `art` (default: `art`) — free nested hierarchy for graphic elements, components, templates, and scenes.
  - `palettes` (default: `palettes`) — color palettes.
  - `styles` (default: `styles`) — reusable visual & text styles.
  - `fonts` (default: `fonts`) — font definitions.
- **Single-entity vs. Collection files:** Inside schema directories (`palettes/`, `styles/`, `fonts/`), a `.toon` file may define either:
  - One entity whose ID matches the filename stem (e.g., `palettes/neon-night.toon` -> `@palettes/neon-night`), OR
  - A named collection/table of entities (e.g., `styles/flyer-styles.toon` -> `@styles/flyer-styles.heading`, `@styles/flyer-styles.card`).

---

## 2. Imports & Namespaces

- **Project resources:** `@palettes/<id>`, `@styles/<id>`, `@fonts/<id>`, `@art/<path-without-ext>` (always anchored to the current project's manifest paths).
- **External dependencies:** Declared with stable aliases in `project.toon` under `deps:` and referenced via `@<alias>/...` (e.g., `@ui/components/badge`).
- **Relative graphic imports:** Allowed inside `art/` for sibling/nearby graphic files (`./components/header.toon`, `../components/badge.toon`).

---

## 3. Coordinate System & Units

- **Origin:** Top-left `(0, 0)`, `+X` right, `+Y` down (matching ThorVG/SVG/Figma).
- **Canonical internal unit:** `px` (`double`).
- **Absolute physical units:** Converted to `px` using `dpi` (from `project.toon`, artboard override, or CLI `--dpi`; default `96`, print flyers typically `300`):
  - `in` = `dpi` px
  - `cm` = `dpi / 2.54` px
  - `mm` = `dpi / 25.4` px
  - `pt` = `dpi / 72.0` px
- **Relative units (`%` and fractions):**
  - `x`, `width`, `rx` in `%` -> relative to reference container `width`.
  - `y`, `height`, `ry` in `%` -> relative to reference container `height`.
  - `r`, `stroke_width` in `%` -> relative to normalized diagonal `sqrt(w^2 + h^2) / sqrt(2)` (SVG convention).
  - Inside `anchors:` definitions -> `%` is relative to the **element's own bounding box** (e.g., `[50%, 100%]` is bottom-center of the element).
  - Inside gradient stops / opacity -> `0%..100%` maps to `0.0..1.0`.
  - Fractions & mixed arithmetic work via expressions: `100% / 3`, `50% - 16px`, `2/5 * $card_w`.
- **Explicit Exceptions (compile-time errors in `check`):**
  1. Root artboard `width` and `height` **cannot** use `%` (no parent container exists).
  2. Inside a `group` without explicit `width`/`height`, `%` resolves against the **nearest bounded ancestor** (component frame or artboard) to prevent circular layout dependencies.

---

## 4. Primitives & Path Representation

Supported node `type` values in MVP:
- Shapes: `rect`, `circle`, `ellipse`, `line`, `polygon`, `path`
- Content: `text`, `image` (PNG/JPG/SVG loaded via ThorVG)
- Structure: `group`, `use` (component/template instantiation), `slot` (placeholder inside templates)

### Dual `path` Representation
A `path` node accepts **either**:
1. **Compact SVG-style `d` string:**
   ```toon
   type: path
   d: "M 0 0 L 120 0 C 140 0 140 40 120 40 L 0 40 Z"
   ```
2. **Structured TOON command table** (easy for tabular editing & future per-vertex animation):
   ```toon
   type: path
   commands[4]{op,x1,y1,x2,y2,x,y}:
     M,0,0,0,0,0,0
     L,0,0,0,0,120,0
     C,140,0,140,40,120,40
     Z,0,0,0,0,0,0
   ```
   *(Specifying both `d` and `commands` on the same node is a validation error.)*

---

## 5. Parameters, Theming, Composition & Slots

### Parameters (`params:`)
Any graphic file (`art/**.toon`) may declare an explicit `params:` interface with types (`Length`, `Number`, `String`, `Color`, `Bool`, `Palette`, `Font`, `Style`) and optional defaults. Missing required parameters are errors in `check`.

### Palette Theming
- `project.toon` defines a default active palette (`defaults.palette: @palettes/neon-night`).
- Any scene/template can accept `palette: Palette = @project.palette` (or any explicit palette ref).
- CLI `--palette @palettes/warm-paper` or `--param palette=@palettes/warm-paper` swaps the entire theme cleanly without editing artwork files.

### Instantiation (`use:`) & Named Slots (`slots:`)
- A node with `type: use` references another component/template (`ref: ./components/header.toon` or `@ui/badge`), overrides parameters via `with:`, and optionally fills named `slots:` declared inside the template via `type: slot`.

---

## 6. Named Anchors (Sockets & Articulations)

Every node automatically provides 9 built-in bounding-box anchors (`top-left`, `top-center`, `top-right`, `center-left`, `center`, `center-right`, `bottom-left`, `bottom-center`, `bottom-right`), and may define custom **named anchors** in local coordinates (absolute or `%` of own bounds):

```toon
anchors:
  badge_pin: [92%, 18%]
  cta_socket: [50%, 100%]
```

### Connecting Elements to Anchors
Two explicit modes are supported:
1. **`pin` (position-only — ideal for layout):** aligns this node's local anchor (`self`, default `top-left`) to a target node's anchor (`target: header.cta_socket`) plus optional `offset: [dx, dy]`. Does **not** inherit target's rotation or scale.
2. **`attach` (rigid transform joint — ideal for components & articulated animation):** binds this node's local anchor (`self`, default `origin`) rigidly to a target node's anchor (`target: upper_arm.elbow`), inheriting target's world position, rotation, and scale. Local `rotate`/`scale` then pivot naturally around the attachment point!

- Anchor references across sibling/container boundaries follow explicit IDs (`<node_id>.<anchor_name>`).
- Circular `pin`/`attach` graphs are detected and rejected by `check` with full cycle diagnostics.

---

## 7. Concrete Reference Example: Parameterized Flyer

### `examples/flyer/project.toon`
```toon
// Flyer MVP project manifest
name: event-flyer-demo
version: 0.1.0

paths:
  art: art
  palettes: palettes
  styles: styles
  fonts: fonts

defaults:
  dpi: 96
  palette: @palettes/neon-night

deps:
  // Local or future remote Git dependencies go here
  // icons: ./vendor/icons

entries:
  default: @art/concert-flyer
```

### `examples/flyer/palettes/neon-night.toon`
```toon
// Color palette using TOON tabular syntax
kind: palette
colors[5]{id,value}:
  bg,#0f1021
  surface,#1b1e3b
  primary,#ff2e88
  accent,#00e5ff
  text,#f7f8fc
```

### `examples/flyer/fonts/typography.toon`
```toon
kind: font_collection
fonts[2]{id,source,family,weight}:
  display,system,DejaVu Sans,700
  body,system,DejaVu Sans,400
```
*(In real bundled projects, `source` can be `file` with a `path: assets/fonts/Inter-Bold.ttf` column; `system` triggers the cross-platform OS font scanner and emits a portability note/warning in strict `check`.)*

### `examples/flyer/art/components/badge.toon`
```toon
kind: component
params:
  label:
    type: String
    default: "LIVE"
  palette:
    type: Palette
    default: @project.palette
  width:
    type: Length
    default: 120px
  height:
    type: Length
    default: 40px

bounds:
  width: $width
  height: $height

anchors:
  mount: [50%, 50%]

nodes:
  - id: pill
    type: rect
    x: 0px
    y: 0px
    width: 100%
    height: 100%
    rx: 20px
    fill: $palette.primary
  - id: text
    type: text
    content: "${label}"
    font: @fonts/typography.display
    size: 16px
    fill: $palette.text
    pin:
      self: center
      target: pill.center
```

### `examples/flyer/art/templates/event-flyer.toon`
```toon
kind: template
params:
  title:
    type: String
  subtitle:
    type: String
    default: "Live Vector Night"
  date:
    type: String
  palette:
    type: Palette
    default: @project.palette

artboard:
  width: 148mm     // A5 width converted via DPI
  height: 210mm    // A5 height converted via DPI
  background: $palette.bg

nodes:
  - id: hero_card
    type: rect
    x: 8%
    y: 8%
    width: 84%
    height: 44%
    rx: 18px
    fill: $palette.surface
    stroke:
      color: "alpha($palette.accent, 0.35)"
      width: 2px
    anchors:
      badge_socket: [92%, 14%]
      title_anchor: [50%, 42%]
      subtitle_anchor: [50%, 64%]

  - id: badge_slot
    type: slot
    name: corner_badge
    attach:
      self: center
      target: hero_card.badge_socket

  - id: headline
    type: text
    content: "${title}"
    font: @fonts/typography.display
    size: 42px
    fill: $palette.text
    pin:
      self: center
      target: hero_card.title_anchor

  - id: subheadline
    type: text
    content: "${subtitle}"
    font: @fonts/typography.body
    size: 20px
    fill: $palette.accent
    pin:
      self: center
      target: hero_card.subtitle_anchor

  - id: footer_slot
    type: slot
    name: footer
    pin:
      self: bottom-center
      target: artboard.bottom-center
      offset: [0px, -12mm]
```

### `examples/flyer/art/concert-flyer.toon`
```toon
kind: scene
use: ./templates/event-flyer.toon
with:
  title: "CODELUSTRATOR LIVE"
  subtitle: "Vector Graphics as Code"
  date: "2026-12-31"
slots:
  corner_badge:
    - id: featured_badge
      type: use
      ref: ./components/badge.toon
      with:
        label: "A5 PRINT"
      rotate: -8deg
  footer:
    - id: date_label
      type: text
      content: "DEC 31 · OPEN SOURCE"
      font: @fonts/typography.display
      size: 18px
      fill: "$palette.accent"
```

## Acceptance Criteria

- [ ] Schema covers all MVP features: manifest, palettes, styles, fonts, units (`px`/`mm`/`cm`/`in`/`pt`/`%`), dual `path`, `params`/`use`/`with`/`slots`, and `pin`/`attach` named anchors.
- [ ] All sample `.toon` files in this spec are valid under the Stage 03 custom TOON parser grammar.
- [ ] Graduated into `docs/language.md` upon completion of Stages 03–06.
