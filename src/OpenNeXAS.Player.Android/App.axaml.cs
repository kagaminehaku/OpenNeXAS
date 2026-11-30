using Avalonia.Controls.ApplicationLifetimes;
using Avalonia.Markup.Xaml;
using Avalonia.Threading;
using OpenNeXAS.Player.Views;

namespace OpenNeXAS.Player.Android;

public partial class App : Avalonia.Application
{
    /// <summary>Game folders are looked up under shared storage: /sdcard/OpenNeXAS/&lt;game&gt;/*.pac.</summary>
    public static string GamesRoot =>
        Path.Combine(global::Android.OS.Environment.ExternalStorageDirectory!.AbsolutePath, "OpenNeXAS");

    public override void Initialize()
    {
        AvaloniaXamlLoader.Load(this);
    }

    public override void OnFrameworkInitializationCompleted()
    {
        if (ApplicationLifetime is ISingleViewApplicationLifetime singleView)
        {
            var view = new MainView();
            singleView.MainView = view;
            view.AttachedToVisualTree += (_, _) => Dispatcher.UIThread.Post(() => OpenFirstGame(view));
        }
        base.OnFrameworkInitializationCompleted();
    }

    private static void OpenFirstGame(MainView view)
    {
        try
        {
            var game = Directory.Exists(GamesRoot)
                ? Directory.GetDirectories(GamesRoot).FirstOrDefault(d => File.Exists(Path.Combine(d, "Script.pac")))
                : null;
            if (game != null) view.OpenGame(game);
        }
        catch (UnauthorizedAccessException)
        {
            // Storage access not granted yet; the user can open the folder from the Game menu.
        }
    }
}
