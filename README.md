# codelustrator

**codelustrator** is a declarative, multi-file vector illustration and animation engine designed with the architecture of a software project.

Instead of storing artwork inside monolithic binary files or giant single-file SVGs, a `codelustrator` project organizes reusable design entities (palettes, styles, fonts) and graphical artwork (scenes, templates, components) as small, human- and AI-friendly `.toon` source files that compose like software libraries and render cleanly via [ThorVG](https://github.com/thorvg/thorvg).

## Quickstart

```bash
# Build debug binary (Clang C++20 + ASan/UBSan on first-party code)
scons -j$(nproc)

# Run full unit & end-to-end test suite under ASan + UBSan + LSan
scons test -j$(nproc)

# Validate, inspect, and render the reference A5 Flyer MVP (outputs to examples/flyer/renders/concert-flyer.png)
./build/debug/bin/codelustrator check --project examples/flyer
./build/debug/bin/codelustrator inspect --project examples/flyer --anchors
./build/debug/bin/codelustrator render --project examples/flyer

# Swap theme, headline, print DPI, and explicit output path from the CLI
./build/debug/bin/codelustrator render --project examples/flyer \
  --palette @palettes/warm-paper \
  --param "title=DESIGN SUMMIT" \
  --dpi 300 \
  -o flyer_print.png

# Print the embedded AI/developer language guide
./build/debug/bin/codelustrator guide
```

## Core Capabilities (Milestone 1 Complete)

- **Software-like multi-file vector projects:** Git-friendly `.toon` source files (`//` comments, tabular arrays, exact `file:line:col` spans), reusable palettes/styles/fonts, and cross-project local imports (`examples/flyer` -> `examples/flyer-lib`).
- **Parameterized & themeable artwork:** Typed `params:`, template reuse with `use:`/`with:`/`slots:`, physical & relative units (`px`, `mm`, `cm`, `in`, `pt`, `%`), pure math/color expressions, and swappable palettes.
- **Named anchors (`pin` & `attach`):** Elements declare named anchor sockets supporting both position-only layout pinning and rigid transform joints ready for articulated animation.
- **AI-native CLI without MCP overhead:** `init`, `check`, `render` (atomic PNG via ThorVG CPU engine), and `inspect` (compact round-trip TOON / JSON bounding boxes & anchors).
- **UI-agnostic, non-locking core:** `core/` never locks user project files on disk, ready for concurrent use with external editors, Git, AI agents, and future VS Code-style visual editors.

## Repository Layout

```text
codelustrator/
├── core/          # Non-executable core engine (ir, loader, eval, inspect, isolated ThorVG render)
├── libs/          # First-party C++20 libraries (common, toon, expr, fonts, pkg)
├── cli/           # Thin CLI executable (`codelustrator`)
├── thirdparty/    # Vendored dependencies (pruned ThorVG 1.2.0, doctest 2.5.3)
├── tests/         # doctest unit & end-to-end integration tests
├── examples/      # Reference MVP projects (`examples/flyer/` + `examples/flyer-lib/`)
├── skills/        # Canonical cross-agent Skill (`SKILL.md`) embedded into `codelustrator guide` & `init`
├── docs/          # Permanent engineering, architecture, build, and language docs
├── specs/         # Temporary roadmap for upcoming stages (07: remote Git pkgs, 08: animation)
└── build/         # Out-of-tree SCons build artifacts (gitignored)
```

## Documentation

- Architecture overview: [docs/architecture.md](docs/architecture.md)
- Build & sanitizers guide: [docs/build.md](docs/build.md)
- `.toon` language & project schema: [docs/language.md](docs/language.md)
- Engineering rules: [docs/rules.md](docs/rules.md)
- CLI reference: [cli/docs/cli.md](cli/docs/cli.md)
- AI agent guide: [GEMINI.md](GEMINI.md)
- Upcoming stages roadmap: [specs/README.md](specs/README.md)

## License

MIT License. See [LICENSE](LICENSE).
