#!/bin/bash
#
# Modified by Claude Opus 5.5 on 2026-12-15.
#   New file for the Android port: fetches and builds the native dependencies into android/deps.
#
# Usage: ANDROID_NDK_HOME=/path/to/ndk/27.2.12479018 android/build-deps.sh
#   deps/gmp-arm64 : GMP 6.3.0, static, cross-compiled for aarch64-linux-android (API 29)
#   deps/glm       : GLM headers (header-only)
# Needs: curl, tar (xz), make, git, m4.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
DEPS="$HERE/deps"
NDK="${ANDROID_NDK_HOME:-${ANDROID_HOME:-$HOME/Android/Sdk}/ndk/27.2.12479018}"
API=29
GMP_VERSION=6.3.0
mkdir -p "$DEPS"

if [[ ! -f "$DEPS/glm/glm/glm.hpp" ]]; then
  git clone --depth 1 https://github.com/g-truc/glm "$DEPS/glm"
fi

if [[ ! -f "$DEPS/gmp-arm64/lib/libgmp.a" ]]; then
  TC="$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin"
  [[ -x "$TC/aarch64-linux-android$API-clang" ]] || { echo "NDK not found at $NDK (set ANDROID_NDK_HOME)"; exit 1; }
  cd "$DEPS"
  [[ -f gmp-$GMP_VERSION.tar.xz ]] || curl -fLO "https://gmplib.org/download/gmp/gmp-$GMP_VERSION.tar.xz"
  rm -rf "gmp-$GMP_VERSION" && tar xf "gmp-$GMP_VERSION.tar.xz"
  cd "gmp-$GMP_VERSION"
  PATH="$TC:$PATH" ./configure --host=aarch64-linux-android --prefix="$DEPS/gmp-arm64" \
    --disable-shared --enable-static \
    CC="aarch64-linux-android$API-clang" CXX="aarch64-linux-android$API-clang++" \
    AR=llvm-ar RANLIB=llvm-ranlib STRIP=llvm-strip CFLAGS="-O3 -fPIC"
  PATH="$TC:$PATH" make -j"$(nproc)"
  PATH="$TC:$PATH" make install
fi
echo "deps ready in $DEPS"
