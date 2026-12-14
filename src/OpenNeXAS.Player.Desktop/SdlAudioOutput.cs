// macOS sound: the game's mix (GameAudio: 44.1 kHz stereo float) on the default device through
// SDL3, as OpenShiina's SdlAudioOutput does. A thread of its own keeps about 60 ms of samples
// queued in an SDL audio stream. Built only for osx-* (the csproj); Windows keeps WaveOut and
// Linux PulseAudio.

using OpenNeXAS.Player.Audio;
using SDL;

namespace OpenNeXAS.Player.Desktop;

public sealed unsafe class SdlAudioOutput : IDisposable
{
    private const int ChunkFrames = 512;
    private const int TargetBytes = GameAudio.SampleRate * GameAudio.Channels * sizeof(float) * 60 / 1000;

    private readonly GameAudio _audio;
    private readonly SDL_AudioStream* _stream;
    private readonly Thread _thread;
    private volatile bool _stop;

    private SdlAudioOutput(GameAudio audio, SDL_AudioStream* stream)
    {
        _audio = audio;
        _stream = stream;
        _thread = new Thread(Feed) { IsBackground = true, Name = "OpenNeXAS sound", Priority = ThreadPriority.AboveNormal };
        _thread.Start();
    }

    /// <summary>Plays the game's sound on the default device; throws when there is none.</summary>
    public static SdlAudioOutput Start(GameAudio audio)
    {
        if (!SDL3.SDL_InitSubSystem(SDL_InitFlags.SDL_INIT_AUDIO))
            throw new InvalidOperationException("SDL audio: " + SDL3.SDL_GetError());
        var spec = new SDL_AudioSpec { format = SDL_AudioFormat.SDL_AUDIO_F32LE, channels = GameAudio.Channels, freq = GameAudio.SampleRate };
        var stream = SDL3.SDL_OpenAudioDeviceStream(SDL3.SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, null, IntPtr.Zero);
        if (stream == null)
        {
            SDL3.SDL_QuitSubSystem(SDL_InitFlags.SDL_INIT_AUDIO);
            throw new InvalidOperationException("SDL audio: no output device");
        }
        SDL3.SDL_ResumeAudioStreamDevice(stream);
        return new SdlAudioOutput(audio, stream);
    }

    private void Feed()
    {
        var buffer = new float[ChunkFrames * GameAudio.Channels];
        while (!_stop)
        {
            if (SDL3.SDL_GetAudioStreamQueued(_stream) >= TargetBytes)
            {
                Thread.Sleep(5);
                continue;
            }
            _audio.Read(buffer);
            fixed (float* p = buffer)
                SDL3.SDL_PutAudioStreamData(_stream, (IntPtr)p, buffer.Length * sizeof(float));
        }
    }

    public void Dispose()
    {
        if (_stop)
            return;
        _stop = true;
        _thread.Join(500);
        SDL3.SDL_DestroyAudioStream(_stream);
        SDL3.SDL_QuitSubSystem(SDL_InitFlags.SDL_INIT_AUDIO);
    }
}
