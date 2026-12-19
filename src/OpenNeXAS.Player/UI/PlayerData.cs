using Avalonia.Controls;
using Avalonia.Platform.Storage;

namespace OpenNeXAS.Player.UI;

/// <summary>
/// The folder of the player's own data (library, settings, a folder of saves per game), where a
/// platform puts it elsewhere than the system's application data (Android), and how it is shown.
/// </summary>
public static class PlayerData
{
    /// <summary>The data folder the platform chose; null: the system's application data.</summary>
    public static string? Root { get; set; }

    /// <summary>Android: shows a folder in its file manager (false: it cannot). Null elsewhere.</summary>
    public static Func<string, bool>? OpenFolder { get; set; }

    // In the old folder: its files have been copied to the shared one.
    private const string MovedMark = "moved-to-shared.txt";

    /// <summary>
    /// Takes <paramref name="shared"/> as the data folder in place of <paramref name="own"/> and
    /// returns the one to use. The first time, the files of the old folder that the shared one does
    /// not have are copied there (and stay in the old one); only once, so that a save deleted from
    /// the shared folder does not come back. The old folder is kept when the shared one fails.
    /// </summary>
    public static string UseShared(string own, string shared)
    {
        try
        {
            Directory.CreateDirectory(shared);
            string mark = Path.Combine(own, MovedMark);
            if (!File.Exists(mark))
            {
                CopyMissing(own, shared);
                Directory.CreateDirectory(own);
                File.WriteAllText(mark, $"The data folder is {shared} since {DateTime.Now:yyyy-MM-dd HH:mm}.\n");
            }
            return shared;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            return own;
        }
    }

    private static void CopyMissing(string from, string to)
    {
        if (!Directory.Exists(from)) return;
        foreach (string file in Directory.EnumerateFiles(from, "*", SearchOption.AllDirectories))
        {
            string relative = Path.GetRelativePath(from, file);
            // (update: a downloaded release)
            if (relative.StartsWith("update" + Path.DirectorySeparatorChar, StringComparison.Ordinal)) continue;
            string target = Path.Combine(to, relative);
            if (File.Exists(target)) continue;
            Directory.CreateDirectory(Path.GetDirectoryName(target)!);
            // Under another name until it is whole: a copy cut short is made again at the next start.
            string part = target + ".part";
            File.Copy(file, part, overwrite: true);
            File.SetLastWriteTimeUtc(part, File.GetLastWriteTimeUtc(file));
            File.Move(part, target);
        }
    }

    /// <summary>
    /// A game's settings file, in its save folder. Earlier versions kept one settings.json in
    /// <paramref name="root"/> for every game: a game played then starts with a copy of it, a game
    /// new to the player with its own defaults.
    /// </summary>
    public static string GameSettings(string root, string saveFolder)
    {
        string file = Path.Combine(saveFolder, "settings.json"), shared = Path.Combine(root, "settings.json");
        try
        {
            if (!File.Exists(file) && File.Exists(shared) && Directory.Exists(saveFolder) &&
                Directory.EnumerateFileSystemEntries(saveFolder).Any())
                File.Copy(shared, file);
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
        }
        return file;
    }

    /// <summary>Shows a folder (made when it is missing) in the system's file manager.</summary>
    public static async Task OpenFolderAsync(Control from, string path)
    {
        Directory.CreateDirectory(path);
        if (OpenFolder != null)
            OpenFolder(path);
        else if (TopLevel.GetTopLevel(from)?.Launcher is { } launcher)
            await launcher.LaunchDirectoryInfoAsync(new DirectoryInfo(path));
    }
}
