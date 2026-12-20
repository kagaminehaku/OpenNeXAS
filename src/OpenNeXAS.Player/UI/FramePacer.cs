using System.Diagnostics;
using System.Runtime.InteropServices;

namespace OpenNeXAS.Player.UI;

/// <summary>
/// The game's pace, 60 frames a second on a screen of any rate. After a drawn frame the next refresh of the
/// screen asks <see cref="Take"/>: a 60 Hz screen runs a frame each time, in step with the screen; a faster
/// one is early, and <see cref="WakeAtNext"/> calls back when the frame is due. (Asking for another refresh
/// instead does not work: with nothing new drawn Avalonia answers with a coarse 16 ms timer, which made 48
/// frames a second at 144 Hz.)
/// </summary>
public sealed class FramePacer : IDisposable
{
    public const double Interval = 1000.0 / 60;

    // A refresh this early still counts, so that a 60 Hz screen does not miss its turn.
    private const double Early = 4;

    private readonly Action _wake;
    private readonly Stopwatch _clock = Stopwatch.StartNew();
    private readonly AutoResetEvent _ask = new(false);
    private readonly ManualResetEvent _stop = new(false);
    private readonly bool _fineClock;
    private double _next;
    private bool _started;

    /// <param name="wake">Called on the pacer's own thread when the frame asked for is due.</param>
    public FramePacer(Action wake)
    {
        _wake = wake;
        // Windows waits in steps of 15.6 ms otherwise.
        _fineClock = OperatingSystem.IsWindows() && timeBeginPeriod(1) == 0;
        new Thread(Run) { IsBackground = true, Name = "Frame pacer", Priority = ThreadPriority.AboveNormal }.Start();
    }

    /// <summary>Forgets the time before: the next frame is due at once (after a pause).</summary>
    public void Restart() => _started = false;

    /// <summary>How many 1/60 s have fallen due (0: too early, 6 at most after a stop).</summary>
    public int Take()
    {
        double now = _clock.Elapsed.TotalMilliseconds;
        if (!_started)
        {
            _started = true;
            _next = now + Interval;
            return 1;
        }
        double late = now - _next;
        if (late < -Early) return 0;
        int frames = 1 + Math.Max(0, (int)(late / Interval));
        if (frames > 6)
        {
            _next = now + Interval;
            return 6;
        }
        _next += frames * Interval;
        return frames;
    }

    public void WakeAtNext() => _ask.Set();

    private void Run()
    {
        WaitHandle[] handles = [_stop, _ask];
        while (WaitHandle.WaitAny(handles) == 1)
        {
            double wait = Volatile.Read(ref _next) - _clock.Elapsed.TotalMilliseconds;
            if (wait >= 1 && _stop.WaitOne((int)wait)) return;
            _wake();
        }
    }

    public void Dispose()
    {
        _stop.Set();
        if (_fineClock) timeEndPeriod(1);
    }

    [DllImport("winmm.dll")]
    private static extern uint timeBeginPeriod(uint period);

    [DllImport("winmm.dll")]
    private static extern uint timeEndPeriod(uint period);
}
