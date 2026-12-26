#!/usr/bin/env bash
# Build BloodTorrent on Linux (x86-64 or arm64, glibc).
#   ./linux/build-app.sh             build for this machine and install into ~/.local
#   ./linux/build-app.sh --cli       the same, without the desktop app
#   ./linux/build-app.sh --dist DIR  portable build into DIR/{bin,lib,share}, for package.sh. Inside the
#                                    repo, use a hidden folder such as .build: Blood reads the others
set -euo pipefail

export PATH="$HOME/.blood/bin:$PATH"
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PREFIX="$HOME/.local"
DATA="${XDG_DATA_HOME:-$HOME/.local/share}"
MODE=install
export BLOOD_CPU=native

case "${1:-}" in
    "") ;;
    --cli) MODE=cli ;;
    --dist)
        MODE=dist
        mkdir -p "${2:?--dist needs a folder}"
        PREFIX="$(cd "$2" && pwd)"
        DATA="$PREFIX/share"
        # Any 64-bit PC since about 2009, instead of only this one.
        if [[ "$(uname -m)" == x86_64 ]]; then BLOOD_CPU=x86-64-v2; else BLOOD_CPU=generic; fi ;;
    *) sed -n '2,6s/^# \{0,1\}//p' "$0" >&2; exit 2 ;;
esac
BIN="$PREFIX/bin"
LIB="$PREFIX/lib/bloodtorrent"

command -v blood >/dev/null || { echo "Blood v0.0.23 is required: run ./linux/setup.sh" >&2; exit 1; }

# Replace an installed file through a rename, so a running copy keeps working.
put() { install -m "$1" "$2" "$3.new" && mv -f "$3.new" "$3"; }

mkdir -p "$BIN"
echo "Building engine, CLI and TUI..."
(cd "$ROOT" && blood build torr.main --opt 3 --lto thin -o "$ROOT/bloodtorrent")
put 755 "$ROOT/bloodtorrent" "$BIN/bloodtorrent"
if [[ ! -e "$BIN/bt" || "$(readlink "$BIN/bt")" == *bloodtorrent ]]; then
    ln -sfn bloodtorrent "$BIN/bt"
else
    echo "Left $BIN/bt alone: it belongs to another program."
fi
echo "Installed $BIN/bloodtorrent"

[[ "$MODE" == cli ]] && exit 0

CC_UI="${BLOOD_CC:-clang}"
missing=()
major="$("$CC_UI" -dumpversion 2>/dev/null | cut -d. -f1 || true)"
[[ "${major:-0}" -ge 16 ]] || missing+=("Clang 16 or newer")
WGPU=""
for p in "${WGPU_NATIVE:-}" "$HOME/.local/wgpu-native" /usr/local /usr; do
    [[ -n "$p" && -e "$p/include/webgpu/wgpu.h" && -e "$p/lib/libwgpu_native.so" ]] && { WGPU="$p"; break; }
done
[[ -n "$WGPU" ]] || missing+=("wgpu-native v29: run ./linux/setup.sh")
for h in wayland-client.h xcb/xcb.h xkbcommon/xkbcommon.h fontconfig/fontconfig.h freetype2/ft2build.h harfbuzz/hb.h; do
    [[ -e "/usr/include/$h" ]] || missing+=("the development package that provides <$h>")
done
if (( ${#missing[@]} )); then
    echo
    echo "Skipped the desktop app. It also needs:"
    printf '  - %s\n' "${missing[@]}"
    [[ "$MODE" == dist ]] && exit 1  # a package must be complete
    exit 0
fi

echo "Building desktop app..."
STAGE="$ROOT/app/.blood/linux-stage"
(cd "$ROOT/app" && blood pkg fetch)
python3 "$ROOT/linux/stage-ui.py" "$ROOT" "$STAGE" "$major"
# wgpu-native is installed next to the app and found relative to it.
cat > "$STAGE/cc" <<CC
#!/bin/sh
exec "$CC_UI" -DUI_LINUX_HAS_WGPU=1 -I"$WGPU/include" -L"$WGPU/lib" '-Wl,-rpath,\$ORIGIN/../lib/bloodtorrent' "\$@"
CC
chmod +x "$STAGE/cc"
(cd "$STAGE" && BLOOD_CC="$STAGE/cc" blood build torr_app.main --opt 3 --lto thin -o "$ROOT/bloodtorrent-gui")

ICONS="$DATA/icons/hicolor/512x512/apps"
mkdir -p "$LIB" "$ICONS" "$DATA/applications"
put 644 "$WGPU/lib/libwgpu_native.so" "$LIB/libwgpu_native.so"
put 644 "$ROOT/linux/wgpu-native.LICENSE" "$LIB/wgpu-native.LICENSE"
put 755 "$ROOT/bloodtorrent-gui" "$BIN/bloodtorrent-gui"
put 644 "$ROOT/linux/bloodtorrent.png" "$ICONS/bloodtorrent.png"
put 644 "$ROOT/linux/bloodtorrent.desktop" "$DATA/applications/bloodtorrent.desktop"
if [[ "$MODE" == install ]]; then  # ~/.local/bin may not be on the desktop session's PATH
    sed -i "s|^Exec=.*|Exec=\"$BIN/bloodtorrent-gui\"|; s|^Icon=.*|Icon=$ICONS/bloodtorrent.png|" \
        "$DATA/applications/bloodtorrent.desktop"
fi
echo "Installed $BIN/bloodtorrent-gui and a menu entry"
