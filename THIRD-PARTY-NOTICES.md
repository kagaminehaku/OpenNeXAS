# Third-party notices

OpenNeXAS is free software under the GNU General Public License, version 3; see
[LICENSE](LICENSE). Code in it that comes from other works:

| Work | Terms | Used in |
|---|---|---|
| [minimp3](https://github.com/lieff/minimp3) | CC0 1.0 (public domain dedication), text in `src/OpenNeXAS.Core/third_party/minimp3/LICENSE` | The MPEG-1 audio (Layer II) of the movies (`src/OpenNeXAS.Core/src/movie.cpp`, `minimp3.cpp`) |
| [stb_vorbis](https://github.com/nothings/stb) v1.22 | Public domain (Unlicense) or MIT, at the user's choice, text at the end of `src/OpenNeXAS.Core/third_party/stb_vorbis/stb_vorbis.c` | The Ogg Vorbis BGM, SE and voices (`src/OpenNeXAS.Core/src/audio_mixer.cpp`) |

NuGet packages used by the frontend (Avalonia, NAudio) keep their own licenses and are
fetched at build time; they are not part of this repository.
