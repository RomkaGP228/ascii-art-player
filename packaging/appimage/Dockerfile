# Toolchain image for building the asciamp AppImage.
# Base is Ubuntu 22.04 (glibc 2.35): the resulting binary runs on any distro
# with glibc >= 2.35 (Ubuntu 22.04+, Debian 12+, Fedora 36+, Arch, ...).
FROM ubuntu:22.04

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y --no-install-recommends \
      build-essential \
      ninja-build \
      pkg-config \
      git \
      wget \
      ca-certificates \
      file \
      python3-pip \
      libmpv-dev \
      libfftw3-dev \
      libutf8proc-dev \
    && rm -rf /var/lib/apt/lists/* \
    && pip3 install --no-cache-dir "cmake>=3.28"
    # ^ FTXUI v7 needs cmake >= 3.28.2; Ubuntu 22.04 ships 3.22, so we take a
    #   fresh one from pip (lands in /usr/local/bin/cmake).

WORKDIR /src
