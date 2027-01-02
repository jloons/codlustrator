# `.toon` Project & Vector Language Reference

This document describes the implemented **codlustrator** project layout and `.toon` schema.

---

## 1. Project Layout (`project.toon`)

A project is a directory with a root `project.toon` manifest:
- `paths:` configures project directories (defaults: `art`, `palettes`, `styles`, `brushes`, `fonts`, `assets`, `renders`).
- `defaults:` sets default `dpi` (default `96`) and active `palette` (e.g., `@palettes/neon-night`).
- `deps:` maps stable dependency aliases to local project directories (`flyerlib: ../flyer-lib`) or remote Git repositories by tag/commit (`brand: git:github.com/acme/brand-tokens@v1.0.0`, pinned in `codlustrator.lock` via `codlustrator deps sync`).
- `entries:` declares named entry scenes (e.g., `default: @art/concert-flyer`, `poster: @art/poster`), addressable by short name in `check`, `inspect`, and `render` (or compiled together via `render --all` into `<paths.renders>/`).

Inside schema directories (`palettes/`, `styles/`, `brushes/`, `fonts/`), files may define either a single entity (`kind: palette | style | brush | brush_group | font`) or a collection (`kind: style_collection | brush_collection | font_collection`). Graphic files under `art/` (`kind: scene | template | component`) may be organized in any nested folder hierarchy.

---

## 2. TOON Syntax Highlights

- **Comments:** `//` starts a line comment at line start (after indentation) or preceded by whitespace outside double quotes. Never conflicts with `#RRGGBB` hex colors or `https://...` URLs.
- **Indentation:** Spaces only (tabs rejected with `E101`).
- **Tabular arrays:** `colors[5]{id,value}:` followed by `5` comma-separated rows (strict row & column count validation).
- **Inline arrays & inline objects:** `[92%, 14%]` for coordinates/offsets, `{ color: $palette.accent, width: 2px }` for inline objects, and `- id: ...` for heterogeneous node lists.
- **Strict schema validation:** Unknown keys on any `.toon` object are rejected with `E220` (with contextual suggestions), and unknown `style:` references (`E311`), unknown `with:` parameters (`E406`), and invalid `timeline.tracks` targets (`E218`) fail `check` immediately.

---

## 3. Coordinates, Units & Expressions

- **Origin:** Top-left `(0, 0)`, `+X` right, `+Y` down; internal unit `px`.
- **Physical units:** `mm`, `cm`, `in`, `pt` converted via effective `dpi`.
- **Relative `%` & fractions:**
  - `x`, `width`, `rx` -> `%` of reference container `width`.
  - `y`, `height`, `ry` -> `%` of reference container `height`.
  - `r`, `stroke.width` -> `%` of normalized diagonal `sqrt(w^2 + h^2) / sqrt(2)` (so `radial.r: 50%` equals the center-to-edge radius).
  - Inside `anchors:` -> `%` of the element's own local bounding box.
  - **Shape positioning:** `(x, y)` on `rect`, `circle`, and `ellipse` specifies the **top-left** of the node's bounding box (`2r×2r` for `circle`, `2rx×2ry` for `ellipse`); use `pin: { self: center, ... }` or `x: cx - r` to center circles/ellipses.
  - **Exceptions:** Root `artboard` dimensions cannot use `%` (`E305`). Inside an unsized `group`, `%` resolves against the nearest bounded ancestor.
- **Pure expressions (`libs/expr/`):** `+`, `-`, `*`, `/`, `%` (modulo on `Number`, `E303` on zero), comparisons (`==`, `!=`, `<`, `<=`, `>`, `>=` returning `Bool`), literal-`0` additive identity with `Length`/`Angle` (`0 - $rx`, `0 - $ang`), unit-aware arithmetic (`50% - 16px`, `100% / 3`), variables (`$param`, `$palette.primary`, `$artboard.w`, `$parent.h`), refs (`@palettes/neon.accent`), constants (`pi`), math functions (`min`, `max`, `clamp`, `abs`, `round`, `floor`, `ceil`, `lerp`, `sin`, `cos`, `tan`, `sqrt`, `pow`, `atan2`), conditionals & cyclic selection (`if(cond, a, b)`, `choose(index, v0, v1, ...)`), color functions (`rgb`, `rgba`, `hsl`, `alpha`, `darken`, `lighten`, `mix`), direct `$var` refs, and `${...}` string interpolation (supported in `text.content`, `path.d`, `pattern.path`, `text.path`, `image.src`, `fill.src`, `stroke.brush`, `clip:`, `path.segments[].ref`, `deform[].guide`).

---

## 4. Primitives, Gradients & Paths

Supported node `type` values across three tiers:
- **Basic Primitives:** `rect`, `circle`, `ellipse`, `line`, `polygon`, `path`, `text`, `image`.
- **Structural Nodes:** `group`, `use`, `slot`.
- **Compound / Generative Nodes:** `pattern`, `polymesh`.

**Parametric Patterns (`type: pattern`):**
- Modes: `linear` (`count`, `step: [dx, dy]`), `polar` (`radius`, **either** `count` **or** `items`, `start_angle`, `sweep`, `align_rotation`), `grid` (`rows`, `cols`, `step: [dx, dy]`), `path` (`path`, **exactly one** of `count`, scalar `step: <Length>`, or explicit `offsets: [<Length|Percent>, ...]`, optional `spacing_ease:` for `count`/`step`, `start_offset`, `end_offset`, `align_rotation`), and data-driven `items` (`items[N]{...}:` binding `$item.<col>`; optionally combined with `path:` + `align_rotation`/`start_offset`/`end_offset` when every row provides either a `t` or `offset` column). Mode-incompatible and conflicting fields are rejected with `E222`.
- In `mode: path`, `end_offset` is an **absolute distance from the path start** (supporting `%` of arc length, e.g. `90%` or `"100% - 24px"`); `end_offset <= start_offset` with `count > 1` (or `step`) emits `W411`. `align_rotation` uses `0deg = +X` (tangent on `path`, `angle + 90deg` on `polar`).
- Child alignment: `align_origin: true` places each child's `origin` directly on the pattern point, and `anchor: <name>` places a specific built-in or custom child anchor on the pattern point (mutually exclusive `E222`; unknown anchor emits `E405`).
- Per-instance variables: `$i`, `$kept_i` (0-based compact index incrementing only for non-skipped instances), `$count`, `$t` (`i / (count - 1)`; normalized path position `s / total_length` for `offsets` and `items`+`path`), `$step_x`, `$step_y`, `$angle`, `$row`, `$col`, `$item.*` (`items` and `polar`).
- Generates real child nodes (`<pattern_id>.0`, `<pattern_id>.1`, ...) visible in `inspect --anchors`, targetable by `pin`/`attach` and `timeline.tracks`, supporting `skip: [...]`, `overrides: { ... }` (including `x`, `y`, `origin`, `rotate`, `scale`, `scale_x`, `scale_y`, `opacity`, `visible`, `fill`, `ref` on `use` prototypes, and `with`), deterministic organic jitter across all modes (`jitter_x`, `jitter_y`, `jitter_rotate`, `jitter_scale`, `seed` keyed independently by `(seed, $i, channel)`), and capped at `4096` instances (`E407`).

**Indexed Polygon Mesh (`type: polymesh`):**
- Shared `vertices[M]{id,x,y}:` table (full expressions) and N-gon `faces[N]{vertices,fill,stroke,opacity,style,id}:` with **space-separated** vertex IDs (`"v1 v2 v3"`, `>= 3` vertices per face; `E222` on duplicate/unknown vertices), inheriting node-level `style:` onto all faces (e.g. `stroke: { color: fill, width: 1.0px }` to seal anti-aliasing seams — increase slightly on dark backgrounds) and supporting watertight vertex animation (`<mesh_id>.vertices.<vid>.x` / `.y`).

**Typography & Curved Text-on-Path (`type: text` & `styles/`):**
- Multi-line layout: `text_align: left | center | right`, `max_width`, `max_height` (`codlustrator check --check-bounds` and `inspect --check-bounds` emit `W412`, or `E412` under `--strict`, when wrapped text overflows `max_height`), `wrap: none | word | character | smart | ellipsis` (defaults to `word` when `max_width` is set), `line_height` (bare `Number` multiplies native `hhea` line advance, default `1.0`; absolute `Length` like `24px`/`18pt`/`8mm` or font-relative `em` like `1.25em` sets explicit advance and animates cleanly across compatible units), `text_box: cap | ascent | tight` (default `cap`, shifting text upward by `hhea.ascent - OS/2.sCapHeight` so `y` aligns with capital tops while keeping `local_bounds` and anchors synchronized; `ascent` preserves raw ThorVG positioning; `tight` aligns with top ink), `letter_spacing` (**advance multiplier, default `1.0` = normal, NOT additive**), and `italic` (`true`/`false` or shear in `[0.0, 0.5]`), reusable via `styles/`.
- Glyph validation: `codlustrator check` and `inspect --check-bounds` check non-whitespace Unicode codepoints in evaluated `text.content` against each font's SFNT `cmap` (Format 12 full Unicode / Format 4 BMP), emitting `W311` (`E311` under `--strict`).
- Curved text (`path:`): places glyphs along any SVG path `d` string (including `A`/`a` arcs) or live `#path_id` reference with animatable `start_offset` (`%` of arc length or `px`), `text_align`, `side: left | right`, `path_overflow: clip | wrap | extend` (`clip` default for open paths, `wrap` default for closed `Z` paths), `text_baseline: alphabetic | middle | top | bottom` (default `alphabetic`), and animatable `baseline_offset` (positive shifts upward above the path; `%` resolves to font `size`; supports `$base` in keyframes; both inheritable via `styles/`).

**Transform Origin, Uniform Scale & Self-Fill Stroke:**
- `origin:` sets the local transform pivot for `rotate`/`scale`/`scale_x`/`scale_y` (any built-in anchor keyword, custom node/component anchor name from `anchors:`, `[ox, oy]` in `%`/`px`, or `$point_var`; default `origin`).
- `scale:` sets uniform proportional scaling (animatable; overridden per-axis by `scale_x`/`scale_y`).
- `stroke.color: fill` (inline or via `styles/`) inherits the node's resolved solid `fill` color (`E316` if no solid fill).
- **Advanced stroke controls & brush libraries (`brushes/`, `@std/brushes/*`):**
  - Native & extended controls (inheritable via `styles/`): `miter_limit` (default `4.0`), `order: over | under` (default `over`), `align: center | inside | outside | left | right` (default `center`), and animatable `trim_start` / `trim_end` (`0%`–`100%` or `px`, slicing standard strokes without trimming `fill` and slicing expanded ribbons by arc length; emits `W414` on `text` and when combining `dash` with `brush`).
  - Vector brush references: `brush: @std/brushes/<id> | @brushes/<id> | @<dep>/brushes/<id>` pointing to a `brush` (`width_profile`, `calligraphic`, or `art_brush` with `body_mode: stretch | repeat`) or a `brush_group`.
  - Deterministic & expression selection: `brush_seed` (default `0`) selects organically from `variants:` / `brush_group` members using a flicker-free hash of the node's qualified ID; `brush_variant` and `brush_index` accept expressions (`$i`, `$t`, `$time`, `params:`, e.g. `"floor($time * 8)"` for animated line boil).
  - Canonical taxonomy: `medium:` (`ink`, `pen`, `marker`, `pencil`, `charcoal`, `paint`, `pastel`, `geometric`) and `tags:` (`anime`, `manga`, `comic`, `cartoon`, `painterly`, `sketch`, `editorial`, `calligraphy`, `tapered`, `organic`, `textured`, `clean`, `bold`, `fine`, `line-boil`; declare local extras via `custom_tags:`). Discover all available brushes and `custom_tags` via `codlustrator brushes [--tag <tag>]` and schema fields via `codlustrator schema brush`.

**Gradients (`fill`, `artboard.background`, `styles/`, and `stroke.color`):**
- Native multi-stop gradients (`stops[N]{offset,color}:`, `spread: pad | reflect | repeat`):
  - `type: linear` (`angle:` or `from: [x1, y1]` + `to: [x2, y2]`)
  - `type: radial` (`center: [cx, cy]`, scalar `r` **or** mutually exclusive elliptical `rx` + `ry` with optional `angle`, optional `focal: [fx, fy]`, `fr`)
  - `type: conic` (`center: [cx, cy]`, `angle`)
- 2D node gradients (`fill`, `artboard.background`, `text`, `styles/`):
  - `type: freeform` (`power`, optional `background`, `points[N]{x,y,color,weight,radius}:`)
  - `type: mesh` (`rows`, `cols`, `interpolation: smooth | linear`, `points[R*C]{x,y,color}:`)
- Gradient sub-properties (`fill.angle`, `fill.stops[i].color/offset`, `fill.points[i].color/x/y/weight`, `fill.center.x/y`, `fill.r`, `fill.rx`, `fill.ry`, `fill.focal.x/y`, `stroke.color.stops[i].*`) are animatable in `timeline.tracks`.

**Images, Shape Image Frames & Dashed Strokes:**
- **Asset references:** `@assets/<path>` (or `@<dep>/assets/<path>`) resolves media files (`PNG`, `JPEG`, `SVG`) strictly inside the owning project's `assets/` directory (`E315` if missing, `E321` on path escape).
- **Standalone `type: image`:** supports `src`, optional `width`/`height` (specifying only one axis automatically preserves the natural aspect ratio; omitting both uses natural pixel size), `fit: contain | cover | stretch`, `align: [ax, ay]`, and `filter: bilinear | nearest`.
- **Image-filled vector frames (`fill: { type: image, src: @assets/..., fit: cover, align: [50%, 50%], offset: [0px, 0px], scale: 1.0, rotate: 0deg, filter: bilinear }`):** works on any shape (`rect`, `circle`, `ellipse`, `polygon`, `path`) and `text`, automatically clipping to the shape and rendering borders (`stroke`, including `dash: [len, gap, ...]` and `dash_offset`) cleanly on top. `fill.offset_x`, `fill.offset_y`, `fill.scale`, `fill.rotate`, and `stroke.dash_offset` are animatable.

- **Compound path fill rule (`fill_rule:`):** `type: path` (and `styles/`) accepts `fill_rule: nonzero | evenodd` (default `nonzero`), enabling clean cutouts and holes inside multi-subpath contours (preserved across `deform:` and `clip: #node_id`).
- **Procedural pattern fills (`fill`, `artboard.background`, `text`, `styles/`, `pattern.overrides`, `polymesh`):**
  - `type: halftone` (manga screentones & Ben-Day dots): `color`, optional `background`, `spacing` (default `8px`), `angle` (`45deg`), `shape: circle | diamond | square`, uniform `radius` (`%` resolves against `spacing`, default `25%`) **or** linear/radial fade (`radius_from` + `radius_to`, `fade: linear | radial`, `fade_angle`/`from`+`to` or `center`/`fade_r`).
  - `type: hatch` (comic parallel / cross-hatching): `color`, optional `background`, `spacing` (`8px`), `line_width` (`1.5px`), `angle` (`45deg`), optional `cross_angle`, deterministic `jitter` + `seed`.
  - Rejected on `stroke.color` with `E221`. Sub-properties (`fill.angle`, `fill.spacing`, `fill.radius`, `fill.radius_from`, `fill.radius_to`, `fill.fade_angle`, `fill.line_width`, `fill.cross_angle`, `fill.color`, `fill.background`) are animatable.

**Clipping, Masking, Blend Modes & Visual Effects:**
- **Artboard bleed clipping:** `artboard:` accepts optional `clip: true | false` (default `false`); when `true`, elements intentionally bleeding past the artboard edge are treated as clipped by `--check-bounds` (suppressing `W410` without needing a root wrapper `group`).
- **Group bounds clipping:** `type: group` accepts `rx`, `ry`, and `clip: true` to clip children to its rounded rectangle bounds.
- **Structured & live reference `clip:`:** any node accepts either an inline shape `clip: { type: rect|circle|ellipse|polygon|path, ... }` (in node-local space) or a live reference `clip: #<node_path>` (e.g., `clip: #hair_base`, `clip: #character.skin_base`) clipping strictly to the target's evaluated world-space fill silhouette (tracking Stage 18 transforms, animations, and deformers; updates `inspect` clipped `world_bounds`; rejects unknown targets `E405`, non-shape targets `E222`, and cycles `E404`). Pair with a Stage 18 `segments: [{ ref: "#hair_base" }]` outline path above shading groups to keep ink strokes crisp over cel-shading.
- **Alpha & luminance `mask:`:** any node accepts `mask: { method: alpha | inv-alpha | luma | inv-luma | add | subtract | intersect | difference | lighten | darken, node: { ... } }` (supports shapes, gradients, text, images, and groups).
- **Blend modes (`blend:`):** `normal`, `multiply`, `screen`, `overlay`, `darken`, `lighten`, `color-dodge`, `color-burn`, `hard-light`, `soft-light`, `difference`, `exclusion`, `hue`, `saturation`, `color`, `luminosity`, `add` (also inheritable via `styles/`).
- **Visual `effects:` stack** (applied in declaration order; also inheritable via `styles/`; animatable via `effects[i].*`):
  - `drop_shadow` (`color`, `opacity`, `offset: [dx, dy]` or `angle`/`distance`, `blur`, `quality`)
  - `inner_shadow` (`color`, `opacity`, `offset: [dx, dy]` or `angle`/`distance`, `blur`, `quality`)
  - `outer_glow` (`color` or `self`, `opacity`, `blur`, `quality`)
  - `inner_glow` (`color`, `opacity`, `blur`, `quality`)
  - `blur` (`sigma`, `direction: both | horizontal | vertical`, `quality`)
  - `grain` (`amount` `0..1`, `scale` `> 0`, `monochrome: true | false`, `blend: overlay | soft-light | multiply`, deterministic animatable `seed`; alpha-masked so transparent backgrounds stay untouched)
- **Parametric paths, composed segments & live `#path_id` curves:**
  - `type: path` supports four mutually exclusive geometry modes (`E212` if mixed): `d:`, `commands:`, `points[N]{id,x,y,in_x,in_y,out_x,out_y}:` (`curve: smooth | polyline`, `closed: true | false`, centripetal Catmull-Rom C1 tangents with optional relative handle overrides `in_*`/`out_*`, animatable via `points.<pid>.*`), and `segments:` (`ref`, `reverse`, `range: [start, end]`, `closed: true | false`) for watertight shared curved contours.
  - `#<node_path>` live curve references work in `pattern.path`, `text.path`, `path.segments[].ref`, and `deform[].guide`, evaluating referenced paths at `time_sec` (including point animations and deformers) with `E404` cycle detection.
  - Read-only `$time` (seconds) and `$progress` (`0..1` normalized timeline phase) are exposed in all expressions.
- **Composable vector `deform:` stack** (on `path`, `rect`, `circle`, `ellipse`, `line`, `polygon`, `polymesh`, `group`, `use`, `pattern`; applied sequentially in node-local space with `<= 0.25px` adaptive cubic subdivision, supporting nested deformers and deformed patterns bottom-up):
  - 1D: `sway`, `wave`, `bend`, `bulge`, `taper`, `twist`, `skew`.
  - 2D: `roughen` (deterministic seeded gradient noise), `lattice` (2D FFD control grid, `smooth` bicubic Catmull-Rom or `linear`), `pins` (Moving Least Squares Puppet Warp).
  - Curve-guided 2D: `spine` (`guide: #path_id`, `rest_axis: x|y`, `stretch: false|true`).

---

## 5. Composition, Templates, Slots & Theming

- **`params:`** declares typed inputs (`Length`, `Number`, `String`, `Color`, `Bool`, `Palette`, `Font`, `Style`, `Brush`) with optional `default:`.
- **`bounds: auto` & component diagnostics:** `kind: component` accepts `bounds: auto` (in addition to `{ width, height }`) to derive local bounds tightly from evaluated child geometry. `check` / evaluation emit `W415` (`E415` under `--strict`) for unreferenced `params:` and `W416` (`E416` under `--strict`) for custom `anchors:` differing from built-in anchors solely by `_` vs `-` (e.g., `bottom_center` vs `bottom-center`).
- **`vars:`** declares sequential graphic-local computed constants: typed scalars, `[x, y]` points, and quoted static or interpolated strings (such as reusable SVG paths `vine_d: "M 10 20 C ..."` or `"M 0 ${$y0} L 100 ${$y1}"`, usable via `$var` in `path.d`, `pattern.path`, `text.path`, and `text.content`; unquoted broken expressions still fail strictly with `E300`/`E301`). Parameter-derived `vars:` are evaluated before `artboard:`/`bounds:` (so `bounds: { width: $d }` works), while `%` and `$artboard.*`-dependent `vars:` resolve right after `artboard:`/`bounds:`. Point vars (`$v_neck`) work directly in `polygon.points`, `anchors:`, `offset:`, `origin:`, and as `$v_neck.x` / `$v_neck.y` in expressions.
- **`use:` / `with:` / `slots:`** instantiates components or templates (either as a top-level scene delegating to a template or via a `type: use` node), passing parameter overrides and injecting child nodes into named `type: slot` placeholders.
- **Imports:** `@palettes/<id>`, `@styles/<id>`, `@brushes/<id>`, `@std/brushes/<id>`, `@fonts/<id>`, `@assets/<path>`, `@art/<path>`, `@<dep_alias>/...`, and relative `./` / `../` inside `art/` (root traversal escapes rejected with `E321`).

### Minimal Examples

```toon
name: sample-project
version: 0.1.0

paths:
  art: art
  palettes: palettes
  styles: styles
  brushes: brushes
  fonts: fonts
  assets: assets
  renders: renders

defaults:
  dpi: 96
  palette: @palettes/default

entries:
  default: @art/main
```

```toon
kind: scene
artboard:
  width: 400px
  height: 300px
  background: #141824
nodes:
  - id: dot_bg
    type: rect
    width: 100%
    height: 100%
    fill:
      type: halftone
      color: #2b3556
      spacing: 10px
      radius_from: 42%
      radius_to: 8%
      fade_angle: 90deg
  - id: wave_ribbon
    type: path
    curve: smooth
    closed: false
    points[3]{id,x,y}:
      p0,40px,150px
      p1,200px,80px
      p2,360px,180px
    stroke:
      brush: @std/brushes/gpen
      width: 4px
      color: #38e8ff
```

---

## 6. Named Anchors (`pin` & `attach`)

Every node provides 10 built-in anchors (`origin`, `top-left`, `top-center`, `top-right`, `center-left`, `center`, `center-right`, `bottom-left`, `bottom-center`, `bottom-right`) plus custom `anchors: { name: [x, y] }`.
- **Global cross-subtree targeting:** `artboard.<anchor>` is valid at any nesting depth; unqualified targets resolve lexically upward through enclosing ancestor scopes; qualified paths (`<group>.<child>.<anchor>`) resolve downward into subtrees.
- **`pin` (position-only):** aligns `self` anchor to `<target>.<anchor>` `+ offset` without inheriting target's rotation or scale (ideal for layout).
- **`attach` (rigid joint):** inherits target's full world position, rotation, and scale at `<target>.<anchor>` (ideal for components and articulated animation rigs).
- Circular anchor dependencies across any subtree depth are rejected with `E404` reporting the full cycle.

---

## 7. Timelines & Keyframe Animation

A `kind: scene` or `kind: template` file may include a `timeline:` block specifying `duration` (`s`/`ms`), `loop` (`true`/`false`), and `tracks` targeting `<node_id>.<property>` with `keyframes[N]{time,value,ease}:` tables (`linear`, `step`, `ease-in`, `ease-out`, `ease-in-out`, or `"cubic(x1, y1, x2, y2)"`). Invalid timeline definitions emit `E217`; unknown targets or unsupported properties emit `E218`.

<!-- BEGIN GENERATED: ANIMATABLE_REFERENCE -->
| Category | Target Properties (Timeline Tracks) | Interpolation |
| --- | --- | --- |
| Transform & Opacity | `x`, `y`, `rotate`, `scale`, `scale_x`, `scale_y`, `opacity` | Linear in resolved `px` / degrees / scalar after easing |
| Geometry | `width`, `height`, `rx`, `ry`, `r` | Linear in resolved `px` after easing |
| Stroke | `stroke.color`, `stroke.width`, `stroke.dash_offset`, `stroke.trim_start`, `stroke.trim_end` | RGBA color / resolved `px` or `%` after easing |
| Text | `line_height`, `letter_spacing`, `start_offset`, `baseline_offset` | Resolved `px` / scalar after easing |
| Solid & Gradient Paint | `fill`, `fill.angle`, `fill.from.x/y`, `fill.to.x/y`, `fill.center.x/y`, `fill.r`, `fill.rx`, `fill.ry`, `fill.fr`, `fill.focal.x/y`, `fill.stops[i].offset`, `fill.stops[i].color`, `fill.points[i].x`, `fill.points[i].y`, `fill.points[i].color`, `fill.points[i].weight`, `stroke.color.<angle/from/to/center/r/rx/ry/focal/fr/stops[i].*>` | RGBA color / resolved `px` / degrees / scalar |
| Image Fill | `fill.offset_x`, `fill.offset_y`, `fill.scale`, `fill.rotate` (offset sub-targets for static `offset: [dx, dy]`) | Resolved `px` / scalar / degrees |
| Procedural Fills (`halftone`, `hatch`) | `fill.color`, `fill.background`, `fill.spacing`, `fill.angle`, `fill.radius`, `fill.radius_from`, `fill.radius_to`, `fill.fade_angle`, `fill.line_width`, `fill.cross_angle` | Resolved `px` / `%` (of `spacing`) / degrees / RGBA |
| Effects | `effects[i].color`, `effects[i].opacity`, `effects[i].angle`, `effects[i].distance`, `effects[i].blur`, `effects[i].sigma`, `effects[i].offset_x`, `effects[i].offset_y`, `effects[i].amount`, `effects[i].scale`, `effects[i].seed` (offset sub-targets for static `offset: [dx, dy]`) | Resolved `px` / scalar / RGBA / degrees / int |
| Patterns (`pattern`) | `radius`, `start_angle`, `sweep`, `start_offset`, `end_offset`, `step_x`, `step_y`, `<pattern_id>.<index>.<prop>` (step sub-targets for static `step: [dx, dy]`) | Resolved `px` / degrees / per-instance property |
| PolyMesh (`polymesh`) | `vertices.<vid>.x`, `vertices.<vid>.y` | Watertight shared vertex `px` coordinates |
| Path Points (`path`) | `points.<pid>.x`, `points.<pid>.y`, `points.<pid>.in_x`, `points.<pid>.in_y`, `points.<pid>.out_x`, `points.<pid>.out_y` | Control point & relative handle `px` coordinates |
| Deformers (`deform`) | `deform[i].amplitude`, `deform[i].power`, `deform[i].frequency`, `deform[i].phase`, `deform[i].angle`, `deform[i].amount`, `deform[i].center`, `deform[i].detail`, `deform[i].points.<pid>.x`, `deform[i].points.<pid>.y`, `deform[i].pins.<pid>.x`, `deform[i].pins.<pid>.y`, `deform[i].pins.<pid>.rotate` | Resolved `px` / degrees / scalar after easing |
<!-- END GENERATED: ANIMATABLE_REFERENCE -->

See [core/docs/animation.md](../core/docs/animation.md), [examples/flyer/](../examples/flyer/project.toon), and [examples/rig/](../examples/rig/project.toon) for complete end-to-end projects.

---

## 8. Auto-Generated Schema Reference

Run `codlustrator schema [topic]` on the CLI for full per-field tables.

<!-- BEGIN GENERATED: SCHEMA_REFERENCE -->
- **Entity `kind`s:** `palette`, `style`, `style_collection`, `brush`, `brush_collection`, `brush_group`, `font`, `font_collection`, `scene`, `template`, `component`
- **`ParamType`s:** `Length`, `Number`, `String`, `Color`, `Bool`, `Palette`, `Font`, `Style`, `Brush`
- **Node `type`s:** `rect`, `circle`, `ellipse`, `line`, `polygon`, `path`, `text`, `image`, `group`, `use`, `slot`, `pattern`, `polymesh`
- **Gradient types:** `linear`, `radial`, `conic`, `freeform`, `mesh`
- **Procedural fill types:** `image`, `halftone`, `hatch`
- **Effect types:** `drop_shadow`, `inner_shadow`, `outer_glow`, `inner_glow`, `blur`, `grain`
- **Deformer types:** `sway`, `wave`, `bend`, `bulge`, `taper`, `twist`, `skew`, `roughen`, `lattice`, `pins`, `spine`
- **Mask methods:** `alpha`, `inv-alpha`, `luma`, `inv-luma`, `add`, `subtract`, `intersect`, `difference`, `lighten`, `darken`
- **Blend modes:** `normal`, `multiply`, `screen`, `overlay`, `darken`, `lighten`, `color-dodge`, `color-burn`, `hard-light`, `soft-light`, `difference`, `exclusion`, `hue`, `saturation`, `color`, `luminosity`, `add`
- **Brush `medium`s:** `ink`, `pen`, `marker`, `pencil`, `charcoal`, `paint`, `pastel`, `geometric`
- **Brush `tags`:** `anime`, `manga`, `comic`, `cartoon`, `painterly`, `sketch`, `editorial`, `calligraphy`, `tapered`, `organic`, `textured`, `clean`, `bold`, `fine`, `line-boil`
- **Built-in `@std/brushes/*`:** `taper`, `taper_in`, `taper_out`, `gpen`, `marupen`, `monoline_soft`, `brush_pen`, `ink_rough`, `dry_brush`, `calligraphy_45`, `calligraphy_30`, `marker`, `cartoon_boil`, `charcoal_fine`, `charcoal_broad`, `flat_bristle`, `soft_pastel`
- **Expression functions:** `abs`, `round`, `floor`, `ceil`, `min`, `max`, `clamp`, `lerp`, `sin`, `cos`, `tan`, `sqrt`, `pow`, `atan2`, `if`, `choose`, `rgb`, `rgba`, `hsl`, `alpha`, `darken`, `lighten`, `mix`

| Node Type | Fields |
| --- | --- |
| `rect` | `id`, `type`, `x`, `y`, `origin`, `rotate`, `scale`, `scale_x`, `scale_y`, `opacity`, `visible`, `style`, `clip`, `mask`, `effects`, `blend`, `anchors`, `pin`, `attach`, `width`, `height`, `rx`, `ry`, `fill`, `stroke`, `deform` |
| `circle` | `id`, `type`, `x`, `y`, `origin`, `rotate`, `scale`, `scale_x`, `scale_y`, `opacity`, `visible`, `style`, `clip`, `mask`, `effects`, `blend`, `anchors`, `pin`, `attach`, `r`, `fill`, `stroke`, `deform` |
| `ellipse` | `id`, `type`, `x`, `y`, `origin`, `rotate`, `scale`, `scale_x`, `scale_y`, `opacity`, `visible`, `style`, `clip`, `mask`, `effects`, `blend`, `anchors`, `pin`, `attach`, `rx`, `ry`, `fill`, `stroke`, `deform` |
| `line` | `id`, `type`, `x`, `y`, `origin`, `rotate`, `scale`, `scale_x`, `scale_y`, `opacity`, `visible`, `style`, `clip`, `mask`, `effects`, `blend`, `anchors`, `pin`, `attach`, `x1`, `y1`, `x2`, `y2`, `stroke`, `deform` |
| `polygon` | `id`, `type`, `x`, `y`, `origin`, `rotate`, `scale`, `scale_x`, `scale_y`, `opacity`, `visible`, `style`, `clip`, `mask`, `effects`, `blend`, `anchors`, `pin`, `attach`, `points`, `fill`, `stroke`, `deform` |
| `path` | `id`, `type`, `x`, `y`, `origin`, `rotate`, `scale`, `scale_x`, `scale_y`, `opacity`, `visible`, `style`, `clip`, `mask`, `effects`, `blend`, `anchors`, `pin`, `attach`, `d`, `commands`, `points`, `curve`, `closed`, `segments`, `fill_rule`, `fill`, `stroke`, `deform` |
| `text` | `id`, `type`, `x`, `y`, `origin`, `rotate`, `scale`, `scale_x`, `scale_y`, `opacity`, `visible`, `style`, `clip`, `mask`, `effects`, `blend`, `anchors`, `pin`, `attach`, `content`, `font`, `size`, `fill`, `stroke`, `text_align`, `max_width`, `max_height`, `wrap`, `line_height`, `letter_spacing`, `italic`, `path`, `start_offset`, `side`, `path_overflow`, `text_baseline`, `baseline_offset`, `text_box` |
| `image` | `id`, `type`, `x`, `y`, `origin`, `rotate`, `scale`, `scale_x`, `scale_y`, `opacity`, `visible`, `style`, `clip`, `mask`, `effects`, `blend`, `anchors`, `pin`, `attach`, `src`, `width`, `height`, `fit`, `align`, `filter` |
| `group` | `id`, `type`, `x`, `y`, `origin`, `rotate`, `scale`, `scale_x`, `scale_y`, `opacity`, `visible`, `style`, `clip`, `mask`, `effects`, `blend`, `anchors`, `pin`, `attach`, `width`, `height`, `rx`, `ry`, `nodes`, `deform` |
| `use` | `id`, `type`, `x`, `y`, `origin`, `rotate`, `scale`, `scale_x`, `scale_y`, `opacity`, `visible`, `style`, `clip`, `mask`, `effects`, `blend`, `anchors`, `pin`, `attach`, `ref`, `with`, `slots`, `deform` |
| `slot` | `id`, `type`, `x`, `y`, `origin`, `rotate`, `scale`, `scale_x`, `scale_y`, `opacity`, `visible`, `style`, `clip`, `mask`, `effects`, `blend`, `anchors`, `pin`, `attach`, `name`, `nodes` |
| `pattern` | `id`, `type`, `x`, `y`, `origin`, `rotate`, `scale`, `scale_x`, `scale_y`, `opacity`, `visible`, `style`, `clip`, `mask`, `effects`, `blend`, `anchors`, `pin`, `attach`, `mode`, `count`, `step`, `offsets`, `spacing_ease`, `radius`, `start_angle`, `sweep`, `rows`, `cols`, `path`, `start_offset`, `end_offset`, `align_rotation`, `align_origin`, `anchor`, `items`, `skip`, `overrides`, `jitter_x`, `jitter_y`, `jitter_rotate`, `jitter_scale`, `seed`, `node`, `deform` |
| `polymesh` | `id`, `type`, `x`, `y`, `origin`, `rotate`, `scale`, `scale_x`, `scale_y`, `opacity`, `visible`, `style`, `clip`, `mask`, `effects`, `blend`, `anchors`, `pin`, `attach`, `vertices`, `faces`, `deform` |
<!-- END GENERATED: SCHEMA_REFERENCE -->

### Sub-Objects & Enums (Auto-Generated)

<!-- BEGIN GENERATED: SUBSCHEMA_REFERENCE -->
| Sub-Object | Fields |
| --- | --- |
| `project.toon` | `name`, `version`, `paths`, `defaults`, `deps`, `entries` |
| `project.paths` | `art`, `palettes`, `styles`, `brushes`, `fonts`, `assets`, `renders` |
| `project.defaults` | `dpi`, `palette` |
| `artboard` | `width`, `height`, `background`, `clip` |
| `bounds` | `width`, `height` |
| `param` | `type`, `default` |
| `pin / attach` | `self`, `target`, `offset` |
| `style` | `kind`, `fill`, `fill_rule`, `stroke`, `stroke.color`, `stroke.width`, `stroke.cap`, `stroke.join`, `stroke.dash_offset`, `stroke.miter_limit`, `stroke.order`, `stroke.align`, `stroke.trim_start`, `stroke.trim_end`, `stroke.brush`, `stroke.brush_seed`, `stroke.brush_variant`, `stroke.brush_index`, `opacity`, `font`, `size`, `text_align`, `wrap`, `line_height`, `letter_spacing`, `italic`, `text_baseline`, `baseline_offset`, `text_box`, `effects`, `blend` |
| `stroke` | `color`, `width`, `cap`, `join`, `dash`, `dash_offset`, `miter_limit`, `order`, `align`, `trim_start`, `trim_end`, `brush`, `brush_seed`, `brush_variant`, `brush_index` |
| `brush` | `kind`, `type`, `medium`, `tags`, `custom_tags`, `recommended_width`, `description`, `variants`, `profile`, `interpolation`, `nib_angle`, `roundness`, `silhouette`, `body_mode`, `cap_start`, `cap_end`, `grain_scale` |
| `brush.variants[]` | `profile`, `interpolation`, `nib_angle`, `roundness`, `silhouette`, `body_mode`, `cap_start`, `cap_end`, `grain_scale` |
| `brush_group` | `kind`, `brushes`, `medium`, `tags`, `custom_tags`, `recommended_width`, `description` |
| `font` | `kind`, `source`, `path`, `family`, `weight`, `italic` |
| `fill: linear` | `type`, `angle`, `from`, `to`, `spread`, `stops` |
| `fill: radial` | `type`, `center`, `r`, `rx`, `ry`, `angle`, `focal`, `fr`, `spread`, `stops` |
| `fill: conic` | `type`, `center`, `angle`, `stops` |
| `stops[]` | `offset`, `color` |
| `fill: freeform` | `type`, `power`, `background`, `points` |
| `freeform.points[]` | `x`, `y`, `color`, `weight`, `radius` |
| `fill: mesh` | `type`, `rows`, `cols`, `interpolation`, `points` |
| `mesh.points[]` | `x`, `y`, `color` |
| `fill: image` | `type`, `src`, `fit`, `align`, `offset`, `scale`, `rotate`, `filter` |
| `fill: halftone` | `type`, `color`, `background`, `spacing`, `angle`, `shape`, `radius`, `radius_from`, `radius_to`, `fade`, `fade_angle`, `from`, `to`, `center`, `fade_r` |
| `fill: hatch` | `type`, `color`, `background`, `spacing`, `line_width`, `angle`, `cross_angle`, `jitter`, `seed` |
| `mask` | `method`, `node` |
| `effect: drop_shadow` | `type`, `color`, `opacity`, `offset`, `angle`, `distance`, `blur`, `quality` |
| `effect: inner_shadow` | `type`, `color`, `opacity`, `offset`, `angle`, `distance`, `blur`, `quality` |
| `effect: outer_glow` | `type`, `color`, `opacity`, `blur`, `quality` |
| `effect: inner_glow` | `type`, `color`, `opacity`, `blur`, `quality` |
| `effect: blur` | `type`, `sigma`, `direction`, `quality` |
| `effect: grain` | `type`, `amount`, `scale`, `monochrome`, `blend`, `seed` |
| `deform: sway` | `type`, `amplitude`, `anchor`, `axis`, `power` |
| `deform: wave` | `type`, `amplitude`, `frequency`, `phase`, `fade`, `axis` |
| `deform: bend` | `type`, `angle`, `axis`, `anchor` |
| `deform: bulge` | `type`, `amount`, `axis`, `center` |
| `deform: taper` | `type`, `amount`, `axis`, `anchor`, `center` |
| `deform: twist` | `type`, `angle`, `axis`, `anchor` |
| `deform: skew` | `type`, `angle`, `axis`, `anchor` |
| `deform: roughen` | `type`, `amount`, `detail`, `seed` |
| `deform: lattice` | `type`, `rows`, `cols`, `interpolation`, `points` |
| `lattice.points[]` | `id`, `x`, `y` |
| `deform: pins` | `type`, `pins` |
| `pins.pins[]` | `id`, `rest_x`, `rest_y`, `x`, `y`, `radius`, `weight`, `rotate` |
| `deform: spine` | `type`, `guide`, `rest_axis`, `stretch` |
| `path.commands[]` | `op`, `x1`, `y1`, `x2`, `y2`, `x`, `y` |
| `path.points[]` | `id`, `x`, `y`, `point`, `in_x`, `in_y`, `out_x`, `out_y` |
| `path.segments[]` | `ref`, `reverse`, `range` |
| `pattern.overrides` | `x`, `y`, `origin`, `rotate`, `scale`, `scale_x`, `scale_y`, `opacity`, `visible`, `fill`, `ref`, `with` |
| `polymesh.vertices[]` | `id`, `x`, `y` |
| `polymesh.faces[]` | `vertices`, `fill`, `stroke`, `stroke.color`, `stroke.width`, `stroke.cap`, `stroke.join`, `stroke.dash_offset`, `stroke.miter_limit`, `stroke.order`, `stroke.align`, `stroke.trim_start`, `stroke.trim_end`, `stroke.brush`, `stroke.brush_seed`, `stroke.brush_variant`, `stroke.brush_index`, `opacity`, `style`, `id` |
| `timeline` | `duration`, `loop`, `tracks` |
| `timeline.tracks[]` | `target`, `keyframes` |
| `keyframes[]` | `time`, `value`, `ease` |

| Enum / Field | Values |
| --- | --- |
| `text_align` | `left`, `center`, `right` |
| `text.wrap` | `none`, `word`, `character`, `smart`, `ellipsis` |
| `text.text_box` | `cap`, `ascent`, `tight` |
| `text.side` | `left`, `right` |
| `text.path_overflow` | `clip`, `wrap`, `extend` |
| `text.text_baseline` | `alphabetic`, `middle`, `top`, `bottom` |
| `stroke.order` | `over`, `under` |
| `stroke.align` | `center`, `inside`, `outside`, `left`, `right` |
| `path.fill_rule` | `nonzero`, `evenodd` |
| `path.curve` | `smooth`, `polyline` |
| `gradient.spread` | `pad`, `reflect`, `repeat` |
| `mesh.interpolation` | `smooth`, `linear` |
| `image.fit` | `contain`, `cover`, `stretch` |
| `image.filter` | `bilinear`, `nearest` |
| `halftone.shape` | `circle`, `diamond`, `square` |
| `halftone.fade` | `linear`, `radial` |
| `blur.direction` | `both`, `horizontal`, `vertical` |
| `grain.blend` | `overlay`, `soft-light`, `multiply` |
| `brush.type` | `width_profile`, `calligraphic`, `art_brush` |
| `brush.interpolation` | `smooth`, `linear` |
| `art_brush.body_mode` | `stretch`, `repeat` |
| `pattern.mode` | `linear`, `polar`, `grid`, `path`, `items` |
| `deform.anchor` | `start`, `center`, `end` |
| `deform.axis` | `x`, `y`, `normal` |
| `deform.rest_axis` | `x`, `y` |
| `deform.fade` | `none`, `start`, `end`, `both` |
| `deform.interpolation` | `smooth`, `linear` |
| `font.source` | `file`, `system` |
<!-- END GENERATED: SUBSCHEMA_REFERENCE -->
