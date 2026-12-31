#!/usr/bin/env bash
# Linux user-level installer for codlustrator (~/.local/bin/codlustrator).
#
# Default (native prebuilt binary from GitHub Releases — no root or container required):
#   curl -fsSL https://raw.githubusercontent.com/jloons/codlustrator/main/scripts/install.sh | bash
#
# Pin a specific release tag:
#   curl -fsSL https://raw.githubusercontent.com/jloons/codlustrator/main/scripts/install.sh | bash -s -- --tag vX.Y.Z
#
# Container-backed wrapper mode (requires Podman or Docker):
#   curl -fsSL https://raw.githubusercontent.com/jloons/codlustrator/main/scripts/install.sh | bash -s -- --container

set -euo pipefail

REPO="${CODLUSTRATOR_REPO:-jloons/codlustrator}"
MODE="native"
TAG="${CODLUSTRATOR_TAG:-}"
BIN_DIR="${CODLUSTRATOR_BIN_DIR:-$HOME/.local/bin}"
IMAGE="${CODLUSTRATOR_IMAGE:-ghcr.io/${REPO}}"
ENGINE="${CODLUSTRATOR_ENGINE:-}"
DO_PULL=1
UNINSTALL=0

usage() {
    cat <<'EOF'
Install codlustrator for the current Linux user into ~/.local/bin/codlustrator.

Usage:
  install.sh [options]

Modes:
  --native              Install prebuilt native Linux binary from GitHub Releases (default)
  --container           Install Podman/Docker container wrapper instead of native binary

Common options:
  --tag <tag>           Release or image tag (default: latest; e.g. vX.Y.Z native or X.Y.Z container)
  --bin-dir <dir>       Target user binary directory (default: ~/.local/bin)
  --uninstall           Remove the installed binary or wrapper script
  -h, --help            Show this help message

Container-mode options (--container):
  --image <repo>        Container image repository (default: ghcr.io/jloons/codlustrator)
  --engine <name>       Force container engine: podman or docker (default: auto-detect)
  --no-pull             Skip pulling the container image (useful with a local image)

Environment overrides:
  CODLUSTRATOR_REPO, CODLUSTRATOR_TAG, CODLUSTRATOR_BIN_DIR,
  CODLUSTRATOR_IMAGE, CODLUSTRATOR_ENGINE, CODLUSTRATOR_RELEASE_BASE_URL
EOF
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --native)
            MODE="native"
            shift
            ;;
        --container)
            MODE="container"
            shift
            ;;
        --tag)
            [[ $# -ge 2 ]] || { echo "error: --tag requires a value" >&2; exit 2; }
            TAG="$2"
            shift 2
            ;;
        --bin-dir)
            [[ $# -ge 2 ]] || { echo "error: --bin-dir requires a value" >&2; exit 2; }
            BIN_DIR="$2"
            shift 2
            ;;
        --image)
            [[ $# -ge 2 ]] || { echo "error: --image requires a value" >&2; exit 2; }
            IMAGE="$2"
            shift 2
            ;;
        --engine)
            [[ $# -ge 2 ]] || { echo "error: --engine requires a value" >&2; exit 2; }
            ENGINE="$2"
            shift 2
            ;;
        --no-pull)
            DO_PULL=0
            shift
            ;;
        --uninstall)
            UNINSTALL=1
            shift
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            echo "error: unknown option '$1' (run with --help)" >&2
            exit 2
            ;;
    esac
done

TARGET_PATH="${BIN_DIR}/codlustrator"

if [[ "$UNINSTALL" -eq 1 ]]; then
    if [[ -f "$TARGET_PATH" || -L "$TARGET_PATH" ]]; then
        rm -f "$TARGET_PATH"
        echo "Removed ${TARGET_PATH}"
    else
        echo "Nothing to remove at ${TARGET_PATH}"
    fi
    exit 0
fi

if [[ "$(uname -s)" != "Linux" ]]; then
    echo "error: this installer targets Linux (detected $(uname -s))." >&2
    exit 1
fi

print_path_hint() {
    case ":${PATH}:" in
        *":${BIN_DIR}:"*)
            echo "Ready! Verify with: codlustrator --version"
            ;;
        *)
            local display_dir="${BIN_DIR/#$HOME/\$HOME}"
            echo ""
            echo "Note: ${display_dir} is not currently in your PATH."
            echo "Add it to Bash and reload your shell:"
            echo "  echo 'export PATH=\"${display_dir}:\$PATH\"' >> ~/.bashrc && source ~/.bashrc"
            echo "Or for Zsh:"
            echo "  echo 'export PATH=\"${display_dir}:\$PATH\"' >> ~/.zshrc && source ~/.zshrc"
            ;;
    esac
}

install_native() {
    local arch_raw arch asset base_url
    arch_raw="$(uname -m)"
    case "$arch_raw" in
        x86_64|amd64) arch="x86_64" ;;
        aarch64|arm64) arch="arm64" ;;
        *)
            echo "error: unsupported Linux architecture '${arch_raw}' (supported: x86_64, arm64)" >&2
            echo "Tip: try '--container' or build from source with scons." >&2
            exit 1
            ;;
    esac

    if ! command -v curl >/dev/null 2>&1; then
        echo "error: 'curl' is required to download release artifacts." >&2
        exit 1
    fi
    if ! command -v tar >/dev/null 2>&1; then
        echo "error: 'tar' is required to extract release archives." >&2
        exit 1
    fi

    asset="codlustrator-linux-${arch}.tar.gz"
    if [[ -n "${CODLUSTRATOR_RELEASE_BASE_URL:-}" ]]; then
        base_url="${CODLUSTRATOR_RELEASE_BASE_URL%/}"
    elif [[ -z "$TAG" || "$TAG" == "latest" ]]; then
        base_url="https://github.com/${REPO}/releases/latest/download"
    else
        base_url="https://github.com/${REPO}/releases/download/${TAG}"
    fi

    TMP_DIR="$(mktemp -d)"
    trap '[[ -n "${TMP_DIR:-}" ]] && rm -rf "$TMP_DIR"' EXIT

    echo "Downloading ${asset} from ${base_url}..."
    curl -fsSL "${base_url}/${asset}" -o "${TMP_DIR}/${asset}"

    if command -v sha256sum >/dev/null 2>&1; then
        if curl -fsSL "${base_url}/SHA256SUMS" -o "${TMP_DIR}/SHA256SUMS" 2>/dev/null; then
            echo "Verifying SHA-256 checksum..."
            (
                cd "$TMP_DIR"
                grep "  ${asset}\$" SHA256SUMS | sha256sum -c -
            )
        else
            echo "warning: SHA256SUMS not found for this release; skipping checksum verification." >&2
        fi
    fi

    tar -xzf "${TMP_DIR}/${asset}" -C "$TMP_DIR"
    if [[ ! -f "${TMP_DIR}/codlustrator" ]]; then
        echo "error: archive ${asset} did not contain expected 'codlustrator' binary." >&2
        exit 1
    fi

    mkdir -p "$BIN_DIR"
    local tmp_bin
    tmp_bin="$(mktemp "${BIN_DIR}/.codlustrator.tmp.XXXXXX")"
    cp "${TMP_DIR}/codlustrator" "$tmp_bin"
    chmod 755 "$tmp_bin"
    mv -f "$tmp_bin" "$TARGET_PATH"

    echo "Installed native binary: ${TARGET_PATH}"

    if ! command -v git >/dev/null 2>&1; then
        echo ""
        echo "Warning: 'git' was not found in PATH."
        echo "Remote 'git:' packages (codlustrator deps sync/update) require git."
        echo "Install it with your system package manager, e.g.:"
        echo "  sudo apt install git   # Debian/Ubuntu"
        echo "  sudo dnf install git   # Fedora/RHEL"
        echo "  sudo pacman -S git     # Arch"
    fi

    print_path_hint
}

install_container() {
    local tag="${TAG:-latest}"

    if [[ -n "$ENGINE" ]]; then
        if [[ "$ENGINE" != "podman" && "$ENGINE" != "docker" ]]; then
            echo "error: unsupported engine '$ENGINE' (expected 'podman' or 'docker')" >&2
            exit 2
        fi
        if ! command -v "$ENGINE" >/dev/null 2>&1; then
            echo "error: requested engine '$ENGINE' was not found in PATH" >&2
            exit 1
        fi
    else
        if command -v podman >/dev/null 2>&1; then
            ENGINE="podman"
        elif command -v docker >/dev/null 2>&1; then
            ENGINE="docker"
        else
            echo "error: neither 'podman' nor 'docker' is installed or in PATH." >&2
            echo "Install Podman or Docker first, or run without --container for native install." >&2
            exit 1
        fi
    fi

    local image_ref="${IMAGE}:${tag}"
    echo "Using container engine: ${ENGINE}"
    echo "Container image: ${image_ref}"

    if [[ "$DO_PULL" -eq 1 ]]; then
        echo "Pulling ${image_ref}..."
        "$ENGINE" pull "$image_ref"
    fi

    mkdir -p "$BIN_DIR"
    local tmp_wrapper
    tmp_wrapper="$(mktemp "${BIN_DIR}/.codlustrator.tmp.XXXXXX")"
    cat >"$tmp_wrapper" <<EOF
#!/usr/bin/env bash
# Auto-generated container wrapper for codlustrator (${ENGINE}).
# Overrides: CODLUSTRATOR_ENGINE, CODLUSTRATOR_IMAGE, CODLUSTRATOR_TAG,
#            CODLUSTRATOR_ROOT (mount root directory), CODLUSTRATOR_CACHE_DIR.
set -euo pipefail

ENGINE="\${CODLUSTRATOR_ENGINE:-${ENGINE}}"
IMAGE="\${CODLUSTRATOR_IMAGE:-${IMAGE}}"
TAG="\${CODLUSTRATOR_TAG:-${tag}}"
IMAGE_REF="\${IMAGE}:\${TAG}"

MOUNT_ROOT="\${CODLUSTRATOR_ROOT:-\$PWD}"
MOUNT_ROOT="\$(cd "\$MOUNT_ROOT" && pwd -P)"
WORK_DIR="\$(pwd -P)"

case "\$WORK_DIR" in
    "\$MOUNT_ROOT"|"\$MOUNT_ROOT"/*) ;;
    *)
        echo "error: current directory (\$WORK_DIR) is outside CODLUSTRATOR_ROOT (\$MOUNT_ROOT)" >&2
        exit 2
        ;;
esac

CACHE_DIR="\${CODLUSTRATOR_CACHE_DIR:-\${XDG_CACHE_HOME:-\$HOME/.cache}/codlustrator}"
mkdir -p "\$CACHE_DIR"

SELINUX_OPT=""
if command -v getenforce >/dev/null 2>&1 && [[ "\$(getenforce 2>/dev/null || true)" == "Enforcing" ]]; then
    SELINUX_OPT=":z"
fi

ARGS=(
    run --rm
    -v "\${MOUNT_ROOT}:\${MOUNT_ROOT}\${SELINUX_OPT}"
    -w "\$WORK_DIR"
    -v "\${CACHE_DIR}:/codlustrator-cache\${SELINUX_OPT}"
    -e "CODLUSTRATOR_CACHE_DIR=/codlustrator-cache"
    -e "HOME=/tmp"
)

if [[ "\$ENGINE" == "docker" ]]; then
    ARGS+=(-u "\$(id -u):\$(id -g)")
fi

if [[ -d /usr/share/fonts ]]; then
    ARGS+=(-v "/usr/share/fonts:/usr/share/fonts:ro")
fi

exec "\$ENGINE" "\${ARGS[@]}" "\$IMAGE_REF" "\$@"
EOF

    chmod 755 "$tmp_wrapper"
    mv -f "$tmp_wrapper" "$TARGET_PATH"

    echo "Installed container wrapper: ${TARGET_PATH}"
    print_path_hint
}

if [[ "$MODE" == "container" ]]; then
    install_container
else
    install_native
fi
