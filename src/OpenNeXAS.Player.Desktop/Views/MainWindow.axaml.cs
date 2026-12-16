using Avalonia;
using Avalonia.Controls;
using OpenNeXAS.Player.UI;
using OpenNeXAS.Player.Views;

namespace OpenNeXAS.Player.Desktop.Views;

public partial class MainWindow : Window
{
    private Size _librarySize = new(1040, 660);

    public MainWindow()
    {
        InitializeComponent();
        Icon = PlayerTheme.WindowIcon();
        this.Use(BackgroundProperty, PlayerTheme.Keys.Background);
        PlayerTheme.Follow(this);

        GameView.TitleChanged += title => Title = title;
        GameView.FullScreenRequested += full =>
        {
            WindowState = full ? WindowState.FullScreen : WindowState.Normal;
            GameView.SetFullscreenState(WindowState == WindowState.FullScreen);
        };
        GameView.GameActiveChanged += active =>
        {
            if (active)
            {
                if (WindowState == WindowState.Normal)
                {
                    _librarySize = ClientSize;
                    // Size to the 800x600 game canvas at crisp 1:1 DIPs (keeping it inside the monitor work area)
                    double w = MainView.ScreenWidth;
                    double h = MainView.ScreenHeight;
                    if (Screens.ScreenFromWindow(this) is { } screen)
                    {
                        double scale = screen.Scaling > 0 ? screen.Scaling : 1.0;
                        double maxW = screen.WorkingArea.Width / scale * 0.92;
                        double maxH = screen.WorkingArea.Height / scale * 0.92;
                        double fit = Math.Min(1.0, Math.Min(maxW / w, maxH / h));
                        w = Math.Round(w * fit);
                        h = Math.Round(h * fit);
                    }
                    ClientSize = new Size(w, h);
                }
            }
            else if (WindowState == WindowState.Normal)
            {
                ClientSize = _librarySize;
            }
        };

        PropertyChanged += (_, e) =>
        {
            if (e.Property == WindowStateProperty)
            {
                GameView.SetFullscreenState(WindowState == WindowState.FullScreen);
                // Minimised: the game's sound stops until the window comes back (issue #1).
                MainView.SetAppActive(WindowState != WindowState.Minimized);
            }
        };

        Closing += (_, e) =>
        {
            if (!GameView.AllowClose())
                e.Cancel = true;
        };

        Opened += (_, _) => GameView.ApplySettings();
    }
}
