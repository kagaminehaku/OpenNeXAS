using Avalonia;
using Avalonia.Controls.ApplicationLifetimes;
using Avalonia.Markup.Xaml;
using OpenNeXAS.Player.Desktop.Views;
using OpenNeXAS.Player.UI;

namespace OpenNeXAS.Player.Desktop;

public partial class App : Application
{
    public override void Initialize()
    {
        AvaloniaXamlLoader.Load(this);
        var settings = PlayerUiSettings.Load();
        UiStrings.Apply(settings.Language);
        Styles.Add(PlayerTheme.Fluent());
        PlayerTheme.Apply(this, settings.Theme);
    }

    public override void OnFrameworkInitializationCompleted()
    {
        if (ApplicationLifetime is IClassicDesktopStyleApplicationLifetime desktop)
        {
            var window = new MainWindow();
            desktop.MainWindow = window;

            // Optional: OpenNeXAS.exe "<game folder>" [--load <slot> | --start <file> <function>]
            // opens it on start (and loads a save, or starts a script function: for tests)
            if (desktop.Args is [var gamePath, ..] && Directory.Exists(gamePath))
            {
                int? slot = desktop.Args is [_, "--load", var s, ..] && int.TryParse(s, out int n) ? n : null;
                (string File, int Function)? start = desktop.Args is [_, "--start", var f, var fn, ..] && int.TryParse(fn, out int fnum)
                    ? (f, fnum) : null;
                window.Opened += (_, _) =>
                {
                    window.GameView.OpenGame(gamePath);
                    if (slot is int load) window.GameView.LoadSlot(load);
                    if (start is var (file, function)) window.GameView.StartScript(file, function);
                };
            }
        }
        base.OnFrameworkInitializationCompleted();
    }
}
