using System.Runtime.InteropServices;

namespace OpenNeXAS.Interop;

/// <summary>P/Invoke declarations for nexas_core (see nexas_api.h).</summary>
public static partial class NativeApi
{
    const string Lib = "nexas_core";

    [LibraryImport(Lib)]
    public static partial void nexas_free(nint ptr);

    // --- Engine ---

    [LibraryImport(Lib)]
    public static partial nint nexas_engine_create();

    [LibraryImport(Lib)]
    public static partial void nexas_engine_destroy(nint engine);

    /// <summary>Returns a UTF-8 JSON string owned by the engine (valid until the next call).</summary>
    [LibraryImport(Lib, StringMarshalling = StringMarshalling.Utf8)]
    public static partial nint nexas_engine_call(nint engine, string requestJson);

    [LibraryImport(Lib, StringMarshalling = StringMarshalling.Utf8)]
    public static unsafe partial int nexas_engine_read_file(nint engine, string archive, string name, byte** outData, uint* outSize);

    [LibraryImport(Lib)]
    public static unsafe partial int nexas_engine_rule_mask(nint engine, int rule, byte** outData, uint* outSize);

    // --- Images ---

    [LibraryImport(Lib)]
    public static unsafe partial int nexas_image_decode(byte* data, uint size, int blackIsTransparent,
        byte** outBgra, int* outWidth, int* outHeight);

    [LibraryImport(Lib)]
    public static unsafe partial void nexas_image_apply_mask(byte* bgra, int width, int height, int stride,
        byte* mask, uint maskSize);

    [LibraryImport(Lib)]
    public static unsafe partial void nexas_image_apply_effect(byte* bgra, int width, int height, int stride,
        int flags, int v1, int v2, int v3);

    // --- Game (see nexas_api.h) ---

    [LibraryImport(Lib)]
    public static partial nint nexas_game_create();

    [LibraryImport(Lib)]
    public static partial void nexas_game_destroy(nint game);

    [LibraryImport(Lib, StringMarshalling = StringMarshalling.Utf8)]
    public static partial int nexas_game_open(nint game, string gameDir, string saveDir, string settingsPath);

    [LibraryImport(Lib, StringMarshalling = StringMarshalling.Utf8)]
    public static partial int nexas_game_open_part(nint game, string gameDir, string part, string saveDir, string settingsPath);

    [LibraryImport(Lib, StringMarshalling = StringMarshalling.Utf8)]
    public static partial nint nexas_game_parts(string gameDir);

    [LibraryImport(Lib)]
    public static partial void nexas_game_set_unlock_all(nint game, int on);

    [LibraryImport(Lib)]
    public static partial int nexas_game_step(nint game, int dtMs);

    [LibraryImport(Lib)]
    public static unsafe partial int nexas_game_audio_read(nint game, float* output, int count);

    [LibraryImport(Lib)]
    public static partial void nexas_game_pointer(nint game, int type, float x, float y, int button);

    [LibraryImport(Lib)]
    public static partial void nexas_game_wheel(nint game, float dy);

    [LibraryImport(Lib)]
    public static unsafe partial int nexas_game_movie_frame(nint game, byte** bgra, int* width, int* height, int* serial);

    [LibraryImport(Lib, StringMarshalling = StringMarshalling.Utf8)]
    public static partial void nexas_game_key(nint game, string name, int down);

    [LibraryImport(Lib)]
    public static unsafe partial int nexas_game_draw(nint game, DrawItem** items, byte** strings, int* stringsSize);

    [LibraryImport(Lib)]
    public static partial nint nexas_game_events(nint game);

    [LibraryImport(Lib)]
    public static partial nint nexas_game_texture(nint game, int id);

    [LibraryImport(Lib, StringMarshalling = StringMarshalling.Utf8)]
    public static partial nint nexas_game_call(nint game, string requestJson);

    [LibraryImport(Lib, StringMarshalling = StringMarshalling.Utf8)]
    public static unsafe partial int nexas_game_read_file(nint game, string archive, string name, byte** outData, uint* outSize);

    [LibraryImport(Lib)]
    public static unsafe partial void nexas_game_transition_blend(nint game, int aux, int cut, byte* src, byte* second, byte* dst, int pixels);

    // --- Utility ---

    [LibraryImport(Lib)]
    public static partial nint nexas_last_error();

    public static string GetLastError()
    {
        var ptr = nexas_last_error();
        return ptr == nint.Zero ? "" : Marshal.PtrToStringUTF8(ptr) ?? "";
    }

    /// <summary>Copies a buffer allocated by nexas_core into managed memory and frees it.</summary>
    public static unsafe byte[] TakeBuffer(byte* data, uint size)
    {
        var result = new ReadOnlySpan<byte>(data, (int)size).ToArray();
        nexas_free((nint)data);
        return result;
    }

    public static string? QueryGamePartsJson(string gameDir)
    {
        nint ptr = nexas_game_parts(gameDir);
        if (ptr == nint.Zero) return null;
        try
        {
            return Marshal.PtrToStringUTF8(ptr);
        }
        finally
        {
            nexas_free(ptr);
        }
    }
}
