#!/usr/bin/env bash
# Builds libghostty-vt into .deps/libghostty.
set -euo pipefail

version=1.1.0
zig=0.17.0
cd "$(dirname "$0")/.."

case "$(uname -s)-$(uname -m)" in
  Darwin-arm64)  target=aarch64-macos ;;
  Darwin-x86_64) target=x86_64-macos ;;
  Linux-aarch64) target=aarch64-linux ;;
  Linux-x86_64)  target=x86_64-linux ;;
  *) echo "unsupported system" >&2; exit 1 ;;
esac

work=.deps/$target
mkdir -p "$work"
cd "$work"

checksum() {
  if command -v sha256sum >/dev/null; then sha256sum -c -; else shasum -a 256 -c -; fi
}

fetch() {
  local url=$1 sum=$2 file
  file=$(basename "$url")
  [ -f "$file" ] || curl -fsSL --retry 3 -o "$file" "$url"
  echo "$sum  $file" | checksum
  tar xf "$file"
}

release=https://release.files.ghostty.org/libghostty-vt/$version/libghostty-vt-$version
fetch "https://ziglang.org/download/$zig/zig-$target-$zig.tar.xz" "$(awk -v t="$target" '$1 == t { print $2 }' ../../scripts/zig.sha256)"
fetch "$release.tar.gz" e6bc7f1299b57c74c61fbf8d8a05cc102974d0a848731dae568bb7a362eee570
fetch "$release-deps.tar.gz" a4165a3ad16193a0740eb77d1b1379d43cfd90f42d42a89bf74ce21794eb5ac8

prefix=$PWD/../libghostty
export ZIG_GLOBAL_CACHE_DIR=$PWD/cache
cd "libghostty-vt-$version"
"../zig-$target-$zig/zig" build --prefix "$prefix" --system "../libghostty-vt-$version-deps" -Doptimize=ReleaseFast -Dcpu=baseline
