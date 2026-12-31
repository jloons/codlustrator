# Stage 04 — Expression Engine, Fonts, Import Resolution & Evaluator

## Purpose

Implement the pure typed expression evaluator (`libs/expr/`), cross-platform zero-dependency font scanner (`libs/fonts/`), local alias/relative import resolver (`libs/pkg/`), and `core/eval/` scene evaluator (parameter binding, theming, slot injection, unit resolution, and `pin`/`attach` anchor graph solving).

---

## 1. Pure Typed Expression Engine (`libs/expr/`)

### Value Types
`ExprValue`: `Number (double)`, `Length { double value; Unit unit; }` (`Px`, `Mm`, `Cm`, `In`, `Pt`, `Percent`), `Angle { double degrees; }` (`deg`, `rad`), `Color { uint8_t r, g, b, a; }`, `String`, `Bool`, `PaletteRef`.

### Capabilities
- **Variable & token lookups:** `$param`, `$palette.primary`, `@palettes/neon-night.accent`, `$artboard.w`, `$artboard.h`, `$parent.w`, `$parent.h`.
- **Arithmetic & fractions:** `+`, `-`, `*`, `/`, unary `-`, parentheses.
  - Supports unit-aware length arithmetic (e.g., `50% - 16px`, `100% / 3`, `2/5 * 148mm`, `10mm + 4px`) resolved using `EvalContext { dpi, ref_width, ref_height }`.
  - Rejects invalid unit combinations (e.g., `10px + #ff0000` or `10px * 20px`) with type errors and exact `SourceSpan`.
- **Built-in pure functions:**
  - Math: `min`, `max`, `clamp`, `abs`, `round`, `floor`, `ceil`, `lerp(a, b, t)`.
  - Color: `rgb(r, g, b)`, `rgba(r, g, b, a)`, `hsl(h, s, l)`, `alpha(color, a)`, `darken(color, pct)`, `lighten(color, pct)`, `mix(c1, c2, t)`.
- **String interpolation:** `"${title} — ${date}"` with automatic formatting of strings/numbers.
- **Strict purity:** No mutable state, no I/O, no loops.

---

## 2. Cross-Platform Font Resolver (`libs/fonts/`)

Supports both portable bundled fonts and installed OS fonts with **zero external dependencies**:
- **Project-local fonts (`source: file`):** Resolves relative to project/package root (`assets/fonts/Inter-Bold.ttf`). Verifies file exists and is readable.
- **OS system fonts (`source: system`):**
  - Scans platform-standard font directories via `std::filesystem::recursive_directory_iterator`:
    - **Linux:** `/usr/share/fonts`, `/usr/local/share/fonts`, `$XDG_DATA_HOME/fonts` (or `~/.local/share/fonts`), `~/.fonts`.
    - **macOS:** `/System/Library/Fonts`, `/Library/Fonts`, `~/Library/Fonts`.
    - **Windows:** `C:\Windows\Fonts`, `%LOCALAPPDATA%\Microsoft\Windows\Fonts`.
  - Parses OpenType/SFNT binary directory headers + `name` table (family/subfamily strings, UTF-16BE / MacRoman) + `OS/2` table (weight class `100..900`, italic bit) in ~150 lines of bounds-checked C++20.
  - Matches requested `(family, weight, italic)` to the closest `.ttf`/`.otf` path and caches the index in memory per run.
  - Emits a non-fatal portability `Warning` (or `Error` under `check --strict`) when a project relies on an unbundled system font.

---

## 3. Local Package & Import Resolver (`libs/pkg/`)

MVP scope (extended in Stage 07 for Git remotes):
- Resolves `@<dep_alias>/...` entries declared in `project.toon` pointing to local filesystem paths (relative or absolute).
- Resolves project-internal `@palettes/...`, `@styles/...`, `@fonts/...`, `@art/...` against the project's configured `paths:`.
- Resolves `./...` and `../...` inside `art/` without allowing path traversal outside the owning project root.
- Detects and rejects circular project/component imports cleanly.

---

## 4. Scene Evaluator & Anchor Solver (`core/eval/`)

### `EvalContext`
```cpp
struct EvalContext {
    double dpi = 96.0;
    double time_sec = 0.0;        // Continuous time (0.0 for static renders; driven in Stage 08)
    double artboard_w = 0.0;
    double artboard_h = 0.0;
    double ref_w = 0.0;           // Nearest bounded ancestor width for % resolution
    double ref_h = 0.0;           // Nearest bounded ancestor height for % resolution
    const PaletteIR* active_palette = nullptr;
    ParamMap params;
    SlotMap slots;
};
```

### Evaluation Order
1. **Resolve entry scene & CLI overrides:** Apply `--dpi`, `--palette`, and `--param k=v` overrides, validating parameter types.
2. **Validate root artboard bounds:** Reject `%` dimensions on root artboard; convert physical units to `px`.
3. **Expand `use:` & `slot:` tree:** Instantiate referenced components/templates recursively (with recursion-depth & cycle guard), binding `with:` params (falling back to defaults) and injecting `slots:`.
4. **Evaluate local geometry & properties:** Resolve styles, fills, strokes, gradients, path commands, fonts, and local bounding boxes for each node.
5. **Solve Named Anchors (`pin` & `attach`):**
   - Build directed dependency graph between sibling/container nodes referencing `<target_id>.<anchor>`.
   - Topologically sort dependencies; reject cycles with a diagnostic listing the full cycle (`A -> B -> A`).
   - Compute target anchor world position & transform matrix:
     - **`attach` (rigid joint):** Composes target's full world affine matrix (translation + rotation + scale) at the target anchor, then applies local `rotate`/`scale` around `self` anchor + local offset.
     - **`pin` (position-only):** Translates this node so its `self` anchor lands at the target anchor's world position `+ offset`, without inheriting target's rotation or scale.
   - Compute final world affine transform and axis-aligned world bounding box (`WorldBounds { x, y, w, h }`) for every node.

### Output: `EvaluatedScene`
A flat/hierarchical, renderer-independent scene graph containing only concrete `px` coordinates, resolved RGBA colors, resolved font file paths, concrete Bézier path commands, affine `3x3` matrices, and `WorldBounds` per node.

## Acceptance Criteria

- [ ] `libs/expr/` passes comprehensive unit tests for units (`px`, `mm`, `cm`, `in`, `pt`, `%`), mixed arithmetic, fractions, color functions, string interpolation, and type errors.
- [ ] `libs/fonts/` locates both bundled `.ttf`/`.otf` files and installed OS fonts (verified with an integration test scanning system fonts on the current machine).
- [ ] `libs/pkg/` resolves `@alias/...`, `@palettes/...`, and relative `./` imports inside `art/` and rejects cycles and root escapes.
- [ ] `core/eval/` evaluates parameterized templates, palette swaps, named slots, `pin` constraints, and `attach` rigid joints (including rotated parents), rejecting `%` on root artboard and anchor cycles.
- [ ] All tests pass under ASan + UBSan (`scons test`).
- [ ] Documented in `libs/docs/expr.md`, `libs/docs/fonts.md`, and `core/docs/evaluator.md`.
