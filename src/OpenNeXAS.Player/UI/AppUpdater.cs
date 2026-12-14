// New releases from GitHub (ported from OpenShiina's AppUpdater): the latest release of the
// OpenNeXAS repository (its API's releases/latest), newer than this build when its tag is, and its
// package for this platform: the Windows zip, the Linux tar.gz or the Android APK. Only builds of a
// release look (AppVersion.IsRelease: not "-dev" ones), when the setting CheckGitHub is on, and a
// release the user skipped is not shown again.
//
// Installing it: on Android the system's installer takes the APK (InstallPackage, set by the Android
// host). On Windows and Linux the package is unpacked into the player folder's update\, the running
// program renamed to <name>.old (both systems allow renaming a program that runs), the new files put
// in its folder and the new program started; the .old is deleted at the next start. A folder the
// player may not write in (Program Files) leaves everything as it was: the release's page opens
// instead.

using System.Diagnostics;
using System.Formats.Tar;
using System.IO.Compression;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text.Json;

namespace OpenNeXAS.Player.UI;

/// <summary>A newer release: its version, what changed, its page, and its package for this platform.</summary>
public sealed record ReleaseInfo(string Version, string Notes, string Page, string PackageUrl, string PackageName, long PackageSize);

/// <summary>The player's version, as its build gives it ("0.2.0", "0.0.0-dev").</summary>
public static class AppVersion
{
    public static string Text { get; } = Read();

    private static string Read()
    {
        string? version = Assembly.GetEntryAssembly()?.GetCustomAttribute<AssemblyInformationalVersionAttribute>()?.InformationalVersion
            ?? typeof(AppVersion).Assembly.GetCustomAttribute<AssemblyInformationalVersionAttribute>()?.InformationalVersion;
        if (string.IsNullOrEmpty(version))
            return "0.0.0";
        int plus = version.IndexOf('+');
        return plus >= 0 ? version[..plus] : version;
    }

    /// <summary>A build of a release (no "-dev" or other suffix): the one that looks for newer releases.</summary>
    public static bool IsRelease => !Text.Contains('-');

    /// <summary>The numbers of a version ("v0.8.6.1" -> 0, 8, 6, 1), for comparing.</summary>
    public static int[] Numbers(string version)
    {
        version = version.TrimStart('v', 'V');
        int dash = version.IndexOf('-');
        if (dash >= 0)
            version = version[..dash];
        return version.Split('.').Select(p => int.TryParse(p, out int n) ? n : 0).ToArray();
    }

    /// <summary>Whether <paramref name="other"/> is a newer version than this build's.</summary>
    public static bool IsNewer(string other)
    {
        int[] a = Numbers(other), b = Numbers(Text);
        for (int i = 0; i < Math.Max(a.Length, b.Length); i++)
        {
            int x = i < a.Length ? a[i] : 0, y = i < b.Length ? b[i] : 0;
            if (x != y)
                return x > y;
        }
        return false;
    }
}

public static class AppUpdater
{
    public const string Repository = "kagaminehaku/OpenNeXAS";

    /// <summary>Android: hands a downloaded APK to the system's installer (false: not allowed yet). Null elsewhere.</summary>
    public static Func<string, bool>? InstallPackage { get; set; }

    private static readonly HttpClient s_http = MakeClient();

    private static HttpClient MakeClient()
    {
        var http = new HttpClient { Timeout = TimeSpan.FromMinutes(30) };
        // (GitHub's API refuses requests without a User-Agent)
        http.DefaultRequestHeaders.UserAgent.ParseAdd($"OpenNeXAS/{AppVersion.Text}");
        return http;
    }

    private static string UpdateFolder => Path.Combine(PlayerUiSettings.AppDataDir, "update");

    /// <summary>The newer release, or null (none, none for this platform, offline, or not a release's build).</summary>
    public static async Task<ReleaseInfo?> CheckAsync(CancellationToken cancel = default)
    {
        if (!AppVersion.IsRelease)
            return null;
        try
        {
            using var request = new HttpRequestMessage(HttpMethod.Get, $"https://api.github.com/repos/{Repository}/releases/latest");
            request.Headers.Accept.ParseAdd("application/vnd.github+json");
            using var response = await s_http.SendAsync(request, cancel);
            if (!response.IsSuccessStatusCode)
                return null;
            using var json = JsonDocument.Parse(await response.Content.ReadAsStringAsync(cancel));
            var root = json.RootElement;
            string tag = root.GetProperty("tag_name").GetString() ?? "";
            if (!AppVersion.IsNewer(tag))
                return null;
            string suffix = PackageSuffix();
            foreach (var asset in root.GetProperty("assets").EnumerateArray())
            {
                string name = asset.GetProperty("name").GetString() ?? "";
                if (name.StartsWith("OpenNeXAS-", StringComparison.Ordinal) && name.EndsWith(suffix, StringComparison.Ordinal))
                    return new ReleaseInfo(tag.TrimStart('v'), root.GetProperty("body").GetString() ?? "", root.GetProperty("html_url").GetString() ?? "",
                        asset.GetProperty("browser_download_url").GetString() ?? "", name, asset.GetProperty("size").GetInt64());
            }
        }
        catch (Exception e) when (e is HttpRequestException or TaskCanceledException or JsonException or KeyNotFoundException or InvalidOperationException)
        {
        }
        return null;
    }

    /// <summary>The end of this platform's package's name (Windows on ARM gets its ARM64 build, also under emulation).</summary>
    private static string PackageSuffix() =>
        OperatingSystem.IsAndroid() ? "-android.apk"
        : OperatingSystem.IsWindows()
            ? (RuntimeInformation.OSArchitecture == Architecture.Arm64 ? "-windows-arm64.zip" : "-windows-x64.zip")
        : OperatingSystem.IsMacOS()
            ? (RuntimeInformation.OSArchitecture == Architecture.Arm64 ? "-macos-arm64.tar.gz" : "-macos-x64.tar.gz")
        : "-linux-x64.tar.gz";

    /// <summary>
    /// Downloads the release's package and installs it: true when the new program was started (the
    /// caller then quits) or the system's installer took it; false when it cannot be done here (the
    /// caller opens the release's page). <paramref name="progress"/> gets the bytes so far.
    /// </summary>
    public static async Task<bool> InstallAsync(ReleaseInfo release, IProgress<long>? progress = null, CancellationToken cancel = default)
    {
        // macOS: files swapped inside a signed .app would break its seal; the release's page instead.
        if (OperatingSystem.IsMacOS())
            return false;
        string folder = UpdateFolder;
        if (Directory.Exists(folder))
            Directory.Delete(folder, recursive: true);
        Directory.CreateDirectory(folder);
        string package = Path.Combine(folder, release.PackageName);
        using (var response = await s_http.GetAsync(release.PackageUrl, HttpCompletionOption.ResponseHeadersRead, cancel))
        {
            response.EnsureSuccessStatusCode();
            await using var from = await response.Content.ReadAsStreamAsync(cancel);
            await using var to = File.Create(package);
            var buffer = new byte[1 << 16];
            long done = 0;
            for (int n; (n = await from.ReadAsync(buffer, cancel)) > 0; )
            {
                await to.WriteAsync(buffer.AsMemory(0, n), cancel);
                done += n;
                progress?.Report(done);
            }
        }
        if (new FileInfo(package).Length != release.PackageSize)
            throw new InvalidDataException($"{release.PackageName} did not come whole");
        if (InstallPackage is { } install)
            return install(package);
        return await Task.Run(() => ReplaceProgram(package, Path.Combine(folder, "files")), cancel);
    }

    /// <summary>The desktop: the package's files in place of the running program's, the new program started.</summary>
    private static bool ReplaceProgram(string package, string unpacked)
    {
        string? program = Environment.ProcessPath;
        if (program == null)
            return false;
        string here = Path.GetDirectoryName(program)!, name = Path.GetFileName(program);
        if (package.EndsWith(".zip", StringComparison.OrdinalIgnoreCase))
            ZipFile.ExtractToDirectory(package, unpacked, overwriteFiles: true);
        else
        {
            using var gz = new GZipStream(File.OpenRead(package), CompressionMode.Decompress);
            Directory.CreateDirectory(unpacked);
            TarFile.ExtractToDirectory(gz, unpacked, overwriteFiles: true);
        }
        // (the tar.gz holds a folder, OpenNeXAS/, the zip the files themselves)
        string? from = Directory.EnumerateFiles(unpacked, name, SearchOption.AllDirectories).FirstOrDefault();
        if (from == null)
            return false;
        string source = Path.GetDirectoryName(from)!;
        string old = program + ".old";
        try
        {
            if (File.Exists(old))
                File.Delete(old);
            File.Move(program, old);
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            return false;
        }
        try
        {
            foreach (var file in Directory.EnumerateFiles(source))
                File.Copy(file, Path.Combine(here, Path.GetFileName(file)), overwrite: true);
            if (!OperatingSystem.IsWindows())
                File.SetUnixFileMode(program, File.GetUnixFileMode(old));
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            // Put the running one back
            if (!File.Exists(program))
                File.Move(old, program);
            return false;
        }
        Process.Start(new ProcessStartInfo(program) { UseShellExecute = false, WorkingDirectory = here });
        return true;
    }

    /// <summary>At the start: the program an update replaced is deleted, and the downloaded package.</summary>
    public static void CleanUp()
    {
        try
        {
            if (Environment.ProcessPath is { } program && File.Exists(program + ".old"))
                File.Delete(program + ".old");
            if (Directory.Exists(UpdateFolder))
                Directory.Delete(UpdateFolder, recursive: true);
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            // (the old program can still be running for a moment: next time)
        }
    }
}
