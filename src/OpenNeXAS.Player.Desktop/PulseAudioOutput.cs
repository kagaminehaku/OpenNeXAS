using System.Runtime.InteropServices;
using OpenNeXAS.Player.Audio;

namespace OpenNeXAS.Player.Desktop;

/// <summary>
/// Linux sound: streams the shared <see cref="AudioMixer"/> to PulseAudio (or PipeWire's
/// Pulse server) through libpulse-simple, from a background thread.
/// </summary>
public sealed partial class PulseAudioOutput : IDisposable
{
    private const string Lib = "libpulse-simple.so.0";
    private const int StreamPlayback = 1;
    private const int SampleFloat32Le = 5;

    [StructLayout(LayoutKind.Sequential)]
    private struct SampleSpec
    {
        public int Format;
        public uint Rate;
        public byte Channels;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct BufferAttr
    {
        public uint MaxLength, TLength, PreBuf, MinReq, FragSize;
    }

    [LibraryImport(Lib, StringMarshalling = StringMarshalling.Utf8)]
    private static partial nint pa_simple_new(string? server, string name, int dir, string? dev,
        string streamName, ref SampleSpec spec, nint channelMap, ref BufferAttr attr, out int error);

    [LibraryImport(Lib)]
    private static unsafe partial int pa_simple_write(nint s, float* data, nuint bytes, out int error);

    [LibraryImport(Lib)]
    private static partial void pa_simple_free(nint s);

    private readonly nint _stream;
    private readonly AudioMixer _mixer;
    private readonly Thread _thread;
    private volatile bool _running = true;

    public PulseAudioOutput(AudioMixer mixer)
    {
        _mixer = mixer;
        var spec = new SampleSpec { Format = SampleFloat32Le, Rate = AudioMixer.SampleRate, Channels = AudioMixer.Channels };
        uint bytesPerSecond = AudioMixer.SampleRate * AudioMixer.Channels * sizeof(float);
        // About 100 ms of buffering; uint.MaxValue = "server default" for the rest.
        var attr = new BufferAttr
        {
            MaxLength = uint.MaxValue,
            TLength = bytesPerSecond / 10,
            PreBuf = uint.MaxValue,
            MinReq = uint.MaxValue,
            FragSize = uint.MaxValue
        };
        _stream = pa_simple_new(null, "OpenNeXAS", StreamPlayback, null, "game", ref spec, 0, ref attr, out int error);
        if (_stream == 0) throw new InvalidOperationException($"PulseAudio stream failed (error {error})");

        _thread = new Thread(Pump) { IsBackground = true, Name = "PulseAudio" };
        _thread.Start();
    }

    private unsafe void Pump()
    {
        var buffer = new float[1024 * AudioMixer.Channels]; // ~23 ms per write
        while (_running)
        {
            _mixer.Read(buffer);
            fixed (float* p = buffer)
            {
                // Blocks until the server has room, which paces the loop.
                if (pa_simple_write(_stream, p, (nuint)(buffer.Length * sizeof(float)), out _) < 0)
                    break;
            }
        }
    }

    public void Dispose()
    {
        _running = false;
        _thread.Join(500);
        pa_simple_free(_stream);
    }
}
