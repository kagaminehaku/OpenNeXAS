using System.Runtime.InteropServices;

namespace OpenNeXAS.Interop;

/// <summary>Handle to the C++ engine (script VM, scene, assets, saves).</summary>
public sealed class NativeEngine : IDisposable
{
    private nint _handle;

    public NativeEngine()
    {
        _handle = NativeApi.nexas_engine_create();
        if (_handle == nint.Zero) throw new InvalidOperationException("nexas_engine_create failed: " + NativeApi.GetLastError());
    }

    /// <summary>Sends a JSON request {"Op": ...} and returns the JSON result.</summary>
    public string Call(string requestJson)
    {
        ObjectDisposedException.ThrowIf(_handle == nint.Zero, this);
        var ptr = NativeApi.nexas_engine_call(_handle, requestJson);
        return ptr == nint.Zero ? "null" : Marshal.PtrToStringUTF8(ptr) ?? "null";
    }

    public unsafe byte[]? ReadFile(string archive, string name)
    {
        if (_handle == nint.Zero) return null;
        byte* data;
        uint size;
        return NativeApi.nexas_engine_read_file(_handle, archive, name, &data, &size) == 0
            ? NativeApi.TakeBuffer(data, size)
            : null;
    }

    public unsafe byte[]? RuleMask(int rule)
    {
        if (_handle == nint.Zero) return null;
        byte* data;
        uint size;
        return NativeApi.nexas_engine_rule_mask(_handle, rule, &data, &size) == 0
            ? NativeApi.TakeBuffer(data, size)
            : null;
    }

    public void Dispose()
    {
        if (_handle == nint.Zero) return;
        NativeApi.nexas_engine_destroy(_handle);
        _handle = nint.Zero;
    }
}

/// <summary>Image helpers from nexas_core: GRP / keyed BMP decoding and the exe's colour effects.</summary>
public static class NativeImage
{
    /// <summary>Premultiplied BGRA pixels, or null when the data is PNG / plain BMP or not an image.</summary>
    public static unsafe (byte[] Bgra, int Width, int Height)? Decode(byte[] data, bool blackIsTransparent)
    {
        byte* bgra;
        int w, h;
        fixed (byte* p = data)
        {
            if (NativeApi.nexas_image_decode(p, (uint)data.Length, blackIsTransparent ? 1 : 0, &bgra, &w, &h) != 0)
                return null;
        }
        return (NativeApi.TakeBuffer(bgra, (uint)(w * h * 4)), w, h);
    }

    public static unsafe void ApplyMask(nint bgra, int width, int height, int stride, byte[] mask)
    {
        fixed (byte* m = mask)
            NativeApi.nexas_image_apply_mask((byte*)bgra, width, height, stride, m, (uint)mask.Length);
    }

    public static unsafe void ApplyEffect(nint bgra, int width, int height, int stride, int flags, int v1, int v2, int v3) =>
        NativeApi.nexas_image_apply_effect((byte*)bgra, width, height, stride, flags, v1, v2, v3);
}
