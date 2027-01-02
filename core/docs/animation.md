# Animation Foundation (`core/ir/timeline.h`, `core/eval/animation.*`, `core/render/gif_exporter.cpp`)

**codlustrator** supports deterministic, declarative keyframe animation over the same multi-file scene graph, typed expressions, and rigid `attach` anchor kinematics used for static vector illustrations.

---

## 1. Timeline Schema (`.toon`)

A `kind: scene` or `kind: template` file may declare an optional top-level `timeline:` block:

```toon
timeline:
  duration: 2.0s
  loop: true
  tracks:
    - target: upper_arm.rotate
      keyframes[3]{time,value,ease}:
        0.0s,-20deg,"cubic(0.42, 0, 0.58, 1)"
        1.0s,-65deg,"cubic(0.42, 0, 0.58, 1)"
        2.0s,-20deg,linear

    - target: hand.fill
      keyframes[3]{time,value,ease}:
        0.0s,$palette.primary,ease-in-out
        1.0s,"lighten($palette.primary, 20%)",ease-in-out
        2.0s,$palette.primary,linear
```

### Schema Rules & Validation (`E217`)

- **`duration:`** Required non-negative time literal (`s` or `ms`, e.g. `2.0s`, `500ms`). Negative values emit `E217`.
- **`loop:`** Optional boolean (default `false`). When `true`, sampled times wrap modulo `duration`; when `false`, times clamp to `[0, duration]`.
- **`tracks:`** Sequence of track objects, each with:
  - `target: <node_id>.<property>` (must match a supported animatable property; otherwise `E217`).
  - `keyframes[N]{time,value,ease}:` (or `{time,value}` with default `linear` easing). Keyframe times must be monotonically non-decreasing (`E217` if out of order).
  - **Relative / additive animation (`$base`):** Keyframe `value` expressions may reference `$base` to evaluate relative to the node's statically evaluated (pre-timeline) value for that property — including values computed by `pattern` loop expressions and `pattern.overrides` (e.g. `"$base + 8deg"`, `"$base + 30px"`, `"lighten($base, 0.2)"`).
  - Because TOON tabular rows are comma-separated, any cell containing commas (such as `"cubic(0.42, 0, 0.58, 1)"` or `"lighten($palette.primary, 20%)"`) must be double-quoted.

### Animatable Properties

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

---

## 2. Easing Curves (`core/eval/animation.cpp`)

Each keyframe specifies the easing curve used on the interval from that keyframe to the next:

- `linear` — identity $f(u) = u$
- `step` — holds the start value until $u \ge 1$
- `ease-in` — cubic Bézier `(0.42, 0, 1, 1)`
- `ease-out` — cubic Bézier `(0, 0, 0.58, 1)`
- `ease-in-out` — cubic Bézier `(0.42, 0, 0.58, 1)`
- `cubic(x1, y1, x2, y2)` — arbitrary cubic Bézier with $x_1, x_2 \in [0, 1]$ (validated at load time; invalid curves emit `E217`)

Cubic Bézier timing $x(t) = u$ is solved deterministically using Newton-Raphson iteration with bisection fallback to guarantee convergence for steep slopes.

---

## 3. Articulated Rigs & `attach` Kinematics

Because `core/eval/` evaluates animated tracks **before** running the topological `pin`/`attach` anchor solver:
- Rotating or translating a parent segment (e.g., `upper_arm.rotate`) automatically updates its custom `anchors:` (`upper_arm.elbow`) in world space.
- Any downstream limb connected via `attach:` (`forearm` -> `upper_arm.elbow`, `hand` -> `forearm.wrist`) rigidly inherits the accumulated translation, rotation, and scale without any extra rigging runtime.
- Elements connected via `pin:` follow the anchor position without inheriting rotation/scale (useful for callouts and floating labels).

See [examples/rig/](../../examples/rig/art/waving-arm.toon) for a complete 3-segment waving arm demo.

---

## 4. Streaming Export (`core/render/gif_exporter.cpp`)

- **Animated GIF (`render_animation_to_gif`):** Streams frames one at a time (`frame_count = max(1, round(duration * fps))`) through `core/eval/` and `render_scene()` into ThorVG's vendored GIF encoder (`<tvgGifEncoder.h>`, strictly isolated inside `core/render/`). Writes to a sibling `.tmp.<pid>.gif` file and atomically renames on success (`E505` on encoder/IO failure). Memory stays $O(1)$ in frame count.
- **PNG Frame Sequence (`render_animation_to_frames`):** Evaluates and writes `frame_0001.png` .. `frame_NNNN.png` atomically into the target directory.
- **Storyboard Contact Sheet (`render_animation_storyboard`):** Samples `cols * rows` evenly spaced frames across `timeline.duration` onto a single PNG sheet with 1px cell borders and timestamp badges (`codlustrator render --storyboard 4x2`).
- **Single-Frame Inspection & Render:** `codlustrator inspect --time <t>` and `codlustrator render --time <t>` evaluate the exact scene pose at timestamp `t` (e.g. `0.5s`, `500ms`).
