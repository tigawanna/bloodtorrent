<p align="center">
  <img src="docs/linux.png" alt="BloodTorrent running on Linux" width="820" />
</p>

<p align="center">
  <strong>BloodTorrent for Linux</strong> &middot; <a href="https://github.com/tigawanna/bloodtorrent/releases/latest">Download</a> &middot; <a href="https://github.com/Illyism/bloodtorrent">Original macOS version</a>
</p>

<p align="center">
  <a href="https://github.com/tigawanna/bloodtorrent/actions/workflows/linux.yml"><img src="https://github.com/tigawanna/bloodtorrent/actions/workflows/linux.yml/badge.svg?branch=linux" alt="Linux build status" /></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-1f1f27?style=flat-square" alt="MIT License" /></a>
</p>

> [!NOTE]
> This is a fork of [Illyism/bloodtorrent](https://github.com/Illyism/bloodtorrent) that adds Linux support. **On a Mac, use [the original](https://github.com/Illyism/bloodtorrent).** This fork doesn't build or test the macOS app.

Native BitTorrent engine, instant video/audio streamer, CastV2 TV player, TUI, CLI, single-tool MCP server, and GPU-drawn desktop app written from scratch in [Blood](https://blood-lang.org).

- **2.2 MB engine and 2.2 MB desktop app**, plus the 9 MB wgpu library: zero Electron/WebView, zero third-party Blood packages.
- **Zero open ports at idle:** owner-only `0600` Unix socket; BitTorrent, local stream, and LAN Cast ports bind on demand and close on stop.
- **Stream or download anything:** sequential streaming into VLC or mpv, native CastV2 to Chromecast & Samsung TVs (10-bit HEVC HLS, WebVTT subs, lossless FLAC), plus automatic handling for audio albums, books, comics, and archives.
- **CLI, TUI & 1-tool MCP:** interactive 24-bit TUI (`bt`), scriptable CLI, and one unified `bloodtorrent` MCP tool (`16` actions).

## Benchmarks (macOS, M5 Max)

Measured by the original project on macOS. They have not been repeated on Linux.

512 MiB x 4 seeders, 3-run medians against the same local C `mmap` BEP 3/6/10 seeder, SHA-256 verified (wire throughput excluding Transmission's 10s idle rechoke):

| Client | Language | Wire MiB/s | Wire Time | CPU s/GiB | Binary |
|---|---|---:|---:|---:|---:|
| **BloodTorrent 0.2** | **Blood** | **`1,057`** | **`484 ms`** | **`1.22`** | **`1.7 MB`** |
| librqbit 9.1 | Rust | `835` | `613 ms` | `2.36` | `15.0 MB` |
| aria2 1.37 | C++ | `137` | `3,745 ms` | `4.86` | `3.2 MB` |
| Transmission 4.1.5 | C++ | `119` | `4,301 ms` | `2.30` | `2.9 MB` |

Single seeder (`128 MiB`): **`1,019 MiB/s`** (`126 ms`) vs Rust `360`, aria2 `178`, Transmission `42`. Live MP4 stream (`moov` at end): **`127 ms`** to first frame, **`1%` CPU**, **`9 MiB` RSS**.

## Install

For 64-bit Intel/AMD PCs with glibc 2.38 or newer, such as Ubuntu 24.04 or Debian 13. This installs into `~/.local`, without `sudo`:

```bash
curl -fsSL https://raw.githubusercontent.com/tigawanna/bloodtorrent/linux/linux/install.sh | sh
```

Or download `bloodtorrent-linux-amd64.deb` from the [latest release](https://github.com/tigawanna/bloodtorrent/releases/latest) and install it for everyone on the computer:

```bash
sudo apt install ./bloodtorrent-linux-amd64.deb
```

Either way you get BloodTorrent in the app menu, and `bloodtorrent` (or `bt`) in the terminal.

- The desktop app needs a Vulkan driver. The file picker needs `zenity` or `kdialog`.
- Streams open in VLC or mpv, or in your browser if neither is installed.
- `ffmpeg` is optional, for casting MKV/HEVC files and for subtitles.
- Casting has only been tested against a simulated Chromecast so far. Reports from real TVs are welcome.

## Build from source

`linux/setup.sh` downloads [Blood](https://blood-lang.org) 0.0.23 and [wgpu-native](https://github.com/gfx-rs/wgpu-native) 29, and checks both against pinned checksums. The rest comes from your distribution. On Ubuntu:

```bash
sudo apt install clang lld libwayland-dev libxcb1-dev libxkbcommon-dev libfreetype-dev libharfbuzz-dev libfontconfig-dev
git clone https://github.com/tigawanna/bloodtorrent.git --branch linux
cd bloodtorrent
./linux/setup.sh
./linux/build-app.sh
```

`build-app.sh` installs into `~/.local`. Add `--cli` to leave out the desktop app.

## Usage

```bash
bt                                             # Interactive TUI
bt app                                         # Open the desktop app
bt stream "magnet:?xt=urn:btih:..."            # Stream in VLC or mpv
bt stream "magnet:..." --cast "Living Room"    # Cast to TV
bt add "magnet:?xt=urn:btih:..."               # Download video, audio, books, comics, files
bt cast ~/Movies/movie.mkv --device "TV"       # Cast local video or FLAC
bt mcp                                         # Single-tool MCP server (stdio)
```

MCP config:

```json
{ "mcpServers": { "bloodtorrent": { "command": "bloodtorrent", "args": ["mcp"] } } }
```

## Branches and releases

- `linux` is this fork's main branch. Every push [builds, installs and starts the app](.github/workflows/linux.yml), and keeps the packages for 14 days on the workflow run.
- `main` is an untouched copy of the original project. To bring in its changes, update `main` and merge it into `linux`.

To publish a release, tag a commit on `linux`:

```bash
git tag linux-v0.2.0
git push origin linux-v0.2.0
```

A tag with a suffix, such as `linux-v0.3.0-beta.1`, becomes a pre-release.

## License

MIT. See [LICENSE](LICENSE).
