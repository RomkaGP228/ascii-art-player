# asciamp — an ASCII-art music player for your terminal

[![Release CI](https://github.com/RomkaGP228/ascii-art-player/actions/workflows/release.yml/badge.svg)](https://github.com/RomkaGP228/ascii-art-player/actions/workflows/release.yml)

English | [Русский](README.ru.md)

A terminal music player drawn entirely in ASCII: `+ - |` borders, album covers
rendered as ASCII art, a spectrum visualizer made of ASCII bars. Classic
media-player layout: pick a folder, see your albums (two covers per row with a
peek of the next row so it's obvious the grid scrolls), track list on the
right. Everything is mouse-clickable, and you can pick the music folder right
inside the player — the `[3] Folder` tab.

```
+----------------------------------------------------------------------------------------------------+
|  [1] Library    [2] Now Playing    [3] Folder                            search: ( / )             |
+---------------------------------------+------------------------------------+-----------------------+
|  .:-=+*#%@....      .:-=+*#%@....     |  9mm  [9mice-9MM[ALAC]]            |  ####@@@@@  <-        |
|  (cover)            (cover)           |  9mice  -  14 tracks               |  full-width           |
|   9mm [ALAC]        9mm [archive]     |  > 1. jenna               2:15     |  spectrum             |
|  ......(next row, peeking)......     |  * 2. nirvana             2:01     |                       |
+---------------------------------------+------------------------------------+-----------------------+
| [|<<] [ || ] [>>|]  [####--------------] 1:23/2:15   VOL[###.....]   [SHUF]  [R:ALL]               |
+----------------------------------------------------------------------------------------------------+
```

## How to run

### Option 1 — ready-made AppImage (nothing to install)

Download `asciamp-x86_64.AppImage` from the
[Releases](https://github.com/RomkaGP228/ascii-art-player/releases) page and run it:

```bash
chmod +x asciamp-x86_64.AppImage
./asciamp-x86_64.AppImage /path/to/music
# if your system complains about FUSE:
./asciamp-x86_64.AppImage --appimage-extract-and-run /path/to/music
```

Runs on Ubuntu 22.04+, Debian 12+, Fedora 36+, Arch — the libraries (libmpv,
taglib, fftw) are bundled inside. The spectrum visualizer uses the system
`ffmpeg` if it's installed; without it the player works fine, just without the
spectrum.

### Option 2 — build from source

**Step 1.** Install the packages for your distro:

| Distro | Command |
|---|---|
| Ubuntu / Debian | `sudo apt install build-essential cmake ninja-build pkg-config libmpv-dev libfftw3-dev libtag1-dev ffmpeg` |
| Arch | `sudo pacman -S --needed base-devel cmake ninja pkgconf mpv taglib fftw ffmpeg` |
| Fedora | `sudo dnf install gcc-c++ cmake ninja-build pkgconf-pkg-config mpv-devel taglib-devel fftw-devel ffmpeg` |

Make sure `pkg-config --modversion taglib` reports **2.0 or newer**.

**Step 2.** Build and run:

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/asciamp /path/to/music
```

<details>
<summary>If your TagLib is older than 2.0 (Ubuntu ≤ 24.04, Debian ≤ 12) — build TagLib 2 from source</summary>

```bash
sudo apt install -y libutf8proc-dev
git clone --depth 1 --recurse-submodules --shallow-submodules \
    --branch v2.0.1 https://github.com/taglib/taglib
cmake -S taglib -B taglib/build -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=ON
cmake --build taglib/build -j$(nproc)
sudo cmake --install taglib/build && sudo ldconfig
```

</details>

### NixOS

A ready-made `shell.nix` sits in the repo root:

```bash
git clone https://github.com/RomkaGP228/ascii-art-player && cd ascii-art-player
nix-shell
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/asciamp ~/Music
```

The AppImage also works there — via `appimage-run`, or enable
`programs.nix-ld.enable = true;` in `configuration.nix` and run it directly.

---

Without arguments the player uses the folder from its config
(`~/.config/asciamp/config`, written automatically on exit). Supported formats:
MP3, FLAC, OGG Vorbis, Opus, WAV, **M4A/ALAC (MP4)**. Minimum terminal size is
90×20; 120×30 or larger is comfortable.

## Library and albums

The folder is scanned recursively: subfolders = albums (hybrid mode — if the
tags inside one folder point to different albums they get split; loose files in
the scan root are grouped into albums by their tags). If the same album lives
in two folders (say, an ALAC and a FLAC copy), the folder name is appended to
the title so the cards don't get confused. New files are picked up by `F5` or
by re-picking the folder.

## Picking the folder inside the player

The `[3] Folder` tab (press `3` or click the button):

```
| /home/user                                                     |
|----------------------------------------------------------------|
| ..                                                             |
| Music/                                                         |
| 9mice - 9MM/                                                   |
| [ scan this folder ]        Enter: open   Backspace: up        |
```

`Enter` / double click — enter a folder, `Backspace` — go up,
`[ scan this folder ]` — scan the current folder (pressing Enter on an audio
file scans its folder). Your choice is saved to the config.

## Controls

| Mouse | action |
|---|---|
| click a cover | select the album (double click — play) |
| click the peeking next row | scroll the grid down |
| click a track | play it |
| click the progress bar | seek (drag works too) |
| click the VOL bar | volume (drag) |
| click `[1]` / `[2]` / `[3]` | Library / Now Playing / Folder tabs |
| click `[shuf]` / `[r:off]` | shuffle / repeat mode |
| mouse wheel | scroll the album grid / track list |

| Keys | action |
|---|---|
| `Space` | play / pause |
| `n` / `p` | next / previous track |
| `←` `→` | seek ±5 s (when the track list has focus) |
| `↑` `↓` `←` `→` | navigate albums / tracks |
| `Enter` | play album / track |
| `Tab` | focus: albums → tracks → search |
| `/` | search albums, `Esc` — reset |
| `1` / `2` / `3` | Library / Now Playing / Folder tabs |
| `s` | shuffle, `r` — repeat off→all→one |
| `v` | spectrum visualizer |
| `c` | colored ASCII covers (truecolor) |
| `+` / `-` | volume |
| `F5` | rescan folder |
| `q` | quit |

## Debugging

```bash
./build/asciamp --dump-library /path           # what the scanner found
./build/asciamp --render-test /path 120 34 --sync-covers   # one UI frame as text
./build/asciamp --render-test /path 220 50 --render-tab 1  # the Now Playing tab
```

`--render-test` renders a single frame of the UI as text — the fastest way to
check layout changes without touching the audio stack.

## Config

`~/.config/asciamp/config`, simple `key=value` lines:

```
music_dir=/home/user/Music   # folder opened at startup
volume=70                    # volume 0..100
color=0                      # 1 — colored ASCII covers by default
```

Written automatically on exit. `--music-dir` on the command line takes
priority.

## Releases (maintainers)

Pushing a `v*` tag triggers `.github/workflows/release.yml`: CI builds the
AppImage (on Ubuntu 22.04, so the binary requires an old glibc and runs
everywhere) and attaches it to the Release. No Docker involved. The icon and
`.desktop` file used for packaging live in `packaging/appimage/`.

## Project layout

```
src/
├── main.cpp            — command line parsing, debug modes
├── settings.*          — config read/write
├── ui/
│   ├── app.*           — state, keys, mouse, geometry (computeLayout)
│   └── widgets.cpp     — rendering: frames, covers, track list, spectrum, buttons
├── core/
│   ├── asciiart.cpp    — image→ASCII converter (the " .:-=+*#%@" ramp)
│   ├── cover.cpp       — cover lookup, in-memory LRU caches, background builds
│   ├── library.cpp     — folder scan, hybrid album grouping
│   ├── metadata.cpp    — tags and artwork extraction (TagLib 2)
│   ├── player.cpp      — queue, shuffle/repeat, next/prev
│   └── types.hpp       — Track/Album structs
├── audio/
│   ├── mpv_backend.cpp — mpv control (async commands only)
│   └── spectrum.cpp    — visualizer: ffmpeg pipe → FFTW → bands
└── packaging/appimage/ — icon and .desktop file used by the CI packaging
```

FTXUI and stb_image are vendored in `external/` (cloned once when the repo is
set up); they are not system packages.

## How it works

- **UI**: FTXUI v7, but the whole interface is one custom render with
  deterministic geometry — every panel size is computed from the terminal
  size, so every mouse click lands on a precisely known rectangle.
- **Audio**: libmpv linked into the process; every command is async-only
  (`mpv_command_async`), so the UI can never block on mpv. Auto-advance to the
  next track happens on END_FILE.
- **Tags & covers**: TagLib 2. A cover is looked up in: the file's tag (APIC /
  FLAC Picture / Xiph METADATA_BLOCK_PICTURE / MP4 `covr`) →
  `cover.jpg`/`folder.jpg`/any image in the album folder → an ASCII fallback
  pattern. The image is decoded with stb_image, box-average downsampled to the
  cell size and mapped to the ` .:-=+*#%@` ramp.
- **No disk cache**: raw images and their ASCII versions live only in small
  in-memory LRU caches; the visualizer decodes the track in parallel through a
  piped `ffmpeg` process (stdout only, no files).
- **Visualizer**: a 1024-sample window ending exactly at the playback position
  (Hann window against spectral leakage) → FFTW → 64 logarithmic bands
  (40 Hz…14 kHz) → smoothing with peak-hold → ASCII bars. The decode buffer is
  bounded to ~2 s ahead of the playhead.
