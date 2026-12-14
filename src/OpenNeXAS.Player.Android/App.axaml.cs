using Avalonia.Controls.ApplicationLifetimes;
using Avalonia.Markup.Xaml;
using Avalonia.Threading;
using OpenNeXAS.Player.UI;
using OpenNeXAS.Player.Views;

namespace OpenNeXAS.Player.Android;

public partial class App : Avalonia.Application
{
    /// <summary>Game folders are looked up under shared storage: /sdcard/OpenNeXAS/&lt;game&gt;/*.pac.</summary>
    public static string GamesRoot =>
        Path.Combine(global::Android.OS.Environment.ExternalStorageDirectory!.AbsolutePath, "OpenNeXAS");

    public override void Initialize()
    {
        DebugLog.InstallGlobalHandlers();
        AvaloniaXamlLoader.Load(this);
        var settings = PlayerUiSettings.Load();
        UiStrings.Apply(settings.Language);
        Styles.Add(PlayerTheme.Fluent());
        PlayerTheme.Apply(this, settings.Theme);
    }

    public override void OnFrameworkInitializationCompleted()
    {
        if (ApplicationLifetime is ISingleViewApplicationLifetime singleView)
        {
            var view = new MainView();
            singleView.MainView = view;
            view.AttachedToVisualTree += (_, _) => Dispatcher.UIThread.Post(() => ScanSharedGames(view));
        }
        base.OnFrameworkInitializationCompleted();
    }

    private static void ScanSharedGames(MainView view)
    {
        try
        {
            if (Directory.Exists(GamesRoot))
            {
                GameLibrary.AddPath(GamesRoot);
                view.RefreshLibrary();
            }
        }
        catch (UnauthorizedAccessException)
        {
            // Storage access not granted yet; the user can add a folder from the Library rail.
        }
    }
}
