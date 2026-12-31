# Stage 08 — Animation Foundation (Timelines, Keyframes & Articulated Rigs)

## Purpose

Activate the animation capabilities prepared in the IR and `EvalContext.time_sec` since Stage 03—supporting timeline keyframes, cubic Bézier easing, parameterized/themeable animations, articulated multi-limb rigging via `attach` anchors, and GIF / PNG-sequence export via ThorVG.

---

## 1. Animation Data Model (Built on Existing IR)

Because Stage 03 already models visual properties as `EvaluableProp<T>` and `EvalContext` carries continuous `time_sec` (`double`), animation requires **zero structural rewrite** of the scene graph or renderer:

### Timeline Schema in `.toon`
A scene or component may declare a `timeline:` block (or separate `animations/<id>.toon` files referenced by ID):
```toon
timeline:
  duration: 2.5s
  loop: true
  tracks:
    - target: featured_badge.rotate
      keyframes[3]{time,value,ease}:
        0.0s,-8deg,ease-in-out
        1.25s,6deg,ease-in-out
        2.5s,-8deg,linear
    - target: upper_arm.rotate
      keyframes[3]{time,value,ease}:
        0.0s,-20deg,cubic(0.42, 0, 0.58, 1)
        1.25s,35deg,cubic(0.42, 0, 0.58, 1)
        2.5s,-20deg,linear
```

### Supported Features
- **Continuous time (`double` seconds):** Frame-rate independent; `fps` is chosen at export/sampling time (`--fps 30`, `--fps 60`).
- **Interpolatable types:** `Number`, `Length`, `Angle`, `Color` (perceptual/RGBA interpolation), and `Point`/`Path` vertex lists (for matching TOON command tables).
- **Easing curves:** Built-in presets (`linear`, `ease-in`, `ease-out`, `ease-in-out`, `step`) plus custom `cubic(x1, y1, x2, y2)` Bézier timing functions.
- **Parameterized animations:** Keyframe values can themselves be expressions referencing `$params` or `$palette` colors (e.g., pulsing from `$palette.primary` to `lighten($palette.primary, 20%)`).
- **Articulated 2D rigging out of the box:** Because `attach` links propagate rigid parent transforms (Stage 04), animating `upper_arm.rotate` automatically carries `forearm` (attached at `upper_arm.elbow`) and `hand` (attached at `forearm.wrist`) smoothly across every frame!

---

## 2. Export & CLI Extensions

- `codelustrator render [entry] --time 0.75s -o frame.png` — Render any exact timestamp as a single PNG frame (also works with `inspect --time 0.75s` so AI agents can verify mid-animation geometry!).
- `codelustrator render [entry] --fps 30 -o anim.gif` — Renders sampled frames via ThorVG's built-in static GIF saver.
- `codelustrator render [entry] --fps 60 --frames-dir out/frames/` — Exports lossless PNG frame sequence (`frame_0001.png`, ...) ready for external video encoding (`ffmpeg`).

## Acceptance Criteria

- [ ] `core/eval/` evaluates `KeyframeTrack<T>` with linear, step, and cubic Bézier easing over continuous `time_sec`.
- [ ] Articulated rig test verifies child nodes connected via `attach` follow parent rotation/translation accurately across sampled timestamps.
- [ ] `render` supports `--time`, `--fps`, GIF output (via ThorVG GIF saver), and PNG frame sequences; `inspect` supports `--time`.
- [ ] Example animated project (e.g., animated flyer or articulated rig) passes `check` and renders cleanly under ASan + UBSan (`scons test`).
- [ ] Documented in `core/docs/animation.md`.
