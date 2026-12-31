# Stage 01 — Build System & Vendored Third-Party Setup

## Purpose

Establish a fast, reproducible, out-of-tree **SCons + Clang C++20** build system with split compiler environments (ASan + UBSan on first-party code, fast `-O2` on vendored third-party libraries) and vendor pruned **ThorVG** and **doctest**.

## Directory Structure to Create in Stage 01

```text
codelustrator/
├── SConstruct
├── thirdparty/
│   ├── README.md          # Exact upstream commits, licenses, pruning notes
│   ├── SConscript         # Compiles libthorvg.a (+ exposes doctest include path)
│   ├── thorvg/            # Pruned snapshot of ThorVG 1.2.0 (MIT)
│   │   ├── LICENSE
│   │   ├── config.h       # Generated/maintained config header for SCons
│   │   ├── inc/thorvg.h
│   │   └── src/...
│   └── doctest/           # Single-header doctest (MIT)
│       ├── LICENSE.txt
│       └── doctest.h
├── libs/
│   ├── SConscript
│   └── common/            # Diagnostic, SourceSpan, Result<T> (bootstrapped here or Stage 03)
├── core/
│   └── SConscript
├── cli/
│   └── SConscript
├── tests/
│   ├── SConscript
│   └── test_smoke.cpp     # Verifies doctest + ASan/UBSan + ThorVG CPU link
└── build/                 # 100% of build artifacts (gitignored)
    ├── debug/
    └── release/
```

## Build System Design (`SConstruct`)

### Command-Line Options
- `scons` — Builds `build/debug/bin/codelustrator` (default mode: `debug`).
- `scons mode=release` — Builds `build/release/bin/codelustrator`.
- `scons test` — Builds and executes `build/debug/bin/codelustrator_tests` (under ASan + UBSan in debug mode).
- `scons sanitize=no` — Optional escape hatch to disable sanitizers in debug mode if profiling.
- `scons -c` — Cleans the selected build variant.

### Out-of-Tree Compilation
- Use `VariantDir('build/' + mode, '.', duplicate=0)` so `.o`, `.a`, and binaries never appear inside `core/`, `libs/`, `cli/`, `tests/`, or `thirdparty/`.

### Split SCons Environments

1. **`thirdparty_env`** (used for `thirdparty/thorvg/`):
   - Compiler: `clang++` (C++14/C++17 compatible as required by ThorVG; ThorVG builds cleanly with `-std=c++14` or `-std=c++17`).
   - Flags: `-O2 -DNDEBUG` (no sanitizers, upstream warnings suppressed with `-w`).
   - Output: static library `build/<mode>/thirdparty/libthorvg.a` (built once and cached across incremental first-party rebuilds).

2. **`firstparty_env`** (used for `libs/`, `core/`, `cli/`, `tests/`):
   - Compiler: `clang++`, `-std=c++20`.
   - Warnings: `-Wall -Wextra -Wpedantic` (zero-warning policy).
   - Exceptions: `-fno-exceptions` for `libs/` and `core/` (and `cli/`); note that `doctest` supports `-DDOCTEST_CONFIG_NO_EXCEPTIONS_BUT_WITH_ALL_ASSERTS` or `tests/` can enable exceptions only if needed by doctest assertions—prefer configuring `doctest` cleanly with `DOCTEST_CONFIG_NO_EXCEPTIONS_BUT_WITH_ALL_ASSERTS` if compatible, otherwise allow exceptions strictly in the `tests/` runner target while keeping `libs/` and `core/` compiled with `-fno-exceptions`.
   - In `mode=debug` (with `sanitize=yes` default):
     - Compile & link flags: `-g -O1 -fno-omit-frame-pointer -fsanitize=address,undefined`
   - In `mode=release`:
     - Compile flags: `-O3 -DNDEBUG`

> **ABI note on mixed ASan + non-ASan static libs:** Because ThorVG's public header (`thorvg.h`) uses raw pointers and ThorVG-owned types rather than passing `std::vector` across the boundary, mixed sanitization works cleanly. Document `ASAN_OPTIONS=detect_container_overflow=0` only if ever triggered by an edge case.

## ThorVG Vendoring & Pruning Plan

Source snapshot: local clone `/root/sw/thorvg` (ThorVG v1.2.0, MIT license).

### Keep
- `LICENSE`
- `inc/thorvg.h`
- `src/common/`
- `src/renderer/` (core + `cpu_engine/` CPU rasterizer, excluding `tvgSwRasterSimd.cpp` for portable Stage 01 builds)
- `src/modules/raw/` (mandatory core picture loader module)
- `src/modules/png/` (`static/load` and `static/save` — zero external `libpng` dependency)
- `src/modules/jpg/static/` (built-in static loader)
- `src/modules/svg/`
- `src/modules/sfnt/` (`ttf` and `otf` loaders)
- `src/modules/gif/save/` (saver for Stage 08 animation)

### Prune (exclude from vendored tree)
- `test/`, `cross/`, `.github/`, `src/bindings/` (C API / WASM / etc. not needed since we use C++ API directly)
- `src/renderer/gl_engine/`, `src/renderer/wg_engine/`
- `src/modules/lottie/`, `src/modules/webp/`, `src/modules/media/`
- `src/modules/png/external/`

### `thirdparty/thorvg/config.h` Defines
```cpp
#define THORVG_VERSION_STRING "1.2.0"
#define THORVG_CPU_ENGINE_SUPPORT 1
#define THORVG_THREAD_SUPPORT 1
#define THORVG_PARTIAL_RENDER_SUPPORT 1
#define THORVG_FILE_IO_SUPPORT 1
#define THORVG_PNG_LOADER_SUPPORT 1
#define THORVG_PNG_SAVER_SUPPORT 1
#define THORVG_JPG_LOADER_SUPPORT 1
#define THORVG_SVG_LOADER_SUPPORT 1
#define THORVG_SFNT_LOADER_SUPPORT 1
#define THORVG_TTF_LOADER_SUPPORT 1
#define THORVG_OTF_LOADER_SUPPORT 1
#define THORVG_GIF_SAVER_SUPPORT 1
#define WIN32_LEAN_AND_MEAN 1
```
Link system threads (`-pthread`) on Linux.

## Prerequisites (Host Environment)

Ensure `clang`, `clang++`, and `scons` are installed on the development machine before executing Stage 01.

## Acceptance Criteria

- [x] `thirdparty/thorvg/` (pruned) and `thirdparty/doctest/` vendored with `LICENSE` files and documented in `thirdparty/README.md`.
- [x] `scons` builds `build/debug/bin/codelustrator` cleanly with zero warnings in first-party code.
- [x] `scons mode=release` builds `build/release/bin/codelustrator` cleanly.
- [x] `scons test` compiles and runs a smoke test that initializes ThorVG CPU engine, renders a simple shape to an RGBA buffer, verifies non-empty pixels, and exits cleanly under ASan + UBSan with zero leaks.
- [x] `git status` confirms zero build artifacts outside `build/`.
- [x] Documented in `docs/build.md` and `thirdparty/README.md`.
