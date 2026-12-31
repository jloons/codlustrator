# Stage 03 — Custom C++20 TOON Parser (`libs/toon/`) & Core IR

## Purpose

Build our first-party C++20 **TOON** parser with exact `file:line:col` spans and `//` comment support (replacing `TOONc` completely), establish `libs/common/` diagnostics, and define the immutable **Project IR** inside `core/` ready for parameterization, named anchors, and future animation.

---

## 1. Shared Diagnostics Library (`libs/common/`)

Provides exception-free error reporting used across `libs/` and `core/`:
- `SourceSpan { std::string file; uint32_t line = 0; uint32_t col = 0; uint32_t length = 0; }`
- `enum class Severity { Error, Warning, Note };`
- `Diagnostic { Severity severity; std::string code; std::string message; SourceSpan span; std::vector<DiagnosticNote> notes; }`
- `Diagnostics` container with deterministic compiler formatting:
  ```text
  art/concert-flyer.toon:14:9: error[E204]: unknown anchor 'hero_card.missing_socket'
  ```
- `template <typename T> class Result` (holds either `std::optional<T>` + `Diagnostics`, allowing non-fatal warnings alongside a valid value, or empty value + errors).

---

## 2. Custom C++20 TOON Parser (`libs/toon/`)

### Supported Dialect
Implements the core **TOON (Token-Oriented Object Notation)** data model with source-file ergonomics:
- **Primitives:** `null`, booleans (`true`/`false`), integers (`int64_t`), floating-point numbers (`double`), unquoted and double-quoted strings (with standard escape sequences `\"`, `\\`, `\n`, `\t`).
- **Indentation-nested objects:** `key: value` and nested `key:\n  child: ...` using consistent spaces (tabs rejected with clear `line:col` error).
- **Inline arrays:** `[a, b, c]` (essential for anchor coordinates `[50%, 100%]`, offsets `[0px, -12mm]`, and short lists).
- **List arrays (`-` items):** YAML/TOON-style sequence items (`- id: hero_card\n  type: rect`) for heterogeneous lists like `nodes:`.
- **TOON tabular arrays:** `name[N]{col1,col2,...}:` followed by `N` comma-separated rows, with **strict validation** of row count (`== N`) and column count per row (`== header columns`), supporting quoted cells containing commas.
- **Line comments:** `// ...` ignored at the start of a line (after indentation) or when preceded by whitespace outside quoted strings (zero conflict with `#RRGGBB` hex colors or `https://` URLs), without breaking indentation tracking.
- **Exact source spans:** Every `DocNode` (object, key, array, table row/cell, scalar) records its exact `SourceSpan { file, line, col, length }`.

### Public C++20 Data Model
```cpp
namespace codelustrator::toon {

struct DocNode {
    SourceSpan span;
    std::variant<
        std::monostate,            // null
        bool,
        int64_t,
        double,
        std::string,
        std::vector<DocNode>,      // array / list / normalized tabular rows
        std::vector<DocField>      // ordered key-value map (preserves authoring order)
    > value;
};

Result<DocNode> parse_string(std::string_view source, std::string_view filename);
Result<DocNode> parse_file(const std::filesystem::path& path);

} // namespace codelustrator::toon
```
- Preserves field order (`std::vector<DocField>`) for deterministic diagnostics and future serialization.
- Rejects duplicate keys in the same object with a clear `line:col` error pointing to both definitions.
- Tabular rows normalize into array-of-objects `DocNode`s (each field carrying its cell's `SourceSpan`) so downstream loaders consume uniform objects regardless of whether the author used a table or list syntax.

---

## 3. Core Project IR (`core/ir/`)

The IR is an **immutable, UI-agnostic, renderer-independent** representation of a parsed project before evaluation:

### Key IR Types
- **`ProjectIR`:**
  - `ManifestIR` (name, version, configured paths, default `dpi`, default `palette`, dependency table `deps`, named `entries`).
  - `PaletteRegistry` (`id -> PaletteIR { colors: id -> RawExpr }`).
  - `StyleRegistry` (`id -> StyleIR`).
  - `FontRegistry` (`id -> FontDeclIR { source: File | System, path / family / weight / italic }`).
  - `GraphicRegistry` (`canonical_id -> GraphicIR` for scenes, templates, components).
- **`EvaluableProp<T>`:**
  - Wraps any authorable visual property (`Length`, `Number`, `Color`, `String`, `Angle`, `Transform`, etc.) as either:
    - Literal typed value,
    - Unparsed/parsed expression AST (from `libs/expr/`), or
    - *(Reserved variant slot for Stage 08)* `KeyframeTrack<T>`.
  - Carries its `SourceSpan` so evaluation errors always map back to the exact `.toon` location.
- **`AnchorDeclIR` & `AnchorLinkIR`:**
  - `AnchorDeclIR { std::string name; EvaluableProp<Length> x; EvaluableProp<Length> y; SourceSpan span; }`
  - `AnchorLinkIR { enum class Mode { Pin, Attach }; std::string self_anchor; std::string target_node_id; std::string target_anchor; EvaluableProp<Length> offset_x; EvaluableProp<Length> offset_y; SourceSpan span; }`
- **`NodeIR`:**
  - Common metadata (`id`, `span`, `anchors`, optional `pin` / `attach`, transforms `x`, `y`, `rotate`, `scale_x`, `scale_y`, `opacity`, `visible`, `clip_path`, `style_ref`).
  - Typed payload variant: `RectIR`, `CircleIR`, `EllipseIR`, `LineIR`, `PolygonIR`, `PathIR` (normalized command sequence from either `d` string or TOON command table), `TextIR`, `ImageIR`, `GroupIR`, `UseIR` (`ref`, `with` param map, `slots` map), `SlotIR` (`name`, fallback children).

### Project Loader (`core/loader/`)
- Reads `project.toon`, resolves configured directories, loads all `.toon` files into memory snapshots (immediately closing file handles — no file locks), parses via `libs/toon/`, validates structural schemas, and produces `Result<ProjectIR>`.
- Accumulates multiple errors across files in a single pass.

## Acceptance Criteria

- [ ] `libs/common/` implements `SourceSpan`, `Diagnostic`, `Diagnostics`, and `Result<T>` with unit tests.
- [ ] `libs/toon/` parses objects, nested indentation, inline arrays, `-` lists, `name[N]{cols}:` tables, `//` comments, strings/escapes, numbers, booleans, `null`, and tracks accurate `line:col` spans.
- [ ] `libs/toon/` rejects mismatched table row counts, mismatched column counts, tabs, duplicate keys, and bad indentation with accurate `file:line:col` diagnostics.
- [ ] `core/ir/` and `core/loader/` load the Stage 02 Flyer `.toon` project structure into `ProjectIR` without errors and accumulate diagnostics on invalid schemas.
- [ ] All tests pass under ASan + UBSan (`scons test`).
- [ ] Documented in `libs/docs/toon.md` and `core/docs/ir.md`.
