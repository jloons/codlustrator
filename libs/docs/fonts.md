# Cross-Platform SFNT Font Resolver (`libs/fonts/`)

## Overview

`libs/fonts/` (`libcodlustrator_fonts.a`) resolves both bundled project fonts (`source: file`) and OS-installed fonts (`source: system`) with **zero external dependencies** (no `fontconfig`, no CoreText, no Win32 GDI).

## SFNT Binary Reader (`libs/fonts/sfnt_reader.{h,cpp}`)

- Bounds-checked big-endian reader supporting TrueType (`.ttf`, `0x00010000`/`'true'`) and OpenType/CFF (`.otf`, `'OTTO'`).
- Extracts:
  - `name` table: typographic family (`nameID 16`, fallback `1`) and subfamily (`nameID 17`, fallback `2`), decoding Windows UTF-16BE (Platform 3) and MacRoman (Platform 1).
  - `OS/2` table: `usWeightClass` (`100..900`), italic/oblique flags (`fsSelection`), and `sCapHeight` (version `>= 2`, falling back to `0.72 * hhea.ascent` when absent or non-positive), with `head.macStyle` and subfamily fallbacks.
  - `head` & `hhea` tables: `unitsPerEm`, `ascent`, `descent`, and `lineGap` via `read_sfnt_vertical_metrics` / `read_sfnt_vertical_metrics_from_bytes`.
  - `cmap` table: prefers full-Unicode Format 12 with Format 4 BMP fallback (handling both `idRangeOffset == 0` glyph-0 holes and `idRangeOffset != 0` `glyphIdArray` lookups) via `read_sfnt_cmap` / `read_sfnt_cmap_from_bytes`, coalesced into sorted inclusive codepoint ranges for `O(log R)` `SfntCmap::has_codepoint(cp)`.
- Closes file handles immediately after reading headers (non-locking).

## Platform Search Directories (`libs/fonts/font_resolver.{h,cpp}`)

- **Linux:** `/usr/share/fonts`, `/usr/local/share/fonts`, `$XDG_DATA_HOME/fonts` (or `~/.local/share/fonts`), `~/.fonts`.
- **macOS:** `/System/Library/Fonts`, `/Library/Fonts`, `~/Library/Fonts`.
- **Windows:** `C:\Windows\Fonts`, `%LOCALAPPDATA%\Microsoft\Windows\Fonts`.
- System directories are indexed lazily once per `FontResolver` instance and matched case-insensitively by family, closest weight, and italic preference.

## Diagnostic Codes (`E310`–`E312`, `W310`–`W311`)

| Code | Severity | Condition |
| --- | --- | --- |
| `E310` | Error | Bundled font file not found or unknown `@fonts/...` reference |
| `E311` | Error | Requested system font family not installed on this machine (or missing `cmap` glyph under `--strict`) |
| `W310` | Warning | Unbundled system font used (portability warning) |
| `W311` | Warning | Non-whitespace Unicode codepoint in `text.content` missing from assigned font's SFNT `cmap` (promoted to `E311` under `--strict`) |
| `E312` | Error | Unbundled system font rejected under `--strict` mode |
