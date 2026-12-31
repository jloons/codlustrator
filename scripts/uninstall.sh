#!/usr/bin/env bash
# Linux uninstaller for codlustrator (works for both native binary and container wrapper installs).
#
# Quick uninstall (removes ~/.local/bin/codlustrator only):
#   curl -fsSL https://raw.githubusercontent.com/jloons/codlustrator/main/scripts/uninstall.sh | bash
#
# Full cleanup (removes binary/wrapper, ALL local container image tags, and package cache):
#   curl -fsSL https://raw.githubusercontent.com/jloons/codlustrator/main/scripts/uninstall.sh | bash -s -- --purge

set -euo pipefail

IMAGE="${CODLUSTRATOR_IMAGE:-ghcr.io/jloons/codlustrator}"
TAG="${CODLUSTRATOR_TAG:-}"
ENGINE="${CODLUSTRATOR_ENGINE:-}"
BIN_DIR="${CODLUSTRATOR_BIN_DIR:-$HOME/.local/bin}"
CACHE_DIR="${CODLUSTRATOR_CACHE_DIR:-${XDG_CACHE_HOME:-$HOME/.cache}/codlustrator}"
REMOVE_IMAGE=0
REMOVE_CACHE=0

usage() {
    cat <<'EOF'
Uninstall codlustrator from ~/.local/bin (native binary or container wrapper).

Usage:
  uninstall.sh [options]

Options:
  --bin-dir <dir>       Directory where codlustrator was installed (default: ~/.local/bin)
  --remove-cache        Also remove the local package cache (~/.cache/codlustrator)
  --remove-image        Also remove local container image(s) for ghcr.io/jloons/codlustrator
  --purge               Remove binary/wrapper, local package cache, and ALL local image tags
  --tag <tag>           Remove only a specific container image tag (default: all local tags)
  --image <repo>        Container image repository (default: ghcr.io/jloons/codlustrator)
  --engine <name>       Force container engine: podman or docker (default: auto-detect)
  -h, --help            Show this help message

Environment overrides:
  CODLUSTRATOR_IMAGE, CODLUSTRATOR_TAG, CODLUSTRATOR_ENGINE,
  CODLUSTRATOR_BIN_DIR, CODLUSTRATOR_CACHE_DIR
EOF
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --bin-dir)
            [[ $# -ge 2 ]] || { echo "error: --bin-dir requires a value" >&2; exit 2; }
            BIN_DIR="$2"
            shift 2
            ;;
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
        --remove-image)
            REMOVE_IMAGE=1
            shift
            ;;
        --remove-cache)
            REMOVE_CACHE=1
            shift
            ;;
        --purge)
            REMOVE_IMAGE=1
            REMOVE_CACHE=1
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

if [[ -f "$TARGET_PATH" || -L "$TARGET_PATH" ]]; then
    rm -f "$TARGET_PATH"
    echo "Removed: ${TARGET_PATH}"
else
    echo "Not found at ${TARGET_PATH}"
fi

if [[ "$REMOVE_IMAGE" -eq 1 ]]; then
    if [[ -z "$ENGINE" ]]; then
        if command -v podman >/dev/null 2>&1; then
            ENGINE="podman"
        elif command -v docker >/dev/null 2>&1; then
            ENGINE="docker"
        fi
    fi

    if [[ -n "$ENGINE" ]]; then
        if [[ -n "$TAG" ]]; then
            IMAGE_REF="${IMAGE}:${TAG}"
            if "$ENGINE" image inspect "$IMAGE_REF" >/dev/null 2>&1; then
                "$ENGINE" rmi "$IMAGE_REF"
                echo "Removed container image: ${IMAGE_REF}"
            else
                echo "Container image not found locally: ${IMAGE_REF}"
            fi
        else
            mapfile -t IMAGE_REFS < <(
                "$ENGINE" images --format '{{.Repository}}:{{.Tag}}' --filter "reference=${IMAGE}" 2>/dev/null \
                    | awk 'NF && $0 !~ /:<none>$/' \
                    | sort -u
            )
            if [[ "${#IMAGE_REFS[@]}" -gt 0 ]]; then
                "$ENGINE" rmi "${IMAGE_REFS[@]}"
                printf 'Removed container image: %s\n' "${IMAGE_REFS[@]}"
            else
                echo "No local container images found for ${IMAGE}"
            fi
        fi
    else
        echo "warning: neither podman nor docker found; skipped removing container images for ${IMAGE}" >&2
    fi
fi

if [[ "$REMOVE_CACHE" -eq 1 ]]; then
    if [[ -d "$CACHE_DIR" ]]; then
        rm -rf "$CACHE_DIR"
        echo "Removed cache directory: ${CACHE_DIR}"
    else
        echo "No cache directory found at ${CACHE_DIR}"
    fi
fi

if [[ "$REMOVE_IMAGE" -eq 0 && "$REMOVE_CACHE" -eq 0 ]]; then
    echo "Tip: pass --remove-cache (or --purge) to also remove cached packages (${CACHE_DIR}) and any local OCI images."
fi
