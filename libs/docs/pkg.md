# Package & Import Resolver (`libs/pkg/`)

## Overview

`libs/pkg/` (`libcodlustrator_pkg.a`) resolves project-internal references, local path dependencies, and remote Git packages (tags and commit SHAs) with deterministic lockfiles and an offline-safe local cache.

---

## 1. Reference & Local Import Resolution (`import_resolver.{h,cpp}`)

- `@project.palette` — Active project default palette.
- `@palettes/<id>[.<color>]`, `@styles/<id>`, `@brushes/<id>`, `@std/brushes/<id>`, `@fonts/<id>`, `@art/<path>`, `@assets/<path>` — Current project resources, built-in standard brushes, and media assets (`paths.assets`, default `assets/`).
- `@<dep_alias>/<section>/<path>` — Resources, components, or `@<dep_alias>/assets/<path>` assets imported from a dependency declared in `project.toon` under `deps:`.
- `./...` and `../...` — Relative imports inside `art/` or asset paths (directory traversal outside the owning root is rejected with `E321`).

---

## 2. Remote Git Dependencies (`git_spec.{h,cpp}`)

Declared in `project.toon` under `deps:` using `git:<url>@<tag-or-commit>`:
- **Full URLs (HTTPS / SSH / `file://`):** `git:https://codeberg.org/studio/vector-icons.git@v1.2.0`, `git:git@gitlab.com:team/assets.git@v0.5.0`.
- **Go-style shorthand:** `git:github.com/acme/brand-tokens@v2.0.1` normalizes to `https://github.com/acme/brand-tokens.git`.
- Works across GitHub, GitLab, Codeberg, Gitea, Forgejo, Bitbucket, and private/local Git servers using standard Git tags (lightweight or annotated) or 40-char commit SHAs—no platform-specific Releases required.

---

## 3. Safe Fetcher, Lockfile & Offline Cache (`fetcher`, `lockfile`, `package_manager`)

- **`IPackageFetcher` / `GitCliFetcher`:** Abstract fetcher interface whose default implementation invokes `git` via POSIX `fork` + `execvp` (never a shell), disables interactive prompts (`GIT_TERMINAL_PROMPT=0`), rejects `-`-prefixed URLs/refs, dereferences annotated tags (`refs/tags/<tag>^{}`), verifies `HEAD == commit`, and strips `.git/` before moving snapshots atomically into the cache.
- **`codlustrator.lock`:** Stored alongside `project.toon` in deterministic TOON tabular format (`packages[N]{alias,url,ref,commit}:`), written atomically (temp sibling + rename). Once pinned, `deps sync` preserves locked commits even if an upstream tag moves; `deps update [alias]` advances pinned commits.
- **Local Cache Directory:**
  - Override: `$CODLUSTRATOR_CACHE_DIR`
  - Linux: `$XDG_CACHE_HOME/codlustrator/pkgs/<host>/<repo>/<commit>/` (default `~/.cache/codlustrator/pkgs/...`)
  - macOS: `~/Library/Caches/codlustrator/pkgs/...`
  - Windows: `%LOCALAPPDATA%\codlustrator\Cache\pkgs\...`
- **Offline safety:** `check`, `render`, and `inspect` resolve directly from cache + `codlustrator.lock` without touching the network when cached; `--offline` forbids all network calls (`E324` if uncached).

---

## Error Codes (`E320`–`E325`)

| Code | Condition |
| --- | --- |
| `E320` | Unknown namespace/dependency alias or missing local dependency directory |
| `E321` | Relative import or asset path escapes its owning project root (`art/` or `assets/`) |
| `E322` | Circular package dependency |
| `E323` | Malformed `git:` dependency spec, unsafe URL/ref, or invalid lockfile |
| `E324` | Git fetch/resolve failure or uncached remote dependency under `--offline` |
| `E325` | Diamond dependency conflict (incompatible commits for the same repository/alias) |
