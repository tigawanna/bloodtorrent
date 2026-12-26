#!/usr/bin/env bash
# Download the two build tools that Linux distributions don't package, at the versions this
# branch is tested with, and check them against pinned SHA-256 sums:
#   Blood 0.0.23           -> ~/.blood
#   wgpu-native 29.0.1.1   -> ~/.local/wgpu-native   (desktop app only)
# Anything already installed is left as it is. x86-64 only.
set -euo pipefail

BLOOD_VERSION=0.0.23
BLOOD_SHA256=22bc7b4896607dfc0d69dab91db54416b94367b81646e77d12054f682866ec9a
WGPU_VERSION=v29.0.1.1
WGPU_SHA256=95a4d90c071005a98d03eab348beaa6b07e16eb00d1dcdb9f8348f75eb97ec5a

[[ "$(uname -m)" == x86_64 ]] || { echo "This script covers x86-64 only." >&2; exit 1; }
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT

fetch() { # URL SHA256 FILE
    curl -fL --retry 3 --no-progress-meter -o "$3" "$1"
    echo "$2  $3" | sha256sum --check --quiet
}

if [[ -x "$HOME/.blood/bin/blood" ]]; then
    echo "Blood is already installed: $("$HOME/.blood/bin/blood" --version | head -1)"
else
    echo "Downloading Blood $BLOOD_VERSION (134 MB)..."
    fetch "https://github.com/anomalyco/blood/releases/download/v$BLOOD_VERSION/blood-$BLOOD_VERSION-linux-x86_64.tar.gz" \
        "$BLOOD_SHA256" "$tmp/blood.tar.gz"
    mkdir "$tmp/blood"
    tar -xzf "$tmp/blood.tar.gz" -C "$tmp/blood"
    src="$(dirname "$(find "$tmp/blood" -maxdepth 3 -type f -name blood | head -1)")"
    mkdir -p "$HOME/.blood/toolchains" "$HOME/.blood/bin"
    mv "$src" "$HOME/.blood/toolchains/v$BLOOD_VERSION"
    ln -sfn "toolchains/v$BLOOD_VERSION" "$HOME/.blood/default"
    ln -sfn ../default/blood "$HOME/.blood/bin/blood"
    echo "Installed Blood in ~/.blood"
fi

if [[ -e "$HOME/.local/wgpu-native/lib/libwgpu_native.so" ]]; then
    echo "wgpu-native is already installed"
else
    echo "Downloading wgpu-native $WGPU_VERSION (16 MB)..."
    fetch "https://github.com/gfx-rs/wgpu-native/releases/download/$WGPU_VERSION/wgpu-linux-x86_64-release.zip" \
        "$WGPU_SHA256" "$tmp/wgpu.zip"
    mkdir -p "$HOME/.local/wgpu-native"
    python3 -I -m zipfile -e "$tmp/wgpu.zip" "$HOME/.local/wgpu-native"
    echo "Installed wgpu-native in ~/.local/wgpu-native"
fi
