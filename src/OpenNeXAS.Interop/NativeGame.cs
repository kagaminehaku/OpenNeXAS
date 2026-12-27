using System.Runtime.InteropServices;

namespace OpenNeXAS.Interop;

/// <summary>One thing to draw, as nexas_core's NexasDrawItem (see draw.h for the fields).</summary>
[StructLayout(LayoutKind.Sequential, Pack = 4)]
public struct DrawItem
{
    public int Kind, Texture, Length, Flags;
    public float Sx, Sy, Sw, Sh;
    public float X, Y, W, H;
    public float Opacity, Angle, Ox, Oy;
    public uint Color, Color2, Color3;
    public float Outline;
    public float ClipX, ClipY, ClipW, ClipH;
    public int Aux, Aux2;
    public float Q0x, Q0y, Q1x, Q1y, Q2x, Q2y, Q3x, Q3y; // SpriteQuad: TL TR BR BL
}

public static class DrawKinds
{
    public const int Sprite = 0, Fill = 1, Text = 2, GroupBegin = 3, GroupEnd = 4, SpriteQuad = 5, MaskBegin = 6, MaskEnd = 7;
    public const int FlagWorld = 1, FlagBold = 2, FlagNoOutline = 4, FlagGradient = 8, FlagInkCentre = 16;
}

/// <summary>A frame's draw items and its UTF-8 string blob (valid until the next call into the game).</summary>
public readonly ref struct DrawFrame(ReadOnlySpan<DrawItem> items, ReadOnlySpan<byte> strings)
{
    public ReadOnlySpan<DrawItem> Items { get; } = items;
    public ReadOnlySpan<byte> Strings { get; } = strings;

    public void Deconstruct(out ReadOnlySpan<DrawItem> items, out ReadOnlySpan<byte> strings)
    {
        items = Items;
        strings = Strings;
    }
}

/// <summary>
/// The C++ player (nexas_game_*): it runs the game, animates it and draws its screens; this side
/// steps it every frame, draws its items, carries out its requests, sends its mixed sound to the
/// device and forwards input.
/// </summary>
public sealed class NativeGame : IDisposable
{
    private nint _handle;

    public NativeGame()
    {
        _handle = NativeApi.nexas_game_create();
        if (_handle == nint.Zero) throw new InvalidOperationException("nexas_game_create failed: " + NativeApi.GetLastError());
    }

    public bool Open(string gameDir, string saveDir, string settingsPath, string part = "") =>
        string.IsNullOrEmpty(part)
            ? NativeApi.nexas_game_open(_handle, gameDir, saveDir, settingsPath) == 0
            : NativeApi.nexas_game_open_part(_handle, gameDir, part, saveDir, settingsPath) == 0;

    public void SetUnlockAll(bool on) =>
        NativeApi.nexas_game_set_unlock_all(_handle, on ? 1 : 0);

    /// <summary>One frame; false when the core threw (the message: <see cref="NativeApi.GetLastError"/>).</summary>
    public bool Step(int dtMs) => NativeApi.nexas_game_step(_handle, dtMs) == 0;

    /// <summary>The game's mixed sound (interleaved 44.1 kHz stereo); called from the audio thread.</summary>
    public unsafe void ReadAudio(Span<float> buffer)
    {
        fixed (float* p = buffer)
            NativeApi.nexas_game_audio_read(_handle, p, buffer.Length);
    }

    public void Pointer(int type, double x, double y, int button) =>
        NativeApi.nexas_game_pointer(_handle, type, (float)x, (float)y, button);

    public void Wheel(double dy) => NativeApi.nexas_game_wheel(_handle, (float)dy);

    public void Key(string name, bool down) => NativeApi.nexas_game_key(_handle, name, down ? 1 : 0);

    /// <summary>The frame's items and its UTF-8 string blob; valid until the next call into the game.</summary>
    public unsafe DrawFrame Draw()
    {
        DrawItem* items;
        byte* strings;
        int size;
        int count = NativeApi.nexas_game_draw(_handle, &items, &strings, &size);
        return new DrawFrame(new ReadOnlySpan<DrawItem>(items, count), new ReadOnlySpan<byte>(strings, size));
    }

    public string Events() => Str(NativeApi.nexas_game_events(_handle));
    public string Texture(int id) => Str(NativeApi.nexas_game_texture(_handle, id));
    public string Call(string requestJson) => Str(NativeApi.nexas_game_call(_handle, requestJson));

    public unsafe byte[]? ReadFile(string archive, string name)
    {
        byte* data;
        uint size;
        return NativeApi.nexas_game_read_file(_handle, archive, name, &data, &size) == 0 ? NativeApi.TakeBuffer(data, size) : null;
    }

    /// <summary>The movie's picture (BGRA, width * 4 bytes a row), valid until the next call into
    /// the game; false when no movie shows.</summary>
    public unsafe bool MovieFrame(out nint bgra, out int width, out int height, out int serial)
    {
        byte* data;
        int w, h, s;
        bool ok = NativeApi.nexas_game_movie_frame(_handle, &data, &w, &h, &s) == 0;
        bgra = (nint)data;
        width = w;
        height = h;
        serial = s;
        return ok;
    }

    /// <summary>One frame of a transition: <paramref name="second"/> is the picture of the group the
    /// group's Length names (CCrossFade's old screen), empty otherwise.</summary>
    public unsafe void TransitionBlend(int aux, int cut, ReadOnlySpan<byte> src, ReadOnlySpan<byte> second, Span<byte> dst)
    {
        fixed (byte* s = src)
        fixed (byte* s2 = second)
        fixed (byte* d = dst)
            NativeApi.nexas_game_transition_blend(_handle, aux, cut, s, second.IsEmpty ? null : s2, d,
                                                  Math.Min(src.Length, dst.Length) / 4);
    }

    private static string Str(nint ptr) => ptr == nint.Zero ? "null" : Marshal.PtrToStringUTF8(ptr) ?? "null";

    public void Dispose()
    {
        if (_handle == nint.Zero) return;
        NativeApi.nexas_game_destroy(_handle);
        _handle = nint.Zero;
    }
}
