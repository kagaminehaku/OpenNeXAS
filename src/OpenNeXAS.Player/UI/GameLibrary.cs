using System.Text.Json;
using System.Text.Json.Serialization;
using OpenNeXAS.Interop;

namespace OpenNeXAS.Player.UI;

public sealed class LibraryGame
{
    public string Folder { get; set; } = "";
    public string Part { get; set; } = "";
    public string PartId { get; set; } = "";
    public string Name { get; set; } = "";
    public string Exe { get; set; } = "";
    public string Generation { get; set; } = "";
    public DateTime? LastPlayed { get; set; }
    public long PlaySeconds { get; set; }
    public long? Bytes { get; set; }
    public bool UnlockAll { get; set; }

    [JsonIgnore]
    public string Key => string.IsNullOrEmpty(Part) ? Folder : $"{Folder}|{Part}";

    [JsonIgnore]
    public bool Available => Directory.Exists(Folder);

    [JsonIgnore]
    public string SaveFolder => string.IsNullOrEmpty(Part)
        ? GameLibrary.SaveFolderFor(Folder)
        : GameLibrary.SaveFolderForPart(!string.IsNullOrEmpty(PartId) ? PartId : Part);
}

/// <summary>
/// Persistent NeXAS game library (%APPDATA%/OpenNeXAS/library.json) with automatic
/// single-game, multi-part, or parent-folder scanning, generation detection, play-time tracking, and undoable removal.
/// </summary>
public static class GameLibrary
{
    private static readonly object s_lock = new();
    private static readonly JsonSerializerOptions s_json = new() { WriteIndented = true };
    private static readonly StringComparer s_cmp = OperatingSystem.IsWindows() || OperatingSystem.IsMacOS()
        ? StringComparer.OrdinalIgnoreCase : StringComparer.Ordinal;

    private static string FilePath => Path.Combine(PlayerUiSettings.AppDataDir, "library.json");

    private sealed record DetectedPart(string Id, string Title, string Exe, string SystemArchive, string Generation);

    public static void SplitKey(string keyOrFolder, out string folder, out string part)
    {
        int bar = keyOrFolder.IndexOf('|');
        if (bar >= 0)
        {
            folder = Path.GetFullPath(keyOrFolder[..bar].TrimEnd('/', '\\'));
            part = keyOrFolder[(bar + 1)..];
        }
        else
        {
            folder = Path.GetFullPath(keyOrFolder.TrimEnd('/', '\\'));
            part = "";
        }
    }

    private static bool MatchesKey(LibraryGame g, string folder, string part) =>
        s_cmp.Equals(g.Folder, folder) && string.Equals(g.Part, part, StringComparison.OrdinalIgnoreCase);

    public static string SaveFolderFor(string gameFolder)
    {
        string title = Path.GetFileName(gameFolder.TrimEnd('/', '\\'));
        string safe = string.Concat(title.Select(c => Path.GetInvalidFileNameChars().Contains(c) ? '_' : c));
        return Path.Combine(PlayerUiSettings.AppDataDir, string.IsNullOrEmpty(safe) ? "default" : safe);
    }

    public static string SaveFolderForPart(string partId)
    {
        string safe = string.Concat(partId.Trim().Select(c => Path.GetInvalidFileNameChars().Contains(c) ? '_' : c));
        return Path.Combine(PlayerUiSettings.AppDataDir, string.IsNullOrEmpty(safe) ? "default" : safe);
    }

    public static string SaveFolderForKey(string keyOrFolder)
    {
        SplitKey(keyOrFolder, out string folder, out string part);
        if (string.IsNullOrEmpty(part)) return SaveFolderFor(folder);
        lock (s_lock)
        {
            var g = ReadRaw().FirstOrDefault(x => MatchesKey(x, folder, part));
            if (g != null) return g.SaveFolder;
        }
        return SaveFolderForPart(part);
    }

    private static string FormatGeneration(string coreGen, string folder) => coreGen switch
    {
        "Parfait" => "NeXAS · Parfait (2005)",
        "Aozora" => "CLasys · Aozora (2006)",
        "Majikoi" => "NeXAS · Majikoi (2009)",
        "MajikoiS" => "NeXAS · Majikoi S (2012)",
        "MajikoiA" when !IsSingleEdition(folder) => "NeXAS · Majikoi A (2016)",
        _ => DetectGeneration(folder),
    };

    private static List<DetectedPart> QueryParts(string folder)
    {
        var result = new List<DetectedPart>();
        try
        {
            string? json = NativeApi.QueryGamePartsJson(folder);
            if (string.IsNullOrEmpty(json)) return result;
            using var doc = JsonDocument.Parse(json);
            if (doc.RootElement.ValueKind != JsonValueKind.Array) return result;
            foreach (var el in doc.RootElement.EnumerateArray())
            {
                string id = el.TryGetProperty("Id", out var pId) ? pId.GetString() ?? "" : "";
                string title = el.TryGetProperty("Title", out var pTitle) ? pTitle.GetString() ?? "" : "";
                string exe = el.TryGetProperty("Exe", out var pExe) ? pExe.GetString() ?? "" : "";
                string sysArc = el.TryGetProperty("SystemArchive", out var pSys) ? pSys.GetString() ?? "" : "";
                string gen = el.TryGetProperty("Generation", out var pGen) ? pGen.GetString() ?? "" : "";
                result.Add(new DetectedPart(id, title, exe, sysArc, gen));
            }
        }
        catch { }
        return result;
    }

    private static List<LibraryGame> UpsertFolder(List<LibraryGame> list, string dir)
    {
        var parts = QueryParts(dir);
        var touched = new List<LibraryGame>();
        if (parts.Count > 1)
        {
            // Remove any legacy unsplit entry for this multi-game folder.
            list.RemoveAll(g => s_cmp.Equals(g.Folder, dir) && string.IsNullOrEmpty(g.Part));
            foreach (var pt in parts)
            {
                string exePath = !string.IsNullOrEmpty(pt.Exe) && File.Exists(Path.Combine(dir, pt.Exe))
                    ? Path.Combine(dir, pt.Exe)
                    : FindGameExe(dir);
                string genLabel = FormatGeneration(pt.Generation, dir);
                string title = !string.IsNullOrEmpty(pt.Title) ? pt.Title : pt.SystemArchive;
                var existing = list.FirstOrDefault(g => MatchesKey(g, dir, pt.SystemArchive));
                if (existing != null)
                {
                    existing.PartId = pt.Id;
                    existing.Name = title;
                    existing.Exe = exePath;
                    existing.Generation = genLabel;
                    touched.Add(existing);
                }
                else
                {
                    var game = new LibraryGame
                    {
                        Folder = dir,
                        Part = pt.SystemArchive,
                        PartId = pt.Id,
                        Name = title,
                        Exe = exePath,
                        Generation = genLabel,
                    };
                    list.Add(game);
                    touched.Add(game);
                }
            }
            return touched;
        }

        string singleGen = parts.Count == 1 ? FormatGeneration(parts[0].Generation, dir) : DetectGeneration(dir);
        string singleExe = parts.Count == 1 && !string.IsNullOrEmpty(parts[0].Exe) && File.Exists(Path.Combine(dir, parts[0].Exe))
            ? Path.Combine(dir, parts[0].Exe)
            : FindGameExe(dir);
        var single = list.FirstOrDefault(g => MatchesKey(g, dir, ""));
        if (single != null)
        {
            if (string.IsNullOrEmpty(single.Exe) || !File.Exists(single.Exe))
                single.Exe = singleExe;
            if (string.IsNullOrEmpty(single.Generation))
                single.Generation = singleGen;
            touched.Add(single);
        }
        else
        {
            var game = new LibraryGame
            {
                Folder = dir,
                Name = Path.GetFileName(dir),
                Exe = singleExe,
                Generation = singleGen,
            };
            list.Add(game);
            touched.Add(game);
        }
        return touched;
    }

    public static List<LibraryGame> Load()
    {
        lock (s_lock)
        {
            var list = ReadRaw();
            // Upgrade any legacy unsplit multi-part folder entry automatically.
            var legacyMulti = list
                .Where(g => string.IsNullOrEmpty(g.Part) && Directory.Exists(g.Folder)
                            && !File.Exists(Path.Combine(g.Folder, "Script.pac"))
                            && !File.Exists(Path.Combine(g.Folder, "Config.pac"))
                            && !File.Exists(Path.Combine(g.Folder, "Table.pac")))
                .Select(g => g.Folder)
                .Distinct(s_cmp)
                .ToList();
            if (legacyMulti.Count > 0)
            {
                foreach (var dir in legacyMulti)
                    UpsertFolder(list, dir);
                WriteRaw(list);
            }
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
            if (pacs.Contains("script.pac") || pacs.Contains("table.pac") || pacs.Contains("config.pac") || pacs.Contains("system.pac"))
                return true;
            return pacs.Count > 0 && QueryParts(folder).Count > 0;
        }
        catch
        {
            return false;
        }
    }

    // Majikoi A sold one part at a time, and SPARK!: their engine is main.bin, started by the game's .exe.
    private static bool IsSingleEdition(string folder) => File.Exists(Path.Combine(folder, "main.bin"));

    public static string DetectGeneration(string folder)
    {
        try
        {
            var pacs = Directory.EnumerateFiles(folder, "*.pac", SearchOption.TopDirectoryOnly)
                .Select(p => Path.GetFileName(p).ToLowerInvariant()).ToHashSet();
            if (pacs.Contains("table.pac")) return "NeXAS · Parfait (2005)";
            if (pacs.Contains("config.pac") && IsSingleEdition(folder)) return "NeXAS · Majikoi A (single)";
            if (pacs.Contains("config.pac") && pacs.Contains("effect.pac")) return "NeXAS · Majikoi S (2012)";
            if (pacs.Contains("config.pac")) return "NeXAS · Majikoi (2009)";
            if (pacs.Contains("system.pac") && pacs.Contains("effect.pac")) return "NeXAS · Majikoi A (2016)";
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
                added.AddRange(UpsertFolder(list, dir));
            WriteRaw(list);
        }
        return added;
    }

    public static LibraryGame? Find(string keyOrFolder)
    {
        SplitKey(keyOrFolder, out string folder, out string part);
        lock (s_lock)
        {
            return ReadRaw().FirstOrDefault(g => MatchesKey(g, folder, part));
        }
    }

    public static void RecordLaunch(string keyOrFolder)
    {
        SplitKey(keyOrFolder, out string folder, out string part);
        lock (s_lock)
        {
            var list = ReadRaw();
            var game = list.FirstOrDefault(g => MatchesKey(g, folder, part));
            if (game == null)
            {
                UpsertFolder(list, folder);
                game = list.FirstOrDefault(g => MatchesKey(g, folder, part))
                    ?? list.FirstOrDefault(g => s_cmp.Equals(g.Folder, folder));
                if (game == null)
                {
                    game = new LibraryGame
                    {
                        Folder = folder,
                        Part = part,
                        Name = string.IsNullOrEmpty(part) ? Path.GetFileName(folder) : part,
                        Exe = FindGameExe(folder),
                        Generation = DetectGeneration(folder),
                    };
                    list.Add(game);
                }
            }
            game.LastPlayed = DateTime.Now;
            if (string.IsNullOrEmpty(game.Exe) || !File.Exists(game.Exe))
                game.Exe = FindGameExe(folder);
            if (string.IsNullOrEmpty(game.Generation))
                game.Generation = DetectGeneration(folder);
            WriteRaw(list);
        }
    }

    public static void AddPlayTime(string keyOrFolder, long seconds)
    {
        if (seconds <= 0) return;
        SplitKey(keyOrFolder, out string folder, out string part);
        lock (s_lock)
        {
            var list = ReadRaw();
            var game = list.FirstOrDefault(g => MatchesKey(g, folder, part));
            if (game != null)
            {
                game.PlaySeconds += seconds;
                game.LastPlayed = DateTime.Now;
                WriteRaw(list);
            }
        }
    }

    public static void SetBytes(string keyOrFolder, long bytes)
    {
        SplitKey(keyOrFolder, out string folder, out _);
        lock (s_lock)
        {
            var list = ReadRaw();
            bool changed = false;
            foreach (var game in list.Where(g => s_cmp.Equals(g.Folder, folder)))
            {
                if (game.Bytes != bytes)
                {
                    game.Bytes = bytes;
                    changed = true;
                }
            }
            if (changed) WriteRaw(list);
        }
    }

    public static bool IsUnlockAll(string keyOrFolder)
    {
        SplitKey(keyOrFolder, out string folder, out string part);
        lock (s_lock)
        {
            var game = ReadRaw().FirstOrDefault(g => MatchesKey(g, folder, part));
            return game?.UnlockAll == true;
        }
    }

    public static void SetUnlockAll(string keyOrFolder, bool on)
    {
        SplitKey(keyOrFolder, out string folder, out string part);
        lock (s_lock)
        {
            var list = ReadRaw();
            var game = list.FirstOrDefault(g => MatchesKey(g, folder, part));
            if (game != null)
            {
                game.UnlockAll = on;
                WriteRaw(list);
            }
        }
    }

    public static void Remove(string keyOrFolder)
    {
        SplitKey(keyOrFolder, out string folder, out string part);
        lock (s_lock)
        {
            var list = ReadRaw();
            list.RemoveAll(g => MatchesKey(g, folder, part));
            WriteRaw(list);
        }
    }

    public static void Restore(LibraryGame game)
    {
        lock (s_lock)
        {
            var list = ReadRaw();
            if (!list.Any(g => MatchesKey(g, game.Folder, game.Part)))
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
            List<string> saveFolders;
            lock (s_lock)
            {
                saveFolders = ReadRaw()
                    .Where(g => s_cmp.Equals(g.Folder, game.Folder))
                    .Select(g => g.SaveFolder)
                    .Append(game.SaveFolder)
                    .Distinct(s_cmp)
                    .ToList();
            }
            if (Directory.Exists(game.Folder))
                Directory.Delete(game.Folder, recursive: true);
            if (withSaves)
            {
                foreach (var sf in saveFolders)
                    if (Directory.Exists(sf))
                        Directory.Delete(sf, recursive: true);
            }
            lock (s_lock)
            {
                var list = ReadRaw();
                list.RemoveAll(g => s_cmp.Equals(g.Folder, game.Folder));
                WriteRaw(list);
            }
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
