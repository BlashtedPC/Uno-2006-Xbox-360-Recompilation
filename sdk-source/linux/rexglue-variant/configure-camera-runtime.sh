#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
sysroot="$root/dev_sdk_sysroot"
export PKG_CONFIG_PATH="$sysroot/usr/lib/x86_64-linux-gnu/pkgconfig:$sysroot/usr/share/pkgconfig"
export PKG_CONFIG_SYSROOT_DIR="$sysroot"
export LD_LIBRARY_PATH="$root/llvm/usr/lib/x86_64-linux-gnu:$root/llvm/usr/lib/llvm-19/lib"
export PATH="$root/llvm/usr/lib/llvm-19/bin:$root/llvm/usr/bin:$root/venv_tools/bin:$sysroot/usr/bin:$PATH"
export PYTHONPATH="$root/venv_tools"
export LDFLAGS="-L$sysroot/usr/lib/x86_64-linux-gnu"
export CMAKE_INCLUDE_PATH="$sysroot/usr/include:$sysroot/usr/include/x86_64-linux-gnu"
export CMAKE_LIBRARY_PATH="$sysroot/usr/lib/x86_64-linux-gnu"
cmake -S "$root/sdk-rebuild-source" -B "$root/dev-rex-camera-sysroot" -G Ninja -U "DBUS_*" -U "__pkg_config_checked_DBUS" -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_COMPILER="$(command -v clang-19)" -DCMAKE_CXX_COMPILER="$(command -v clang++-19)" \
  -DCMAKE_C_FLAGS=-march=x86-64-v2 -DCMAKE_CXX_FLAGS=-march=x86-64-v2 -DREXGLUE_UNO_MONO_OUTPUT=ON -DREXGLUE_UNO_VULKAN_ACCESSIBILITY=ON -DREXGLUE_UNO_LINUX_CAMERA=ON -DREXGLUE_ENABLE_TRACY=OFF
