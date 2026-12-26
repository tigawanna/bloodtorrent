#!/usr/bin/env python3
"""Lay out a workspace in which Blood 0.0.23 can build the desktop app on Linux.

Blood compiles C from dependencies with -fno-gnu-inline-asm, and the 0.0.23 `ui` package names its
system libraries with inline assembly, so no app outside Blood's own repository can link a window
(https://github.com/anomalyco/blood/issues/229). The fix is merged upstream but not released.

Until it is, this copies the exact packages pinned in app/package.lock next to the app and rewrites
that one macro to the equivalent `#pragma comment(lib, ...)`. Once a release has the fix, delete
this file and build app/ directly.

Usage: stage-ui.py REPO OUT CLANG_MAJOR
"""
import os
import re
import shutil
import sys
from pathlib import Path

repo, out, clang_major = Path(sys.argv[1]), Path(sys.argv[2]), int(sys.argv[3])
cache = Path(os.environ.get("BLOOD_PKG_CACHE") or Path.home() / ".cache/blood/v1/pkgs")

if out.exists():
    shutil.rmtree(out)
lock = (repo / "app/package.lock").read_text()
packages = re.findall(r'hash: "blake3:([0-9a-f]+)"\s+path: "([^"]+)"', lock)
if not packages:
    sys.exit("stage-ui: no packages found in app/package.lock")
for digest, path in packages:
    shutil.copytree(cache / digest, out / path, dirs_exist_ok=True)
for p in out.rglob("*"):
    p.chmod(p.stat().st_mode | 0o200)  # the package cache is read-only

app = out / "app"
app.mkdir()
for f in [*(repo / "app").glob("*.blood"), *(repo / "app").glob("*.c")]:
    if f.is_file():  # skips the .blood build folder
        shutil.copy(f, app)
manifest = (app / "package.blood").read_text()
manifest = manifest.replace(", source: .Blood", "")
manifest = re.sub(r", allow_callbacks: \[[^\]]*\]", "", manifest)  # external packages only
(app / "package.blood").write_text(manifest)
members = ", ".join(f'"{m}"' for m in ["app", *(path for _, path in packages)])
(out / "workspace.blood").write_text(f"Workspace {{ members: [{members}] }}\n")

header = out / "pkg/ui/linux/ui_linux.h"
text = header.read_text()
asm = re.compile(r"#  define UI_LINUX_DEP_LIB\(lib\) \\\n\s+__asm__\([^\n]*\n")
text, n = asm.subn(
    lambda _: "#  define UI_LINUX_DEP_LIB_PRAGMA(x) _Pragma(#x)\n"
    "#  define UI_LINUX_DEP_LIB(name) \\\n"
    "     UI_LINUX_DEP_LIB_PRAGMA(comment(lib, name)) extern int ui_linux_deplib_unused(void)\n",
    text,
)
if n != 1:
    sys.exit("stage-ui: the ui package changed; this workaround may no longer be needed")
header.write_text(text)

if clang_major < 19:  # no C23 #embed: write the shader bytes out instead
    shaders = out / "pkg/ui/linux/shaders_wgsl.h"
    data = (out / "pkg/ui/linux/shaders.wgsl.inc").read_bytes()
    embed = '#embed "shaders.wgsl.inc" suffix(,)'
    text = shaders.read_text()
    if embed not in text:
        sys.exit("stage-ui: unexpected shaders_wgsl.h; use Clang 19 or newer")
    shaders.write_text(text.replace(embed, ",".join(map(str, data)) + ","))
