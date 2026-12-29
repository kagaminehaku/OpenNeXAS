using System.Text.Json;
using System.Text.Json.Serialization;

namespace OpenNeXAS.Player.UI;

[JsonConverter(typeof(JsonStringEnumConverter))]
public enum AppTheme
{
    MidnightSky,
    SkyPaper,
    Graphite,
    White,
    System,
}

/// <summary>How often the game runs and draws a frame.</summary>
[JsonConverter(typeof(JsonStringEnumConverter))]
public enum FramePacing
{
    /// <summary>The engine's own pace: 60 frames a second, whatever the screen's rate.</summary>
    Game,
    /// <summary>A frame for every refresh of the screen.</summary>
    Display,
}

public enum SettingsPage
{
    Appearance,
    Graphics,
    Controls,
    Storage,
}

public sealed class PlayerUiSettings
{
    public AppTheme Theme { get; set; } = AppTheme.MidnightSky;
    public string Language { get; set; } = "auto";
    public bool LibraryByName { get; set; }
    public bool StretchFill { get; set; }
    public bool CrispPixels { get; set; }
    public bool StartFullscreen { get; set; }
    public bool ShowFps { get; set; }
    public FramePacing FramePacing { get; set; } = FramePacing.Game;
    /// <summary>Phones and tablets: the finger moves the pointer as on a touchpad (TouchGestures).</summary>
    public bool Touchpad { get; set; }
    public double TouchpadSpeed { get; set; } = 1.5;
    /// <summary>Look for newer releases on GitHub (AppUpdater); off: the player does not go online.</summary>
    public bool CheckGitHub { get; set; } = true;
    /// <summary>The release the user chose to skip: not told of again.</summary>
    public string SkippedRelease { get; set; } = "";
    /// <summary>Settings &gt; Debug: debug.log, script.log and perf.log in the game's save folder (DebugLog).</summary>
    public bool DebugLogs { get; set; }

    public static string AppDataDir => PlayerData.Root ??
        Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "OpenNeXAS");

    private static string FilePath => Path.Combine(AppDataDir, "ui_settings.json");

    private static readonly JsonSerializerOptions s_json = new() { WriteIndented = true };

    public static PlayerUiSettings Load()
    {
        try
        {
            if (File.Exists(FilePath))
            {
                var loaded = JsonSerializer.Deserialize<PlayerUiSettings>(File.ReadAllText(FilePath), s_json);
                if (loaded != null) return loaded;
            }
        }
        catch { }
        return new PlayerUiSettings();
    }

    public void Save()
    {
        try
        {
            Directory.CreateDirectory(AppDataDir);
            File.WriteAllText(FilePath, JsonSerializer.Serialize(this, s_json));
        }
        catch { }
    }
}
