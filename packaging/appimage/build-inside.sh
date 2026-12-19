#!/bin/bash
# Runs INSIDE the container. Sources are mounted at /src, output lands in /out.
# Everything runs as a non-root user (--user $(id -u):$(id -g)), so all
# writable state lives in /tmp; only /out receives the finished AppImage.
set -euxo pipefail

# ---------------------------------------------------------------- taglib 2 --
# Ubuntu 22.04 ships taglib 1.x; we need the TagLib 2.x API. Install into a
# user-writable prefix and point pkg-config/CMake at it.
git clone --depth 1 --recurse-submodules --shallow-submodules \
    --branch v2.0.1 https://github.com/taglib/taglib /tmp/taglib
cmake -S /tmp/taglib -B /tmp/taglib/build -G Ninja \
      -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=ON \
      -DCMAKE_INSTALL_PREFIX=/tmp/taglib-install
cmake --build /tmp/taglib/build -j"$(nproc)"
cmake --install /tmp/taglib/build

export PKG_CONFIG_PATH="/tmp/taglib-install/lib/pkgconfig:${PKG_CONFIG_PATH:-}"
export CMAKE_PREFIX_PATH="/tmp/taglib-install:${CMAKE_PREFIX_PATH:-}"

# ------------------------------------------------------------------ project --
# Build inside the container filesystem (not in the mounted /src) so nothing
# root-owned leaks into the user's checkout.
cmake -S /src -B /tmp/build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/build -j"$(nproc)"

# ------------------------------------------------------------------- AppDir --
rm -rf /out/AppDir
mkdir -p /out/AppDir/usr/bin \
         /out/AppDir/usr/share/applications \
         /out/AppDir/usr/share/icons/hicolor/256x256/apps
cp /src/packaging/appimage/asciamp.desktop /out/AppDir/usr/share/applications/
cp /src/packaging/appimage/asciamp.png \
   /out/AppDir/usr/share/icons/hicolor/256x256/apps/asciamp.png

# ------------------------------------------------------------- linuxdeploy --
# Collects the binary + all linked shared libraries into the AppImage.
cd /out
wget -q https://github.com/linuxdeploy/linuxdeploy/releases/download/continuous/linuxdeploy-x86_64.AppImage \
     -O /tmp/linuxdeploy.AppImage
chmod +x /tmp/linuxdeploy.AppImage
/tmp/linuxdeploy.AppImage --appimage-extract-and-run \
    --appdir /out/AppDir \
    -e /tmp/build/asciamp \
    -d /out/AppDir/usr/share/applications/asciamp.desktop \
    -i /out/AppDir/usr/share/icons/hicolor/256x256/apps/asciamp.png \
    --output appimage

ls -la /out/*.AppImage
