# Stage 27 — Unified Debug Overlays, Scoped Overlaps, Resource Introspection & Smart `bake`

**Status:** `planned`  
**Milestone:** 6  
**Motivation:** 4/5 `v0.3.0` evaluations (`flag-waving`, `elec-flyer`, `anime-girl-eye`, `concentric-hexagons`) hit label saturation in `--debug-anchors` and missing deformer visualization in `--debug-mesh`; text-heavy flyers hit overlap-checking needs in 3/3 consecutive rounds (`FR-013`); 2/5 projects hit component-file explosion in default modular `bake`; and agents requested self-contained `info --assets`/`--fonts`, `brushes --detail`/`--preview`, custom multi-timestamp `--times`, and faster animated GIF rendering.

---

## 1. Scope & Goals

### 1.1 Shared `--filter`, `--depth` & `--times` Across `inspect` and `render`
- Reuse `core/inspect/` node-filtering (`--filter <glob>`) and depth-limiting (`--depth <N>`) logic inside `codlustrator render` whenever debug overlays are enabled.
- Add `--times <t1,t2,...>` (e.g., `0.32s,0.56s,2.16s,3.27s`) to both:
  - `codlustrator inspect`: emit snapshots for multiple timestamps in one TOON or JSON invocation.
  - `codlustrator render --storyboard`: render those exact timestamps onto the contact-sheet PNG instead of evenly spaced sampling.

### 1.2 Separated Debug Overlay Layers & Deformer Visualization
- Separate overlay concerns cleanly:
  - `--debug-bounds`: dashed node bounding boxes and node ID pill labels (respecting `--filter`/`--depth`).
  - `--debug-anchors`: **only** custom `anchors:` crosshairs, anchor labels, and `pin`/`attach` connection vectors (eliminating box/ID clutter over dense `pattern` scenes).
- Extend `--debug-mesh` to visualize spatial deformers alongside `polymesh` wireframes:
  - `deform: lattice` control grid lines and control point markers/IDs.
  - `deform: pins` `rest -> target` displacement vectors and influence radius circles.
  - `deform: spine` guide curve and tangent ticks.
- Include `[rest_bounds -> deformed_bounds]` metadata in `inspect --details` for deformed nodes.

### 1.3 Scoped Overlap & Text-Overflow Checks (`FR-013`, `FR-034`)
- Add `codlustrator inspect --check-overlaps`:
  - Default (no `--filter`): checks pairwise world-bounds intersections among visible `text` nodes only (avoiding false positives from layered vector shapes).
  - With `--filter <glob>`: checks pairwise intersections among all matching visible nodes.
  - Emits a compact TOON/JSON `overlaps[K]{a,b,overlap_w,overlap_h}` section.
- Add `check --check-text-overflow` (and/or surface clipped `text` warnings even when `artboard.clip: true`) so decorative bleed bands never mask accidental text clipping.

### 1.4 CLI Resource Introspection & Static-Layer GIF Caching
- Extend `codlustrator info`:
  - `--assets`: list project image assets with native `WxH` dimensions and aspect ratio (via `core/eval/image_prober.cpp`).
  - `--fonts`: list declared/local fonts with family, weight, italic, `hhea`/cap-height ratios, and static-vs-variable status (via `libs/fonts/`).
- Extend `codlustrator brushes`:
  - `--detail <ref>`: emit full metadata (`description`, `custom_tags`, `nib_angle`, `roundness`, `body_mode`, `cap_start`/`cap_end`, `grain_scale`, `profile`/`silhouette`, `variants`) in TOON/JSON.
  - `--preview <ref> -o <out.png>`: render a standardized test sheet (straight stroke, S-curve, zigzag, closed circle) for rapid visual inspection.
- Cache invariant leading static layers (e.g., `grain`-textured gradient backdrop unaffected by `$time`/`timeline`) across frames in `core/render/gif_exporter.cpp` and `render_animation_to_frames()` to speed up multi-second animated exports.

### 1.5 Smart Modular `bake` (`--inline-leaves` & Extraction Threshold)
- Refine default modular `codlustrator bake` so single-primitive leaf nodes (`path`, `circle`, `rect`, `ellipse`, `line`, `polygon`) are kept inline rather than extracted into dozens of tiny component files unless deduplicated across multiple identical instances above an extraction threshold.
- Add explicit `--inline-leaves` flag and update `SKILL.md` / `cli/docs/cli.md` with clear guidance on when to choose `--flat` vs modular vs `--keep-refs` (`FR-037`).

---

## 2. Module Impact

- `cli/{cli_registry.cpp,app.cpp}` — Register `--debug-bounds`, `--filter`/`--depth`/`--times` on `render`, `--times`/`--check-overlaps` on `inspect`, `--check-text-overflow` on `check`, `--assets`/`--fonts` on `info`, `--detail`/`--preview` on `brushes`, and `--inline-leaves` on `bake`.
- `core/inspect/inspector.{h,cpp}` — Export shared filter/depth matcher; add multi-timestamp `inspect`, scoped `--check-overlaps`, deformed rest/deformed bounds details, `info --assets`/`--fonts`, and `--check-text-overflow`.
- `core/render/{debug_overlay.{h,cpp},storyboard.cpp,gif_exporter.cpp,renderer.{h,cpp}}` — Separate `--debug-bounds` vs `--debug-anchors`, add `lattice`/`pins`/`spine` overlays, support custom `--times` in storyboard, and cache invariant static leading layers during animated export.
- `core/bake/baker.{h,cpp}` — Inline single-primitive leaf items by default unless reused above threshold and support `--inline-leaves`.
- `libs/fonts/sfnt_reader.{h,cpp}` — Expose static-vs-variable (`fvar` presence) and `hhea`/cap ratios for `info --fonts`.
- `tests/` — Add unit and integration tests in `test_cli.cpp`, `test_inspect.cpp`, `test_render.cpp`, `test_bake.cpp`, and `test_schema_sync.cpp`.
- `skills/codlustrator/SKILL.md` & `cli/docs/cli.md` — Sync via `scripts/sync_docs.py`.

---

## 3. Acceptance Criteria

1. `--debug-bounds` draws boxes/IDs while `--debug-anchors` draws only custom anchors and `pin`/`attach` arrows; both respect `--filter` and `--depth`.
2. `--debug-mesh` visualizes `polymesh` wireframes, `lattice` grids, `pins` vectors/radii, and `spine` guides.
3. `--times t1,t2,...` works identically on both `inspect` and `render --storyboard`.
4. `inspect --check-overlaps` detects overlapping `text` nodes (and `--filter`-scoped nodes) cleanly in TOON and JSON without false positives on unrelated shapes.
5. `info --assets` / `--fonts` and `brushes --detail` / `--preview` run standalone via the CLI with valid TOON/JSON and PNG outputs.
6. Static leading backdrop layers (including `grain`) are cached across GIF/frame-sequence exports with pixel-identical output and measurable speedup.
7. Modular `bake` avoids single-primitive leaf-file explosion (e.g., on nested patterns) and honors `--inline-leaves`.
8. `scons && python3 scripts/sync_docs.py && scons && scons test` passes cleanly with zero warnings under ASan + UBSan.
