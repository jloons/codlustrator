# Declarative TOON ↔ Core Schema Bridge (`core/schema/`)

This document describes the architecture, mandatory extension workflow, automated guarantees, and known limitations of the **codlustrator** TOON-to-IR binding bridge.

---

## 1. Purpose & Two-Layer Architecture

Before `core/schema/` existed, `.toon` parsing rules, `E220` key validation, `E218` timeline target checks, `codlustrator schema [topic]`, and reference tables in `docs/` and `skills/codlustrator/SKILL.md` could drift apart. The bridge eliminates that drift by binding every `.toon` representation and its C++ IR struct/enum **once**:

1. **Domain-Agnostic Engine — [`libs/toon/codec.{h,cpp}`](../../libs/docs/toon.md#4-declarative-codec--enum-binding-engine-libstooncodechcpp):**
   - `EnumSpec<E, N>` (`make_enum_spec`): single `constexpr` mapping between a C++ `enum class` and canonical TOON strings (`parse()`, `name_of()`, `all_names()`, `format_pipe_list()`, diagnostic-emitting `decode()`).
   - `ObjectCodec<T, Ctx>`: fluent descriptor binding C++ member pointers (`Member T::*`) and reusable field sets (`include_fields()`) directly to TOON keys, type descriptions, `required`/`animatable` flags, semantic `notes`, and `.validate(...)` hooks.
   - `validate_object_keys()` & `format_object_schema_table()`: shared `E220` unknown-key validator (with contextual hint callbacks and Levenshtein `<= 2` suggestions) and Markdown field-table formatter.
2. **Authoritative TOON ↔ IR Bridge — `core/schema/`:**
   - `core/schema/enums.h`: canonical `EnumSpec` definitions for all IR enums.
   - `core/schema/codecs.{h,cpp}`: authoritative `ObjectCodec` definitions for every `.toon` object schema (`project.toon`, `palette`, `style`, `stroke`, `brush`, `font`, `scene`/`template`/`component`, all 13 node types, gradients, `image_fill`, `halftone`, `hatch`, `mask`, all 6 `effects`, all 11 `deform` deformers, `path` rows, `pattern_override`, `polymesh` rows, `pin`/`attach`, `timeline`).
   - `core/schema/registry.{h,cpp}`: compile-time `-Wswitch` enum guard (`verify_enum_coverage()`), `ObjectSchema` accessors, `E218` track property parsers, `codlustrator schema [topic]` output formatters, and programmatic Markdown generators consumed by `scripts/sync_docs.py`:
     - `format_schema_markdown_reference()` → `<!-- BEGIN GENERATED: SCHEMA_REFERENCE -->`
     - `format_subschema_markdown_reference()` → `<!-- BEGIN GENERATED: SUBSCHEMA_REFERENCE -->`
     - `format_animatable_markdown_reference()` → `<!-- BEGIN GENERATED: ANIMATABLE_REFERENCE -->`

*(CLI subcommands and flags follow the same single-source-of-truth pattern in `cli/cli_registry.{h,cpp}`, generating `<!-- BEGIN GENERATED: CLI_REFERENCE -->`.)*

---

## 2. Mandatory Extension Workflow

Follow this checklist whenever adding or modifying a core capability:

1. **Enums:**
   - Add the enumerator or `enum class` in `core/ir/*.h`.
   - Register it in `core/schema/enums.h` as an `EnumSpec`.
   - Add the matching `case` inside `verify_enum_coverage()` in `core/schema/registry.cpp` (guarded by `-Wswitch`).
   - Expose it in `format_schema_markdown_reference()` or `format_subschema_markdown_reference()` (enforced by `tests/test_schema_sync.cpp`).
   - Never write ad-hoc string `if`/`else` enum switches in `core/loader/`.
2. **`.toon` Structs & Fields:**
   - Bind every field through `ObjectCodec` in `core/schema/codecs.{h,cpp}`, reusing shared field sets (`make_common_node_fields`, `make_flat_stroke_bindings`, `make_shadow_bindings`, `make_brush_entry_bindings`).
   - Never read raw `.toon` keys via `obj.get(...)` outside `core/schema/`.
3. **Animatable Properties:**
   - Mark the field `.animatable()` on its `ObjectCodec`.
   - Wire any new structured/indexed target syntax in `core/schema/registry.cpp` (`is_known_animatable_property`, `is_animatable_on_node`, `parse_*_track_prop`).
   - Consume the track in `core/eval/evaluator.cpp` and add unit tests in `tests/test_animation.cpp`.
4. **Expression Functions & CLI Options:**
   - Register new expression functions in `libs/expr/evaluator.cpp` (`all_expression_functions()`).
   - Register new CLI commands or flags in `cli/cli_registry.cpp` (all options are gated by `CliRegistry::is_flag_allowed()`).
5. **Sync & Double Rebuild:**
   ```bash
   scons && python3 scripts/sync_docs.py && scons && scons test
   ```
   The **second `scons`** is mandatory whenever `scripts/sync_docs.py` updates `skills/codlustrator/SKILL.md`, because `cli/SConscript` embeds `SKILL.md` and `AGENTS.template.md` into `build/<mode>/cli/embedded_guides.h` at build time (powering both `codlustrator guide` and `codlustrator init`).

---

## 3. Automated Guarantees vs. Known Limitations

### Enforced Automatically (Compile-Time & `scons test`)
- **Exhaustive enum coverage:** `-Wswitch` in `verify_enum_coverage()` catches any IR enumerator missing from `core/schema/enums.h`.
- **Zero unregistered `.toon` keys:** `validate_object_keys()` rejects unknown keys with `E220` and contextual/Levenshtein suggestions across every decoded object.
- **Shared field-set parity:** `style*` and `polymesh.faces` reuse `make_flat_stroke_bindings()`, guaranteeing identical flat `stroke.*` column support.
- **Byte-for-byte doc sync:** `tests/test_schema_sync.cpp` verifies `CLI_REFERENCE`, `ANIMATABLE_REFERENCE`, `SCHEMA_REFERENCE`, and `SUBSCHEMA_REFERENCE` in `skills/codlustrator/SKILL.md`, `docs/language.md`, `core/docs/animation.md`, and `cli/docs/cli.md`, plus bidirectional CLI flag parity and `EnumSpec` coverage across generated references.
- **Deep doc snippet validation:** every ```` ```toon ```` block in docs and live `codlustrator schema <topic>` outputs is parsed and loaded via `loader::load_project()`.

### Known Limitations (Require Manual Discipline)
1. **Cross-field & semantic constraints:** `ObjectCodec` enforces key presence, `E220`, types, enums, and `animatable` metadata, but multi-field invariants (e.g., the 4 mutually exclusive `path` geometry modes `E212`, `radial` `r` vs `rx`/`ry`, `pattern` mode-specific rules) still require manual `.validate(...)` hooks and loader/evaluator semantic checks.
2. **`.schema_field(...)` escape hatch on complex node payloads:** several type-specific node fields (`rect`..`polymesh`) are registered via `.schema_field(...)` and decoded imperatively inside `parse_node()`. Adding a new node field therefore still requires updating both `parse_node()` and the node's codec (though `E220` catches any unregistered key immediately in tests).
3. **String-keyed track lookups in `evaluator.cpp`:** `core/eval/evaluator.cpp` still queries animation tracks using string literals (`find_track(scope, id, "...")`), so adding an animatable property requires keeping `codecs.cpp`, `registry.cpp`, and `evaluator.cpp` aligned.
4. **Freeform prose, recipes & behavioral semantics:** `scripts/sync_docs.py` only regenerates delimited reference blocks. Narrative workflow instructions, design recipes, and behavioral gotchas (e.g., top-left origin on `circle`/`ellipse`, multiplicative `letter_spacing`, `end_offset` semantics) remain manually reviewed prose in `skills/codlustrator/SKILL.md` and `docs/`.
5. **Compile-time footprint:** per-field `std::function` closures inside `core/schema/codecs.cpp` take ~75 seconds to compile under ASan+UBSan or `-O3`. SCons caches `codecs.o`, so everyday edits outside `core/schema/codecs.{h,cpp}` and `core/schema/registry.h` stay fast.
