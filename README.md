# ScummVM X-Files: an engine for *The X-Files Game* (1998)

This is a fork of [ScummVM](https://www.scummvm.org/) that adds `xfiles`, an engine for *The X-Files Game*
(Fox Interactive / HyperBole Studios, 1998), the full-motion-video adventure on seven CDs. The original runs only on
old Windows with QuickTime 3; this engine plays the game's own files on current Windows, Linux and in the browser.

The upstream ScummVM readme is kept unchanged as [README-original.md](README-original.md).

## Aim

- Play the whole game from the original discs, with the behaviour of the original `XFiles.exe`: the engine was
  written from a study of the original's data formats and program, and is checked against recorded runs of the
  original.
- Keep every change in ScummVM's style, so the media decoders and later the engine can be offered upstream.
- The fork holds no game data. You need your own copy of the game.

Status: the engine is new and marked *unstable* in ScummVM (it shows a warning when a game starts). The English,
French, German, Spanish and Italian Windows releases are detected; the Mac release is not.

## Preparing the game files

Copy each of the seven discs, whole, into its own folder `cd1` … `cd7` inside one game folder, and put nothing else
there:

```
X-Files/          the folder you add in ScummVM
  cd1/            all of CD 1 (its MININST folder holds the databases the engine detects)
  cd2/            all of CD 2
  ...
  cd7/            all of CD 7
```

- Keep the discs apart: many file names exist on more than one disc with different contents.
- Copy the files as they are, with their subfolders (`MININST`, `XN`, `XV`, ...). Upper or lower case does not matter.
- All seven discs are needed to finish the game. With only `cd1` the game starts, but fails at the first scene on
  another disc. The engine never asks to insert a disc.
- The discs are Mac/PC hybrids: copy only the Windows side. Copy from the mounted disc or ISO image (in Windows,
  double-click the `.iso`). Do **not** extract the images with 7-Zip: it writes the Mac resource forks in place of
  some real files.
- An installed copy (for example `C:\Program Files (x86)\X-Files`) can serve instead of `cd1/MININST`, but `cd1` …
  `cd7` are still needed next to it.

In all, about 3.8 GB.

## How to play

In every version: start ScummVM, choose **Add Game...**, select the `X-Files` folder (the one that holds `cd1` …
`cd7`, not a disc folder) and press **Start**. The game options have a **Widescreen layout** switch that shows the
view larger on wide screens (menus and computer screens stay 4:3).

### Windows

1. Download `scummvm-xfiles-windows-x86_64.zip` from the
   [latest release](https://github.com/vromantp/scummvm-xfiles/releases/latest).
2. Unzip it anywhere and run `scummvm.exe`. Everything it needs is in the zip.

### Linux (x86-64)

1. Download `scummvm-xfiles-linux-x86_64.tar.gz` from the
   [latest release](https://github.com/vromantp/scummvm-xfiles/releases/latest).
2. Unpack it and run the binary from its own folder (it finds `fonts.dat` and the themes there):

   ```sh
   tar xzf scummvm-xfiles-linux-x86_64.tar.gz
   cd scummvm-xfiles-linux-x86_64
   ./scummvm
   ```

The binary is built on Ubuntu 22.04 (glibc 2.34 or newer) and uses the system's libraries: on Debian or Ubuntu,
`sudo apt install libsdl2-2.0-0 libsdl2-net-2.0-0 libfreetype6 libjpeg-turbo8 libpng16-16 libfribidi0 libvorbis0a
libvorbisfile3 libflac8 libmad0 libcurl4` gives them (package names differ a little between releases).

### In the browser

Open **<https://vromantp.github.io/scummvm-xfiles/>**. Nothing is installed and no game file is uploaded: the page
reads your local game folder directly.

- **Add Game...** opens the browser's folder picker: pick the `X-Files` folder. It is mounted read-only.
- Chrome and Edge remember the folder: after a reload they ask once for permission when you start the game. Other
  browsers show the folder picker again on Start (their "upload N files" confirmation uploads nothing); pick the same
  folder.
- Saves and settings are kept in the browser's storage for the site.
- The first click on the game only gives it focus.

## Building

The engine needs FreeType and libjpeg; without them `configure` leaves it out silently (check with
`./scummvm --list-engines`).

### Linux

```sh
sudo apt install build-essential libsdl2-dev libjpeg-dev libfreetype-dev libpng-dev zlib1g-dev libfribidi-dev
git clone -b xfiles-engine https://github.com/vromantp/scummvm-xfiles.git
cd scummvm-xfiles
./configure --disable-all-engines --enable-engine=xfiles --enable-release
make -j$(nproc)
cp dists/engine-data/fonts.dat .     # captions and dialog text use these fonts
./scummvm
```

### Windows (MSYS2)

In an MSYS2 **CLANG64** shell:

```sh
pacman -S --needed git make pkgconf mingw-w64-clang-x86_64-toolchain mingw-w64-clang-x86_64-SDL2 \
  mingw-w64-clang-x86_64-libjpeg-turbo mingw-w64-clang-x86_64-freetype mingw-w64-clang-x86_64-libpng \
  mingw-w64-clang-x86_64-zlib
git clone -b xfiles-engine https://github.com/vromantp/scummvm-xfiles.git
cd scummvm-xfiles
./configure --disable-all-engines --enable-engine=xfiles --enable-release
make -j$(nproc)
cp dists/engine-data/fonts.dat .
./scummvm.exe
```

Run it from the CLANG64 shell, or copy the DLLs it needs next to `scummvm.exe` to run it outside MSYS2.

### Web (Emscripten)

On Linux (or WSL), with `pkg-config` and `zip` installed:

```sh
./dists/emscripten/build.sh configure build dist --disable-all-engines --enable-engine=xfiles \
  --enable-freetype2 --enable-jpeg --enable-zlib
cd build-emscripten && python3 -m http.server 8080
```

`build.sh` downloads the Emscripten SDK itself. Open `http://localhost:8080/scummvm.html` and add the game folder as
above. More in [dists/emscripten/README.md](dists/emscripten/README.md).

### CI

[`.github/workflows/build-xfiles.yml`](.github/workflows/build-xfiles.yml) builds Windows, Linux and the web version.
A run of it on `xfiles-engine` publishes the web version on GitHub Pages; an `xfiles-v*` tag also drafts a release
with the Windows and Linux packages.

## What this fork changes

Branches: `xfiles-engine` (everything below; the default for building) and `xfiles-media` (the media patches alone,
on top of upstream, one commit each so they can go upstream separately). `xfiles-engine` is merged with upstream
`master` from time to time.

### The `xfiles` engine

[`engines/xfiles/`](engines/xfiles/): a new engine for HyperBole's VirtualCinema runtime as *The X-Files Game*
uses it.

- Reading the game's databases (`XFILES.HDB`/`.GAM`), the `.pff` picture archives, the resources of the original
  exe and DLLs (texts, cursors), the TrueType fonts and the `.HOT` timed-hotspot files.
- The VirtualCinema script interpreter and the game-specific hooks the original program provides.
- Navigation, views and hotspots, the interface bar and inventory, conversations, the PDA, phone, camera and other
  tools, the computer screens, game preferences, timed action scenes and deaths with "Try again".
- Video and sound playback with the game's captions, over the seven-disc layout.
- Saving and loading through ScummVM, detection of the five Windows releases, and an optional widescreen layout.

### Media decoders

Shared ScummVM code the game's QuickTime files need (also on `xfiles-media`):

- `IMAGE`: a Motion JPEG-A decoder; RPZA samples that hold several chunks; PICT 32-bit pictures with their alpha
  plane, and unpacked 32-bit rows narrower than 8 bytes.
- `AUDIO`: a QDesign Music 1 (QDMC) decoder.
- `VIDEO`: QuickTime text tracks (the game's captions); seeks and edits past the last sample no longer abort, and a
  seek at the very end shows the last frame.

### Web version

Changes to the Emscripten port so the game can be played from a local folder on a static site:

- `EMSCRIPTEN: FS`: a filesystem for a folder the user picks in the browser (File System Access API, or a
  `webkitdirectory` input elsewhere), read by byte range so the CD videos are not loaded whole into memory; Chrome
  and Edge keep the folder between visits.
- `EMSCRIPTEN: DIALOGS`: **Add Game...** and the other folder fields open the browser's own folder picker.
- The data files are fetched relative to the page, so the site works under a sub-path such as GitHub Pages.
- Keyboard fix: SDL's key listeners are removed with the window, so a key press no longer types several characters.

### Build workflow

- `CI`: the `build-xfiles.yml` workflow above (Windows, Linux, web, GitHub Pages, draft releases).

## License

ScummVM and this fork are licensed under the GNU GPL version 3 or later: see [COPYING](COPYING). *The X-Files* and
*The X-Files Game* belong to their owners; this project is not affiliated with them.
