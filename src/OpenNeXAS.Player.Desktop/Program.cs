using System.Runtime.Versioning;
using Avalonia;
using OpenNeXAS.Player.Audio;
using OpenNeXAS.Player.UI;
using OpenNeXAS.Player.Views;

namespace OpenNeXAS.Player.Desktop;

class Program
{
    [STAThread]
    public static void Main(string[] args)
    {
        DebugLog.InstallGlobalHandlers();
        if (OperatingSystem.IsWindows())
            MainView.AudioOutputFactory = CreateWaveOut;
        else if (OperatingSystem.IsLinux())
            MainView.AudioOutputFactory = audio => new PulseAudioOutput(audio);
#if OPENNEXAS_SDL_AUDIO
        else if (OperatingSystem.IsMacOS())
            MainView.AudioOutputFactory = SdlAudioOutput.Start;
#endif

        BuildAvaloniaApp().StartWithClassicDesktopLifetime(args);
    }

    [SupportedOSPlatform("windows")]
    private static IDisposable CreateWaveOut(GameAudio audio) => new WaveOutAudio(audio);

    public static AppBuilder BuildAvaloniaApp()
        => AppBuilder.Configure<App>()
            .UsePlatformDetect()
            .WithInterFont()
            .LogToTrace();
}
