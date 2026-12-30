#!/bin/bash
# Build static libzmq 4.3.5 for SimBridge on Linux x86_64, like build_mac.sh: no CURVE/libsodium.
# Unreal on Linux links its own libc++, so libzmq is built with the engine's clang toolchain and libc++ headers;
# a library built with the system gcc/libstdc++ does not link. Writes lib/Linux/libzmq.a and include/zmq.h next
# to this script. Needs cmake, make and network access.
#   ./build_linux.sh /path/to/UE_5.9 [work_dir]
# The toolchain is found under the engine (Engine/Extras/ThirdPartyNotUE/SDKs/HostLinux/Linux_x64/v26_clang-*)
# or in $LINUX_MULTIARCH_ROOT. Then commit lib/Linux/libzmq.a (Git LFS) so the rest of the team does not need to build it.
set -euo pipefail

UE_ROOT="${1:?usage: build_linux.sh /path/to/UE_5.9 [work_dir]}"
WORK="${2:-$(mktemp -d)}"
VERSION=4.3.5
SHA256=6653ef5910f17954861fe72332e68b03ca6e4d9c7160eb3a8de5a5a913bfab43
URL="https://github.com/zeromq/libzmq/releases/download/v${VERSION}/zeromq-${VERSION}.tar.gz"
HERE="$(cd "$(dirname "$0")" && pwd)"

# Engine clang toolchain (sysroot with clang, lld and glibc headers).
if [[ -n "${LINUX_MULTIARCH_ROOT:-}" ]]; then
  TOOLCHAIN="${LINUX_MULTIARCH_ROOT%/}/x86_64-unknown-linux-gnu"
else
  TOOLCHAIN="$(ls -d "$UE_ROOT"/Engine/Extras/ThirdPartyNotUE/SDKs/HostLinux/Linux_x64/v*_clang-*/x86_64-unknown-linux-gnu 2>/dev/null | sort | tail -1 || true)"
fi
[[ -x "$TOOLCHAIN/bin/clang++" ]] || { echo "no engine clang toolchain found (looked in $TOOLCHAIN); set LINUX_MULTIARCH_ROOT" >&2; exit 1; }
# Unreal's libc++ headers.
LIBCXX="$(find "$UE_ROOT/Engine/Source/ThirdParty/Unix" -type d -path '*include/c++/v1' 2>/dev/null | head -1 || true)"
[[ -n "$LIBCXX" ]] || { echo "no libc++ headers under $UE_ROOT/Engine/Source/ThirdParty/Unix" >&2; exit 1; }
echo "toolchain: $TOOLCHAIN"
echo "libc++:    $LIBCXX"

mkdir -p "$WORK"
cd "$WORK"
[[ -f zeromq.tar.gz ]] || curl -fsSL -o zeromq.tar.gz "$URL"
echo "$SHA256  zeromq.tar.gz" | sha256sum -c -
rm -rf "zeromq-${VERSION}" build
tar xzf zeromq.tar.gz

FLAGS="--sysroot=$TOOLCHAIN -fPIC"
cmake -S "zeromq-${VERSION}" -B build \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_COMPILER="$TOOLCHAIN/bin/clang" \
  -DCMAKE_CXX_COMPILER="$TOOLCHAIN/bin/clang++" \
  -DCMAKE_C_FLAGS="$FLAGS" \
  -DCMAKE_CXX_FLAGS="$FLAGS -nostdinc++ -isystem $LIBCXX" \
  -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
  -DBUILD_SHARED=OFF -DBUILD_STATIC=ON -DBUILD_TESTS=OFF \
  -DWITH_LIBSODIUM=OFF -DENABLE_CURVE=OFF -DWITH_DOCS=OFF -DENABLE_DRAFTS=OFF \
  -DENABLE_CPACK=OFF -DWITH_PERF_TOOL=OFF -DZMQ_BUILD_TESTS=OFF > cmake.log
cmake --build build --target libzmq-static -j "$(nproc)" > build.log

mkdir -p "$HERE/lib/Linux" "$HERE/include"
cp build/lib/libzmq.a "$HERE/lib/Linux/libzmq.a"
cp "zeromq-${VERSION}/include/zmq.h" "$HERE/include/zmq.h"
cp "zeromq-${VERSION}/LICENSE" "$HERE/LICENSE"
echo "libzmq ${VERSION} -> $HERE/lib/Linux/libzmq.a"
