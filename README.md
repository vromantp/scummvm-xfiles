# ScummVM X-Files: an engine for *The X-Files Game* (1998)

This is a fork of [ScummVM](https://www.scummvm.org/) that adds `xfiles`, an engine for *The X-Files Game*
(Fox Interactive / HyperBole Studios, 1998), the full-motion-video adventure on seven CDs. With it you can play your
own copy of the game on current Windows, on Linux, or in a web browser, without the original program.

The upstream ScummVM readme is kept unchanged as [README-original.md](README-original.md).

**Contents:** [Why this fork exists](#why-this-fork-exists) · [Preparing the game files](#preparing-the-game-files) ·
[How to play](#how-to-play) · [Building](#building) · [What this fork changes](#what-this-fork-changes) ·
[How the engine was made](#how-the-engine-was-made)

## Why this fork exists

*The X-Files Game* was written for Windows 95 on HyperBole's VirtualCinema engine and needs QuickTime 3 for its
video. Neither runs on a current system: today the game is usually played by booting a whole Windows 95 installation
inside DOSBox. ScummVM did not support the game, and the formats it uses (the VirtualCinema databases and script,
and several old QuickTime codecs) were not documented anywhere.

This fork fills that gap:

- **Play the whole game from the original discs**, behaving as the original `XFiles.exe` does: the same story logic,
  puzzles, timings, captions and deaths, now with ScummVM's saves, scaling and platforms (and an optional widescreen
  layout).
- **Run it where the original can't**: native Windows and Linux builds, and a web version that reads the game folder
  on your own disk.
- **Do it the ScummVM way**, so the work can go upstream: the media decoders are separate commits written for that,
  and the engine follows ScummVM's engine guidelines.

The fork holds no game data: you need your own copy of the game.

**Status:** the engine is young and marked *unstable* in ScummVM (a warning shows when the game starts). The English,
French, German, Spanish and Italian Windows releases are detected; the Mac release is not. Please report problems as
[issues](https://github.com/vromantp/scummvm-xfiles/issues).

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

### Quality-of-life changes

Small, deliberate improvements over the original game:

- **Widescreen layout** (game option *Widescreen layout*, off by default): the view is shown larger on a 16:9
  canvas while text and controls keep their size; menus and computer screens stay 4:3. It can be switched while
  playing.
- **Mouse-wheel scrolling**: the wheel scrolls every list or text that the game scrolls with on-screen arrow buttons
  (conversation topics, e-mail and record texts, the notepad, help, the inbox, the address book, the photo viewer).
  One notch does what one click on the arrow does.
- **Larger radio buttons**: on the FBI computer's database search screen a click on a radio button's label selects
  it, not only a click on the small button itself.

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

## How the engine was made

No source code of the original survives in public, so the engine was rebuilt from the outside: by reading the
game's files and program, and by recording what the original actually does while it runs. Every behaviour in the
engine is meant to trace back to one of those two sources rather than to guesswork.

### Reverse engineering the formats and the program

- **Data formats.** The databases `XFILES.HDB`/`.GAM` are NeoAccess object stores holding about 40 VirtualCinema
  classes: scenes, views, hotspots, characters, conversations, assets, variables, and the triggers and actions that
  make up the game's script. Each class layout was decoded and checked against every object in the files, and the
  same goes for the `.pff` picture archives, `.HOT` timed-hotspot files and the resources in the exe and DLLs.
  Readers were first written as Python tools, then ported to C++; the engine's dump tool (`vcdump`) prints exactly the
  same text as the Python tools, so the two could be compared byte for byte.
- **The program.** `XFiles.exe` was disassembled and decompiled with [Ghidra](https://ghidra-sre.org/) to learn what
  the script's actions and roughly 200 game-specific hooks (phone, PDA, computers, tools, timed scenes ...) really
  do, including edge cases such as timers, pausing and what happens when a click lands mid-video.
- **Media.** The video and audio codecs the game uses that ScummVM lacked were implemented and checked against every
  affected file of the game (against ffmpeg for the decoders), before any engine code used them.
- **Prior work.** The decoded classes were cross-checked against the independent research in
  [mthcore/x-files-game](https://github.com/mthcore/x-files-game), which targets another build of the game; every
  claim taken from it was verified against our own files.

### Reference runs of the original

To see the original's behaviour, not only its code, the real `XFiles.exe` is run in DOSBox on Windows 95 with
QuickTime 3, and made to report what it does:

- A small logging DLL (`xfref.dll`) is **injected** by adding it to a copy of the exe's import table, so Windows 95
  loads it at start. It hooks the Windows API calls the game makes (text drawing, fonts, timers, sound) and patches
  jumps into internal functions of the exe (object activation, triggers, script actions, media starts and stops, saves).
- Each event is written as a timestamped line to DOSBox's emulated **serial port**, which a script on the host
  captures. The same serial link carries commands back into the guest, so the DLL can **replay input**: clicks, keys
  and mouse moves arrive as real input, and a run can be scripted as a route and replayed exactly.
- Runs were played by hand or by route through the story, from new game and from saved games, covering the
  opening, conversations, the inventory, PDA, phone, computers, action scenes, deaths and menus.

### Checking the engine against the original

- The engine's interpreter writes the same kind of event log. A compare tool lines up an engine run with the
  reference run of the same input and reports every difference in events, order and state; save games of both are
  compared field by field.
- Reference runs are kept as **test fixtures**: about 80 runs and 35 save states, with the event sequence and the
  input but none of the game's content (drawn text is stored only as hashes). A sweep replays all of them on the
  engine after each change and fails on any new difference; a separate check keeps the interpreter's output on the
  whole database fixed.
- The research (format notes, analysis of the exe, tools, fixtures) lives in a separate repository; nothing
  game-derived enters this public fork.

The work was done with AI assistance (Anthropic's Claude) for analysis, tooling and code, under human direction and
review; commits note this with an `Assisted-by:` trailer, as ScummVM's [AI guidelines](AI-GUIDELINES.md) ask.

## License

ScummVM and this fork are licensed under the GNU GPL version 3 or later: see [COPYING](COPYING). *The X-Files* and
*The X-Files Game* belong to their owners; this project is not affiliated with them.
