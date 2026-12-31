# Container Usage & Installation (Podman & Docker)

**codlustrator** publishes multi-architecture OCI container images (`linux/amd64`, `linux/arm64`) to GitHub Container Registry (`ghcr.io/jloons/codlustrator`) built from [Containerfile](../Containerfile).

Because `codlustrator` is a stateless CLI, you can either install a lightweight `~/.local/bin/codlustrator` wrapper script (recommended on Linux for both humans and AI agents) or invoke the image directly with `podman run --rm` / `docker run --rm`.

---

## 1. Quick Linux Install (Recommended Wrapper Script)

Requires **Podman** or **Docker** on Linux. This script detects your container engine, pulls `ghcr.io/jloons/codlustrator:0.1`, and installs an executable wrapper at `~/.local/bin/codlustrator`:

```bash
curl -fsSL https://raw.githubusercontent.com/jloons/codlustrator/main/scripts/install.sh | bash
```

To pin an exact release version (e.g., `0.1.0`) or select a specific engine:

```bash
curl -fsSL https://raw.githubusercontent.com/jloons/codlustrator/main/scripts/install.sh \
  | bash -s -- --tag 0.1.0 --engine podman
```

Verify the installation:

```bash
codlustrator --version
codlustrator guide | head -n 15
```

> **Note:** Make sure `~/.local/bin` is in your `PATH` (for both interactive shells and non-interactive tools/AI agents). To uninstall, run:
> ```bash
> curl -fsSL https://raw.githubusercontent.com/jloons/codlustrator/main/scripts/install.sh | bash -s -- --uninstall
> ```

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
podman pull ghcr.io/jloons/codlustrator:0.1

# Run commands in the current project directory
podman run --rm \
  -v "$PWD:$PWD" -w "$PWD" \
  -v "${HOME}/.cache/codlustrator:/codlustrator-cache" \
  -e CODLUSTRATOR_CACHE_DIR=/codlustrator-cache \
  ghcr.io/jloons/codlustrator:0.1 check --strict

podman run --rm \
  -v "$PWD:$PWD" -w "$PWD" \
  ghcr.io/jloons/codlustrator:0.1 render
```

### Docker
```bash
docker run --rm \
  -u "$(id -u):$(id -g)" \
  -e HOME=/tmp \
  -v "$PWD:$PWD" -w "$PWD" \
  -v "${HOME}/.cache/codlustrator:/codlustrator-cache" \
  -e CODLUSTRATOR_CACHE_DIR=/codlustrator-cache \
  ghcr.io/jloons/codlustrator:0.1 render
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
./scripts/install.sh --image localhost/codlustrator --tag local --no-pull
# (For Docker: --image codlustrator --tag local --no-pull)
```

### Optional: Creating a Reusable Named Container

If you prefer an interactive shell inside a container rather than ephemeral `--rm` runs:

```bash
podman run -it --name codlustrator-dev \
  --entrypoint /bin/bash \
  -v "$PWD:$PWD" -w "$PWD" \
  ghcr.io/jloons/codlustrator:0.1
```
