# Dev/build environment for asciamp on NixOS.
# Usage:  nix-shell
# then:   cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
#         cmake --build build
#         ./build/asciamp /path/to/music
{ pkgs ? import <nixpkgs> {} }:
pkgs.mkShell {
  packages = with pkgs; [
    stdenv.cc      # компилятор с C++20
    cmake          # нужен >= 3.28 (FTXUI v7); в актуальном nixpkgs >= 3.29
    ninja
    pkg-config
    mpv-unwrapped  # libmpv + заголовки + mpv.pc для pkg-config
    taglib         # >= 2.0 (в nixpkgs с середины 2024)
    fftw
    ffmpeg         # системный ffmpeg для спектр-визуализатора
    fftwFloat
    zlib

  ];

  shellHook = ''
    echo "asciamp build shell:"
    echo "  cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release"
    echo "  cmake --build build"
    echo "  ./build/asciamp /path/to/music"
  '';
}
