#!/usr/bin/env bash
# Builds the Linux x64 port inside the image from linux/Dockerfile (nothing is installed on the host):
#   docker build -t gow2-linux-build linux
#   docker run --rm -v "$PWD:/src" gow2-linux-build bash /src/linux/build.sh
# Needs your own game/default.xex in the repo (the build recompiles it, as on Windows). The result is
# out/linux/ (gow2, librexruntime.so, librexgpu-xenos.so, gow2.toml, assets); scripts/package-linux.sh
# turns it into the tarball.
set -euo pipefail

SRC=${SRC:-/src}
SDK_COMMIT=923c1a5
SDK_URL=https://github.com/rexglue/rexglue-sdk.git
SDK=${SDK:-$SRC/out/sdk-linux-src}
SDK_INSTALL=${SDK_INSTALL:-$SRC/out/sdk-linux}
OUT=${OUT:-$SRC/out/linux}
JOBS=${JOBS:-$(nproc)}

[ -f "$SRC/game/default.xex" ] || { echo "no game/default.xex in $SRC: the build recompiles your own copy"; exit 1; }

if [ ! -f "$SDK/.gow2-patched" ]; then
  echo "== SDK $SDK_COMMIT + sdk/patches"
  rm -rf "$SDK"
  git clone --filter=blob:none "$SDK_URL" "$SDK"
  git -C "$SDK" checkout -f "$SDK_COMMIT"
  git -C "$SDK" submodule update --init --recursive
  for p in "$SRC"/sdk/patches/*.patch; do
    git -C "$SDK" apply --ignore-whitespace --whitespace=nowarn "$p"
  done
  touch "$SDK/.gow2-patched"
fi

if [ ! -f "$SDK_INSTALL/lib/librexruntime.so" ]; then
  echo "== SDK build"
  cd "$SDK"
  cmake --preset linux-amd64
  cmake --build --preset linux-amd64-release -j"$JOBS"
  cmake --install out/build/linux-amd64 --config Release --prefix "$SDK_INSTALL"
fi

echo "== game build"
cd "$SRC"
# generated/ is not in the repository: the Linux rexglue recompiles game/default.xex into it first.
if [ ! -f generated/rexglue.cmake ]; then
  mkdir -p out/logs
  "$SDK_INSTALL/bin/rexglue" --log-file out/logs/codegen.log codegen gow2_manifest.toml
fi
cmake -S . -B "$OUT" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$SDK_INSTALL" \
  -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++
# The codegen patcher can rewrite generated/ during the first build; a second pass sees the patched tree.
cmake --build "$OUT" -j"$JOBS" || cmake --build "$OUT" -j"$JOBS"
ls -la "$OUT/gow2" "$OUT"/*.so
