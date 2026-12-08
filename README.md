# TMNT (2003) for Android

An unofficial Android port of **Teenage Mutant Ninja Turtles** (Konami, 2003, PC), the beat 'em up
based on the 2003 animated series. It is not a source port and not an emulator: the game's x86 code
is **statically recompiled to ARM** ahead of time. Everything happens on your computer; the phone
gets a self-contained native binary and runs the original game logic at full speed.

This repository is the **Android port**. It is built on top of
[ZekLab/TMNT-2003-PSVita-Port](https://github.com/ZekLab/TMNT-2003-PSVita-Port) — the same
translators, the same libc/Win32/D3D9 runtime, the same build philosophy (see
[Credits](#credits-and-licenses)). The PSVita build continues to live in that repository; this one
keeps it working while adding the Android target.

> [!IMPORTANT]
> **The full game is NOT included.** You need a legally obtained copy of the PC game (the `TMNT_EN.EXE`
> executable). You run a tool on it, which produces `tmnt_code.so` and the game data. This repository
> contains the *port* — the runtime and the build for it — not the game. It also contains no images,
> models, audio, dialogue, or text from the game.

## Status

The port is feature-complete for a first release. Everything the PSVita port does is intended to work
here as well — all levels, combat, cutscenes, in-game options and saves — plus touch controls and a
data folder on the internal storage. This section will be updated as testing reveals issues.

Known limitations:

- **One build, one game version** — `tmnt_code.so` is produced from *your* executable, so the
  `turtles.exe` used for translation and the `TMNT_EN.EXE` you provide must come from the same copy.
- **One save** — the game writes a single `turtles.cfg`, as it did on PC.
- Touch controls are new in this port and the game was designed for a gamepad; a Bluetooth/USB
  gamepad gives the intended experience.

## How it works

The game uses old PC technology. The port translates it to what Android has today:

| The game uses (2003)         | The port provides                                                                 |
|------------------------------|-----------------------------------------------------------------------------------|
| x86 32-bit executable        | `tmnt_code.so` — the game's code translated to ARM64 at build time                |
| Windows 2000/XP              | `rt/` runtime: file system, threading, timing, and dialogs (SDL)                  |
| Direct3D 9                   | OpenGL ES 2 through a compact GL driver                                          |
| DirectInput / XInput         | Touch overlay, on-screen buttons, gamepads (SDL)                                  |
| DirectSound                  | OpenSL ES                                                                          |
| Sofdec movies (`TMNT_V*.DAT`) | pl_mpeg — the same MPEG-1 picture on a worker thread, the game's own sound        |

## What you need

- **The PC game** — see [Supported versions](#supported-versions).
- **A 64-bit PC** — Linux (x86-64; `gcc-multilib`), macOS (x86-64 or Apple Silicon), or Windows
  (WSL2 is the tested way). The translators must run where 32-bit x86 code is executable.
  Python 3.8+ and `clang` are needed.
- **A GitHub account** — the Android APK is built by GitHub Actions (Ubuntu runner with the full
  Android SDK/NDK). Building the APK with the Android SDK + NDK 26 locally also works.
- **An Android device** — arm64-v8a, Android 5.0 (API 21) or newer. Most phones and tablets qualify.
  1 GB of free space for the game data.

## Building the APK

The port ships as a normal Android app (`org.tmnt2003.port`), built by the
[android.yml](.github/workflows/android.yml) workflow:

1. Push this repository to GitHub (or fork it).
2. Open the **Actions** tab → **Android CI** → **Run workflow** (or just push to `main`).
3. When the run finishes, download the **TMNT2003-Android** artifact — it contains
   `TMNT2003-Android-debug.apk` and `TMNT2003-Android-release.apk`.

The workflow builds both the APK and the `make_android_files.py` tool, and runs the tool's smoke
tests on every push. The same workflow supports CI in **two modes**:

- **default** (what you want): fetches SDL2 and gl4es from GitHub, builds them for arm64-v8a, and
  assembles the APK;
- **bring-your-own-dependencies**: set repository variables `SDL2_DIST_URL` and `GL4ES_URL` to
  tarballs of prebuilt arm64-v8a libraries to skip building SDL2/gl4es (useful when the GitHub
  network to the sources is unreliable). The tarball layout expected is
  `lib/arm64-v8a/lib{SDL2,main?}.a` + `include/` for SDL and `lib/arm64-v8a/libGL.a` + `include/GL/`
  for gl4es.

Release tags `v*` additionally attach the APKs to a draft GitHub release.

## Making the game files

Run the tool with two folders — the game's, and where to write:

```sh
python3 tools/make_android_files.py GAME_FOLDER build/android-files
```

`GAME_FOLDER` is the installed game (the folder with `TMNT_EN.EXE`; the GOG version, see
[Supported versions](#supported-versions)). The tool checks the executable, translates the code,
and writes one folder:

- `tmnt_code.so` — the translated game code (64-bit ARM),
- `TMNT_EN.EXE` — the game's executable (the image is laid out from it at start),
- `TMNT.DAT`, `TMNT_V00..02.DAT`, `bgm.afs`, `se.afs`, `voice.afs` — the game data with the
  names the game opens.

Copy that folder to the device — anywhere at all (Downloads, SD card, a folder you made). Then
start the app: it offers **Select game folder**; pick the folder you copied. The app reads it in
place (nothing is copied) and starts; the choice is remembered. On Android 11+ the picker asks
once for "All files access" so the game can read that folder directly.

Or put the files into the app's own folder with adb and skip the picker:

```sh
adb push build/android-files/. /sdcard/Android/data/org.tmnt2003.port/files/
```

If something is wrong, the app opens a dialog with the exact error (the missing file's name,
"does not match", and so on), and `adb logcat -s TMNT2003` has the details.

<details>
<summary><strong>Running the translators with Wine</strong></summary>

On a Linux x86-64 machine without a Windows installation the translators can run under Wine. From
the repository root:

```sh
mkdir -p wineprefix
export WINEPREFIX=$PWD/wineprefix WINEDEBUG=-all WINEARCH=win32
wineboot --init
winetricks -q vb6run vcrun6 d3dx9 d3dcompiler_43
export PATH="$PWD/tools/wine:$PATH"
python3 tools/make_android_files.py game/ build/android-files
```

`tools/wine/` contains `cl.exe` and `link.exe` shims that map to `clang`. If `winetricks` cannot
reach its download servers (SourceForge), download the two VB6 `msvbvm60`/`mfc42` DLLs from a
machine that has them and place them in `wineprefix/drive_c/windows/system32/`, or copy a prepared
prefix from another computer. The `game/` folder is bind-mounted read-only into the Wine prefix, so
the install can live on a case-sensitive filesystem.

</details>

## Supported versions

`make_android_files.py` (and `make_vita_files.py`) accept one executable — the **GOG** build of the
game:

| Region  | File          | SHA-1                                          |
| ------- | ------------- | ---------------------------------------------- |
| English | `TMNT_EN.EXE` | `4e56dd020e9b3c9fdf755f3d655fd5f2a84e4777`     |

The US and European retail discs (SecuROM) executables do not work; the tool checks the signature
and stops with a clear message if the copy is different. Next to `TMNT_EN.EXE` the game folder must
hold the data files (`TMNT_EN.DAT`, `TMNT_V00.DAT`…`TMNT_V02.DAT`, `bgm.afs`, `se.afs`,
`voice.afs`); the tool verifies that too. Use `--exe <path>` if the executable is elsewhere in the
folder tree.

## Controls

The game was made for a gamepad and plays best with one. All gamepads SDL knows about (Bluetooth or
USB) are mapped automatically. The on-screen buttons are described in the overlay itself.

### Gamepad

| PS-style              | Xbox-style       | In game                        |
| --------------------- | ---------------- | ------------------------------ |
| Left stick / d-pad    | Left stick / d-pad | Move and menu                 |
| ✕                     | A                | Attack (weak) / confirm        |
| □                     | X                | Attack (strong) / back         |
| △                     | Y                | Jump                           |
| ○                     | B                | Throw shuriken                 |
| L1                    | LB               | Dash (hold for charge)         |
| R1                    | RB               | Juggling attack                |
| L1 + R1               | LB + RB          | Special attack                 |
| SELECT                | BACK             | Change shuriken type           |
| START                 | START            | Pause / options                |
| PS                    | GUIDE            | Android system                 |

### Touch overlay

The overlay shows the same buttons on screen. Multi-touch is supported; buttons are pressed and
released independently. In menus the on-screen buttons double as d-pad and A/B. Hold **L + R** for
the special attack. Disable the overlay with `TMNT_TOUCH=0` in `tmnt_env.txt` when using a gamepad.

## Options

Most settings are in the game's own **OPTIONS** menu — display mode, level of detail, volume,
controller settings. The port's **in-game menu** (the overlay menu; `tmnt_env.txt` is its
persistent store, `#` comments allowed) manages the rest:

| Key                | In the menu as       | Meaning                                        |
| ------------------ | -------------------- | ---------------------------------------------- |
| `TMNT_FPS_LOCK`    | 30 FPS lock          | `1` locks the game to 30 FPS (default `1`)     |
| `TMNT_VOLUME`      | Sound volume         | `0`..`10` (default `10`)                       |
| `TMNT_CHECKPOINTS` | Substage Checkpoint  | `1` restarts at substage checkpoints           |
| `TMNT_STAGE_PICK`  | Stage area choice    | `1` lets you pick the stage area               |
| `TMNT_PIPELINE`    | Pipeline (test)      | experimental renderer pipeline                 |
| `TMNT_TOUCH`       | —                    | `0` hides the touch overlay                    |
| `TMNT_VSYNC`       | —                    | present → vsync on; remove the line to disable |

Changes made in the menu are written back to `tmnt_env.txt`. Diagnostic switches for developers
(`TMNT_TRACE_*`, `TMNT_DUMP_FRAME`, `TMNT_MOVIE_BENCH`, …) are read from the same file.

### Changing the language

Launch the game once so it writes `turtles.cfg` in the files folder, then change the `LANGUAGE` line
from `LANGUAGE=0` (English) to `LANGUAGE=1` (Russian). Only these two are supported.

## Saves

There is one save, written to `turtles.cfg` (plus `tmnt_runtime.log` with `TMNT_LOG=1`) in the app's
files folder — `Android/data/org.tmnt2003.port/files/`. Copy that file to keep or move it. The game
also saves between levels automatically.

## Troubleshooting

The app opens a dialog with the exact problem, and `adb logcat -s TMNT2003` (plus `files/log.txt`)
has the details:

- **"The game code (tmnt_code.so) is missing"** — `lib/` was not pushed into
  `Android/data/org.tmnt2003.port/`, or the push was interrupted. Check with a file manager.
- **"tmnt_code.so does not match this version of the app"** — the code file is from a different
  release of the tools. Re-run `make_android_files.py` and push again.
- **"TMNT_EN.EXE does not match tmnt_code.so"** — the executable and `tmnt_code.so` come from
  different runs/copies of the game. Build both again from one game folder, in one run of the tool.
- **A named data file is reported missing** — the push did not finish; push `files/` again.
- **A controller does not respond** — Android 12+ needs the "Nearby devices" permission for some
  Bluetooth gamepads; USB gamepads need an OTG cable. In the game's own OPTIONS menu, the
  controller can be re-assigned.
- **The game is too slow** — enable "Level of detail = LOW" in the game's OPTIONS menu.

## Making the game code (`tmnt_code.so`)

`make_android_files.py GAME_FOLDER OUT_FOLDER` does the full flow:

1. **Reference check** — the tool verifies `TMNT_EN.EXE` against the reference SHA-1 and the data
   files next to it ([Supported versions](#supported-versions)).
2. **Translation** (`recomp/`) — three translators run over the executable: `discover` (sections,
   imports, entry points — static disassembly; nothing of the game is executed), `gen_c` (x86 → C),
   `gen_tables` (branch/evidence tables). `clang` compiles the generated C to `tmnt_code.so`, a
   self-contained module with the code, stack, data, and the game's original imports and exports.
3. **Game data** — the data files are copied with the names the game opens: `TMNT_EN.DAT` →
   `TMNT.DAT`, alongside `TMNT_V00..02.DAT`, `bgm.afs`, `se.afs`, `voice.afs`.
4. **Packaging** — the whole output folder, ready to copy to the device. The game's Sofdec movies
   stay inside `TMNT_V*.DAT` and play as they are (pl_mpeg picture + the game's own audio); no
   movie conversion is needed on Android.

Developers: `python3 tools/make_android_files.py --code-only OUT_FOLDER [compiler flags]`
compiles `recomp/out/c` alone into `OUT_FOLDER/tmnt_code.so`. Nothing of the game leaves your
computer.

## Repository layout

| Path                   | What it is                                                               |
| ---------------------- | ------------------------------------------------------------------------ |
| `android/`             | Android Studio/Gradle project: JNI shell, SDLActivity glue, manifest      |
| `docs/`                | Port notes (D3D9→GL pipeline, API) and screenshots                       |
| `recomp/`              | C++ translators: x86 → C. Reference headers under `recomp/headers/`       |
| `rt/`                  | The port's runtime: Win32, Direct3D9 (→ GL), DirectSound (→ OpenSL ES)   |
| `tools/make_android_files.py` | Builds `tmnt_code.so` + game data from a game folder            |
| `tools/make_vita_files.py`    | Same for the PSVita build                                      |
| `.github/workflows/`   | CI: `android.yml` (APK), `builder.yml` (this README), Vita workflow      |

## Building the Vita version

The PSVita build is unchanged and lives upstream:
[ZekLab/TMNT-2003-PSVita-Port](https://github.com/ZekLab/TMNT-2003-PSVita-Port) contains the Vita
workflow, `vita/` module keys, and `tools/make_vita_files.py` works here as well.

## Credits and licenses

- [ZekLab/TMNT-2003-PSVita-Port](https://github.com/ZekLab/TMNT-2003-PSVita-Port) — the original
  PSVita port this Android port is based on: the recompilation toolchain (`recomp/`), the Win32 /
  Direct3D9 / DirectSound runtime (`rt/`), the game-data pipeline (`tools/`), and the research
  behind them. All of their work is upstream of everything here; this repository only adds the
  Android platform layer (SDL Activity + JNI shell, `rt/plat_sdl.c` Android paths, touch overlay,
  Gradle/NDK build) and keeps the toolchain building.
- [repentogxm](https://github.com/0xl0cal/repentogxm) — the translators, guest CPU model, and the
  `rt/` runtime this port reuses (GPL-2.0-or-later).
- [SDL2](https://libsdl.org/) — window, input, and audio backends (zlib license).
- [gl4es](https://github.com/ptitSeb/gl4es) — desktop-GL to OpenGL ES translation (MIT).
- [pl_mpeg](https://github.com/phoboslab/pl_mpeg) — Bink-compatible MPEG-1 video (MIT).
- The **Teenage Mutant Ninja Turtles** name, characters, and the game itself belong to their
  respective owners (Konami, Viacom). This port is an unofficial, fan-made, non-commercial project
  and is not affiliated with or endorsed by them.

The port code and tools in this repository are released under GPL-2.0-or-later (see
[LICENSE](LICENSE)).
