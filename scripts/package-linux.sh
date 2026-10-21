#!/usr/bin/env bash
# Packs the Linux build (linux/build.sh -> out/linux) into out/gow2-linux-x64-<version>.tar.gz.
# No game data goes in; the launcher asks for the folder of the player's own copy.
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
build=${1:-$root/out/linux}
version=$(sed -n 's/.*GOW2_VERSION "\([^"]*\)".*/\1/p' "$root/CMakeLists.txt" | head -1)
name=gow2-linux-x64-$version
stage=$root/out/$name

for f in gow2 librexruntime.so librexgpu-xenos.so gow2.toml gamecontrollerdb.txt assets/keycaps/overlay0.png assets/keycaps/overlay1.png; do
  [ -e "$build/$f" ] || { echo "missing $build/$f: run linux/build.sh first"; exit 1; }
done

rm -rf "$stage"
mkdir -p "$stage/assets/keycaps"
cp "$build/gow2" "$build/librexruntime.so" "$build/librexgpu-xenos.so" "$build/gow2.toml" \
   "$build/gamecontrollerdb.txt" "$stage/"
cp "$build/assets/keycaps/"*.png "$stage/assets/keycaps/"
cp "$root/LICENSE" "$root/THIRD_PARTY_NOTICES.md" "$root/README.md" "$root/docs/LINUX.md" "$stage/"
cp "$root/linux/gow2.sh" "$stage/gow2.sh"
chmod +x "$stage/gow2.sh" "$stage/gow2"

tar -C "$root/out" -czf "$root/out/$name.tar.gz" "$name"
ls -la "$root/out/$name.tar.gz"
