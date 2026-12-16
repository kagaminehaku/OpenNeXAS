using OpenNeXAS.Interop;

namespace OpenNeXAS.Player.Audio;

/// <summary>
/// The game's sound for the platform heads: the core decodes and mixes it; this hands their audio
/// callback interleaved 44.1 kHz stereo floats from whichever game is open (silence when none is).
/// </summary>
public sealed class GameAudio
{
    public const int SampleRate = 44100;
    public const int Channels = 2;

    private readonly object _lock = new();
    private NativeGame? _game;

    /// <summary>
    /// The app is in the background (phone home screen, another app in front): silence, and the
    /// core's mixer is not read, so music and voices continue from where they were on return.
    /// </summary>
    public volatile bool Paused;

    /// <summary>Sets the game to pull from; once it returns, no read of the previous one is running.</summary>
    public void Attach(NativeGame? game)
    {
        lock (_lock) _game = game;
    }

    /// <summary>Fills the buffer; always returns its full length.</summary>
    public int Read(Span<float> buffer)
    {
        lock (_lock)
        {
            if (_game == null || Paused) buffer.Clear();
            else _game.ReadAudio(buffer);
        }
        return buffer.Length;
    }
}
