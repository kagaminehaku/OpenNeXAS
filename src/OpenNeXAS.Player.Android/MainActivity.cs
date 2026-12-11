using Android.App;
using Android.Content;
using Android.Content.PM;
using Android.OS;
using Android.Provider;
using Avalonia;
using Avalonia.Android;
using OpenNeXAS.Player.Views;

namespace OpenNeXAS.Player.Android;

[Activity(
    Label = "OpenNeXAS Player",
    Theme = "@style/MyTheme.NoActionBar",
    MainLauncher = true,
    ScreenOrientation = ScreenOrientation.SensorLandscape,
    ConfigurationChanges = ConfigChanges.Orientation | ConfigChanges.ScreenSize | ConfigChanges.UiMode)]
public class MainActivity : AvaloniaMainActivity<App>
{
    /// <summary>The running activity (AndroidUpdates hands the installer from it).</summary>
    public static MainActivity? Current { get; private set; }

    protected override void OnCreate(Bundle? savedInstanceState)
    {
        Current = this;
        MainView.AudioOutputFactory = audio => new AndroidAudioOutput(audio);
        OpenNeXAS.Player.UI.AppUpdater.InstallPackage = AndroidUpdates.InstallPackage;
        base.OnCreate(savedInstanceState);
        RequestStorageAccess();
    }

    /// <summary>
    /// The .pac archives are opened by native code with plain file paths, which needs
    /// "all files access" on Android 11+ (or the legacy read permission before that).
    /// </summary>
    private void RequestStorageAccess()
    {
        if (OperatingSystem.IsAndroidVersionAtLeast(30))
        {
            if (!global::Android.OS.Environment.IsExternalStorageManager)
            {
                var intent = new Intent(Settings.ActionManageAppAllFilesAccessPermission,
                    global::Android.Net.Uri.Parse("package:" + PackageName));
                StartActivity(intent);
            }
        }
        else if (CheckSelfPermission(global::Android.Manifest.Permission.ReadExternalStorage) != Permission.Granted)
        {
            RequestPermissions([global::Android.Manifest.Permission.ReadExternalStorage], 1);
        }
    }

    protected override AppBuilder CustomizeAppBuilder(AppBuilder builder)
    {
        return base.CustomizeAppBuilder(builder)
            .WithInterFont();
    }
}
