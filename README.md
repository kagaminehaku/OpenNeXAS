# OpenNeXAS

An unofficial, open-source player for visual novels made with the **NeXAS** engine (Giga). It
reads the games' original files (`.pac` archives, scripts, tables) and runs their scripts with an
engine rewritten from the original executables. There is no emulator and no Windows compatibility
layer.

> OpenNeXAS contains no game data: you need your own copy of the game.

## Supported games

| Game | Year | Status |
|---|---|---|
| 真剣で私に恋しなさい！ (Majikoi, Ver1.01.0) | 2009 | plays to the end |
| この青空に約束を― (Kono Aozora ni Yakusoku o) | 2006 | plays to the end |
| パルフェ ～ショコラ second brew～ Re-order | 2005 | plays to the end |

Details, and how each was checked: [docs/compatibility.md](docs/compatibility.md). Other NeXAS
games are not supported yet. Opening one shows what is missing.

## Install

Download the package for your system from
[Releases](https://github.com/kagaminehaku/OpenNeXAS/releases):

| System | Package | Notes |
|---|---|---|
| Windows x64 | `-windows-x64.zip` | |
| macOS | `-macos-arm64.tar.gz` (Apple Silicon), `-macos-x64.tar.gz` (Intel) | only in 0.1.0 for now; not notarized: the first time, allow it in *System Settings → Privacy & Security → Open Anyway* |
| Linux x64 | `-linux-x64.tar.gz` | needs a Japanese font (`fonts-noto-cjk`) and PulseAudio or PipeWire |
| Android | `-android.apk` | put each game in `/sdcard/OpenNeXAS/<game>` |

Open OpenNeXAS, add a game folder (the one with the game's `.pac` files), and press Play.
Saves and settings are kept in the folder shown in *Settings → Storage*. The player looks for
new versions on GitHub; you can turn that off there.

## Reporting a bug

Turn on *Settings → Storage → Write debug logs*, open the game again, and reproduce the problem.
Then attach the `debug.log`, `script.log` and `perf.log` files from the game's save folder. A
`crash.log` is written there whenever the engine hits an error, with or without debug.

## Building

You need the .NET 11 SDK, CMake, a C++17 compiler and zlib (on Windows, Visual Studio and vcpkg).

```powershell
.\build.ps1 -Configuration Release          # Windows: core + player
.\build.ps1 -Configuration Release -Linux   # also linux-x64 (through WSL)
.\build.ps1 -Configuration Release -Android # also the APK (Android NDK)
```

Elsewhere, build the core with CMake (`cmake -S src/OpenNeXAS.Core -B build/core && cmake --build
build/core --target nexas_core`), put the library next to the player, then run
`dotnet publish src/OpenNeXAS.Player.Desktop`. Pushing a `v*` tag builds every package and
publishes them (`.github/workflows/release.yml`).

| Document | Contents |
|---|---|
| [docs/architecture.md](docs/architecture.md) | How the C++ core and the Avalonia player fit together |
| [docs/engine-notes.md](docs/engine-notes.md) | NeXAS formats and behaviour, with the exe addresses they were read from |
| [docs/adding-a-game.md](docs/adding-a-game.md) | Checking a new game and adding a generation |
| [docs/tools.md](docs/tools.md) | `nexas_tools`, `nexas_run`, sweeps and the reverse-engineering scripts |

## License

Copyright (C) 2026 kagaminehaku. Licensed under the GNU General Public License v3.0
([LICENSE](LICENSE)). Third-party code and libraries: [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).

OpenNeXAS is not affiliated with Giga, the NeXAS engine's developers or any game publisher. All
trademarks belong to their owners. Use it only with games you own.
