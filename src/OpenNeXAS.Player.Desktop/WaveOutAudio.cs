using NAudio.Wave;
using OpenNeXAS.Player.Audio;

namespace OpenNeXAS.Player.Desktop;

/// <summary>Plays the shared <see cref="AudioMixer"/> through the Windows waveOut API.</summary>
[System.Runtime.Versioning.SupportedOSPlatform("windows")]
public sealed class WaveOutAudio : IDisposable
{
    private readonly WaveOut _output;

    private sealed class MixerProvider(AudioMixer mixer) : ISampleProvider
    {
        public WaveFormat WaveFormat { get; } =
            WaveFormat.CreateIeeeFloatWaveFormat(AudioMixer.SampleRate, AudioMixer.Channels);

        public int Read(Span<float> buffer) => mixer.Read(buffer);
    }

    public WaveOutAudio(AudioMixer mixer)
    {
        _output = new WaveOut();
        _output.Init(new MixerProvider(mixer));
        _output.Play();
    }

    public void Dispose()
    {
        _output.Stop();
        _output.Dispose();
    }
}
