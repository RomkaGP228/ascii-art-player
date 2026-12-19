#!/usr/bin/env bash
# Build the AppImage locally: docker build (toolchain) + docker run (build).
# Result: dist/asciamp-x86_64.AppImage
set -euo pipefail
cd "$(dirname "$0")/../.."

docker build -t asciamp-buildimg packaging/appimage
mkdir -p dist
docker run --rm \
  --user "$(id -u):$(id -g)" \
  -v "$PWD":/src \
  -v "$PWD/dist":/out \
  asciamp-buildimg \
  bash /src/packaging/appimage/build-inside.sh

echo
echo "Готово: dist/asciamp-x86_64.AppImage"
echo "Запуск: ./dist/asciamp-x86_64.AppImage /путь/к/музыке"
echo "(если в системе нет FUSE2: ./dist/asciamp-x86_64.AppImage --appimage-extract-and-run)"
