#!/usr/bin/env bash
# Build and install BloodTorrent on Linux (x86-64 or arm64, glibc).
#   ./linux/build-app.sh          engine, CLI and TUI, plus the desktop app when its needs are met
#   ./linux/build-app.sh --cli    engine, CLI and TUI only
set -euo pipefail

export PATH="$HOME/.blood/bin:$PATH"
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BIN="$HOME/.local/bin"
DATA="${XDG_DATA_HOME:-$HOME/.local/share}"

command -v blood >/dev/null || { echo "Blood v0.0.23+ is required: https://blood-lang.org" >&2; exit 1; }

# Replace an installed file through a rename, so a running copy keeps working.
put() { install -m "$1" "$2" "$3.new" && mv -f "$3.new" "$3"; }

mkdir -p "$BIN"
echo "Building engine, CLI and TUI..."
(cd "$ROOT" && BLOOD_CPU=native blood build torr.main --opt 3 --lto thin -o "$ROOT/bloodtorrent")
put 755 "$ROOT/bloodtorrent" "$BIN/bloodtorrent"
if [[ ! -e "$BIN/bt" || "$(readlink "$BIN/bt")" == *bloodtorrent ]]; then
    ln -sfn bloodtorrent "$BIN/bt"
else
    echo "Left $BIN/bt alone: it belongs to another program."
fi
echo "Installed $BIN/bloodtorrent"

[[ "${1:-}" == "--cli" ]] && exit 0

CC_UI="${BLOOD_CC:-clang}"
missing=()
major="$("$CC_UI" -dumpversion 2>/dev/null | cut -d. -f1 || true)"
[[ "${major:-0}" -ge 16 ]] || missing+=("Clang 16 or newer")
WGPU=""
for p in "${WGPU_NATIVE:-}" "$HOME/.local/wgpu-native" /usr/local /usr; do
    [[ -n "$p" && -e "$p/include/webgpu/wgpu.h" && -e "$p/lib/libwgpu_native.so" ]] && { WGPU="$p"; break; }
done
[[ -n "$WGPU" ]] || missing+=("wgpu-native v29, unpacked into ~/.local/wgpu-native: https://github.com/gfx-rs/wgpu-native/releases")
for h in wayland-client.h xcb/xcb.h xkbcommon/xkbcommon.h fontconfig/fontconfig.h freetype2/ft2build.h harfbuzz/hb.h; do
    [[ -e "/usr/include/$h" ]] || missing+=("the development package that provides <$h>")
done
if (( ${#missing[@]} )); then
    echo
    echo "Skipped the desktop app. It also needs:"
    printf '  - %s\n' "${missing[@]}"
    exit 0
fi

echo "Building desktop app..."
STAGE="$ROOT/app/.blood/linux-stage"
(cd "$ROOT/app" && blood pkg fetch)
python3 "$ROOT/linux/stage-ui.py" "$ROOT" "$STAGE" "$major"
cat > "$STAGE/cc" <<CC
#!/bin/sh
exec "$CC_UI" -DUI_LINUX_HAS_WGPU=1 -I"$WGPU/include" -L"$WGPU/lib" -Wl,-rpath,"$WGPU/lib" "\$@"
CC
chmod +x "$STAGE/cc"
(cd "$STAGE" && BLOOD_CC="$STAGE/cc" BLOOD_CPU=native blood build torr_app.main --opt 3 --lto thin -o "$ROOT/bloodtorrent-gui")
put 755 "$ROOT/bloodtorrent-gui" "$BIN/bloodtorrent-gui"

ICONS="$DATA/icons/hicolor/1024x1024/apps"
mkdir -p "$ICONS" "$DATA/applications"
put 644 "$ROOT/macos/AppIcon.png" "$ICONS/bloodtorrent.png"
cat > "$DATA/applications/bloodtorrent.desktop" <<DESKTOP
[Desktop Entry]
Type=Application
Name=BloodTorrent
Comment=Stream and download torrents
Exec="$BIN/bloodtorrent-gui"
Icon=$ICONS/bloodtorrent.png
Terminal=false
Categories=Network;FileTransfer;P2P;
Keywords=torrent;magnet;stream;chromecast;
DESKTOP
echo "Installed $BIN/bloodtorrent-gui and a menu entry"
