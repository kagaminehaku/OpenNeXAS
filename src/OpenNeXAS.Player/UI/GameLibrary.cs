using System.Text.Json;
using System.Text.Json.Serialization;

namespace OpenNeXAS.Player.UI;

public sealed class LibraryGame
{
    public string Folder { get; set; } = "";
    public string Name { get; set; } = "";
    public string Exe { get; set; } = "";
    public string Generation { get; set; } = "";
    public DateTime? LastPlayed { get; set; }
    public long PlaySeconds { get; set; }
    public long? Bytes { get; set; }
    public bool UnlockAll { get; set; }

    [JsonIgnore]
    public bool Available => Directory.Exists(Folder);

    [JsonIgnore]
    public string SaveFolder => GameLibrary.SaveFolderFor(Folder);
}

/// <summary>
/// Persistent NeXAS game library (%APPDATA%/OpenNeXAS/library.json) with automatic
/// single-game or parent-folder scanning, generation detection, play-time tracking, and undoable removal.
/// </summary>
public static class GameLibrary
{
    private static readonly object s_lock = new();
    private static readonly JsonSerializerOptions s_json = new() { WriteIndented = true };
    private static readonly StringComparer s_cmp = OperatingSystem.IsWindows() || OperatingSystem.IsMacOS()
        ? StringComparer.OrdinalIgnoreCase : StringComparer.Ordinal;

    private static string FilePath => Path.Combine(PlayerUiSettings.AppDataDir, "library.json");

    public static string SaveFolderFor(string gameFolder)
    {
        string title = Path.GetFileName(gameFolder.TrimEnd('/', '\\'));
        string safe = string.Concat(title.Select(c => Path.GetInvalidFileNameChars().Contains(c) ? '_' : c));
        return Path.Combine(PlayerUiSettings.AppDataDir, string.IsNullOrEmpty(safe) ? "default" : safe);
    }

    public static List<LibraryGame> Load()
    {
        lock (s_lock)
        {
            var list = ReadRaw();
            list.Sort((a, b) =>
            {
                if (a.LastPlayed != b.LastPlayed)
                    return Nullable.Compare(b.LastPlayed, a.LastPlayed);
                return StringComparer.CurrentCultureIgnoreCase.Compare(a.Name, b.Name);
            });
            return list;
        }
    }

    private static List<LibraryGame> ReadRaw()
    {
        try
        {
            if (File.Exists(FilePath))
            {
                var list = JsonSerializer.Deserialize<List<LibraryGame>>(File.ReadAllText(FilePath), s_json);
                if (list != null) return list;
            }
        }
        catch { }
        return [];
    }

    private static void WriteRaw(List<LibraryGame> list)
    {
        try
        {
            Directory.CreateDirectory(PlayerUiSettings.AppDataDir);
            File.WriteAllText(FilePath, JsonSerializer.Serialize(list, s_json));
        }
        catch { }
    }

    public static bool IsNexasFolder(string folder)
    {
        try
        {
            if (!Directory.Exists(folder)) return false;
            var pacs = Directory.EnumerateFiles(folder, "*.pac", SearchOption.TopDirectoryOnly)
                .Select(p => Path.GetFileName(p).ToLowerInvariant()).ToHashSet();
            return pacs.Contains("script.pac") || pacs.Contains("table.pac") || pacs.Contains("config.pac") || pacs.Contains("system.pac");
        }
        catch
        {
            return false;
        }
    }

    public static string DetectGeneration(string folder)
    {
        try
        {
            var pacs = Directory.EnumerateFiles(folder, "*.pac", SearchOption.TopDirectoryOnly)
                .Select(p => Path.GetFileName(p).ToLowerInvariant()).ToHashSet();
            if (pacs.Contains("table.pac")) return "NeXAS · Parfait (2005)";
            if (pacs.Contains("config.pac") && pacs.Contains("effect.pac")) return "NeXAS · Majikoi S (2012)";
            if (pacs.Contains("config.pac")) return "NeXAS · Majikoi (2009)";
            if (pacs.Contains("system.pac")) return "CLasys · Aozora (2006)";
        }
        catch { }
        return "NeXAS";
    }

    public static string FindGameExe(string folder)
    {
        try
        {
            var exes = Directory.EnumerateFiles(folder, "*.exe", SearchOption.TopDirectoryOnly)
                .Where(p =>
                {
                    string n = Path.GetFileNameWithoutExtension(p).ToLowerInvariant();
                    return !n.StartsWith("unins") && !n.Contains("setup") && !n.Contains("config")
                        && !n.Contains("alphacheck") && !n.Contains("install") && !n.Contains("update");
                })
                .OrderByDescending(p => new FileInfo(p).Length)
                .ToList();
            return exes.FirstOrDefault() ?? "";
        }
        catch
        {
            return "";
        }
    }

    /// <summary>
    /// Adds a single game folder, or scans immediate child folders if the picked directory holds multiple games.
    /// Returns the list of newly added or updated games.
    /// </summary>
    public static List<LibraryGame> AddPath(string folder)
    {
        folder = Path.GetFullPath(folder.TrimEnd('/', '\\'));
        var candidates = new List<string>();
        if (IsNexasFolder(folder))
        {
            candidates.Add(folder);
        }
        else if (Directory.Exists(folder))
        {
            try
            {
                foreach (var sub in Directory.EnumerateDirectories(folder))
                    if (IsNexasFolder(sub)) candidates.Add(Path.GetFullPath(sub.TrimEnd('/', '\\')));
            }
            catch { }
        }
        if (candidates.Count == 0) return [];

        var added = new List<LibraryGame>();
        lock (s_lock)
        {
            var list = ReadRaw();
            foreach (var dir in candidates)
            {
                var existing = list.FirstOrDefault(g => s_cmp.Equals(g.Folder, dir));
                if (existing != null)
                {
                    if (string.IsNullOrEmpty(existing.Exe) || !File.Exists(existing.Exe))
                        existing.Exe = FindGameExe(dir);
                    if (string.IsNullOrEmpty(existing.Generation))
                        existing.Generation = DetectGeneration(dir);
                    added.Add(existing);
                }
                else
                {
                    var game = new LibraryGame
                    {
                        Folder = dir,
                        Name = Path.GetFileName(dir),
                        Exe = FindGameExe(dir),
                        Generation = DetectGeneration(dir),
                    };
                    list.Add(game);
                    added.Add(game);
                }
            }
            WriteRaw(list);
        }
        return added;
    }

    public static void RecordLaunch(string folder)
    {
        folder = Path.GetFullPath(folder.TrimEnd('/', '\\'));
        lock (s_lock)
        {
            var list = ReadRaw();
            var game = list.FirstOrDefault(g => s_cmp.Equals(g.Folder, folder));
            if (game == null)
            {
                game = new LibraryGame
                {
                    Folder = folder,
                    Name = Path.GetFileName(folder),
                    Exe = FindGameExe(folder),
                    Generation = DetectGeneration(folder),
                };
                list.Add(game);
            }
            game.LastPlayed = DateTime.Now;
            if (string.IsNullOrEmpty(game.Exe) || !File.Exists(game.Exe))
                game.Exe = FindGameExe(folder);
            if (string.IsNullOrEmpty(game.Generation))
                game.Generation = DetectGeneration(folder);
            WriteRaw(list);
        }
    }

    public static void AddPlayTime(string folder, long seconds)
    {
        if (seconds <= 0) return;
        folder = Path.GetFullPath(folder.TrimEnd('/', '\\'));
        lock (s_lock)
        {
            var list = ReadRaw();
            var game = list.FirstOrDefault(g => s_cmp.Equals(g.Folder, folder));
            if (game != null)
            {
                game.PlaySeconds += seconds;
                game.LastPlayed = DateTime.Now;
                WriteRaw(list);
            }
        }
    }

    public static void SetBytes(string folder, long bytes)
    {
        lock (s_lock)
        {
            var list = ReadRaw();
            var game = list.FirstOrDefault(g => s_cmp.Equals(g.Folder, folder));
            if (game != null)
            {
                game.Bytes = bytes;
                WriteRaw(list);
            }
        }
    }

    public static bool IsUnlockAll(string folder)
    {
        folder = Path.GetFullPath(folder.TrimEnd('/', '\\'));
        lock (s_lock)
        {
            var game = ReadRaw().FirstOrDefault(g => s_cmp.Equals(g.Folder, folder));
            return game?.UnlockAll == true;
        }
    }

    public static void SetUnlockAll(string folder, bool on)
    {
        folder = Path.GetFullPath(folder.TrimEnd('/', '\\'));
        lock (s_lock)
        {
            var list = ReadRaw();
            var game = list.FirstOrDefault(g => s_cmp.Equals(g.Folder, folder));
            if (game != null)
            {
                game.UnlockAll = on;
                WriteRaw(list);
            }
        }
    }

    public static void Remove(string folder)
    {
        lock (s_lock)
        {
            var list = ReadRaw();
            list.RemoveAll(g => s_cmp.Equals(g.Folder, folder));
            WriteRaw(list);
        }
    }

    public static void Restore(LibraryGame game)
    {
        lock (s_lock)
        {
            var list = ReadRaw();
            if (!list.Any(g => s_cmp.Equals(g.Folder, game.Folder)))
            {
                list.Add(game);
                WriteRaw(list);
            }
        }
    }

    public static string? Delete(LibraryGame game, bool withSaves)
    {
        try
        {
            if (Directory.Exists(game.Folder))
                Directory.Delete(game.Folder, recursive: true);
            if (withSaves && Directory.Exists(game.SaveFolder))
                Directory.Delete(game.SaveFolder, recursive: true);
            Remove(game.Folder);
            return null;
        }
        catch (Exception ex)
        {
            return ex.Message;
        }
    }

    public static long FolderBytes(string folder)
    {
        if (!Directory.Exists(folder)) return 0;
        long total = 0;
        try
        {
            foreach (var file in Directory.EnumerateFiles(folder, "*", SearchOption.AllDirectories))
            {
                try { total += new FileInfo(file).Length; } catch { }
            }
        }
        catch { }
        return total;
    }
}
