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
    Label = "OpenNeXAS",
    Theme = "@style/MyTheme.NoActionBar",
    Icon = "@mipmap/icon",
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

    private static bool s_resolverInstalled;

    /// <summary>
    /// Workaround for CoreCLR .NET 10 Android (dotnet/android#12826): Avalonia.Android P/Invokes
    /// into "android"/"libandroid.so" from its render thread while the main thread waits on the
    /// first frame, causing a 3s + 3s = 6s monodroid timeout. Pre-opening libandroid.so on the
    /// main thread and returning its handle from a DllImportResolver on Avalonia.Android avoids
    /// the cross-thread loader entirely.
    /// </summary>
    private static void InstallLibAndroidResolver()
    {
        if (s_resolverInstalled) return;
        s_resolverInstalled = true;
        if (!NativeLibrary.TryLoad("libandroid.so", out var libAndroid) &&
            !NativeLibrary.TryLoad("/system/lib64/libandroid.so", out libAndroid))
            return;
        try
        {
            NativeLibrary.SetDllImportResolver(typeof(AvaloniaMainActivity).Assembly, (name, _, _) =>
                name is "android" or "libandroid.so" ? libAndroid : IntPtr.Zero);
        }
        catch { }
    }

    protected override void OnCreate(Bundle? savedInstanceState)
    {
        Current = this;
        InstallLibAndroidResolver();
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
        App.OnResumed();
        MainView.SetAppActive(true);
    }

    // Home screen or another app in front: the game's sound stops until it comes back (issue #1).
    protected override void OnPause()
    {
        MainView.SetAppActive(false);
        base.OnPause();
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
#pragma warning disable CA1422
            window.SetDecorFitsSystemWindows(false);
#pragma warning restore CA1422
            if (window.InsetsController is { } controller)
            {
                controller.SystemBarsBehavior = (int)WindowInsetsControllerBehavior.ShowTransientBarsBySwipe;
                controller.Hide(WindowInsets.Type.SystemBars());
            }
        }
        else if (window.DecorView is { } decor)
        {
#pragma warning disable CA1422, CS0618
            decor.SystemUiVisibility = (StatusBarVisibility)(
                SystemUiFlags.ImmersiveSticky |
                SystemUiFlags.LayoutStable |
                SystemUiFlags.LayoutHideNavigation |
                SystemUiFlags.LayoutFullscreen |
                SystemUiFlags.HideNavigation |
                SystemUiFlags.Fullscreen);
#pragma warning restore CA1422, CS0618
        }
    }

    /// <summary>
    /// The .pac archives are opened by native code with plain file paths, which needs
    /// "all files access" on Android 11+ (or the legacy storage permissions before that). The saves
    /// are kept in the shared storage too (AndroidStorage).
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
        else if (!AndroidStorage.HasSharedAccess(this))
        {
            RequestPermissions([global::Android.Manifest.Permission.ReadExternalStorage,
                                global::Android.Manifest.Permission.WriteExternalStorage], 1);
        }
    }

    protected override AppBuilder CustomizeAppBuilder(AppBuilder builder)
    {
        return base.CustomizeAppBuilder(builder)
            .WithInterFont();
    }
}
