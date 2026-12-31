# Building CvS2-Recomp

You need your own USA disc. The repository has no game files and no code made from the game, so the first step makes that code from your disc.

## Tools

- Windows: Visual Studio 2022 (or its Build Tools) with **Desktop development with C++** and **C++ Clang tools for Windows**, CMake, Git Bash,
  Python 3.12 with `pip install capstone`, and [SDL3](https://github.com/libsdl-org/SDL/releases) 3.4.20 (the `SDL3-devel-3.4.20-VC` package).
- Linux: clang 15 or later, CMake, Ninja, SDL3 3.4.20. The translation itself (`regen.sh`) runs in Git Bash on Windows.
- Android: NDK r27c, SDK build tools 34 and platform 34, a JDK, and SDL3 3.4.20 with its source, built for `arm64-v8a`.
- Setup (`CvS2-Setup`): [Inno Setup 6](https://jrsoftware.org/isinfo.php).

## 1. The game's program

```
discs/usa/      every file of the USA disc
discs/usatu/    default.xbe of the game's Xbox Live update, version 0x102
```

`bash scripts/extract.sh` unpacks `Capcom vs. SNK 2 EO (USA).iso`, placed in this folder, to `discs/usa`. The port is translated from the updated program.
If your console or xemu has downloaded the update, `py -3.12 scripts/xemu_update.py <xbox_hdd image> <folder>` copies it out of the drive image.
Players do not need it: the finished game makes it from their disc.

```
bash scripts/regen.sh usa        # -> src/gen/usa; never share this folder
```

## 2. Windows

```
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DSDL3_DIR=<SDL3-3.4.20>/cmake
cmake --build build --config Release --parallel 4
cmake -S lobby -B build_lobby -G "Visual Studio 17 2022" -A x64        # the room server
cmake --build build_lobby --config Release
```

The generated files need up to 3 GB of memory each while they compile, so keep `--parallel` low. The game is `build/Release/cvs2_usa.exe`; it asks for
your disc image at the first start. Rename `setup_insignia.exe` to `Setup Insignia.exe`, then `bash scripts/package.sh` makes the Setup and the ZIP in `installer/Output`.

The other regions (`discs/japan`, `europe`, `korea`): `regen.sh japan` and `-DCVS2_REGIONS="usa;japan;europe;korea"`. Online play and the packages are USA only.

## 3. Linux and Android

```
cmake -S port -B build_linux -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DSDL3_DIR=<SDL3 build>
cmake --build build_linux

cmake -S port -B build_android -G Ninja -DCMAKE_BUILD_TYPE=Release -DSDL3_DIR=<SDL3 Android build> \
      -DCMAKE_TOOLCHAIN_FILE=<ndk>/build/cmake/android.toolchain.cmake -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-29
cmake --build build_android
```

`port/linux/build_appimage.sh` and `port/android/build_apk.sh` pack them; the settings each needs are at the top of the file. An app must be signed with a
key of your own.

## Playing against other builds

Two games play each other only when their sync ID is the same. It is made from everything that decides a frame, so the same source gives the same ID on every
system: `python scripts/build_id.py --shared build/Release/cvs2_usa.exe build_linux/cvs2_recomp`.

## Layout

| Path | What |
|---|---|
| `src/` | The port's own code, shared by all systems |
| `port/` | Linux and Android |
| `toolkit/xboxrecomp` | The recompiler (`tools`) and the Xbox runtime (`src`), changed for this game |
| `config/`, `scripts/patch_gen.py` | Where the hooked routines are, and what puts the hooks into the generated code |
| `lobby/` | The room server and its packages |
| `installer/`, `tools/insignia_setup` | Setup, the disc copier, the texture download, Setup Insignia |
| `borders/`, `resources/`, `third_party/` | Pictures, the phone chat page, bundled libraries |
