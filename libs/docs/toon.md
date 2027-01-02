# `libs/common` Diagnostics & `libs/toon` C++20 Parser

## Overview

`libs/common/` and `libs/toon/` form the exception-free foundation of **codlustrator** (`-fno-exceptions`, C++20, zero third-party dependencies):
- **`libs/common/`** (`libcodlustrator_common.a`): `SourceSpan`, `Diagnostic`, `Diagnostics`, and `Result<T>`.
- **`libs/toon/`** (`libcodlustrator_toon.a`): first-party C++20 TOON (Token-Oriented Object Notation) parser producing an ordered `DocNode` AST with exact 1-based `file:line:col` spans.

---

## 1. Shared Diagnostics (`libs/common/`)

### Core Types
- `SourceSpan { std::string file; uint32_t line; uint32_t col; uint32_t length; }` (1-based `line` and `col`).
- `Diagnostic { Severity severity; std::string code; std::string message; SourceSpan span; std::vector<DiagnosticNote> notes; }`.
- `Diagnostics`: accumulates multiple errors, warnings, and notes, formatting them in standard compiler style:
  ```text
  art/main.toon:12:5: error[E103]: duplicate key 'fill'
    art/main.toon:4:5: note: first defined here
  ```
- `Result<T>`: holds `std::optional<T>` alongside `Diagnostics`, allowing callers to return a valid value with non-fatal warnings or an error result without C++ exceptions.

---

## 2. TOON Parser (`libs/toon/`)

### Entry Points
```cpp
Result<DocNode> codlustrator::toon::parse_string(std::string_view source, std::string_view filename);
Result<DocNode> codlustrator::toon::parse_file(const std::filesystem::path& path);
```
`parse_file` reads the file into a memory buffer and immediately closes the file handle (non-locking contract).

### Supported Dialect
- **Scalars:** `null`, `true`/`false`, strict `int64_t`, strict `double`, double-quoted strings (`\"`, `\\`, `\n`, `\r`, `\t`), and unquoted strings (lengths like `148mm`, `%`, hex colors `#0f1021`, `@refs`, `$params`, relative paths, Git URLs).
- **Comments (`//`):** `//` starts a line comment when placed at the start of a line (after indentation) or preceded by a space outside double quotes. This guarantees zero conflict with `#RRGGBB` hex colors, `/` division, or `https://...` URLs.
- **Indentation-nested objects:** Space-only indentation (`\t` rejected). Field order is preserved (`std::vector<DocField>`). Empty `key:` blocks (e.g., `deps:` containing only comments) parse as empty objects.
- **Inline arrays & inline objects:** `[a, b, c]` and `{ key: value, key2: [10%, 20%] }` (including nested arrays, nested inline objects, and function calls with commas such as `rgba(255, 0, 0, 0.5)`).
- **Sequence lists (`-`):** Supports `- scalar`, bare `-` with nested blocks, and `- key: value` multi-field object items.
- **Tabular arrays:**
  - `name[N]{col1,col2,...}:` followed by `N` indented comma-separated rows (supporting quoted cells containing commas). Normalized into an array of object `DocNode`s where each cell keeps its exact `SourceSpan`.
  - `name[N]: a,b,c` (inline primitive array) or indented single-column rows.
  - Row count and column count are strictly validated against the header.

### Error Codes (`E100`–`E109`)

| Code | Condition |
| --- | --- |
| `E100` | File cannot be opened or read |
| `E101` | Tab character used in indentation |
| `E102` | Inconsistent indentation, malformed `key: value`, or unexpected list marker |
| `E103` | Duplicate key in the same object (includes `note` pointing to original definition) |
| `E104` | Unterminated `[`/`{` or malformed inline array / inline object |
| `E105` | Malformed tabular header or row-count mismatch against `[N]` |
| `E106` | Table row column-count mismatch against `{col1,col2,...}` |
| `E107` | Invalid or incomplete escape sequence inside double-quoted string |
| `E108` | Unterminated double-quoted string |
| `E109` | Unexpected trailing characters after closing quote |

---

## 3. Comment-Preserving Formatter (`libs/toon/formatter.{h,cpp}`)

Separated strictly from the read-only parser so `E105` row-count enforcement remains intact during compilation:
```cpp
Result<FormatResult> codlustrator::toon::format_string(
    std::string_view source, std::string_view filename, const FormatOptions& options = {});
```
- Canonicalizes indentation to **2 spaces** per nesting level (rejecting tabs with `E101`).
- Preserves standalone and aligned inline `//` comments, collapses multiple consecutive blank lines to a single blank line, strips trailing blank lines, and ensures a single trailing `\n` on non-empty files (idempotent).
- With `FormatOptions::fix_counts = true`, recalculates `[N]` headers on tabular arrays, single-column multiline arrays, empty brackets `[]`, and inline primitive arrays (`tags[N]: a,b,c`) from actual rows/items on disk.
- Post-validates every formatted buffer via `parse_string()`, guaranteeing `codlustrator fmt` never emits invalid TOON.

---

## 4. Declarative Codec & Enum Binding Engine (`libs/toon/codec.{h,cpp}`)

Provides the zero-exception, domain-agnostic binding primitives consumed by `core/schema/`:
- **`EnumSpec<E, N>` (`make_enum_spec`):** Single `constexpr` mapping between a C++ enum and its canonical TOON strings, supporting `parse()`, `name_of()`, `all_names()`, `format_pipe_list()`, and diagnostic-emitting `decode()`.
- **`ObjectCodec<T, Ctx>`:** Fluent descriptor binding C++ struct member pointers (`Member T::*`) and reusable field sets (`include_fields()`) directly to TOON keys, type descriptions, `required`/`animatable` flags, semantic `notes`, and `.validate()` hooks. Generates `ObjectSchema` metadata directly from the decoder definition.
- **`validate_object_keys()` & `format_object_schema_table()`:** Shared `E220` unknown-key validator (with contextual hint callbacks + Levenshtein `<= 2` suggestions) and Markdown schema table formatter.
