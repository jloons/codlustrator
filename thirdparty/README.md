# Third-Party Dependencies

All vendored third-party libraries live under this directory and are compiled as static libraries via SCons without sanitizers (`-O2`) for fast builds.

## Vendoring Rules

1. Keep every upstream `LICENSE` file and copyright notice intact inside its directory.
2. Prune unused directories (tests, examples, unused backends/bindings) when vendoring, and record the exact upstream version/commit and pruning notes below.
3. Avoid modifying upstream source files. If a minimal patch is strictly required, document it explicitly in this file.

## Vendored Libraries

| Library | License | Upstream Version / Commit | Purpose | Notes |
| --- | --- | --- | --- | --- |
| `thorvg` | MIT | `1.2.0` (`50714efbd91e8f9e973adb4468537ca3c616495b`) | CPU 2D vector renderer (`cpu_engine` + static `raw`/`png`/`jpg`/`svg`/`sfnt`/`gif` modules) | Pruned snapshot; compiled directly by SCons using `thirdparty/thorvg/config.h` and `-DTVG_STATIC`. Zero upstream source modifications. |
| `doctest` | MIT | `2.5.3` | Single-header C++ unit test framework | Header-only (`thirdparty/doctest/doctest.h` + `LICENSE.txt`). |

### ThorVG Pruning Details

- **Included:** `LICENSE`, `inc/thorvg.h`, `src/common/`, `src/renderer/` (core + `cpu_engine/` excluding `tvgSwRasterSimd.cpp`), `src/modules/raw/`, `src/modules/svg/`, `src/modules/sfnt/`, `src/modules/png/static/`, `src/modules/jpg/static/`, `src/modules/gif/save/`.
- **Excluded:** `test/`, `cross/`, `.github/`, `src/bindings/`, `src/renderer/gpu_engine/`, `src/modules/lottie/`, `src/modules/webp/`, `src/modules/media/`, `src/modules/png/external/`, `src/modules/jpg/external/`, `src/modules/gif/load/`, and all `meson.build` files.
- **Added configuration file:** `thirdparty/thorvg/config.h` (replaces Meson-generated `config.h`).
