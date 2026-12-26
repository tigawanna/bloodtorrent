#!/bin/sh
# Install the latest BloodTorrent for Linux release into ~/.local (no sudo).
#   curl -fsSL https://raw.githubusercontent.com/tigawanna/bloodtorrent/linux/linux/install.sh | sh
# Pin a version with `sh -s -- linux-v0.2.0`.
set -eu

REPO="tigawanna/bloodtorrent"
VERSION="${1:-latest}"
name="bloodtorrent-linux-amd64"

case "$(uname -s) $(uname -m)" in
  "Linux x86_64") ;;
  *) echo "Only 64-bit Intel/AMD Linux builds are published. For macOS see https://github.com/Illyism/bloodtorrent" >&2; exit 1 ;;
esac

if [ "$VERSION" = latest ]; then
  base="https://github.com/$REPO/releases/latest/download"
else
  base="https://github.com/$REPO/releases/download/$VERSION"
fi
base="${BLOODTORRENT_BASE_URL:-$base}"  # for testing the installer

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT INT TERM

echo "Downloading $name.tar.gz ($VERSION)..."
curl -fsSL "$base/$name.tar.gz" -o "$tmp/$name.tar.gz"
curl -fsSL "$base/SHA256SUMS" -o "$tmp/SHA256SUMS"

# Refuse to install anything whose hash doesn't match the release's SHA256SUMS.
expected=$(awk -v name="$name.tar.gz" '$2 == name { print $1 }' "$tmp/SHA256SUMS")
actual=$(sha256sum "$tmp/$name.tar.gz" | awk '{ print $1 }')
if [ -z "$expected" ] || [ "$actual" != "$expected" ]; then
  echo "Checksum mismatch: expected ${expected:-none}, got $actual" >&2
  exit 1
fi
echo "Checksum verified."
tar -xzf "$tmp/$name.tar.gz" -C "$tmp"

src="$tmp/$name"
bin="$HOME/.local/bin"
lib="$HOME/.local/lib/bloodtorrent"
data="${XDG_DATA_HOME:-$HOME/.local/share}"
icons="$data/icons/hicolor/512x512/apps"
mkdir -p "$bin" "$lib" "$data/applications" "$icons"

# Replace files through a rename, so a running copy keeps working.
put() { install -m "$1" "$2" "$3.new" && mv -f "$3.new" "$3"; }
put 644 "$src/lib/bloodtorrent/libwgpu_native.so" "$lib/libwgpu_native.so"
put 644 "$src/lib/bloodtorrent/wgpu-native.LICENSE" "$lib/wgpu-native.LICENSE"
put 755 "$src/bin/bloodtorrent" "$bin/bloodtorrent"
put 755 "$src/bin/bloodtorrent-gui" "$bin/bloodtorrent-gui"
if [ ! -e "$bin/bt" ] || [ "$(readlink "$bin/bt")" = bloodtorrent ]; then
  ln -sfn bloodtorrent "$bin/bt"
else
  echo "Left $bin/bt alone: it belongs to another program."
fi
put 644 "$src/share/icons/hicolor/512x512/apps/bloodtorrent.png" "$icons/bloodtorrent.png"
sed "s|^Exec=.*|Exec=\"$bin/bloodtorrent-gui\"|; s|^Icon=.*|Icon=$icons/bloodtorrent.png|" \
  "$src/share/applications/bloodtorrent.desktop" > "$tmp/bloodtorrent.desktop"
put 644 "$tmp/bloodtorrent.desktop" "$data/applications/bloodtorrent.desktop"

echo "Installed BloodTorrent. Open it from your app menu, or run: bloodtorrent"
missing=$(ldd "$bin/bloodtorrent-gui" | awk '/not found/ { print $1 }')
[ -z "$missing" ] || echo "The desktop app also needs these system libraries:" $missing
case ":$PATH:" in
  *":$bin:"*) ;;
  *) echo "Add $bin to your PATH to run it by name." ;;
esac
