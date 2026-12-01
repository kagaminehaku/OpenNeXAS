using NAudio.Wave;
using OpenNeXAS.Player.Audio;

namespace OpenNeXAS.Player.Desktop;

/// <summary>Plays the game's sound (<see cref="GameAudio"/>) through the Windows waveOut API.</summary>
[System.Runtime.Versioning.SupportedOSPlatform("windows")]
public sealed class WaveOutAudio : IDisposable
{
    private readonly WaveOut _output;

    private sealed class AudioProvider(GameAudio audio) : ISampleProvider
    {
        public WaveFormat WaveFormat { get; } =
            WaveFormat.CreateIeeeFloatWaveFormat(GameAudio.SampleRate, GameAudio.Channels);

        public int Read(Span<float> buffer) => audio.Read(buffer);
    }

    public WaveOutAudio(GameAudio audio)
    {
        _output = new WaveOut();
        _output.Init(new AudioProvider(audio));
        _output.Play();
    }

    public void Dispose()
    {
        _output.Stop();
        _output.Dispose();
    }
}
