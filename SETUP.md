# kDOOM Setup Guide

This guide explains how to build and run kDOOM on Windows from a clean
machine, including the common `windres` / `gcc` "system cannot find the file
specified" error.

## 1. Prerequisites

### Windows

- **MSYS2** (provides MinGW-w64 `gcc` and `windres`). Install from
  <https://www.msys2.org/>. The default install location is `C:\msys64`.
  After installing, open an MSYS2 shell and run:
  ```sh
  pacman -S mingw-w64-x86_64-gcc
  ```
- **GNU Make**. Either use the one shipped with MSYS2 (`C:\msys64\usr\bin\make.exe`)
  or install via Chocolatey (`choco install make`). The Makefile is written to
  work with the Windows `cmd.exe`-style make.
- **raylib 5.5 MinGW release**, already vendored in `vendor/raylib-5.5_win64_mingw-w64`.
  No separate install is needed.

### Linux / macOS

Install raylib and a C compiler through your package manager, then just run `make`.
The Makefile auto-detects non-Windows platforms.

## 2. Making the toolchain discoverable

The most common build failure on Windows is:

```
make (e=2): The system cannot find the file specified.
make: *** [Makefile:63: kdoom.res] Error 2
```

This happens because `make` runs recipes in `cmd.exe`, which cannot find
`windres.exe` / `gcc.exe` unless their directory is on `PATH`.

**Option A (recommended, no system changes):** The Makefile already prepends the
standard MSYS2 locations to `PATH` for its own recipes:

```make
export PATH := C:/msys64/mingw64/bin;C:/msys64/ucrt64/bin;$(PATH)
```

So a plain `make` / `make run` works as long as MSYS2 is installed in the
default location.

**Option B (system-wide):** Add `C:\msys64\mingw64\bin` (and optionally
`C:\msys64\usr\bin`) to your user `PATH` environment variable, then restart
your terminal. This also makes `gcc`/`windres` available outside of `make`.

If you installed MSYS2 somewhere other than `C:\msys64`, either edit the
`export PATH` line in the Makefile or use Option B with your actual path.

## 3. Building

From the project root (in PowerShell, cmd, or Git Bash):

```sh
make            # build kdoom.exe (Windows) or kdoom (Linux/macOS)
make run        # build and play E1M1 of wad/doom1.wad
make run IWAD=wad/doom2.wad MAP=1     # pick another IWAD and map
make clean      # delete the executable and resource file
```

## 4. Troubleshooting

- **`Access is denied` / `cannot open output file kdoom.exe: Permission denied`**
  A previous `kdoom.exe` is still running and locks the file. Close the game
  window (or `taskkill /IM kdoom.exe /F`) before rebuilding.
- **`windres`/`gcc` still not found after setup:** confirm the binaries exist
  at `C:\msys64\mingw64\bin\gcc.exe` and `...\windres.exe`. If not, install
  the `mingw-w64-x86_64-gcc` package in MSYS2.
- **Wrong architecture / linker errors:** make sure you are using the
  `mingw64` (not `mingw32`) toolchain to match the vendored raylib 5.5
  `win64_mingw-w64` binaries.
- **Raylib not found:** verify `vendor/raylib-5.5_win64_mingw-w64/include` and
  `.../lib` exist. Override the location with `make RAYLIB=path/to/raylib`.

## 5. Running

```sh
kdoom                                   # first map of the IWAD
kdoom -warp 1 3                         # E1M1/E1M3 style warp
kdoom -warp 07                          # MAP07 (Doom II)
kdoom -warp MAP07                       # by name
kdoom -iwad wad/doom2.wad -warp 1 1     # explicit IWAD + map
```

kDOOM reads `kdoom.cfg` from the current directory (or the executable's
directory) for window size, fullscreen, render resolution scaling/filtering,
sector light mode, dynamic lights/brightmaps, GPU post-processing and skill
settings. Press F11 in game to toggle borderless fullscreen at native desktop
resolution. On Linux/macOS the build also needs pthreads (the Makefile passes
`-pthread`).
