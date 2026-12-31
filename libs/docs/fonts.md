# Cross-Platform SFNT Font Resolver (`libs/fonts/`)

## Overview

`libs/fonts/` (`libcodelustrator_fonts.a`) resolves both bundled project fonts (`source: file`) and OS-installed fonts (`source: system`) with **zero external dependencies** (no `fontconfig`, no CoreText, no Win32 GDI).

## SFNT Binary Reader (`libs/fonts/sfnt_reader.{h,cpp}`)

- Bounds-checked big-endian reader supporting TrueType (`.ttf`, `0x00010000`/`'true'`) and OpenType/CFF (`.otf`, `'OTTO'`).
- Extracts:
  - `name` table: typographic family (`nameID 16`, fallback `1`) and subfamily (`nameID 17`, fallback `2`), decoding Windows UTF-16BE (Platform 3) and MacRoman (Platform 1).
  - `OS/2` table: `usWeightClass` (`100..900`) and italic/oblique flags (`fsSelection`), with `head.macStyle` and subfamily fallbacks.
- Closes file handles immediately after reading headers (non-locking).

## Platform Search Directories (`libs/fonts/font_resolver.{h,cpp}`)

- **Linux:** `/usr/share/fonts`, `/usr/local/share/fonts`, `$XDG_DATA_HOME/fonts` (or `~/.local/share/fonts`), `~/.fonts`.
- **macOS:** `/System/Library/Fonts`, `/Library/Fonts`, `~/Library/Fonts`.
- **Windows:** `C:\Windows\Fonts`, `%LOCALAPPDATA%\Microsoft\Windows\Fonts`.
- System directories are indexed lazily once per `FontResolver` instance and matched case-insensitively by family, closest weight, and italic preference.

## Diagnostic Codes (`E310`–`E312`, `W310`)

| Code | Severity | Condition |
| --- | --- | --- |
| `E310` | Error | Bundled font file not found or unknown `@fonts/...` reference |
| `E311` | Error | Requested system font family not installed on this machine |
| `W310` | Warning | Unbundled system font used (portability warning) |
| `E312` | Error | Unbundled system font rejected under `--strict` mode |
