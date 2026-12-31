# Third-Party Dependencies

All vendored third-party libraries live under this directory and are compiled as static libraries via SCons without sanitizers (`-O2`) for fast builds.

## Vendoring Rules

1. Keep every upstream `LICENSE` file and copyright notice intact inside its directory.
2. Prune unused directories (tests, examples, unused backends/bindings) when vendoring, and record the exact upstream version/commit and pruning notes below.
3. Avoid modifying upstream source files. If a minimal patch is strictly required, document it explicitly in this file.

## Planned Vendored Libraries (Stage 01)

| Library | License | Upstream Version / Commit | Purpose | Notes |
| --- | --- | --- | --- | --- |
| `thorvg` | MIT | *(to be recorded in Stage 01 — v1.2.0)* | CPU 2D vector renderer (`sw_engine` + static PNG/JPG/SVG/SFNT/GIF) | Pruned; compiled directly by SCons with generated `config.h` |
| `doctest` | MIT | *(to be recorded in Stage 01)* | Single-header C++ unit test framework | Header-only (`doctest.h`) |
