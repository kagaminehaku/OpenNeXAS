using System.Text.Json;
using System.Text.Json.Nodes;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Input;
using Avalonia.Interactivity;
using Avalonia.Media.Imaging;
using Avalonia.Platform.Storage;
using OpenNeXAS.Interop;
using OpenNeXAS.Player.Audio;

namespace OpenNeXAS.Player.Views;

/// <summary>
/// The frontend shell around the C++ player (nexas_game_*): each frame it steps the game, redraws
/// the canvas from the game's draw list, carries out the game's requests (cursor, window,
/// thumbnails), sends the game's sound to the platform's audio output and forwards pointer, wheel
/// and key input. All game logic, layout, animation and sound decoding and mixing live in nexas_core.
/// </summary>
public partial class MainView : UserControl
{
    public const int ScreenWidth = GameCanvas.ScreenWidth, ScreenHeight = GameCanvas.ScreenHeight;

    /// <summary>Set by the platform head: starts sound output pulling the game's sound.</summary>
    public static Func<GameAudio, IDisposable?>? AudioOutputFactory { get; set; }

    /// <summary>Asks the platform head to switch between full screen and a window.</summary>
    public event Action<bool>? FullScreenRequested;

    public double MenuHeight => MainMenu.Bounds.Height;

    private readonly GameAudio _audio = new();
    private IDisposable? _audioOutput;
    private NativeGame? _game;
    private string _gamePath = "";
    private TimeSpan? _lastFrame;
    private bool _attached;
    private readonly Dictionary<int, Cursor?> _cursors = new();

    public MainView()
    {
        InitializeComponent();
        Canvas.PointerPressed += (_, e) => Pointer(e, 1, Button(e.GetCurrentPoint(Canvas).Properties.PointerUpdateKind));
        Canvas.PointerReleased += (_, e) => Pointer(e, 2, Button(e.InitialPressMouseButton));
        Canvas.PointerMoved += (_, e) => Pointer(e, 0, 0);
        Canvas.PointerWheelChanged += (_, e) =>
        {
            _game?.Wheel(e.Delta.Y);
            e.Handled = true;
        };
    }

    private static int Button(PointerUpdateKind kind) => kind switch
    {
        PointerUpdateKind.RightButtonPressed => 1,
        PointerUpdateKind.MiddleButtonPressed => 2,
        _ => 0,
    };

    private static int Button(MouseButton button) => button switch
    {
        MouseButton.Right => 1,
        MouseButton.Middle => 2,
        _ => 0,
    };

    private void Pointer(PointerEventArgs e, int type, int button)
    {
        if (_game == null) return;
        var p = e.GetPosition(Canvas);
        _game.Pointer(type, p.X, p.Y, button);
        e.Handled = true;
    }

    protected override void OnAttachedToVisualTree(VisualTreeAttachmentEventArgs e)
    {
        base.OnAttachedToVisualTree(e);
        _attached = true;
        if (TopLevel.GetTopLevel(this) is { } top)
        {
            top.KeyDown += OnKeyDown;
            top.KeyUp += OnKeyUp;
            top.RequestAnimationFrame(Frame);
        }
        Focus();
        try
        {
            _audioOutput ??= AudioOutputFactory?.Invoke(_audio);
        }
        catch (Exception ex)
        {
            Console.Error.WriteLine($"[Audio] no output device: {ex.Message}");
        }
    }

    protected override void OnDetachedFromVisualTree(VisualTreeAttachmentEventArgs e)
    {
        _attached = false;
        if (TopLevel.GetTopLevel(this) is { } top)
        {
            top.KeyDown -= OnKeyDown;
            top.KeyUp -= OnKeyUp;
        }
        _game?.Call("{\"Op\":\"SaveSettings\"}");
        _audioOutput?.Dispose();
        _audioOutput = null;
        _audio.Attach(null);
        Canvas.Game = null;
        _game?.Dispose(); // saves the global data
        _game = null;
        base.OnDetachedFromVisualTree(e);
    }

    // --- Frame loop ---

    private void Frame(TimeSpan time)
    {
        if (!_attached) return;
        int dt = _lastFrame is { } last ? (int)Math.Clamp((time - last).TotalMilliseconds, 0, 100) : 16;
        _lastFrame = time;
        if (_game != null)
        {
            _game.Step(dt);
            HandleEvents();
            Canvas.InvalidateVisual();
        }
        TopLevel.GetTopLevel(this)?.RequestAnimationFrame(Frame);
    }

    private void HandleEvents()
    {
        if (_game == null) return;
        using var doc = JsonDocument.Parse(_game.Events());
        if (doc.RootElement.ValueKind != JsonValueKind.Array) return;
        foreach (var ev in doc.RootElement.EnumerateArray())
        {
            string op = Str(ev, "Op");
            try
            {
                switch (op)
                {
                    case "fullscreen": FullScreenRequested?.Invoke(ev.GetProperty("On").GetBoolean()); break;
                    case "cursor": SetCursor((int)Num(ev, "Type")); break;
                    case "quit":
                        if (TopLevel.GetTopLevel(this) is Window window) window.Close();
                        break;
                    case "thumbnail": SaveThumbnail(Str(ev, "Path")); break;
                    case "edit": OpenEditBox(ev); break;
                    case "font": Canvas.SetFont(Str(ev, "Name")); break;
                    case "screenshot": SaveScreenshot(Str(ev, "Dir")); break;
                }
            }
            catch (Exception ex)
            {
                Console.Error.WriteLine($"[{op}] {ex.Message}");
            }
        }
    }

    private static string Str(JsonElement e, string name) =>
        e.TryGetProperty(name, out var v) && v.ValueKind == JsonValueKind.String ? v.GetString() ?? "" : "";

    private static double Num(JsonElement e, string name, double fallback = 0) =>
        e.TryGetProperty(name, out var v) && v.ValueKind == JsonValueKind.Number ? v.GetDouble() : fallback;

    /// <summary>Mouse.png: TYPE1 (katana) is the right 45x45 cell, TYPE2 (rapier) the left; both point with the top-left.</summary>
    private void SetCursor(int type)
    {
        if (!_cursors.TryGetValue(type, out var cursor))
        {
            cursor = type == 3 ? new Cursor(StandardCursorType.None) : null; // 3: hidden (0x012, endings)
            if (type is 0 or 1 && _game?.ReadFile("System", "Mouse.png") is { } data && GameCanvas.Decode(data, false) is { } sheet)
            {
                var cell = new RenderTargetBitmap(new PixelSize(45, 45));
                using (var ctx = cell.CreateDrawingContext())
                    ctx.DrawImage(sheet, new Rect(type == 0 ? 45 : 0, 0, 45, 45), new Rect(0, 0, 45, 45));
                cursor = new Cursor(cell, new PixelPoint(0, 0));
            }
            _cursors[type] = cursor;
        }
        Canvas.Cursor = cursor ?? Cursor.Default;
    }

    // The core's text box (Game::edit_text): Enter answers with the text, Escape without.
    private void OpenEditBox(JsonElement ev)
    {
        EditBox.Margin = new Thickness(Num(ev, "X"), Num(ev, "Y"), 0, 0);
        EditBox.Width = Math.Max(20, Num(ev, "W"));
        EditBox.Height = Math.Max(12, Num(ev, "H"));
        EditBox.FontSize = Math.Max(8, Num(ev, "H") - 6);
        EditBox.MaxLength = (int)Num(ev, "MaxBytes", 0);
        EditBox.Text = Str(ev, "Text");
        EditBox.IsVisible = true;
        EditBox.KeyDown -= OnEditKey;
        EditBox.KeyDown += OnEditKey;
        EditBox.Focus();
        EditBox.SelectAll();
    }

    private void OnEditKey(object? sender, KeyEventArgs e)
    {
        if (e.Key is not (Key.Enter or Key.Return or Key.Escape)) return;
        e.Handled = true;
        bool ok = e.Key != Key.Escape;
        string text = EditBox.Text ?? "";
        EditBox.IsVisible = false;
        var request = new JsonObject { ["Op"] = "EditDone", ["Ok"] = ok, ["Text"] = text };
        _game?.Call(request.ToJsonString());
        Focus();
    }

    private void SaveThumbnail(string path)
    {
        using var full = Canvas.RenderWorld();
        if (full == null || path.Length == 0) return;
        using var small = new RenderTargetBitmap(new PixelSize(133, 100));
        using (var ctx = small.CreateDrawingContext())
            ctx.DrawImage(full, new Rect(0, 0, ScreenWidth, ScreenHeight), new Rect(0, 0, 133, 100));
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        small.Save(path);
    }

    /// <summary>画面保存: the exe writes ScreenShot\%04d.bmp; this writes the next free %04d.png.</summary>
    private void SaveScreenshot(string dir)
    {
        using var full = Canvas.RenderWorld();
        if (full == null || dir.Length == 0) return;
        Directory.CreateDirectory(dir);
        int n = 0;
        while (File.Exists(Path.Combine(dir, $"{n:D4}.png"))) n++;
        full.Save(Path.Combine(dir, $"{n:D4}.png"));
    }

    // --- Keys ---

    private void OnKeyDown(object? sender, KeyEventArgs e)
    {
        if (_game == null || EditBox.IsVisible) return;
        _game.Key(e.Key.ToString(), true);
        e.Handled = e.Key is not (Key.LeftAlt or Key.RightAlt or Key.F10);
    }

    private void OnKeyUp(object? sender, KeyEventArgs e) => _game?.Key(e.Key.ToString(), false);

    // --- Opening a game ---

    private static string AppData => Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "OpenNeXAS");

    public void OpenGame(string path)
    {
        try
        {
            _audio.Attach(null);
            Canvas.Game = null;
            _game?.Dispose();
            _game = new NativeGame();
            _audio.Attach(_game);
            _cursors.Clear();
            string title = Path.GetFileName(path.TrimEnd('/', '\\'));
            string saveDir = Path.Combine(AppData, string.Concat(title.Select(c => Path.GetInvalidFileNameChars().Contains(c) ? '_' : c)));
            if (!_game.Open(path, saveDir, Path.Combine(AppData, "settings.json")))
            {
                string error = NativeApi.GetLastError();
                TxtWelcome.Text = string.IsNullOrEmpty(error) ? "No .pac archives found in " + path : error;
                _audio.Attach(null);
                _game.Dispose();
                _game = null;
                return;
            }
            _gamePath = path;
            Canvas.Game = _game;
            // The system's fonts, for the config's font type buttons (the exe enumerates them too).
            var fonts = new JsonArray();
            foreach (var f in Avalonia.Media.FontManager.Current.SystemFonts) fonts.Add(f.Name);
            _game.Call(new JsonObject { ["Op"] = "Fonts", ["List"] = fonts }.ToJsonString());
            PanelWelcome.IsVisible = false;
            if (TopLevel.GetTopLevel(this) is Window w) w.Title = $"OpenNeXAS - {title}";
            BuildMenus();
            HandleEvents();
        }
        catch (Exception ex)
        {
            TxtWelcome.Text = "Error: " + ex.Message;
            Console.Error.WriteLine(ex);
        }
    }

    public void LoadSlot(int slot) => Command(new JsonObject { ["Op"] = "LoadSlot", ["Slot"] = slot });

    /// <summary>Starts a script function directly (as the Script menu does).</summary>
    public void StartScript(string file, int function) =>
        Command(new JsonObject { ["Op"] = "StartScript", ["File"] = file, ["Function"] = function });

    /// <summary>Re-sends the window, cursor and volume requests (after the head subscribed to them).</summary>
    public void ApplySettings()
    {
        if (_game == null) return;
        _game.Call("{\"Op\":\"ApplySettings\"}");
        HandleEvents();
    }

    private JsonNode? Command(JsonObject request)
    {
        if (_game == null) return null;
        var result = JsonNode.Parse(_game.Call(request.ToJsonString()));
        HandleEvents();
        return result;
    }

    // --- Developer menu ---

    private async void MenuOpenGame_Click(object? sender, RoutedEventArgs e)
    {
        var topLevel = TopLevel.GetTopLevel(this);
        if (topLevel == null) return;
        var folders = await topLevel.StorageProvider.OpenFolderPickerAsync(new FolderPickerOpenOptions
        {
            Title = "Select NeXAS Game Folder",
            AllowMultiple = false
        });
        var path = folders.Count > 0 ? folders[0].TryGetLocalPath() ?? PathFromDocumentTree(folders[0].Path) : null;
        if (!string.IsNullOrEmpty(path)) OpenGame(path);
        else if (folders.Count > 0) TxtWelcome.Text = "This folder has no file path (choose one on internal storage)";
    }

    /// <summary>
    /// Android's folder picker returns content://com.android.externalstorage.documents/tree/primary:Dir;
    /// the native archive reader needs the real path, /storage/emulated/0/Dir.
    /// </summary>
    private static string? PathFromDocumentTree(Uri uri)
    {
        if (uri.Scheme != "content") return null;
        string decoded = Uri.UnescapeDataString(uri.AbsolutePath);
        int tree = decoded.IndexOf("/tree/", StringComparison.Ordinal);
        if (tree < 0) return null;
        string id = decoded[(tree + 6)..];
        int colon = id.IndexOf(':');
        if (colon < 0) return null;
        string volume = id[..colon], relative = id[(colon + 1)..];
        string root = volume == "primary" ? "/storage/emulated/0" : $"/storage/{volume}";
        string path = relative.Length > 0 ? $"{root}/{relative}" : root;
        return Directory.Exists(path) ? path : null;
    }

    private const int SaveSlots = 50;

    private void MenuSave_SubmenuOpened(object? sender, RoutedEventArgs e) => FillSlotMenu(MenuSave, save: true);
    private void MenuLoad_SubmenuOpened(object? sender, RoutedEventArgs e) => FillSlotMenu(MenuLoad, save: false);
    private void MenuQuickSave_Click(object? sender, RoutedEventArgs e) => Command(new JsonObject { ["Op"] = "SaveSlot", ["Slot"] = 0 });
    private void MenuQuickLoad_Click(object? sender, RoutedEventArgs e) => LoadSlot(0);

    private void FillSlotMenu(MenuItem menu, bool save)
    {
        menu.Items.Clear();
        if (_game == null)
        {
            menu.Items.Add(new MenuItem { Header = "(no game open)", IsEnabled = false });
            return;
        }
        for (int slot = 1; slot <= SaveSlots; slot++)
        {
            var info = Command(new JsonObject { ["Op"] = "SaveInfo", ["Slot"] = slot }) as JsonObject;
            string time = info?["Time"]?.GetValue<string>() ?? "";
            if (time.Length >= 16) time = time[..16].Replace('T', ' ');
            string label = info == null ? $"{slot,2}.  (empty)" : $"{slot,2}.  {time}   {info["Summary"]?.GetValue<string>()}";
            var item = new MenuItem { Header = label, IsEnabled = save || info != null };
            int target = slot;
            item.Click += (_, _) =>
            {
                if (save) Command(new JsonObject { ["Op"] = "SaveSlot", ["Slot"] = target });
                else LoadSlot(target);
            };
            menu.Items.Add(item);
        }
    }

    private void BuildMenus()
    {
        MenuScriptList.Items.Clear();
        if (Command(new JsonObject { ["Op"] = "ScriptNames" }) is JsonArray names)
            foreach (var n in names)
            {
                string name = n?.GetValue<string>() ?? "";
                var item = new MenuItem { Header = name };
                item.Click += (_, _) => Command(new JsonObject { ["Op"] = "StartScript", ["File"] = name, ["Function"] = 0 });
                MenuScriptList.Items.Add(item);
            }

        MenuEvents.Items.Clear();
        if (Command(new JsonObject { ["Op"] = "Events" }) is JsonArray events)
            foreach (var group in events.OfType<JsonObject>().GroupBy(ev => ev["File"]?.GetValue<string>() ?? ""))
            {
                var sub = new MenuItem { Header = Path.GetFileNameWithoutExtension(group.Key) };
                foreach (var ev in group)
                {
                    string file = group.Key;
                    int function = ev["Function"]?.GetValue<int>() ?? 0;
                    var item = new MenuItem { Header = ev["Title"]?.GetValue<string>() };
                    item.Click += (_, _) => Command(new JsonObject { ["Op"] = "StartScript", ["File"] = file, ["Function"] = function });
                    sub.Items.Add(item);
                }
                MenuEvents.Items.Add(sub);
            }
    }

    private void MenuPlay_SubmenuOpened(object? sender, RoutedEventArgs e)
    {
        bool unread = Command(new JsonObject { ["Op"] = "State" })?["SkipUnread"]?.GetValue<bool>() ?? false;
        MenuSkipUnread.Header = unread ? "Skip unread text: on" : "Skip unread text: off";
    }

    private void MenuAutoPlay_Click(object? sender, RoutedEventArgs e) => Command(new JsonObject { ["Op"] = "ToggleAuto" });
    private void MenuSkip_Click(object? sender, RoutedEventArgs e) => Command(new JsonObject { ["Op"] = "ToggleSkip" });
    private void MenuHistory_Click(object? sender, RoutedEventArgs e) => Command(new JsonObject { ["Op"] = "Backlog" });

    private void MenuSkipUnread_Click(object? sender, RoutedEventArgs e)
    {
        bool unread = Command(new JsonObject { ["Op"] = "State" })?["SkipUnread"]?.GetValue<bool>() ?? false;
        Command(new JsonObject { ["Op"] = "SkipUnread", ["On"] = !unread });
    }
}
