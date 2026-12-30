#!/bin/zsh
# Build static libzmq for SimBridge on macOS: universal (arm64 + x86_64), macOS 14.0 like Unreal 5.9
# (Engine/Config/Mac/Mac_SDK.json), no CURVE/libsodium (sim and edge talk over localhost or a trusted LAN).
# Writes lib/Mac/libzmq.a and include/zmq.h next to this script. Needs cmake and network access.
#   ./build_mac.sh [work_dir]
set -euo pipefail

VERSION=4.3.5
SHA256=6653ef5910f17954861fe72332e68b03ca6e4d9c7160eb3a8de5a5a913bfab43  # Homebrew formula zeromq 4.3.5
URL="https://github.com/zeromq/libzmq/releases/download/v${VERSION}/zeromq-${VERSION}.tar.gz"
HERE="${0:A:h}"
WORK="${1:-$(mktemp -d)}"

mkdir -p "$WORK"
cd "$WORK"
[[ -f zeromq.tar.gz ]] || curl -fsSL -o zeromq.tar.gz "$URL"
echo "$SHA256  zeromq.tar.gz" | shasum -a 256 -c -
rm -rf "zeromq-${VERSION}" build
tar xzf zeromq.tar.gz

cmake -S "zeromq-${VERSION}" -B build \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64" \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=14.0 \
  -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
  -DBUILD_SHARED=OFF -DBUILD_STATIC=ON -DBUILD_TESTS=OFF \
  -DWITH_LIBSODIUM=OFF -DENABLE_CURVE=OFF -DWITH_DOCS=OFF -DENABLE_DRAFTS=OFF \
  -DENABLE_CPACK=OFF -DWITH_PERF_TOOL=OFF -DZMQ_BUILD_TESTS=OFF > cmake.log
cmake --build build --target libzmq-static -j 8 > build.log

mkdir -p "$HERE/lib/Mac" "$HERE/include"
cp build/lib/libzmq.a "$HERE/lib/Mac/libzmq.a"
cp "zeromq-${VERSION}/include/zmq.h" "$HERE/include/zmq.h"
cp "zeromq-${VERSION}/LICENSE" "$HERE/LICENSE"
echo "libzmq ${VERSION}: $(lipo -info "$HERE/lib/Mac/libzmq.a")"
