using Avalonia;

namespace OpenNeXAS.Player.UI;

/// <summary>
/// Turns fingers into the mouse the games are made for (the direct part is from OpenShiina's GameView.Touch).
///
/// Direct touch:
///   - Touching moves the pointer there without pressing (menus light the item under it); lifting the finger near where it
///     went down clicks there.
///   - Moving further than a few pixels presses where it went down and drags (sliders, scroll bars) until it lifts. While
///     the story is read there is nothing to drag: the pointer only follows the finger, and lifting it clicks nothing.
///   - Holding a finger still presses the left button until it lifts.
/// Touchpad: the pointer stays where it is and moves as the finger does, wherever that is on the screen.
///   - A tap clicks where the pointer is. A tap and then a touch that moves drags.
///   - A tap of two fingers is a right click.
/// Both: two fingers moved up or down turn the wheel: down is a turn away (the backlog opens, and scrolls back), up a turn
/// towards.
/// </summary>
public sealed class TouchGestures
{
    private const double Slop = 12, PadSlop = 6, TapAgainReach = 48, WheelStep = 48; // device-independent pixels
    private static readonly TimeSpan HoldTime = TimeSpan.FromMilliseconds(300), StoryHoldTime = TimeSpan.FromMilliseconds(500);
    private static readonly TimeSpan TapTime = TimeSpan.FromMilliseconds(300);

    /// <summary>The mouse of the game: type (0 moved, 1 pressed, 2 released), place, button (0 left, 1 right).</summary>
    public required Action<int, double, double, int> Mouse { get; init; }
    public required Action<int> Wheel { get; init; }
    /// <summary>The story is read: no screen with sliders or scroll bars is up.</summary>
    public required Func<bool> Reading { get; init; }
    public required Action<TimeSpan, Action> Later { get; init; }
    public required Func<TimeSpan> Clock { get; init; }

    public bool Touchpad { get; set; }
    /// <summary>How far the pointer goes for the way of the finger.</summary>
    public double Speed { get; set; } = 1.5;
    public Size Screen { get; set; }
    /// <summary>Where the pointer is, in the game's pixels.</summary>
    public Point At { get; set; }

    private object? _finger, _second;
    private Point _start, _last, _startGame, _lastGame;
    private bool _dragging, _holding, _twoFingers, _hovering, _again, _wheeled;
    private int _press;
    private double _wheelRest;
    private TimeSpan _down, _lastTap = TimeSpan.MinValue;
    private Point _lastTapAt;

    /// <summary>view: the finger on the screen; game: the same in the game's pixels.</summary>
    public void Pressed(object finger, Point view, Point game)
    {
        if (_finger == null)
        {
            _finger = finger;
            _start = _last = view;
            _startGame = _lastGame = game;
            _dragging = _twoFingers = _holding = _hovering = _wheeled = false;
            _wheelRest = 0;
            _down = Clock();
            int press = ++_press;
            _again = Touchpad && _lastTap != TimeSpan.MinValue && _down - _lastTap < TapTime && Distance(view, _lastTapAt) < TapAgainReach;
            if (Touchpad) return;
            Move(game);
            Later(Reading() ? StoryHoldTime : HoldTime, () =>
            {
                if (press != _press || _finger == null || _dragging || _hovering || _twoFingers) return;
                _holding = true;
                Mouse(1, At.X, At.Y, 0);
            });
        }
        else if (_second == null && !_dragging && !_holding && finger != _finger)
        {
            // Two fingers: the wheel when they move.
            _second = finger;
            _twoFingers = true;
            _press++;
        }
    }

    public void Moved(object finger, Point view, Point game)
    {
        if (finger != _finger) return;
        if (_twoFingers)
        {
            _wheelRest += view.Y - _last.Y;
            while (Math.Abs(_wheelRest) >= WheelStep)
            {
                int turn = _wheelRest > 0 ? 1 : -1; // fingers going down pull the text down: earlier lines
                Wheel(turn);
                _wheeled = true;
                _wheelRest -= turn * WheelStep;
            }
        }
        else if (Touchpad)
        {
            if (!_dragging && !_hovering)
            {
                if (Distance(view, _start) <= PadSlop) return; // a tap trembles; _last and _lastGame stay behind
                _press++;
                if (_again) Mouse(1, At.X, At.Y, 0);
                _dragging = _again;
                _hovering = !_again;
            }
            Move(At + (game - _lastGame) * Speed);
        }
        else if (_dragging || _hovering)
            Move(game);
        else if (Distance(view, _start) > Slop)
        {
            _press++;
            if (!_holding && Reading())
                _hovering = true;
            else
            {
                // A drag: the button goes down where the finger did (a hold has it down already).
                if (!_holding) Mouse(1, _startGame.X, _startGame.Y, 0);
                _dragging = true;
                _holding = false;
            }
            Move(game);
        }
        _last = view;
        _lastGame = game;
    }

    public void Released(object finger)
    {
        if (finger == _second)
        {
            _second = null;
            return;
        }
        if (finger != _finger) return;
        _press++;
        var now = Clock();
        _lastTap = TimeSpan.MinValue;
        if (_dragging || _holding)
            Mouse(2, At.X, At.Y, 0);
        else if (_twoFingers)
        {
            if (Touchpad && !_wheeled && now - _down < TapTime) Click(At, 1);
        }
        else if (!_hovering)
        {
            // A tap: a click where the finger went down, or where the pointer is.
            Click(Touchpad ? At : _startGame, 0);
            _lastTap = now;
            _lastTapAt = _start;
        }
        End();
    }

    /// <summary>The system took the finger (a gesture of its own): a drag or a hold lets go. No finger given: all.</summary>
    public void Lost(object? finger = null)
    {
        if (finger != null && finger == _second) _second = null;
        if (_finger == null || (finger != null && finger != _finger)) return;
        _press++;
        if (_dragging || _holding) Mouse(2, At.X, At.Y, 0);
        End();
    }

    private void End()
    {
        _finger = null;
        _dragging = _holding = _twoFingers = _hovering = _again = false;
    }

    private void Click(Point at, int button)
    {
        Mouse(1, at.X, at.Y, button);
        Mouse(2, at.X, at.Y, button);
    }

    private void Move(Point to)
    {
        if (Touchpad) to = new Point(Math.Clamp(to.X, 0, Math.Max(0, Screen.Width - 1)), Math.Clamp(to.Y, 0, Math.Max(0, Screen.Height - 1)));
        At = to;
        Mouse(0, to.X, to.Y, 0);
    }

    private static double Distance(Point a, Point b) => Math.Sqrt((a.X - b.X) * (a.X - b.X) + (a.Y - b.Y) * (a.Y - b.Y));
}
