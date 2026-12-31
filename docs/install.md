# Installation Guide (Linux)

**codlustrator** can be installed for the current user as a **native Linux binary** (recommended — ~600 KB download, zero root privileges, no container mount restrictions) or run via **Podman / Docker containers** (see [docs/containers.md](containers.md)).

---

## 1. Quick User Install (Native Linux Binary)

Supported architectures: **`linux-x86_64`** and **`linux-arm64`** (built with statically linked C++ runtime; requires `glibc >= 2.36`, compatible with Debian 12+, Ubuntu 23.04+, Fedora 37+, Arch, Linux Mint 22+, etc.).

Install into `~/.local/bin/codlustrator` (with automatic SHA-256 verification):

```bash
curl -fsSL https://raw.githubusercontent.com/jloons/codlustrator/main/scripts/install.sh | bash
```

Pin a specific release tag (replace `vX.Y.Z` with any published GitHub Release tag):

```bash
curl -fsSL https://raw.githubusercontent.com/jloons/codlustrator/main/scripts/install.sh \
  | bash -s -- --tag vX.Y.Z
```

If `~/.local/bin` is not yet in your `PATH`, add it and reload your shell:

```bash
echo 'export PATH="$HOME/.local/bin:$PATH"' >> ~/.bashrc && source ~/.bashrc
codlustrator --version
```

---

## 2. Host System Packages (Required When Installing Without Containers)

Because the native binary runs directly on your host OS instead of inside a container image, you must ensure the required host packages are installed through your distribution's package manager.

As **codlustrator** evolves, additional host dependencies may be added to this table:

| Package | Requirement | Purpose |
| --- | --- | --- |
| `git` | **Required for `deps sync` / `deps update`** | Fetching remote `git:` packages into `~/.cache/codlustrator` |
| System fonts (e.g., `fonts-dejavu-core` or `fonts-liberation`) | *Optional* | Only needed if a project uses `source: system` fonts instead of bundled `.ttf`/`.otf` files |

*(ThorVG, PNG, JPEG, GIF, SVG, and SFNT font loading are statically compiled into the `codlustrator` binary and require no system graphics libraries.)*

Install the host packages with your package manager:

```bash
# Debian / Ubuntu
sudo apt-get update && sudo apt-get install -y git fonts-dejavu-core

# Fedora / RHEL
sudo dnf install -y git dejavu-sans-fonts

# Arch Linux
sudo pacman -S --needed git ttf-dejavu
```

---

## 3. Manual User Installation (Without `install.sh`)

```bash
ARCH="$(uname -m)"
[ "$ARCH" = "aarch64" ] && ARCH="arm64"

mkdir -p "$HOME/.local/bin"
curl -fsSL "https://github.com/jloons/codlustrator/releases/latest/download/codlustrator-linux-${ARCH}.tar.gz" \
  | tar -xz -C "$HOME/.local/bin" codlustrator
chmod +x "$HOME/.local/bin/codlustrator"
```

---

## 4. Updating & Uninstalling

- **Update:** Re-run `scripts/install.sh` — it downloads the latest release, verifies `SHA256SUMS`, and atomically replaces `~/.local/bin/codlustrator` while preserving `~/.cache/codlustrator`.
- **Uninstall binary only:**
  ```bash
  curl -fsSL https://raw.githubusercontent.com/jloons/codlustrator/main/scripts/uninstall.sh | bash
  ```
- **Uninstall binary + package cache (`--remove-cache` / `--purge`):**
  ```bash
  curl -fsSL https://raw.githubusercontent.com/jloons/codlustrator/main/scripts/uninstall.sh | bash -s -- --purge
  ```
- **Manual removal:**
  ```bash
  rm -f "$HOME/.local/bin/codlustrator"
  rm -rf "${XDG_CACHE_HOME:-$HOME/.cache}/codlustrator"
  ```

---

## 5. Alternative: Containerized Execution (Podman & Docker)

If you prefer full isolation without managing host system packages, see [docs/containers.md](containers.md) or pass `--container` to `scripts/install.sh`:

```bash
curl -fsSL https://raw.githubusercontent.com/jloons/codlustrator/main/scripts/install.sh | bash -s -- --container
```
