#!/usr/bin/env bash
set -euo pipefail

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
arch="${1:-native}"
build_dir="${SEQUENCER8_BUILD_DIR:-$repo_root/build-$arch}"
cmake_args=(-S "$repo_root" -B "$build_dir" -G Ninja -DCMAKE_BUILD_TYPE="${CMAKE_BUILD_TYPE:-Release}")

case "$arch" in
  native|x86_64)
    ;;
  arm64|aarch64)
    pi_sysroot="${GROOVEBOX_ARM64_SYSROOT:-${ARM_SYSROOT:-${PI_SYSROOT:-/opt/pi-sysroot}}}"
    if [[ ! -d "$pi_sysroot" ]]; then
      echo "ARM64 sysroot not found at $pi_sysroot." >&2
      echo "Run sync-pi-sysroot.sh, or set GROOVEBOX_ARM64_SYSROOT." >&2
      exit 1
    fi
    pi_sysroot="$(cd "$pi_sysroot" && pwd -P)"
    export SEQUENCER8_ARM64_SYSROOT="$pi_sysroot"
    helper_dir="$repo_root/../../bin/arm64-juce-helpers"
    export PATH="$helper_dir:$PATH"
    # Compiler and linker initialisers are cached by CMake. Clear them so a
    # synced sysroot with a newer GCC cannot retain incompatible old settings.
    cmake_args+=(
      "-UCMAKE_C_COMPILER"
      "-UCMAKE_CXX_COMPILER"
      "-UCMAKE_C_FLAGS"
      "-UCMAKE_CXX_FLAGS"
      "-UCMAKE_EXE_LINKER_FLAGS"
      "-UCMAKE_SHARED_LINKER_FLAGS"
      "-UCMAKE_MODULE_LINKER_FLAGS"
    )
    cmake_args+=("-DCMAKE_TOOLCHAIN_FILE=$repo_root/cmake/linux-aarch64.cmake")
    cmake_args+=("-DPI_SYSROOT=$pi_sysroot")
    # The deployed client is the standalone JACK service. LV2/VST3 packaging
    # runs newly built ARM helpers that cannot execute on the x86 build host.
    cmake_args+=("-DSEQUENCER8_PLUGIN_FORMATS=Standalone")
    cmake_args+=("-DSEQUENCER8_BUILD_TESTS=OFF")
    ;;
  *)
    echo "Usage: ./build.sh [native|x86_64|arm64|aarch64]" >&2
    exit 2
    ;;
esac

if [[ -n "${JUCE_SOURCE_DIR:-}" ]]; then
  cmake_args+=("-DJUCE_SOURCE_DIR=$JUCE_SOURCE_DIR")
fi

cmake "${cmake_args[@]}"
cmake --build "$build_dir" --parallel
if [[ "$arch" == "arm64" || "$arch" == "aarch64" ]]; then
  echo "Skipping target test execution for $arch build."
else
  ctest --test-dir "$build_dir" --output-on-failure
fi
