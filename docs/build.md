# Build & Testing Guide

**codlustrator** uses **Clang (C++20)** and **SCons** with strict out-of-tree compilation into `build/`.

## Prerequisites

- **Clang / Clang++** (C++20 support; tested with Clang 19 on Debian 13)
- **SCons** (tested with SCons 4.8.1)

On Debian/Ubuntu:
```bash
sudo apt-get update && sudo apt-get install -y clang libclang-rt-dev scons
```

No external system graphics libraries (`libpng`, `libjpeg`, `freetype`, etc.) are required—all third-party dependencies are vendored and built statically from [thirdparty/](../thirdparty/README.md).

### Optional Development Tools (Not Required for Builds or CI)

- **`clang-format`** (recommended for contributors editing C/C++ code so changes match [.clang-format](../.clang-format)):
  ```bash
  sudo apt-get install -y clang-format
  clang-format -i <changed-files...>
  ```
  `clang-format` is **not required** to build or run tests for **codlustrator**, so it can be omitted in build-only environments such as GitHub Actions workflows or packaging containers.

## Common Commands

```bash
# Default debug build (ASan + UBSan on first-party code, -O2 on thirdparty/)
scons -j$(nproc)

# Build and run unit/integration tests under ASan + UBSan + LSan
scons test -j$(nproc)

# Optimized release build (-O3 -DNDEBUG, no sanitizers)
scons mode=release -j$(nproc)

# Portable Linux release build (statically links libstdc++ and libgcc)
scons mode=release portable=yes -j$(nproc)

# Debug build without sanitizers (useful for profiling)
scons mode=debug sanitize=no -j$(nproc)

# Clean a build variant
scons -c
scons mode=release -c
```

## Output Layout

All compiled object files, static archives, SCons `.sconsign` databases, and executables live strictly under `build/` (gitignored):

```text
build/
├── debug/                 # mode=debug sanitize=yes (default)
│   ├── .sconsign.dblite
│   ├── thirdparty/libthorvg.a
│   ├── libs/libcodlustrator_common.a
│   ├── core/libcodlustrator_core.a
│   └── bin/
│       ├── codlustrator
│       └── codlustrator_tests
├── debug-nosan/           # mode=debug sanitize=no
└── release/               # mode=release
    └── bin/
        └── codlustrator
```

## Split Compiler Environments

`SConstruct` defines two independent compiler environments so sanitizer overhead never slows down third-party rebuilds:

| Environment | Targets | Flags (debug) | Flags (release) |
| --- | --- | --- | --- |
| `thirdparty_env` | `thirdparty/thorvg/` | `clang++ -std=c++17 -O2 -DNDEBUG -w -fno-exceptions -DTVG_STATIC` | Same |
| `firstparty_env` | `libs/`, `core/`, `cli/`, `tests/` | `clang++ -std=c++20 -Wall -Wextra -Wpedantic -fno-exceptions -g -O1 -fno-omit-frame-pointer -fsanitize=address,undefined` | `clang++ -std=c++20 -Wall -Wextra -Wpedantic -fno-exceptions -O3 -DNDEBUG` |

> **Why RTTI is kept enabled on `thirdparty_env`:** Clang's `-fsanitize=undefined` includes `vptr` checks that reference C++ `typeinfo` across the `core/render/` -> `libthorvg.a` boundary. Keeping RTTI enabled in `thirdparty_env` preserves full UBSan `vptr` coverage with zero performance impact.

## Architectural Isolation Enforcement

- `core/SConscript` is the **only** first-party build script that adds `thirdparty/thorvg/inc` (`-isystem`) and `-DTVG_STATIC`—strictly for `core/render/` translation units.
- `libs/`, `cli/`, and `tests/` cannot `#include <thorvg.h>` even accidentally; the build enforces this boundary at compile time.
- `tests/` compiles with `DOCTEST_CONFIG_NO_EXCEPTIONS_BUT_WITH_ALL_ASSERTS` so the entire repository builds cleanly with `-fno-exceptions`.
