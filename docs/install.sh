#!/bin/sh
# One-line installer for CommonML (macOS & Linux).
# Downloads the latest release archive, or bootstraps from source if needed.
set -eu

REPO="RohanGoparaju028/CommonML"
PREFIX=${PREFIX:-"$HOME/.local"}
BIN_DIR="$PREFIX/bin"
SHARE_DIR="$PREFIX/share/commonml"

os=$(uname -s)
case "$os" in
    Darwin) asset="commonml-macos-latest.tar.gz" ;;
    Linux)  asset="commonml-ubuntu-latest.tar.gz" ;;
    *)
        echo "Unsupported OS for install.sh: $os" >&2
        exit 1
        ;;
esac

work=$(mktemp -d "${TMPDIR:-/tmp}/commonml-install.XXXXXX")
trap 'rm -rf "$work"' EXIT

url="https://github.com/$REPO/releases/latest/download/$asset"
echo "Downloading CommonML from $url ..."
if command -v curl >/dev/null 2>&1 && curl -fsSL "$url" -o "$work/commonml.tar.gz" 2>/dev/null; then
    tar -xzf "$work/commonml.tar.gz" -C "$work"
    mkdir -p "$BIN_DIR" "$SHARE_DIR"
    cp "$work/commonml/bin/cml" "$BIN_DIR/cml"
    chmod 755 "$BIN_DIR/cml"
    cp -R "$work/commonml/share/commonml/." "$SHARE_DIR/"
    echo "Installed cml to $BIN_DIR/cml"
else
    echo "Prebuilt release archive unavailable; bootstrapping from main..."
    git clone --depth 1 "https://github.com/$REPO.git" "$work/src"
    PREFIX="$PREFIX" sh "$work/src/install.sh"
fi

case ":$PATH:" in
    *":$BIN_DIR:"*) echo "Ready: run 'cml new my_app' from any directory." ;;
    *) echo "Add '$BIN_DIR' to your PATH to run 'cml' from any directory." ;;
esac
