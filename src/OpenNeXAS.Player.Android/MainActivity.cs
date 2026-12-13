using System.Runtime.InteropServices;
using Android.App;
using Android.Content;
using Android.Content.PM;
using Android.OS;
using Android.Provider;
using Android.Views;
using Avalonia;
using Avalonia.Android;
using OpenNeXAS.Player.Views;

namespace OpenNeXAS.Player.Android;

[Activity(
    Label = "OpenNeXAS Player",
    Theme = "@style/MyTheme.NoActionBar",
    MainLauncher = true,
    LaunchMode = LaunchMode.SingleTask,
    ScreenOrientation = ScreenOrientation.SensorLandscape,
    ConfigurationChanges = ConfigChanges.Orientation | ConfigChanges.ScreenSize | ConfigChanges.SmallestScreenSize |
        ConfigChanges.ScreenLayout | ConfigChanges.UiMode | ConfigChanges.Keyboard | ConfigChanges.KeyboardHidden |
        ConfigChanges.Navigation | ConfigChanges.Density)]
public class MainActivity : AvaloniaMainActivity<App>
{
    /// <summary>The running activity (AndroidUpdates hands the installer from it).</summary>
    public static MainActivity? Current { get; private set; }

    [DllImport("android")]
    private static extern IntPtr AChoreographer_getInstance();

    protected override void OnCreate(Bundle? savedInstanceState)
    {
        Current = this;
        // Preload libandroid.so on the main thread to avoid CoreCLR .NET 10 6s startup stall.
        try { _ = AChoreographer_getInstance(); } catch { }
        MainView.AudioOutputFactory = audio => new AndroidAudioOutput(audio);
        OpenNeXAS.Player.UI.AppUpdater.InstallPackage = AndroidUpdates.InstallPackage;
        base.OnCreate(savedInstanceState);

        // Draw into the display cutout area (punch-hole / notch) on Android 9+ (OpenShiina pattern).
        if (OperatingSystem.IsAndroidVersionAtLeast(28) && Window?.Attributes is { } attrs)
            attrs.LayoutInDisplayCutoutMode = OperatingSystem.IsAndroidVersionAtLeast(30)
                ? LayoutInDisplayCutoutMode.Always
                : LayoutInDisplayCutoutMode.ShortEdges;

        // Hardware volume keys control media volume even between sounds.
        VolumeControlStream = global::Android.Media.Stream.Music;
        HideSystemBars();
        RequestStorageAccess();
    }

    protected override void OnResume()
    {
        Current = this;
        base.OnResume();
        HideSystemBars();
    }

    public override void OnWindowFocusChanged(bool hasFocus)
    {
        base.OnWindowFocusChanged(hasFocus);
        if (hasFocus) HideSystemBars();
    }

    private void HideSystemBars()
    {
        var window = Window;
        if (window == null) return;
        if (OperatingSystem.IsAndroidVersionAtLeast(30))
        {
            window.SetDecorFitsSystemWindows(false);
            if (window.InsetsController is { } controller)
            {
                controller.SystemBarsBehavior = (int)WindowInsetsControllerBehavior.ShowTransientBarsBySwipe;
                controller.Hide(WindowInsets.Type.SystemBars());
            }
        }
        else if (window.DecorView is { } decor)
        {
#pragma warning disable CA1422
            decor.SystemUiVisibility = (StatusBarVisibility)(
                SystemUiFlags.ImmersiveSticky |
                SystemUiFlags.LayoutStable |
                SystemUiFlags.LayoutHideNavigation |
                SystemUiFlags.LayoutFullscreen |
                SystemUiFlags.HideNavigation |
                SystemUiFlags.Fullscreen);
#pragma warning restore CA1422
        }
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
