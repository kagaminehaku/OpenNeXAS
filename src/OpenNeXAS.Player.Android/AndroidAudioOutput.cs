using Android.Media;
using OpenNeXAS.Player.Audio;

namespace OpenNeXAS.Player.Android;

/// <summary>Streams the game's sound (<see cref="GameAudio"/>) to an AudioTrack (float stereo) from a background thread.</summary>
public sealed class AndroidAudioOutput : IDisposable
{
    private readonly AudioTrack _track;
    private readonly GameAudio _audio;
    private readonly Thread _thread;
    private volatile bool _running = true;

    public AndroidAudioOutput(GameAudio audio)
    {
        _audio = audio;
        int minBytes = AudioTrack.GetMinBufferSize(GameAudio.SampleRate, ChannelOut.Stereo, Encoding.PcmFloat);
        _track = new AudioTrack.Builder()
            .SetAudioAttributes(new AudioAttributes.Builder()
                .SetUsage(AudioUsageKind.Game)!
                .SetContentType(AudioContentType.Music)!
                .Build()!)
            .SetAudioFormat(new AudioFormat.Builder()
                .SetEncoding(Encoding.PcmFloat)!
                .SetSampleRate(GameAudio.SampleRate)!
                .SetChannelMask(ChannelOut.Stereo)!
                .Build()!)
            .SetBufferSizeInBytes(Math.Max(minBytes, 4096 * sizeof(float)))
            .SetTransferMode(AudioTrackMode.Stream)
            .Build();
        _track.Play();
        _thread = new Thread(Pump) { IsBackground = true, Name = "AudioTrack" };
        _thread.Start();
    }

    private void Pump()
    {
        var buffer = new float[1024 * GameAudio.Channels];
        bool playing = true;
        while (_running)
        {
            // In the background (GameAudio.Paused): the track stops and drops what it holds.
            if (_audio.Paused)
            {
                if (playing)
                {
                    _track.Pause();
                    _track.Flush();
                    playing = false;
                }
                Thread.Sleep(50);
                continue;
            }
            if (!playing)
            {
                _track.Play();
                playing = true;
            }
            _audio.Read(buffer);
            // Blocking write paces the loop to the hardware.
            if (_track.Write(buffer, 0, buffer.Length, WriteMode.Blocking) < 0) break;
        }
    }

    public void Dispose()
    {
        _running = false;
        _thread.Join(500);
        _track.Stop();
        _track.Release();
    }
}
