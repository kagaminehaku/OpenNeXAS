using Avalonia;
using Avalonia.Controls;
using OpenNeXAS.Player.Views;

namespace OpenNeXAS.Player.Desktop.Views;

public partial class MainWindow : Window
{
    public MainWindow()
    {
        InitializeComponent();
        // Start with the 800x600 game screen at exactly 1:1 (resampling blurs it);
        // the menu bar's real height is only known after layout.
        Opened += (_, _) =>
        {
            ClientSize = new Size(MainView.ScreenWidth, MainView.ScreenHeight + GameView.MenuHeight);
            // SYSTEM page 画面: フルスクリーン / 仮想フルスクリーン / ウィンドウ
            GameView.FullScreenRequested += full =>
                WindowState = full ? WindowState.FullScreen : WindowState.Normal;
            GameView.ApplySettings();
        };
    }
}
