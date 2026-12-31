# Container Usage & Installation (Podman & Docker)

**codlustrator** publishes multi-architecture OCI container images (`linux/amd64`, `linux/arm64`) to GitHub Container Registry (`ghcr.io/jloons/codlustrator`) built from [Containerfile](../Containerfile).

Because `codlustrator` is a stateless CLI, you can either install a lightweight `~/.local/bin/codlustrator` wrapper script (recommended on Linux for both humans and AI agents) or invoke the image directly with `podman run --rm` / `docker run --rm`.

---

## 1. Quick Linux Install (Recommended Wrapper Script)

Requires **Podman** or **Docker** on Linux. This script detects your container engine, pulls `ghcr.io/jloons/codlustrator:latest`, and installs an executable wrapper at `~/.local/bin/codlustrator`:

```bash
curl -fsSL https://raw.githubusercontent.com/jloons/codlustrator/main/scripts/install.sh | bash -s -- --container
```

To pin an exact release version (e.g., `X.Y.Z`) or select a specific engine:

```bash
curl -fsSL https://raw.githubusercontent.com/jloons/codlustrator/main/scripts/install.sh \
  | bash -s -- --container --tag X.Y.Z --engine podman
```

Verify the installation:

```bash
codlustrator --version
codlustrator guide | head -n 15
```

> **Note:** Make sure `~/.local/bin` is in your `PATH` (the standard XDG user binary directory on Linux):
> ```bash
> echo 'export PATH="$HOME/.local/bin:$PATH"' >> ~/.bashrc && source ~/.bashrc
> ```

### Updating an Existing Installation

Re-running `scripts/install.sh --container` is safe and idempotent: it pulls the latest container image for the selected tag and atomically replaces `~/.local/bin/codlustrator` while keeping your cached remote dependencies intact:

```bash
curl -fsSL https://raw.githubusercontent.com/jloons/codlustrator/main/scripts/install.sh | bash -s -- --container
```

### How the Wrapper Works

The installed `~/.local/bin/codlustrator` wrapper:
- Mounts `$PWD` at the **same absolute path** inside the container (`-v "$PWD:$PWD" -w "$PWD"`) so compiler diagnostics (`file:line:col`) match host paths 1:1.
- Persists remote `git:` package caches across runs by mounting `${XDG_CACHE_HOME:-$HOME/.cache}/codlustrator` to `/codlustrator-cache` (`CODLUSTRATOR_CACHE_DIR`).
- Mounts host `/usr/share/fonts` read-only if present (in addition to the image's bundled DejaVu & Liberation fonts).
- Runs with `-u "$(id -u):$(id -g)"` under Docker (and rootless UID mapping under Podman) so generated `renders/` files belong to your user, not `root`.
- Never allocates a TTY (`-t`), keeping `stdout` clean for pipelines and AI agents running `codlustrator inspect`.

#### Working with Parent Directories or Sibling Local Dependencies

If your project imports a local dependency outside `$PWD` (for example `deps: { flyerlib: ../flyer-lib }`) or writes to a sibling directory, set `CODLUSTRATOR_ROOT` to the common parent directory:

```bash
CODLUSTRATOR_ROOT="$(cd .. && pwd)" codlustrator render
```

---

## 2. Running Directly from the Image (No Install)

You do not need to create a persistent container first—the image sets `ENTRYPOINT ["/usr/local/bin/codlustrator"]`, so `--rm` executes any subcommand directly:

### Podman
```bash
# Pull once (or let `podman run` pull automatically)
podman pull ghcr.io/jloons/codlustrator:latest

# Run commands in the current project directory
podman run --rm \
  -v "$PWD:$PWD" -w "$PWD" \
  -v "${HOME}/.cache/codlustrator:/codlustrator-cache" \
  -e CODLUSTRATOR_CACHE_DIR=/codlustrator-cache \
  ghcr.io/jloons/codlustrator:latest check --strict

podman run --rm \
  -v "$PWD:$PWD" -w "$PWD" \
  ghcr.io/jloons/codlustrator:latest render
```

### Docker
```bash
docker run --rm \
  -u "$(id -u):$(id -g)" \
  -e HOME=/tmp \
  -v "$PWD:$PWD" -w "$PWD" \
  -v "${HOME}/.cache/codlustrator:/codlustrator-cache" \
  -e CODLUSTRATOR_CACHE_DIR=/codlustrator-cache \
  ghcr.io/jloons/codlustrator:latest render
```

*(On SELinux-enforcing hosts such as Fedora/RHEL, append `:z` to the writable `-v` mounts, e.g., `-v "$PWD:$PWD:z"`.)*

---

## 3. Building the Image Locally from `Containerfile`

```bash
# With Podman
podman build -t codlustrator:local -f Containerfile .

# With Docker
docker build -t codlustrator:local -f Containerfile .
```

You can also install the wrapper pointing at your locally built image without pulling from GHCR:

```bash
./scripts/install.sh --container --image localhost/codlustrator --tag local --no-pull
# (For Docker: --container --image codlustrator --tag local --no-pull)
```

### Optional: Creating a Reusable Named Container

If you prefer an interactive shell inside a container rather than ephemeral `--rm` runs:

```bash
podman run -it --name codlustrator-dev \
  --entrypoint /bin/bash \
  -v "$PWD:$PWD" -w "$PWD" \
  ghcr.io/jloons/codlustrator:latest
```

---

## 4. Uninstalling

### Using `scripts/uninstall.sh`

Remove only the `~/.local/bin/codlustrator` wrapper script:

```bash
curl -fsSL https://raw.githubusercontent.com/jloons/codlustrator/main/scripts/uninstall.sh | bash
```

Remove the wrapper **plus** ALL local `ghcr.io/jloons/codlustrator` image tags (regardless of version) and `~/.cache/codlustrator` package cache (`--purge`):

```bash
curl -fsSL https://raw.githubusercontent.com/jloons/codlustrator/main/scripts/uninstall.sh | bash -s -- --purge
```

*(You can also pass `--remove-image`, `--remove-cache`, `--tag <tag>` to remove only one specific tag, or `--bin-dir <dir>` individually.)*

### Manual Removal

```bash
# 1. Remove the CLI wrapper script
rm -f "$HOME/.local/bin/codlustrator"

# 2. Remove all local OCI images for codlustrator (Podman or Docker)
podman images --format '{{.Repository}}:{{.Tag}}' --filter reference=ghcr.io/jloons/codlustrator | xargs -r podman rmi
# or: docker images --format '{{.Repository}}:{{.Tag}}' --filter reference=ghcr.io/jloons/codlustrator | xargs -r docker rmi

# 3. Remove cached remote git: dependencies (optional)
rm -rf "${XDG_CACHE_HOME:-$HOME/.cache}/codlustrator"
```
