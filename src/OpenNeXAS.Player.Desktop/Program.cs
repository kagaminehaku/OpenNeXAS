using System.Runtime.Versioning;
using Avalonia;
using OpenNeXAS.Player.Audio;
using OpenNeXAS.Player.Views;

namespace OpenNeXAS.Player.Desktop;

class Program
{
    [STAThread]
    public static void Main(string[] args)
    {
        if (OperatingSystem.IsWindows())
            MainView.AudioOutputFactory = CreateWaveOut;
        else if (OperatingSystem.IsLinux())
            MainView.AudioOutputFactory = mixer => new PulseAudioOutput(mixer);

        BuildAvaloniaApp().StartWithClassicDesktopLifetime(args);
    }

    [SupportedOSPlatform("windows")]
    private static IDisposable CreateWaveOut(AudioMixer mixer) => new WaveOutAudio(mixer);

    public static AppBuilder BuildAvaloniaApp()
        => AppBuilder.Configure<App>()
            .UsePlatformDetect()
            .WithInterFont()
            .LogToTrace();
}
