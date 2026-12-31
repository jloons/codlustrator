#!/usr/bin/env bash
# Linux installer for codlustrator (container-backed CLI wrapper via Podman or Docker).
#
# Quick install:
#   curl -fsSL https://raw.githubusercontent.com/jloons/codlustrator/main/scripts/install.sh | bash
#
# Pin a specific image tag:
#   curl -fsSL https://raw.githubusercontent.com/jloons/codlustrator/main/scripts/install.sh | bash -s -- --tag 0.1.0

set -euo pipefail

IMAGE="${CODLUSTRATOR_IMAGE:-ghcr.io/jloons/codlustrator}"
TAG="${CODLUSTRATOR_TAG:-0.1}"
ENGINE="${CODLUSTRATOR_ENGINE:-}"
BIN_DIR="${CODLUSTRATOR_BIN_DIR:-$HOME/.local/bin}"
DO_PULL=1
UNINSTALL=0

usage() {
    cat <<'EOF'
Install the codlustrator CLI wrapper for Linux (requires Podman or Docker).

Usage:
  install.sh [options]

Options:
  --tag <tag>           Container image tag to pull/pin (default: 0.1)
  --image <repo>        Container image repository (default: ghcr.io/jloons/codlustrator)
  --engine <name>       Force container engine: podman or docker (default: auto-detect)
  --bin-dir <dir>       Target directory for wrapper script (default: ~/.local/bin)
  --no-pull             Skip pulling the container image (useful with a local image)
  --uninstall           Remove the installed wrapper script
  -h, --help            Show this help message

Environment overrides:
  CODLUSTRATOR_IMAGE, CODLUSTRATOR_TAG, CODLUSTRATOR_ENGINE, CODLUSTRATOR_BIN_DIR
EOF
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --tag)
            [[ $# -ge 2 ]] || { echo "error: --tag requires a value" >&2; exit 2; }
            TAG="$2"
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
        --bin-dir)
            [[ $# -ge 2 ]] || { echo "error: --bin-dir requires a value" >&2; exit 2; }
            BIN_DIR="$2"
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
    if [[ -f "$TARGET_PATH" ]]; then
        rm -f "$TARGET_PATH"
        echo "Removed ${TARGET_PATH}"
    else
        echo "Nothing to remove at ${TARGET_PATH}"
    fi
    exit 0
fi

if [[ "$(uname -s)" != "Linux" ]]; then
    echo "warning: this installer targets Linux; proceeding anyway on $(uname -s)." >&2
fi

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
        echo "Install Podman or Docker first, then re-run this script." >&2
        exit 1
    fi
fi

IMAGE_REF="${IMAGE}:${TAG}"
echo "Using container engine: ${ENGINE}"
echo "Container image: ${IMAGE_REF}"

if [[ "$DO_PULL" -eq 1 ]]; then
    echo "Pulling ${IMAGE_REF}..."
    "$ENGINE" pull "$IMAGE_REF"
fi

mkdir -p "$BIN_DIR"

TMP_WRAPPER="$(mktemp "${BIN_DIR}/.codlustrator.tmp.XXXXXX")"
cat >"$TMP_WRAPPER" <<EOF
#!/usr/bin/env bash
# Auto-generated container wrapper for codlustrator (${ENGINE}).
# Overrides: CODLUSTRATOR_ENGINE, CODLUSTRATOR_IMAGE, CODLUSTRATOR_TAG,
#            CODLUSTRATOR_ROOT (mount root directory), CODLUSTRATOR_CACHE_DIR.
set -euo pipefail

ENGINE="\${CODLUSTRATOR_ENGINE:-${ENGINE}}"
IMAGE="\${CODLUSTRATOR_IMAGE:-${IMAGE}}"
TAG="\${CODLUSTRATOR_TAG:-${TAG}}"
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

chmod +x "$TMP_WRAPPER"
mv -f "$TMP_WRAPPER" "$TARGET_PATH"

echo "Installed wrapper: ${TARGET_PATH}"

case ":${PATH}:" in
    *":${BIN_DIR}:"*)
        echo "Ready! Verify with: codlustrator --version"
        ;;
    *)
        DISPLAY_BIN_DIR="${BIN_DIR/#$HOME/\$HOME}"
        echo ""
        echo "Note: ${DISPLAY_BIN_DIR} is not currently in your PATH."
        echo "Add it to Bash and reload your shell:"
        echo "  echo 'export PATH=\"${DISPLAY_BIN_DIR}:\$PATH\"' >> ~/.bashrc && source ~/.bashrc"
        echo "Or for Zsh:"
        echo "  echo 'export PATH=\"${DISPLAY_BIN_DIR}:\$PATH\"' >> ~/.zshrc && source ~/.zshrc"
        ;;
esac
