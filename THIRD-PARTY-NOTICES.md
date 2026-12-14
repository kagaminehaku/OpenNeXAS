# Third-party notices

OpenNeXAS is free software under the GNU General Public License, version 3; see
[LICENSE](LICENSE). It contains code from the works below, and its packages ship with the
libraries listed after them. Each keeps its own license.

## Code in this repository

| Work | License | Used in |
|---|---|---|
| [minimp3](https://github.com/lieff/minimp3) | CC0 1.0 (public domain dedication), text in `src/OpenNeXAS.Core/third_party/minimp3/LICENSE` | The MPEG-1 audio (Layer II) of the movies (`src/OpenNeXAS.Core/src/media/movie.cpp`, `minimp3.cpp`) |
| [stb_vorbis](https://github.com/nothings/stb) v1.22 | Public domain (Unlicense) or MIT, at the user's choice, text at the end of `src/OpenNeXAS.Core/third_party/stb_vorbis/stb_vorbis.c` | The Ogg Vorbis BGM, SE and voices (`src/OpenNeXAS.Core/src/media/audio_mixer.cpp`) |

## Libraries the packages ship with

| Library | License |
|---|---|
| [.NET](https://github.com/dotnet/runtime) (the self-contained runtime) | MIT |
| [Avalonia](https://github.com/AvaloniaUI/Avalonia) | MIT |
| [SkiaSharp](https://github.com/mono/SkiaSharp) and [HarfBuzzSharp](https://github.com/mono/SkiaSharp) (through Avalonia) | MIT (Skia: BSD-3-Clause; HarfBuzz: Old MIT) |
| [Inter](https://github.com/rsms/inter) font (through Avalonia.Fonts.Inter) | SIL Open Font License 1.1 |
| [NAudio](https://github.com/naudio/NAudio) (Windows sound) | MIT |
| [SDL3](https://github.com/libsdl-org/SDL) through [SDL3-CS](https://github.com/ppy/SDL3-CS) (macOS sound) | zlib (SDL3), MIT (SDL3-CS) |
| [zlib](https://zlib.net) (the Windows package's `zlib1.dll`; the system's elsewhere) | zlib |
| [AndroidX](https://developer.android.com/jetpack/androidx) libraries (through Avalonia.Android, Android package) | Apache-2.0 |
