#!/usr/bin/env bash
# Check an installed copy: the CLI answers, the engine starts and stops, the desktop app opens
# a window. Uses a throwaway home. The window check needs xvfb-run and a Vulkan driver.
#   ./linux/smoke-test.sh [BIN_DIR]      (default /usr/bin)
set -euo pipefail

bin="${1:-/usr/bin}"
HOME="$(mktemp -d)"
export HOME XDG_CONFIG_HOME="$HOME/.config" XDG_DATA_HOME="$HOME/.local/share"
trap '"$bin/bloodtorrent" daemon --stop >/dev/null 2>&1 || true; rm -rf "$HOME"' EXIT
unset WAYLAND_DISPLAY
if [[ "$bin" != /usr/bin ]]; then  # a per-user copy looks for its engine in ~/.local/bin
    mkdir -p "$HOME/.local"
    ln -s "$(cd "$bin" && pwd)" "$HOME/.local/bin"
fi

"$bin/bloodtorrent" --version
"$bin/bloodtorrent" daemon --json
"$bin/bloodtorrent" list
"$bin/bloodtorrent" daemon --stop

if ldd "$bin/bloodtorrent-gui" | grep 'not found'; then exit 1; fi
# timeout ends the app after 8 s and reports 124; any other status means it quit by itself.
status=0
timeout 8 xvfb-run -a -s "-screen 0 980x620x24" "$bin/bloodtorrent-gui" || status=$?
[[ $status == 124 ]] || { echo "The desktop app stopped early (status $status)" >&2; exit 1; }
echo "Desktop app stayed open"
"$bin/bloodtorrent" daemon --json | grep -q '"started":false' || { echo "The desktop app did not start the engine" >&2; exit 1; }
echo "Desktop app started the engine"
