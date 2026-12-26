<p align="center">
  <a href="https://bloodtorrent.com/launch.mp4">
    <img src="docs/preview.webp" alt="BloodTorrent launch film preview" width="100%" />
  </a>
</p>

<p align="center">
  <strong>BloodTorrent</strong> &middot; <a href="https://bloodtorrent.com">bloodtorrent.com</a> &middot; <a href="https://bloodtorrent.com/launch.mp4">Watch full 36s film with audio (1080p60)</a>
</p>

<p align="center">
  <a href="https://github.com/Illyism/bloodtorrent/releases/latest"><img src="https://img.shields.io/badge/release-v0.2.0-1f1f27?style=flat-square" alt="Release v0.2.0" /></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-1f1f27?style=flat-square" alt="MIT License" /></a>
  <img src="https://img.shields.io/badge/engine-1.7%20MB%20Blood-e5283b?style=flat-square" alt="1.7 MB Blood engine" />
  <img src="https://img.shields.io/badge/idle%20ports-0-30c888?style=flat-square" alt="0 open ports at idle" />
</p>

Native BitTorrent engine, instant video/audio streamer, CastV2 TV player, TUI, CLI, single-tool MCP server, and pure-Blood Metal GPU macOS app written from scratch in [Blood](https://blood-lang.org).

- **1.7 MB engine / 5.2 MB Metal `.app`:** zero Swift, zero Electron/WebView, zero third-party Blood packages.
- **Zero open ports at idle:** owner-only `0600` Unix socket; BitTorrent, local stream, and LAN Cast ports bind on demand and close on stop.
- **Stream or download anything:** sequential streaming into IINA/VLC, native CastV2 to Chromecast & Samsung TVs (10-bit HEVC HLS, WebVTT subs, lossless FLAC), plus automatic handling for audio albums, books, comics, and archives.
- **CLI, TUI & 1-tool MCP:** interactive 24-bit TUI (`bt`), scriptable CLI, and one unified `bloodtorrent` MCP tool (`16` actions).

## Benchmarks (M5 Max)

512 MiB x 4 seeders, 3-run medians against the same local C `mmap` BEP 3/6/10 seeder, SHA-256 verified (wire throughput excluding Transmission's 10s idle rechoke):

| Client | Language | Wire MiB/s | Wire Time | CPU s/GiB | Binary |
|---|---|---:|---:|---:|---:|
| **BloodTorrent 0.2** | **Blood** | **`1,057`** | **`484 ms`** | **`1.22`** | **`1.7 MB`** |
| librqbit 9.1 | Rust | `835` | `613 ms` | `2.36` | `15.0 MB` |
| aria2 1.37 | C++ | `137` | `3,745 ms` | `4.86` | `3.2 MB` |
| Transmission 4.1.5 | C++ | `119` | `4,301 ms` | `2.30` | `2.9 MB` |

Single seeder (`128 MiB`): **`1,019 MiB/s`** (`126 ms`) vs Rust `360`, aria2 `178`, Transmission `42`. Live MP4 stream (`moov` at end): **`127 ms`** to first frame, **`1%` CPU**, **`9 MiB` RSS**.

## Install (macOS Apple Silicon)

Requires [Blood](https://blood-lang.org) `v0.0.23+` and Xcode CLI tools (`ffmpeg` optional for MKV/HEVC casting and subtitles):

```bash
git clone https://github.com/Illyism/bloodtorrent.git
cd bloodtorrent && ./macos/build-app.sh
```

Installs `/Applications/BloodTorrent.app` and `~/.local/bin/bloodtorrent` (`bt` alias).

## Install (Linux)

Requires [Blood](https://blood-lang.org) `v0.0.23` and Clang 16+ (`ffmpeg` optional, as above). Casting uses the system's OpenSSL library.

```bash
./linux/build-app.sh
```

Installs `~/.local/bin/bloodtorrent` (`bt` alias). It also builds the desktop app and adds a menu entry if you have:

- [wgpu-native](https://github.com/gfx-rs/wgpu-native/releases) v29 unpacked into `~/.local/wgpu-native`, and a Vulkan driver
- development packages for Wayland, XCB, xkbcommon, FreeType, HarfBuzz and Fontconfig
- `zenity` or `kdialog` for the file picker

`./linux/build-app.sh --cli` skips the desktop app. Streams open in VLC or mpv, or in your browser if neither is installed.

## Usage

```bash
bt                                             # Interactive TUI
bt app                                         # Open Metal macOS app
bt stream "magnet:?xt=urn:btih:..."            # Stream in IINA/VLC
bt stream "magnet:..." --cast "Living Room"    # Cast to TV
bt add "magnet:?xt=urn:btih:..."               # Download video, audio, books, comics, files
bt cast ~/Movies/movie.mkv --device "TV"       # Cast local video or FLAC
bt mcp                                         # Single-tool MCP server (stdio)
```

MCP config:

```json
{ "mcpServers": { "bloodtorrent": { "command": "bloodtorrent", "args": ["mcp"] } } }
```

## License

MIT. See [LICENSE](LICENSE).
