# codlustrator

**codlustrator** is a declarative, multi-file vector illustration and animation engine designed with the architecture of a software project.

Instead of storing artwork inside monolithic binary files or giant single-file SVGs, a `codlustrator` project organizes reusable design entities (palettes, styles, brushes, fonts) and graphical artwork (scenes, templates, components) as small, human- and AI-friendly `.toon` source files that compose like software libraries and render cleanly via [ThorVG](https://github.com/thorvg/thorvg).

## Quick User Install (Linux)

Install the prebuilt native binary (~600 KB) for your user into `~/.local/bin/codlustrator` (no root or containers required):

```bash
curl -fsSL https://raw.githubusercontent.com/jloons/codlustrator/main/scripts/install.sh | bash
codlustrator --version
```

> **Host packages (without containers):** Make sure required runtime tools are installed via your distro package manager—currently `git` (for `deps sync`/`update` remote packages) and optional system fonts if not bundling `.ttf` files (e.g., `sudo apt install git fonts-dejavu-core`). See [docs/install.md](docs/install.md) for the full dependency table, manual download, and uninstall steps.

Prefer containerized execution via **Podman** or **Docker** (`ghcr.io/jloons/codlustrator`)? Pass `--container` to `install.sh` or run directly from the OCI image:

```bash
curl -fsSL https://raw.githubusercontent.com/jloons/codlustrator/main/scripts/install.sh | bash -s -- --container
# Or run directly without installing:
podman run --rm -v "$PWD:$PWD" -w "$PWD" ghcr.io/jloons/codlustrator:latest --version
```

See [docs/containers.md](docs/containers.md) for Docker usage, local `Containerfile` builds, SELinux notes, and `CODLUSTRATOR_ROOT`.

## Build from Source & Quickstart

```bash
# Build debug binary (Clang C++20 + ASan/UBSan on first-party code)
scons -j$(nproc)

# Run full unit & end-to-end test suite under ASan + UBSan + LSan
scons test -j$(nproc)

# Validate, inspect, and render the reference A5 Flyer MVP (outputs to examples/flyer/renders/concert-flyer.png)
./build/debug/bin/codlustrator check --project examples/flyer
./build/debug/bin/codlustrator inspect --project examples/flyer --anchors
./build/debug/bin/codlustrator render --project examples/flyer

# Swap theme, headline, print DPI, and explicit output path from the CLI
./build/debug/bin/codlustrator render --project examples/flyer \
  --palette @palettes/warm-paper \
  --param "title=DESIGN SUMMIT" \
  --dpi 300 \
  -o flyer_print.png

# Print the embedded AI/developer language guide
./build/debug/bin/codlustrator guide

# Export the articulated waving-arm rig example as an animated GIF
./build/debug/bin/codlustrator render --project examples/rig --fps 15 -o waving-arm.gif
```

## Core Capabilities

- **Software-like multi-file vector projects:** Git-friendly `.toon` source files (`//` comments, tabular arrays, inline objects, strict `E220` schema validation with exact `file:line:col` spans), reusable palettes/styles/brushes/fonts, built-in `@std/brushes/*` vector brush library, local `@assets/` media, cross-project local imports (`examples/flyer` -> `examples/flyer-lib`), and remote Go-style `git:` dependencies pinned in `codlustrator.lock`.
- **Rich fills, strokes, imagery, typography & effects:** Multi-stop `linear`/`radial` (circular or elliptical `rx`/`ry`/`angle`)/`conic` gradients, 2D node `freeform` and `mesh` gradients, procedural `halftone` and `hatch` fills, `fill_rule: evenodd`, aspect-safe `image` nodes and image-filled vector shape frames, dashed strokes, `miter_limit`/`order`/`align` (`inside`/`outside`/`left`/`right`), animatable `trim_start`/`trim_end`, first-party `width_profile`/`calligraphic`/`art_brush` vector brushes (`stretch`/`repeat` with deterministic `variants:`), structured and live `#node_id` `clip:`, 10-mode `mask:`, 17 `blend:` modes, 6 ordered `effects:` (`drop_shadow`, `inner_shadow`, `outer_glow`, `inner_glow`, `blur`, `grain`), multi-line wrapped typography (`text_box`, `em`/`Length` `line_height`, SFNT `cmap` glyph checks), and curved text-on-path (`A`/`a` SVG arcs).
- **Parameterized composition, parametric paths, deformers & compound geometry:** Typed `params:`, sequential local `vars:` (scalars, `[x, y]` points, and interpolated strings), `use:`/`with:`/`slots:`, 4-mode `path` (`d:`, `commands:`, `points:`, `segments:` with live `#path_id` refs), 11 composable vector `deform:` deformers (`sway`, `wave`, `bend`, `bulge`, `taper`, `twist`, `skew`, `roughen`, `lattice`, `pins`, `spine`), CAD-style `pattern` (`linear`/`polar`/`grid`/`path`/`items` with `skip`, `overrides`, and deterministic jitter), and watertight indexed `polymesh` geometry.
- **Global cross-subtree anchors (`pin` & `attach`) & keyframe animation:** Named anchor sockets across arbitrary subtree depth, keyframe animation over transforms, geometry, gradients, image fills, effects, patterns, and polymesh vertices, plus streaming GIF, PNG-sequence, and `--storyboard` contact-sheet export (`examples/rig/`).
- **AI-native CLI without MCP overhead:** `init`, `info` (entries, palettes, artboards, timelines, and declared `params:` in TOON/JSON), `fmt` (2-space indent, `//` comment preservation, `--check`, `--fix-counts`), `check` (`--all`, `--check-bounds` with full-timeline exit detection), `render` (atomic PNG, GIF, PNG sequences, `--storyboard`, `--debug-*`), `inspect` (qualified hierarchical TOON/JSON bounding boxes, `--anchors`, `--details`, `--depth`, `--filter`, `--summary`, `--check-bounds`, `--time`), `bake` (non-destructive standalone `.toon` export with `--bake-strokes`), `brushes` (`@std/brushes/*`, local `brushes/`, and `deps:` discovery), `deps sync`/`update`, `guide`, and live `schema [topic]`.
- **UI-agnostic, non-locking core:** `core/` never locks user project files on disk, ready for concurrent use with external editors, Git, AI agents, and future VS Code-style visual editors.

## Repository Layout

```text
codlustrator/
├── core/          # Non-executable core engine (ir, schema, loader, eval, bake, inspect, isolated ThorVG render)
├── libs/          # First-party C++20 libraries (common, toon, expr, fonts, pkg)
├── cli/           # Thin CLI executable (`codlustrator`)
├── thirdparty/    # Vendored dependencies (pruned ThorVG 1.2.0, doctest 2.5.3)
├── tests/         # doctest unit & end-to-end integration tests
├── examples/      # Reference projects (`examples/flyer/`, `examples/flyer-lib/`, `examples/rig/`)
├── skills/        # Canonical cross-agent Skill (`SKILL.md`) embedded into `codlustrator guide` & `init`
├── scripts/       # Linux user installer & uninstaller (`install.sh` native/--container, `uninstall.sh`)
├── Containerfile  # Multi-stage Podman/Docker image definition (published to GHCR)
├── docs/          # Permanent engineering, architecture, install, build, container, and language docs
├── specs/         # Graduated stage roadmap archive (see `specs/README.md`)
└── build/         # Out-of-tree SCons build artifacts (gitignored)
```

## Documentation

- Release changelog: [CHANGELOG.md](CHANGELOG.md)
- Native Linux user installation & host packages: [docs/install.md](docs/install.md)
- Container installation & usage (Podman/Docker): [docs/containers.md](docs/containers.md)
- Architecture overview: [docs/architecture.md](docs/architecture.md)
- Build & sanitizers guide: [docs/build.md](docs/build.md)
- `.toon` language & project schema: [docs/language.md](docs/language.md)
- Engineering rules: [docs/rules.md](docs/rules.md)
- CLI reference: [cli/docs/cli.md](cli/docs/cli.md)
- AI agent guide: [GEMINI.md](GEMINI.md)
- Upcoming stages roadmap: [specs/README.md](specs/README.md)

## License

MIT License. See [LICENSE](LICENSE).
