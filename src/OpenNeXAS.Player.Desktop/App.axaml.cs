using Avalonia;
using Avalonia.Controls.ApplicationLifetimes;
using Avalonia.Markup.Xaml;
using OpenNeXAS.Player.Desktop.Views;

namespace OpenNeXAS.Player.Desktop;

public partial class App : Application
{
    public override void Initialize()
    {
        AvaloniaXamlLoader.Load(this);
    }

    public override void OnFrameworkInitializationCompleted()
    {
        if (ApplicationLifetime is IClassicDesktopStyleApplicationLifetime desktop)
        {
            var window = new MainWindow();
            desktop.MainWindow = window;

            // Optional: OpenNeXAS.Player.Desktop.exe "<game folder>" [--load <slot>] opens it on start
            if (desktop.Args is [var gamePath, ..] && Directory.Exists(gamePath))
            {
                int? slot = desktop.Args is [_, "--load", var s, ..] && int.TryParse(s, out int n) ? n : null;
                window.Opened += (_, _) =>
                {
                    window.GameView.OpenGame(gamePath);
                    if (slot is int load) window.GameView.LoadSlot(load);
                };
            }
        }
        base.OnFrameworkInitializationCompleted();
    }
}
