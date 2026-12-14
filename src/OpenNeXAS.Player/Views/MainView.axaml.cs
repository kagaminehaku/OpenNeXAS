using System.Runtime.InteropServices;
using System.Text.Json;
using System.Text.Json.Nodes;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Input;
using Avalonia.Media;
using Avalonia.Media.Imaging;
using Avalonia.Platform.Storage;
using OpenNeXAS.Interop;
using OpenNeXAS.Player.Audio;
using OpenNeXAS.Player.UI;

namespace OpenNeXAS.Player.Views;

/// <summary>
/// Frontend shell around the C++ player (nexas_game_*): hosts the OpenNeXAS Library/Settings home
/// screen and switches cleanly to the full-window 800x600 game canvas when a game is launched.
/// All game logic, layout, animation and sound decoding/mixing live in nexas_core.
/// </summary>
public partial class MainView : UserControl
{
    public const int ScreenWidth = GameCanvas.ScreenWidth, ScreenHeight = GameCanvas.ScreenHeight;

    /// <summary>Set by the platform head: starts sound output pulling the game's sound.</summary>
    public static Func<GameAudio, IDisposable?>? AudioOutputFactory { get; set; }

    /// <summary>Asks the platform head to switch between full screen and a window.</summary>
    public event Action<bool>? FullScreenRequested;

    /// <summary>Notifies the platform head when the window title should change.</summary>
    public event Action<string>? TitleChanged;

    /// <summary>Notifies the platform head when entering (true) or leaving (false) gameplay.</summary>
    public event Action<bool>? GameActiveChanged;

    public bool IsPlaying => _game != null;

    private readonly GameAudio _audio = new();
    private IDisposable? _audioOutput;
    private NativeGame? _game;
    private string _gamePath = "";
    private string _defaultTitle = "OpenNeXAS";
    private DateTime _sessionStart;
    private TimeSpan? _lastFrame;
    private bool _attached;
    private bool _isFullscreen;
    private bool _showFps;
    private string _saveDir = "";
    private DebugLog.Perf? _perf;
    private string _lastCoreError = "";
    private readonly System.Diagnostics.Stopwatch _stepWatch = new();
    private int _fpsFrames;
    private double _fpsElapsedMs;
    private readonly Dictionary<int, Cursor?> _cursors = new();
    private LibraryView _library = null!;
    private Avalonia.Controls.Platform.IInsetsManager? _insets;
    private Thickness _safeArea;
    private Border? _touchBar;
    private StackPanel? _touchBarButtons;
    private Button? _touchBarFold;
    private bool _touchBarFolded;

    public MainView()
    {
        InitializeComponent();
        // Views pad their own controls by SafeAreaPadding so backgrounds reach behind cutouts (OpenShiina pattern).
        TopLevel.SetAutoSafeAreaPadding(this, false);
        BuildLibrary();
        if (PlayerTheme.IsTouch)
            GameLayer.Children.Add(BuildTouchBar());
        ApplyUiSettings();

        Canvas.PointerPressed += (_, e) => Pointer(e, 1, Button(e.GetCurrentPoint(Canvas).Properties.PointerUpdateKind));
        Canvas.PointerReleased += (_, e) => Pointer(e, 2, Button(e.InitialPressMouseButton));
        Canvas.PointerMoved += (_, e) => Pointer(e, 0, 0);
        Canvas.PointerWheelChanged += (_, e) =>
        {
            _game?.Wheel(e.Delta.Y);
            e.Handled = true;
        };
    }

    private void BuildLibrary(SettingsPage? openSettings = null)
    {
        _library = new LibraryView();
        _library.Play += OpenGame;
        _library.AddRequested += () => _ = AddGameFolderAsync();
        _library.SettingsChanged += ApplyUiSettings;
        // An update installed and its new program started (AppUpdater): this one quits.
        _library.QuitForUpdate += () =>
        {
            if (Avalonia.Application.Current?.ApplicationLifetime is Avalonia.Controls.ApplicationLifetimes.IClassicDesktopStyleApplicationLifetime desktop)
                desktop.Shutdown();
            else
                Environment.Exit(0);
        };
        _library.LanguageChanged += () => BuildLibrary(SettingsPage.Appearance);
        LibraryHost.Children.Clear();
        LibraryHost.Children.Add(_library);
        _library.Refresh(_gamePath.Length > 0 ? _gamePath : null);
        if (openSettings is { } page)
            _library.OpenSettings(page);
    }

    public void RefreshLibrary(string? selectFolder = null) => _library.Refresh(selectFolder);

    public void SetFullscreenState(bool fullscreen) => _isFullscreen = fullscreen;

    public void ApplyUiSettings()
    {
        var s = PlayerUiSettings.Load();
        GameBox.Stretch = s.StretchFill ? Stretch.Fill : Stretch.Uniform;
        RenderOptions.SetBitmapInterpolationMode(
            Canvas,
            s.CrispPixels ? BitmapInterpolationMode.None : BitmapInterpolationMode.HighQuality);
        _showFps = s.ShowFps;
        FpsBadge.IsVisible = _showFps && _game != null;
    }

    /// <summary>
    /// Called by the window's Closing handler: if a game is currently running, returns cleanly
    /// to the Library (cancelling window close); if already on the Library, allows the app to exit.
    /// </summary>
    public bool AllowClose()
    {
        if (_game == null) return true;
        CloseGame();
        return false;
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

    private Control BuildTouchBar()
    {
        Button Make(string text, Action action)
        {
            var btn = new Button
            {
                Content = text, Width = 58, Height = 40, Padding = new Thickness(0), FontSize = 13,
                HorizontalContentAlignment = Avalonia.Layout.HorizontalAlignment.Center,
                VerticalContentAlignment = Avalonia.Layout.VerticalAlignment.Center,
                Background = Brushes.Transparent, Foreground = Brushes.White, Focusable = false,
            };
            btn.Click += (_, _) => action();
            return btn;
        }
        var skip = new Button
        {
            Content = "Skip", Width = 58, Height = 40, Padding = new Thickness(0), FontSize = 13,
            HorizontalContentAlignment = Avalonia.Layout.HorizontalAlignment.Center,
            VerticalContentAlignment = Avalonia.Layout.VerticalAlignment.Center,
            Background = Brushes.Transparent, Foreground = Brushes.White, Focusable = false,
        };
        skip.AddHandler(PointerPressedEvent, (_, e) =>
        {
            _game?.Key("LeftCtrl", true);
            skip.Background = new SolidColorBrush(Color.FromArgb(0x40, 0xFF, 0xFF, 0xFF));
            e.Pointer.Capture(skip);
            e.Handled = true;
        }, Avalonia.Interactivity.RoutingStrategies.Tunnel);
        skip.AddHandler(PointerReleasedEvent, (_, _) =>
        {
            _game?.Key("LeftCtrl", false);
            skip.Background = Brushes.Transparent;
        }, Avalonia.Interactivity.RoutingStrategies.Tunnel);
        skip.PointerCaptureLost += (_, _) =>
        {
            _game?.Key("LeftCtrl", false);
            skip.Background = Brushes.Transparent;
        };
        _touchBarButtons = new StackPanel
        {
            Spacing = 2,
            Children =
            {
                Make("Menu", SendRightClick),
                Make("Auto", () => TapKey("A")),
                skip,
                Make("Log", () => _game?.Wheel(1)),
                Make("Exit", CloseGame),
            },
        };
        _touchBarFold = Make("›", () =>
        {
            _touchBarFolded = !_touchBarFolded;
            if (_touchBarButtons != null) _touchBarButtons.IsVisible = !_touchBarFolded;
            if (_touchBarFold != null) _touchBarFold.Content = _touchBarFolded ? "‹" : "›";
        });
        _touchBar = new Border
        {
            Background = new SolidColorBrush(Color.FromArgb(0x90, 0x10, 0x10, 0x14)),
            CornerRadius = new CornerRadius(10),
            Padding = new Thickness(2),
            Margin = new Thickness(0, 0, 8, 0),
            HorizontalAlignment = Avalonia.Layout.HorizontalAlignment.Right,
            VerticalAlignment = Avalonia.Layout.VerticalAlignment.Center,
            Opacity = 0.85,
            Child = new StackPanel { Spacing = 2, Children = { _touchBarFold, _touchBarButtons } },
        };
        return _touchBar;
    }

    private void SendRightClick()
    {
        if (_game == null) return;
        _game.Pointer(1, ScreenWidth / 2.0, ScreenHeight / 2.0, 1);
        _game.Pointer(2, ScreenWidth / 2.0, ScreenHeight / 2.0, 1);
    }

    private void TapKey(string key)
    {
        if (_game == null) return;
        _game.Key(key, true);
        _game.Key(key, false);
    }

    private void OnSafeAreaChanged(object? sender, Avalonia.Controls.Platform.SafeAreaChangedArgs e) =>
        ApplySafeArea(e.SafeAreaPadding);

    private void ApplySafeArea(Thickness safe)
    {
        _safeArea = safe;
        FpsBadge.Margin = new Thickness(10 + safe.Left, 10 + safe.Top, 10, 10);
        if (_touchBar != null)
            _touchBar.Margin = new Thickness(0, 0, 8 + safe.Right, 0);
    }

    private void OnBackRequested(object? sender, Avalonia.Interactivity.RoutedEventArgs e)
    {
        if (_game != null)
        {
            SendRightClick();
            e.Handled = true;
        }
        else if (_library.HandleBack())
        {
            e.Handled = true;
        }
    }

    protected override void OnAttachedToVisualTree(VisualTreeAttachmentEventArgs e)
    {
        base.OnAttachedToVisualTree(e);
        _attached = true;
        if (TopLevel.GetTopLevel(this) is { } top)
        {
            top.KeyDown += OnKeyDown;
            top.KeyUp += OnKeyUp;
            top.BackRequested += OnBackRequested;
            if (PlayerTheme.IsTouch && top.InsetsManager is { } insets)
            {
                top.Background = Brushes.Black;
                insets.DisplayEdgeToEdge = true;
                insets.IsSystemBarVisible = false;
                insets.SystemBarColor = Colors.Transparent;
                _insets = insets;
                insets.SafeAreaChanged += OnSafeAreaChanged;
                ApplySafeArea(insets.SafeAreaPadding);
            }
            top.RequestAnimationFrame(Frame);
        }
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
            top.BackRequested -= OnBackRequested;
        }
        if (_insets != null)
        {
            _insets.SafeAreaChanged -= OnSafeAreaChanged;
            _insets = null;
        }
        DisposeCurrentGame(saveTime: true);
        _audioOutput?.Dispose();
        _audioOutput = null;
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
            _stepWatch.Restart();
            if (!_game.Step(dt))
            {
                // The core threw: written once per message to crash.log (DebugLog), the game goes on.
                string error = NativeApi.GetLastError();
                if (error != _lastCoreError)
                {
                    _lastCoreError = error;
                    DebugLog.Crash(_saveDir, "core step", error);
                    Console.Error.WriteLine($"[core] {error}");
                }
            }
            _perf?.Frame(dt, _stepWatch.Elapsed.TotalMilliseconds);
            try
            {
                HandleEvents();
            }
            catch (Exception ex)
            {
                DebugLog.Crash(_saveDir, "events", ex.ToString());
            }
            Canvas.InvalidateVisual();

            if (_showFps)
            {
                _fpsFrames++;
                _fpsElapsedMs += dt;
                if (_fpsElapsedMs >= 400)
                {
                    int fps = (int)Math.Round(_fpsFrames * 1000.0 / _fpsElapsedMs);
                    TxtFps.Text = $"{fps} FPS";
                    _fpsFrames = 0;
                    _fpsElapsedMs = 0;
                }
            }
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
                    case "fullscreen":
                        bool on = ev.GetProperty("On").GetBoolean();
                        _isFullscreen = on;
                        FullScreenRequested?.Invoke(on);
                        break;
                    case "cursor": SetCursor((int)Num(ev, "Type")); break;
                    case "quit":
                        CloseGame();
                        return;
                    case "thumbnail": SaveThumbnail(Str(ev, "Path")); break;
                    case "edit": OpenEditBox(ev); break;
                    case "font": Canvas.SetFont(Str(ev, "Name")); break;
                    case "screenshot": SaveScreenshot(Str(ev, "Dir")); break;
                    case "title":
                        string t = Str(ev, "Title");
                        TitleChanged?.Invoke(t.Length > 0 ? t : _defaultTitle);
                        break;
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
        if (PlayerTheme.IsTouch) return;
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
        if (e.Key is Key.None or Key.VolumeUp or Key.VolumeDown or Key.VolumeMute
            or Key.MediaPlayPause or Key.MediaStop or Key.MediaNextTrack or Key.MediaPreviousTrack)
            return;

        if (e.Key == Key.F11 || (e.Key is Key.Enter or Key.Return && e.KeyModifiers.HasFlag(KeyModifiers.Alt)))
        {
            _isFullscreen = !_isFullscreen;
            FullScreenRequested?.Invoke(_isFullscreen);
            e.Handled = true;
            return;
        }

        _game.Key(e.Key.ToString(), true);
        e.Handled = e.Key is not (Key.LeftAlt or Key.RightAlt or Key.F10);
    }

    private void OnKeyUp(object? sender, KeyEventArgs e) => _game?.Key(e.Key.ToString(), false);

    // --- Opening / closing games ---

    public void OpenGame(string path)
    {
        try
        {
            DisposeCurrentGame(saveTime: true);

            var game = new NativeGame();
            string title = Path.GetFileName(path.TrimEnd('/', '\\'));
            string saveDir = GameLibrary.SaveFolderFor(path);
            string settingsPath = Path.Combine(PlayerUiSettings.AppDataDir, "settings.json");

            if (GameLibrary.IsUnlockAll(path))
                game.SetUnlockAll(true);

            if (!game.Open(path, saveDir, settingsPath))
            {
                string error = NativeApi.GetLastError();
                game.Dispose();
                _library.ShowToast(string.IsNullOrEmpty(error) ? UiStrings.NoNexasFound : error);
                return;
            }

            _game = game;
            _gamePath = path;
            _saveDir = saveDir;
            _lastCoreError = "";
            DebugLog.StartSession(game, path, saveDir);
            _perf = DebugLog.Enabled ? new DebugLog.Perf(saveDir) : null;
            _sessionStart = DateTime.UtcNow;
            _fpsFrames = 0;
            _fpsElapsedMs = 0;
            _cursors.Clear();
            _audio.Attach(_game);
            Canvas.Game = _game;

            GameLibrary.RecordLaunch(path);

            // System fonts for the in-game config font list (matches まじこい.exe 0x454ad0 / 0x454b00).
            var fonts = new JsonArray();
            foreach (var name in EnumerateConfigFonts()) fonts.Add(name);
            _game.Call(new JsonObject { ["Op"] = "Fonts", ["List"] = fonts }.ToJsonString());

            LibraryHost.IsVisible = false;
            GameLayer.IsVisible = true;
            ApplyUiSettings();

            _defaultTitle = $"OpenNeXAS — {title}";
            TitleChanged?.Invoke(_defaultTitle);
            GameActiveChanged?.Invoke(true);

            HandleEvents();

            if (PlayerUiSettings.Load().StartFullscreen && !_isFullscreen)
            {
                _isFullscreen = true;
                FullScreenRequested?.Invoke(true);
            }

            Focus();
        }
        catch (Exception ex)
        {
            _library.ShowToast("Error: " + ex.Message);
            Console.Error.WriteLine(ex);
        }
    }

    public void CloseGame()
    {
        if (_game == null) return;
        string lastFolder = _gamePath;
        DisposeCurrentGame(saveTime: true);

        if (_isFullscreen)
        {
            _isFullscreen = false;
            FullScreenRequested?.Invoke(false);
        }

        EditBox.IsVisible = false;
        FpsBadge.IsVisible = false;
        GameLayer.IsVisible = false;
        LibraryHost.IsVisible = true;

        GameActiveChanged?.Invoke(false);
        TitleChanged?.Invoke("OpenNeXAS");

        _library.Refresh(lastFolder);
        _library.Focus();
    }

    private void DisposeCurrentGame(bool saveTime)
    {
        if (_game == null) return;
        if (saveTime && _gamePath.Length > 0)
        {
            long seconds = (long)Math.Max(0, (DateTime.UtcNow - _sessionStart).TotalSeconds);
            GameLibrary.AddPlayTime(_gamePath, seconds);
        }
        try { _game.Call("{\"Op\":\"SaveSettings\"}"); } catch { }
        _audio.Attach(null);
        Canvas.Game = null;
        Canvas.Cursor = Cursor.Default;
        _game.Dispose(); // saves global data
        _game = null;
        _perf = null;
    }

    public void LoadSlot(int slot) => Command(new JsonObject { ["Op"] = "LoadSlot", ["Slot"] = slot });

    /// <summary>Starts a script function directly (used by CLI --start).</summary>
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

    // --- Adding games to the library ---

    private async Task AddGameFolderAsync()
    {
        var topLevel = TopLevel.GetTopLevel(this);
        if (topLevel == null) return;
        var folders = await topLevel.StorageProvider.OpenFolderPickerAsync(new FolderPickerOpenOptions
        {
            Title = UiStrings.SelectGameFolder,
            AllowMultiple = false,
        });
        if (folders.Count == 0) return;

        var path = folders[0].TryGetLocalPath() ?? PathFromDocumentTree(folders[0].Path);
        if (string.IsNullOrEmpty(path))
        {
            _library.ShowToast(UiStrings.FolderNoLocalPath);
            return;
        }

        var added = GameLibrary.AddPath(path);
        if (added.Count == 0)
        {
            _library.ShowToast(UiStrings.NoNexasFound);
            return;
        }

        _library.Message = "";
        _library.ShowHome();
        _library.Refresh(added[0].Folder);
        _library.ShowToast(string.Format(UiStrings.AddedGames, added.Count));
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

    // Matches まじこい.exe 0x436b6f → 0x454ad0 / 0x454b00: FIXED_PITCH (lfPitchAndFamily & 1),
    // SHIFTJIS_CHARSET (0x80), TRUETYPE_FONTTYPE (4), < 30 cp932 bytes, not '@'-prefixed.
    private delegate int EnumFontFamProc(IntPtr lpelf, IntPtr lpntm, uint fontType, IntPtr lParam);

    [DllImport("user32.dll")]
    private static extern IntPtr GetDC(IntPtr hWnd);

    [DllImport("user32.dll")]
    private static extern int ReleaseDC(IntPtr hWnd, IntPtr hDC);

    [DllImport("gdi32.dll", CharSet = CharSet.Unicode)]
    private static extern int EnumFontFamiliesW(IntPtr hdc, string? lpLogfont, EnumFontFamProc lpProc, IntPtr lParam);

    private static List<string> EnumerateConfigFonts()
    {
        var result = new List<string>();
        if (OperatingSystem.IsWindows())
        {
            var seen = new HashSet<string>(StringComparer.Ordinal);
            IntPtr hdc = GetDC(IntPtr.Zero);
            if (hdc != IntPtr.Zero)
            {
                try
                {
                    EnumFontFamProc cb = (lpelf, _, fontType, _) =>
                    {
                        if ((fontType & 4u) == 0) return 1; // TRUETYPE_FONTTYPE
                        byte charSet = Marshal.ReadByte(lpelf, 23);         // LOGFONTW.lfCharSet
                        byte pitchAndFamily = Marshal.ReadByte(lpelf, 27);  // LOGFONTW.lfPitchAndFamily
                        if (charSet != 0x80 || (pitchAndFamily & 1) == 0) return 1; // SHIFTJIS_CHARSET + FIXED_PITCH
                        string? name = Marshal.PtrToStringUni(lpelf + 28, 32);
                        if (string.IsNullOrEmpty(name)) return 1;
                        int nul = name.IndexOf('\0');
                        if (nul >= 0) name = name[..nul];
                        if (name.Length == 0 || name[0] == '@') return 1;
                        int bytes = 0;
                        foreach (char ch in name) bytes += ch < 0x80 || (ch >= 0xFF61 && ch <= 0xFF9F) ? 1 : 2;
                        if (bytes >= 30) return 1;
                        if (seen.Add(name)) result.Add(name);
                        return 1;
                    };
                    EnumFontFamiliesW(hdc, null, cb, IntPtr.Zero);
                }
                finally
                {
                    ReleaseDC(IntPtr.Zero, hdc);
                }
            }
        }
        if (result.Count == 0)
            foreach (var f in FontManager.Current.SystemFonts) result.Add(f.Name);
        return result;
    }
}
