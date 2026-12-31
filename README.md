# codelustrator

**codelustrator** is a declarative, multi-file vector illustration and animation engine designed with the architecture of a software project.

Instead of storing artwork inside monolithic binary files or giant single-file SVGs, a `codelustrator` project organizes reusable design entities (palettes, styles, fonts) and graphical artwork (scenes, templates, components) as small, human- and AI-friendly `.toon` source files that compose like software libraries and render cleanly via [ThorVG](https://github.com/thorvg/thorvg).

## Core Goals

- **Software-like architecture for vector graphics:** Git-friendly diffs, clear module boundaries, reusable design tokens, and composable projects that can import other projects (locally or from Git repositories).
- **Parameterized & themeable artwork:** Components and templates declare explicit typed parameters, named slots, pure expressions, and swappable color palettes.
- **Named anchors & articulations:** Elements declare named anchor/pivot sockets supporting both layout pinning (`pin`) and rigid transform attachment (`attach`), unifying precision layout and articulated 2D animation.
- **AI-native workflow without MCP overhead:** Compact TOON syntax, compiler-grade `file:line:col` diagnostics (`check`), fast PNG renders (`render`), and machine-readable bounding-box inspection (`inspect`).
- **UI-agnostic, non-locking core:** `core/` operates on in-memory snapshots without locking project files on disk, enabling external editors, Git, AI agents, and future VS Code-style visual editors to coexist safely.

## Repository Layout

```text
codelustrator/
├── core/          # Non-executable core engine library (IR, evaluator, scene graph, ThorVG bridge)
├── libs/          # Modular internal libraries (custom C++20 TOON parser, expression engine, font scanner, package resolver)
├── cli/           # Command-line executable (`codelustrator`)
├── thirdparty/    # Vendored third-party libraries (pruned ThorVG, doctest)
├── tests/         # Unit and integration tests (doctest)
├── examples/      # Reference projects (starting with a parameterized flyer MVP)
├── docs/          # Repository-wide engineering rules and documentation
├── specs/         # Temporary numbered specification roadmap (graduated into module docs/ upon completion)
└── build/         # Out-of-tree SCons build artifacts (gitignored)
```

## Tech Stack

- **Language:** C++20
- **Compiler:** Clang (`-Wall -Wextra`, with ASan + UBSan enabled on first-party code in debug builds)
- **Build System:** SCons (out-of-tree via `VariantDir` into `build/`)
- **Vector Renderer:** Vendored, pruned ThorVG (CPU `sw_engine` + static PNG/JPG/SVG/SFNT/GIF modules)
- **Source Format:** Custom C++20 TOON parser (`libs/toon/`) with exact `line:col` source spans and `//` comments
- **Testing:** `doctest` (single-header, vendored)

## Documentation & Roadmap

- Project engineering rules: [docs/rules.md](docs/rules.md)
- AI agent instructions: [GEMINI.md](GEMINI.md)
- Numbered specification roadmap (temporary): [specs/README.md](specs/README.md)

## License

MIT License. See [LICENSE](LICENSE).
