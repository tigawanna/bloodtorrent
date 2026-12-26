#!/usr/bin/env bash
# Package a portable build as a .deb and a .tar.gz, plus SHA256SUMS:
#   ./linux/build-app.sh --dist .build && ./linux/package.sh .build 0.2.0 dist
set -euo pipefail

[[ $# -eq 3 ]] || { sed -n '2,3s/^# \{0,1\}//p' "$0" >&2; exit 2; }
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
tree="$1" version="$2" out="$3"
[[ "$version" =~ ^[0-9][0-9A-Za-z.~+-]*$ ]] || { echo "Not a version: $version" >&2; exit 1; }
for f in bin/bloodtorrent bin/bloodtorrent-gui lib/bloodtorrent/libwgpu_native.so; do
    [[ -f "$tree/$f" ]] || { echo "$tree/$f is missing; run build-app.sh --dist first" >&2; exit 1; }
done
mkdir -p "$out"
out="$(cd "$out" && pwd)"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

name=bloodtorrent-linux-amd64
mkdir "$work/$name"
cp -a "$tree/." "$ROOT/LICENSE" "$work/$name/"
tar -C "$work" --owner=0 --group=0 -czf "$out/$name.tar.gz" "$name"

pkg="$work/deb"
mkdir -p "$pkg/DEBIAN" "$pkg/usr/share/doc/bloodtorrent"
cp -a "$tree/." "$pkg/usr/"
install -m 644 "$ROOT/LICENSE" "$pkg/usr/share/doc/bloodtorrent/copyright"
find "$pkg" -type d -exec chmod 755 {} +
# A hyphen would start a Debian revision, and ~ sorts pre-releases before the release.
cat > "$pkg/DEBIAN/control" <<CONTROL
Package: bloodtorrent
Version: ${version/-/\~}
Architecture: amd64
Maintainer: tigawanna <tigawanna@users.noreply.github.com>
Section: net
Priority: optional
Installed-Size: $(du -sk "$pkg/usr" | cut -f1)
Homepage: https://github.com/tigawanna/bloodtorrent
Depends: libc6 (>= 2.38), libssl3t64 | libssl3, libwayland-client0, libxcb1, libxkbcommon0, libharfbuzz0b, libfontconfig1, libfreetype6, libvulkan1, xdg-utils
Recommends: mesa-vulkan-drivers, zenity | kdialog, ffmpeg, vlc | mpv
Description: BitTorrent streamer and Chromecast player
 Engine, command line, terminal UI and desktop app. This is the Linux port of
 https://github.com/Illyism/bloodtorrent
CONTROL
dpkg-deb --build --root-owner-group "$pkg" "$out/$name.deb" >/dev/null

(cd "$out" && sha256sum "$name.deb" "$name.tar.gz" > SHA256SUMS)
ls -lh "$out"
