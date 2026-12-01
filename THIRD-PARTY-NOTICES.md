# Third-party notices

Code in OpenNeXAS that comes from other works, with where it is used.

| Work | Terms | Used in |
|---|---|---|
| [minimp3](https://github.com/lieff/minimp3) | CC0 1.0 (public domain dedication), text in `src/OpenNeXAS.Core/third_party/minimp3/LICENSE` | The MPEG-1 audio (Layer II) of the movies (`src/OpenNeXAS.Core/src/movie.cpp`, `minimp3.cpp`) |
| OpenShiina MPEG-1 decoder (`native/src/formats/MpegVideo.h/.cpp`, `ParallelRows`) | Same author as OpenNeXAS; ported, not linked | The movies' video (`src/OpenNeXAS.Core/include/mpeg_video.h`, `src/mpeg_video.cpp`, `include/parallel_rows.h`) |

NuGet packages used by the frontend (Avalonia, NVorbis, NAudio) keep their own licenses and are
fetched at build time; they are not part of this repository.
