using System.Runtime.InteropServices;
using OpenNeXAS.Interop;

namespace OpenNeXAS.Player.UI;

/// <summary>
/// Logs for bug reports (as OpenShiina keeps them), written into the game's save folder:
/// <list type="bullet">
/// <item><c>crash.log</c>, always: an error the C++ core threw while the game ran, or one the
/// player itself did not catch (that one goes to the app's data folder).</item>
/// <item>With Settings &gt; Debug on (or <c>OPENNEXAS_DEBUG=1</c>): <c>debug.log</c> (version, system,
/// game, the support check), <c>script.log</c> (every builtin the scripts call, from the core) and
/// <c>perf.log</c> (frames and the core's time each second).</item>
/// </list>
/// </summary>
public static class DebugLog
{
    public static bool Enabled =>
        Environment.GetEnvironmentVariable("OPENNEXAS_DEBUG") == "1" || PlayerUiSettings.Load().DebugLogs;

    private static string Platform =>
        $"{RuntimeInformation.OSDescription} {RuntimeInformation.OSArchitecture}, .NET {Environment.Version}";

    private static void Append(string folder, string file, string text)
    {
        try
        {
            Directory.CreateDirectory(folder);
            File.AppendAllText(Path.Combine(folder, file), text);
        }
        catch { }
    }

    /// <summary>Errors nothing else caught: written to crash.log in the app's data folder.</summary>
    public static void InstallGlobalHandlers()
    {
        AppDomain.CurrentDomain.UnhandledException += (_, e) =>
            Crash(PlayerUiSettings.AppDataDir, "unhandled", e.ExceptionObject?.ToString() ?? "?");
        TaskScheduler.UnobservedTaskException += (_, e) =>
        {
            Crash(PlayerUiSettings.AppDataDir, "task", e.Exception.ToString());
            e.SetObserved();
        };
    }

    public static void Crash(string folder, string where, string message) =>
        Append(folder, "crash.log",
            $"{DateTime.Now:yyyy-MM-dd HH:mm:ss} OpenNeXAS {AppVersion.Text}, {Platform} [{where}]{Environment.NewLine}" +
            $"{message}{Environment.NewLine}{Environment.NewLine}");

    /// <summary>A game was opened: with debug on, its debug.log header and the core's script.log.</summary>
    public static void StartSession(NativeGame game, string gamePath, string saveDir)
    {
        if (!Enabled)
            return;
        string support = "";
        try { support = game.Call("{\"Op\":\"SupportReport\"}"); } catch { }
        Append(saveDir, "debug.log",
            $"{DateTime.Now:yyyy-MM-dd HH:mm:ss} OpenNeXAS {AppVersion.Text}, {Platform}{Environment.NewLine}" +
            $"game: {gamePath}{Environment.NewLine}support: {support}{Environment.NewLine}{Environment.NewLine}");
        string path = Path.Combine(saveDir, "script.log");
        try { game.Call(System.Text.Json.JsonSerializer.Serialize(new { Op = "DebugLog", Path = path })); } catch { }
    }

    /// <summary>Frame times for perf.log, written once a second while debug is on.</summary>
    public sealed class Perf
    {
        private readonly string _folder;
        private int _frames;
        private double _stepMs, _stepMax, _elapsed;

        public Perf(string folder) => _folder = folder;

        public void Frame(int dtMs, double stepMs)
        {
            _frames++;
            _stepMs += stepMs;
            _stepMax = Math.Max(_stepMax, stepMs);
            _elapsed += dtMs;
            if (_elapsed < 1000)
                return;
            Append(_folder, "perf.log",
                $"{DateTime.Now:HH:mm:ss} {_frames * 1000.0 / _elapsed:0.0} fps, core step {_stepMs / _frames:0.00} ms avg, {_stepMax:0.00} ms max{Environment.NewLine}");
            _frames = 0;
            _stepMs = _stepMax = _elapsed = 0;
        }
    }
}
