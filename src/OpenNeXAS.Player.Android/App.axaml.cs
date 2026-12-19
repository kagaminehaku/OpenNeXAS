using Avalonia.Controls.ApplicationLifetimes;
using Avalonia.Markup.Xaml;
using Avalonia.Threading;
using OpenNeXAS.Player.UI;
using OpenNeXAS.Player.Views;

namespace OpenNeXAS.Player.Android;

public partial class App : Avalonia.Application
{
    private static MainView? s_view;

    public override void Initialize()
    {
        // First: the settings, the library and crash.log are in the data folder.
        PlayerData.OpenFolder = AndroidStorage.OpenFolder;
        AndroidStorage.UseSharedData(global::Android.App.Application.Context);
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
            var view = s_view = new MainView();
            singleView.MainView = view;
            view.AttachedToVisualTree += (_, _) => Dispatcher.UIThread.Post(() => ScanSharedGames(view));
        }
        base.OnFrameworkInitializationCompleted();
    }

    /// <summary>Back in front: access to the storage may just have been given. Not while a game has its saves open.</summary>
    public static void OnResumed()
    {
        if (s_view is { HasGame: false } view && AndroidStorage.UseSharedData(global::Android.App.Application.Context))
            ScanSharedGames(view);
    }

    private static void ScanSharedGames(MainView view)
    {
        try
        {
            if (Directory.Exists(AndroidStorage.GamesRoot))
            {
                GameLibrary.AddPath(AndroidStorage.GamesRoot);
                view.RefreshLibrary();
            }
        }
        catch (UnauthorizedAccessException)
        {
            // Storage access not granted yet; the user can add a folder from the Library rail.
        }
    }
}
