using System.Text;
using Avalonia;
using Avalonia.Animation;
using Avalonia.Automation;
using Avalonia.Controls;
using Avalonia.Controls.Presenters;
using Avalonia.Controls.Primitives;
using Avalonia.Controls.Shapes;
using Avalonia.Input;
using Avalonia.Layout;
using Avalonia.Media;
using Avalonia.Media.Imaging;
using Avalonia.Platform.Storage;
using Avalonia.Styling;
using Avalonia.Threading;
using PathShape = Avalonia.Controls.Shapes.Path;

namespace OpenNeXAS.Player.UI;

/// <summary>
/// Home screen ported from OpenShiina's LibraryView and styled with OpenNeXAS's Midnight Sky palette:
/// left navigation rail, searchable/sortable game tile grid with .exe icon hue tinting, right detail
/// card with generation tag & stats, remove/delete overlay dialog, undo toast, and integrated Settings.
/// </summary>
public sealed class LibraryView : UserControl
{
    private readonly Grid _home;
    private readonly ContentControl _page = new();
    private readonly WrapPanel _tiles = new() { Orientation = Orientation.Horizontal };
    private readonly Border _detail = new();
    private readonly ColumnDefinition _detailColumn = new(360, GridUnitType.Pixel);
    private readonly ColumnDefinition _railColumn = new(68, GridUnitType.Pixel);
    private readonly Border _rail;
    private readonly Control _wordmark;
    private readonly Button _railLibrary, _railSettings;
    private readonly TextBlock _empty;
    private readonly TextBlock _message = new() { TextWrapping = TextWrapping.Wrap, IsVisible = false };
    private readonly TextBlock _noMatch;
    private const double SearchBarHeight = 44;

    private TopLevel? _window;
    private Avalonia.Controls.Platform.IInsetsManager? _insets;
    private Thickness _safeArea;
    private readonly TextBox _search;
    private readonly Button _order = new() { CornerRadius = new CornerRadius(10), VerticalAlignment = VerticalAlignment.Stretch };
    private bool _byName = PlayerUiSettings.Load().LibraryByName;
    private readonly Panel _overlay = new() { IsVisible = false };
    private readonly Border _toast = new() { IsVisible = false };
    private DispatcherTimer? _toastTimer;

    private List<LibraryGame> _games = [];
    private string? _chosen;
    private readonly Dictionary<string, Button> _tileOf = new(StringComparer.OrdinalIgnoreCase);
    private readonly Dictionary<string, bool> _available = new(StringComparer.OrdinalIgnoreCase);
    private readonly Dictionary<string, (long Game, long Saves)> _sizes = new(StringComparer.OrdinalIgnoreCase);
    private bool _compact = PlayerTheme.IsTouch;

    public event Action<string>? Play;
    public event Action? AddRequested;
    public event Action? LanguageChanged;
    public event Action? SettingsChanged;
    /// <summary>An update was installed and the new program started: the host quits.</summary>
    public event Action? QuitForUpdate;

    public LibraryView()
    {
        this.Use(BackgroundProperty, PlayerTheme.Keys.Background);
        Styles.AddRange(PlayerTheme.CardStyles());
        Styles.Add(new Style(x => x.OfType<Button>().Class("rail").Template().OfType<ContentPresenter>().Name("PART_ContentPresenter"))
        {
            Setters = { new Setter(Animatable.TransitionsProperty, PlayerTheme.EaseBrushes()) },
        });

        _empty = new TextBlock { Text = UiStrings.NoGamesYet, TextWrapping = TextWrapping.Wrap, Margin = new Thickness(8, 16) }
            .Use(TextBlock.ForegroundProperty, PlayerTheme.Keys.InkMuted);
        _message.Use(TextBlock.ForegroundProperty, PlayerTheme.Keys.Ink);
        _noMatch = new TextBlock { Text = UiStrings.NoGamesMatch, TextWrapping = TextWrapping.Wrap, Margin = new Thickness(8, 16), IsVisible = false }
            .Use(TextBlock.ForegroundProperty, PlayerTheme.Keys.InkMuted);

        _search = new TextBox { Watermark = UiStrings.SearchGames, CornerRadius = new CornerRadius(10) };
        _search.Classes.Add("clearButton");
        AutomationProperties.SetName(_search, UiStrings.SearchGames);
        _search.TextChanged += (_, _) => ShowTiles();
        _search.KeyDown += (_, e) =>
        {
            if (e.Key == Key.Escape && !string.IsNullOrEmpty(_search.Text))
                _search.Text = "";
            else if (e.Key == Key.Enter && _games.FirstOrDefault(g => string.Equals(g.Key, _chosen, StringComparison.OrdinalIgnoreCase)) is { } chosen
                     && _tileOf.TryGetValue(chosen.Key, out var tile) && _tiles.Children.Contains(tile))
                PlayGame(chosen);
            else
                return;
            e.Handled = true;
        };

        ToolTip.SetTip(_order, UiStrings.OrderTip);
        AutomationProperties.SetName(_order, UiStrings.OrderTip);
        _order.Click += (_, _) =>
        {
            _byName = !_byName;
            var s = PlayerUiSettings.Load();
            s.LibraryByName = _byName;
            s.Save();
            ShowTiles();
        };

        AttachedToVisualTree += (_, _) =>
        {
            _window = TopLevel.GetTopLevel(this);
            _window?.AddHandler(KeyDownEvent, FindKey);
            LookOnline();
            if (_window is Window w) w.Activated += OnWindowActivated;
            if (PlayerTheme.IsTouch && _window?.InsetsManager is { } insets)
            {
                _insets = insets;
                insets.SafeAreaChanged += OnSafeAreaChanged;
                _safeArea = insets.SafeAreaPadding;
                Arrange(Bounds.Size);
            }
        };
        DetachedFromVisualTree += (_, _) =>
        {
            _window?.RemoveHandler(KeyDownEvent, FindKey);
            if (_window is Window w) w.Activated -= OnWindowActivated;
            if (_insets != null)
            {
                _insets.SafeAreaChanged -= OnSafeAreaChanged;
                _insets = null;
            }
            _window = null;
        };

        _railLibrary = RailButton(Icons.Library, UiStrings.Library, PlayerTheme.Keys.Ink);
        _railLibrary.Click += (_, _) => ShowHome();
        var add = RailButton(Icons.Add, UiStrings.AddGame, PlayerTheme.Keys.Highlight);
        add.Click += (_, _) => AddRequested?.Invoke();
        _railSettings = RailButton(Icons.Settings, UiStrings.Settings, PlayerTheme.Keys.Ink);
        _railSettings.Click += (_, _) => OpenSettings(SettingsPage.Appearance);

        var logo = PlayerTheme.LogoBadge(36);
        logo.Margin = new Thickness(0, 0, 0, 14);
        _rail = new Border
        {
            BorderThickness = new Thickness(0, 0, 1, 0),
            Child = new StackPanel
            {
                Spacing = 6,
                Margin = new Thickness(0, 12),
                Children = { logo, RailItem(_railLibrary), RailItem(add), RailItem(_railSettings) },
            },
        }.Use(Border.BackgroundProperty, PlayerTheme.Keys.Surface)
         .Use(Border.BorderBrushProperty, PlayerTheme.Keys.Border);

        var wordmark = PlayerTheme.Wordmark(26);
        wordmark.Margin = new Thickness(8, 0, 0, 10);
        _wordmark = wordmark;

        var list = new StackPanel { Children = { _tiles, _empty, _noMatch } };
        var scroll = new ScrollViewer { Content = list, HorizontalScrollBarVisibility = ScrollBarVisibility.Disabled };
        var bar = new Grid
        {
            ColumnDefinitions = new ColumnDefinitions("*,Auto"),
            ColumnSpacing = 8,
            Margin = new Thickness(5, 0, 5, 6),
            Children = { _search, At(_order, 1) },
        };
        var tiles = new Grid { RowDefinitions = new RowDefinitions("Auto,*"), Children = { bar, At(scroll, 0, 1) } };
        var messages = new ScrollViewer
        {
            MaxHeight = 180,
            Content = new StackPanel { Spacing = 8, Margin = new Thickness(0, 10, 0, 0), Children = { _message } },
        };
        var detail = new Grid { RowDefinitions = new RowDefinitions("*,Auto"), Children = { _detail, At(messages, 0, 1) } };

        _home = new Grid
        {
            ColumnDefinitions = { new ColumnDefinition(GridLength.Star), _detailColumn },
            RowDefinitions = new RowDefinitions("Auto,*"),
            Children = { _wordmark, At(tiles, 0, 1), At(detail, 1, 1) },
        };
        Grid.SetColumnSpan(_wordmark, 2);

        _page.Content = _home;
        var layout = new Grid
        {
            ColumnDefinitions = { _railColumn, new ColumnDefinition(GridLength.Star) },
            Children = { _rail, At(_page, 1) },
        };
        Content = new Grid { Children = { layout, _toast, _overlay } };

        SizeChanged += (_, e) => Arrange(e.NewSize);
        Chosen(_railLibrary, true);
        Refresh();
    }

    private void FindKey(object? sender, KeyEventArgs e)
    {
        if (e.Key != Key.F || e.KeyModifiers is not (KeyModifiers.Control or KeyModifiers.Meta) || _page.Content != _home || !IsEffectivelyVisible)
            return;
        _search.Focus();
        _search.SelectAll();
        e.Handled = true;
    }

    public bool HandleBack()
    {
        if (_overlay.IsVisible)
        {
            CloseOverlay();
            return true;
        }
        if (_page.Content != _home)
        {
            ShowHome();
            return true;
        }
        return false;
    }

    private void OnSafeAreaChanged(object? sender, Avalonia.Controls.Platform.SafeAreaChangedArgs e)
    {
        _safeArea = e.SafeAreaPadding;
        Arrange(Bounds.Size);
    }

    private void Arrange(Size size)
    {
        var safe = _safeArea;
        bool compact = PlayerTheme.IsTouch || size.Width < 720 || size.Height < 480;
        double rail = compact ? 60 : 68;
        if (size.Width < rail + safe.Left + safe.Right + 200 || size.Height < safe.Top + safe.Bottom + 100) return;

        // Rail fills behind a left cutout while its buttons stay clear; right cutout pads the page (OpenShiina pattern).
        _rail.Padding = new Thickness(safe.Left, safe.Top, 0, safe.Bottom);
        _page.Padding = new Thickness(0, safe.Top, safe.Right, safe.Bottom);
        _railColumn.Width = new GridLength(rail + safe.Left);
        double room = size.Width - rail - safe.Left - safe.Right;
        double height = size.Height - safe.Top - safe.Bottom;
        double detail = compact ? Math.Round(room * 0.52) : Math.Clamp(Math.Round(room * 0.42), 290, 480);
        _detailColumn.Width = new GridLength(detail);
        double gap = compact ? 12 : 20;
        _home.Margin = new Thickness(gap);
        _detail.Margin = new Thickness(gap / 2, 5, 0, 0);
        _wordmark.IsVisible = !compact;

        double list = room - detail - 2 * gap - 12;
        int columns = compact ? 2 : Math.Max(2, (int)(list / 148));
        double width = Math.Max(80, Math.Floor(list / columns));
        _tiles.ItemWidth = width;
        _tiles.ItemHeight = compact ? Math.Clamp(Math.Floor((height - 2 * gap - SearchBarHeight) / 2), 110, 165) : Math.Round(width * 0.92);

        if (compact != _compact)
        {
            _compact = compact;
            Choose(_games.FirstOrDefault(g => string.Equals(g.Key, _chosen, StringComparison.OrdinalIgnoreCase)));
        }
    }

    private void OnWindowActivated(object? sender, EventArgs e)
    {
        if (_page.Content != _home || !IsEffectivelyVisible) return;
        if (_games.Any(g => _available.TryGetValue(g.Key, out bool was) && was != g.Available))
            Refresh();
    }

    public void Refresh(string? selectKey = null)
    {
        if (!string.IsNullOrEmpty(selectKey)) _chosen = selectKey;
        _games = GameLibrary.Load();
        _tiles.Children.Clear();
        _tileOf.Clear();
        _available.Clear();
        foreach (var game in _games)
        {
            _available[game.Key] = game.Available;
            _tileOf[game.Key] = Tile(game);
        }
        _empty.IsVisible = _games.Count == 0;
        Choose(_games.FirstOrDefault(g => string.Equals(g.Key, _chosen, StringComparison.OrdinalIgnoreCase))
               ?? _games.FirstOrDefault(g => string.Equals(g.Folder, _chosen, StringComparison.OrdinalIgnoreCase))
               ?? _games.FirstOrDefault());
        ShowTiles();
    }

    private void ShowTiles()
    {
        _order.Content = _byName ? UiStrings.OrderByName : UiStrings.OrderRecent;
        string query = Folded(_search.Text);
        var games = _byName ? _games.OrderBy(g => g.Name, StringComparer.CurrentCultureIgnoreCase).ToList() : _games;
        var shown = games.Where(g => query.Length == 0 || Matches(g, query)).ToList();
        _tiles.Children.Clear();
        foreach (var game in shown)
            _tiles.Children.Add(_tileOf[game.Key]);
        _noMatch.IsVisible = _games.Count > 0 && shown.Count == 0;
        if (shown.Count > 0 && !shown.Any(g => string.Equals(g.Key, _chosen, StringComparison.OrdinalIgnoreCase)))
            Choose(shown[0]);
    }

    private static bool Matches(LibraryGame game, string query) =>
        Folded(game.Name).Contains(query, StringComparison.Ordinal)
        || Folded(game.PartId).Contains(query, StringComparison.Ordinal)
        || Folded(System.IO.Path.GetFileName(game.Folder)).Contains(query, StringComparison.Ordinal)
        || Folded(System.IO.Path.GetFileNameWithoutExtension(game.Exe)).Contains(query, StringComparison.Ordinal)
        || Folded(game.Generation).Contains(query, StringComparison.Ordinal);

    private static string Folded(string? text) =>
        string.IsNullOrWhiteSpace(text) ? "" : text.Trim().Normalize(NormalizationForm.FormKC).ToLowerInvariant();

    private void Choose(LibraryGame? game)
    {
        _chosen = game?.Key;
        foreach (var (key, tile) in _tileOf)
            tile.Classes.Set("chosen", string.Equals(key, _chosen, StringComparison.OrdinalIgnoreCase));
        _detail.Child = game == null ? Welcome() : Card(game);
        if (game != null)
            _ = MeasureAsync(game);
    }

    private Button Tile(LibraryGame game)
    {
        var face = new Border { CornerRadius = new CornerRadius(12), Padding = new Thickness(8), Background = PlayerTheme.Tint(null, 0) };
        var icon = IconBox(game, 56, colour => face.Background = PlayerTheme.Tint(colour, 0.22));
        icon.HorizontalAlignment = HorizontalAlignment.Center;

        var name = new TextBlock
        {
            Text = game.Name,
            FontSize = 13,
            FontWeight = FontWeight.SemiBold,
            MaxLines = 2,
            TextTrimming = TextTrimming.CharacterEllipsis,
            TextWrapping = TextWrapping.Wrap,
            TextAlignment = TextAlignment.Center,
            HorizontalAlignment = HorizontalAlignment.Center,
        }.Use(TextBlock.ForegroundProperty, PlayerTheme.Keys.Ink);

        face.Child = new StackPanel { Spacing = 8, VerticalAlignment = VerticalAlignment.Center, Children = { icon, name } };
        var tile = new Button
        {
            Margin = new Thickness(5),
            Padding = new Thickness(0),
            HorizontalAlignment = HorizontalAlignment.Stretch,
            VerticalAlignment = VerticalAlignment.Stretch,
            HorizontalContentAlignment = HorizontalAlignment.Stretch,
            VerticalContentAlignment = VerticalAlignment.Stretch,
            Opacity = game.Available ? 1 : 0.5,
            Content = face,
        };
        tile.Classes.Add("card");
        AutomationProperties.SetName(tile, game.Name);
        ToolTip.SetTip(tile, game.Folder);
        tile.Click += (_, _) => Choose(game);
        tile.DoubleTapped += (_, _) => PlayGame(game);
        return tile;
    }

    private Control Card(LibraryGame game)
    {
        bool available = game.Available;
        var face = new Border { CornerRadius = new CornerRadius(16), Padding = new Thickness(_compact ? 16 : 20), Background = PlayerTheme.Tint(null, 0) };
        double iconSize = _compact ? 68 : 88;
        var icon = IconBox(game, iconSize, colour => face.Background = PlayerTheme.Tint(colour, 0.30));

        var heading = new StackPanel { Spacing = 4, VerticalAlignment = VerticalAlignment.Center, Margin = new Thickness(14, 0, 4, 0) };
        if (game.LastPlayed != null && _games.FirstOrDefault()?.Key == game.Key)
            heading.Children.Add(new TextBlock { Text = UiStrings.Continue, FontSize = 12.5, FontWeight = FontWeight.SemiBold }
                .Use(TextBlock.ForegroundProperty, PlayerTheme.Keys.HighlightText));

        heading.Children.Add(new TextBlock
        {
            Text = game.Name,
            FontSize = _compact ? 18 : 21,
            FontWeight = FontWeight.SemiBold,
            TextWrapping = TextWrapping.Wrap,
            MaxLines = 3,
            TextTrimming = TextTrimming.CharacterEllipsis,
        }.Use(TextBlock.ForegroundProperty, PlayerTheme.Keys.Ink));

        var badges = new WrapPanel { Orientation = Orientation.Horizontal };
        if (!string.IsNullOrEmpty(game.Generation))
        {
            badges.Children.Add(new Border
            {
                CornerRadius = new CornerRadius(6),
                Padding = new Thickness(8, 2),
                Margin = new Thickness(0, 0, 6, 4),
                BorderThickness = new Thickness(1),
                Child = new TextBlock { Text = game.Generation, FontSize = 11.5, FontWeight = FontWeight.Medium }
                    .Use(TextBlock.ForegroundProperty, PlayerTheme.Keys.HighlightText),
            }.Use(Border.BackgroundProperty, PlayerTheme.Keys.SurfaceHigh)
             .Use(Border.BorderBrushProperty, PlayerTheme.Keys.Border));
        }
        var unlockBadge = new Border
        {
            CornerRadius = new CornerRadius(6),
            Padding = new Thickness(8, 2),
            Margin = new Thickness(0, 0, 0, 4),
            BorderThickness = new Thickness(1),
            IsVisible = game.UnlockAll,
            Child = new TextBlock { Text = UiStrings.UnlockAllBadge, FontSize = 11.5, FontWeight = FontWeight.SemiBold }
                .Use(TextBlock.ForegroundProperty, PlayerTheme.Keys.OnHighlight),
        }.Use(Border.BackgroundProperty, PlayerTheme.Keys.Highlight)
         .Use(Border.BorderBrushProperty, PlayerTheme.Keys.Highlight);
        badges.Children.Add(unlockBadge);
        heading.Children.Add(badges);

        var more = new Button
        {
            Content = new PathShape { Data = Icons.More, Width = 18, Stretch = Stretch.Uniform }.Use(Shape.FillProperty, PlayerTheme.Keys.Ink),
            Width = 40,
            Height = 40,
            Padding = new Thickness(0),
            CornerRadius = new CornerRadius(20),
            HorizontalContentAlignment = HorizontalAlignment.Center,
            VerticalContentAlignment = VerticalAlignment.Center,
            Background = Brushes.Transparent,
            VerticalAlignment = VerticalAlignment.Top,
        };
        AutomationProperties.SetName(more, UiStrings.More);
        ToolTip.SetTip(more, UiStrings.More);
        var menu = Menu(game);
        more.Click += (_, e) => { menu.ShowAt(more); e.Handled = true; };

        var top = new Grid { ColumnDefinitions = new ColumnDefinitions("Auto,*,Auto"), Children = { icon, At(heading, 1), At(more, 2) } };

        var facts = new StackPanel { Spacing = 4, Margin = new Thickness(0, 14, 0, 0) };
        facts.Children.Add(Fact(!available ? UiStrings.FolderGone : game.LastPlayed is { } played ? string.Format(UiStrings.PlayedWhen, Ago(played)) : UiStrings.NotPlayedYet));
        if (game.PlaySeconds > 0)
            facts.Children.Add(Fact(game.PlaySeconds < 60 ? UiStrings.PlayTimeUnderMinute : string.Format(UiStrings.PlayTime, Duration(game.PlaySeconds))));
        var size = Fact(SizeText(game));
        size.IsVisible = size.Text!.Length > 0;
        facts.Children.Add(size);
        if (!PlayerTheme.IsTouch)
            facts.Children.Add(Fact(game.Folder, trim: true));

        var play = new Border
        {
            CornerRadius = new CornerRadius(24),
            Padding = new Thickness(20, 10, 24, 10),
            HorizontalAlignment = HorizontalAlignment.Right,
            VerticalAlignment = VerticalAlignment.Bottom,
            Margin = new Thickness(0, 14, 0, 0),
            IsVisible = available,
            Child = new StackPanel
            {
                Orientation = Orientation.Horizontal,
                Spacing = 8,
                Children =
                {
                    new PathShape { Data = Icons.Play, Width = 14, Height = 16, Stretch = Stretch.Uniform, VerticalAlignment = VerticalAlignment.Center }
                        .Use(Shape.FillProperty, PlayerTheme.Keys.OnHighlight),
                    new TextBlock { Text = UiStrings.Play, FontSize = 15.5, FontWeight = FontWeight.SemiBold, VerticalAlignment = VerticalAlignment.Center }
                        .Use(TextBlock.ForegroundProperty, PlayerTheme.Keys.OnHighlight),
                },
            },
        }.Use(Border.BackgroundProperty, PlayerTheme.Keys.Highlight);

        face.Child = new Grid { RowDefinitions = new RowDefinitions("Auto,Auto,*"), Children = { top, At(facts, 0, 1), At(play, 0, 2) } };
        face.Tag = size;

        var card = new Button
        {
            Padding = new Thickness(0),
            HorizontalAlignment = HorizontalAlignment.Stretch,
            VerticalAlignment = _compact ? VerticalAlignment.Stretch : VerticalAlignment.Top,
            MinHeight = _compact ? 0 : 270,
            HorizontalContentAlignment = HorizontalAlignment.Stretch,
            VerticalContentAlignment = VerticalAlignment.Stretch,
            Opacity = available ? 1 : 0.7,
            Content = face,
        };
        card.Classes.Add("card");
        card.Classes.Add("chosen");
        AutomationProperties.SetName(card, string.Format(UiStrings.PlayGame, game.Name));
        card.ContextFlyout = menu;
        // Holding the card opens the menu, and lifting the finger from it is still a click.
        card.Click += (_, _) =>
        {
            if (!menu.IsOpen) PlayGame(game);
        };

        // Per-game non-destructive Unlock All toggle strip below the Play card.
        var unlockSwitch = new ToggleSwitch
        {
            IsChecked = game.UnlockAll,
            OnContent = UiStrings.On,
            OffContent = UiStrings.Off,
            VerticalAlignment = VerticalAlignment.Center,
            Margin = new Thickness(12, 0, 0, 0),
        };
        unlockSwitch.IsCheckedChanged += (_, _) =>
        {
            bool on = unlockSwitch.IsChecked == true;
            game.UnlockAll = on;
            unlockBadge.IsVisible = on;
            GameLibrary.SetUnlockAll(game.Key, on);
        };
        var unlockLabels = new StackPanel
        {
            Spacing = 2,
            VerticalAlignment = VerticalAlignment.Center,
            Children =
            {
                new TextBlock { Text = UiStrings.UnlockAll, FontSize = 13.5, FontWeight = FontWeight.SemiBold }
                    .Use(TextBlock.ForegroundProperty, PlayerTheme.Keys.Ink),
                new TextBlock { Text = UiStrings.UnlockAllHelp, FontSize = 11.5, TextWrapping = TextWrapping.Wrap }
                    .Use(TextBlock.ForegroundProperty, PlayerTheme.Keys.InkMuted),
            },
        };
        var unlockBar = new Border
        {
            CornerRadius = new CornerRadius(14),
            Padding = new Thickness(16, 12),
            Margin = new Thickness(0, 10, 0, 0),
            BorderThickness = new Thickness(1),
            IsVisible = available,
            Child = new Grid
            {
                ColumnDefinitions = new ColumnDefinitions("*,Auto"),
                Children = { unlockLabels, At(unlockSwitch, 1) },
            },
        }.Use(Border.BackgroundProperty, PlayerTheme.Keys.Surface)
         .Use(Border.BorderBrushProperty, PlayerTheme.Keys.Border);

        var panel = new StackPanel { Children = { card, unlockBar }, Tag = size };
        return panel;
    }

    private Control Welcome()
    {
        var add = new Button { Content = UiStrings.AddGame, HorizontalAlignment = HorizontalAlignment.Left };
        add.Classes.Add("accent");
        add.Click += (_, _) => AddRequested?.Invoke();
        return new Border
        {
            CornerRadius = new CornerRadius(16),
            Padding = new Thickness(20),
            BorderThickness = new Thickness(1),
            VerticalAlignment = VerticalAlignment.Top,
            Child = new StackPanel
            {
                Spacing = 12,
                Children =
                {
                    PlayerTheme.Wordmark(24),
                    new TextBlock { Text = UiStrings.WelcomeText, TextWrapping = TextWrapping.Wrap }
                        .Use(TextBlock.ForegroundProperty, PlayerTheme.Keys.InkMuted),
                    add,
                },
            },
        }.Use(Border.BackgroundProperty, PlayerTheme.Keys.Surface)
         .Use(Border.BorderBrushProperty, PlayerTheme.Keys.Border);
    }

    private void PlayGame(LibraryGame game)
    {
        if (game.Available)
        {
            Message = "";
            Play?.Invoke(game.Key);
        }
        else
        {
            if (_available.TryGetValue(game.Key, out bool was) && was)
                Refresh();
            Message = string.Format(UiStrings.FolderGoneMessage, game.Name, game.Folder);
        }
    }

    private MenuFlyout Menu(LibraryGame game)
    {
        var menu = new MenuFlyout();
        var saves = new MenuItem { Header = UiStrings.OpenSaveFolder };
        saves.Click += async (_, _) => await OpenFolderAsync(game.SaveFolder);
        menu.Items.Add(saves);
        if (!PlayerTheme.IsTouch)
        {
            var folder = new MenuItem { Header = UiStrings.OpenGameFolder, IsEnabled = game.Available };
            folder.Click += async (_, _) => await OpenFolderAsync(game.Folder);
            menu.Items.Add(folder);
        }
        menu.Items.Add(new Separator());
        var remove = new MenuItem { Header = UiStrings.RemoveMenu }.Use(MenuItem.ForegroundProperty, PlayerTheme.Keys.Danger);
        remove.Click += (_, _) => ShowRemove(game);
        menu.Items.Add(remove);
        return menu;
    }

    private async Task MeasureAsync(LibraryGame game)
    {
        var sizes = await Task.Run(() =>
        {
            long folder = game.Available ? GameLibrary.FolderBytes(game.Folder) : 0;
            long saves = GameLibrary.FolderBytes(game.SaveFolder);
            if (game.Available && folder != game.Bytes)
                GameLibrary.SetBytes(game.Key, folder);
            return (folder, saves);
        });
        _sizes[game.Key] = sizes;
        if (string.Equals(_chosen, game.Key, StringComparison.OrdinalIgnoreCase) && _detail.Child?.Tag is TextBlock size)
        {
            size.Text = SizeText(game);
            size.IsVisible = size.Text.Length > 0;
        }
    }

    private string SizeText(LibraryGame game)
    {
        (long Game, long Saves)? known = _sizes.TryGetValue(game.Key, out var sizes) ? sizes : null;
        if (!game.Available)
            return known is { } k && k.Saves > 0 ? string.Format(UiStrings.SavesOnly, Bytes(k.Saves)) : "";
        long? folder = known?.Game ?? game.Bytes;
        if (folder == null) return UiStrings.Measuring;
        return known is { } m ? $"{Bytes(folder.Value)} · {Saves(m.Saves)}" : Bytes(folder.Value);
    }

    private void ShowRemove(LibraryGame game)
    {
        var sizes = _sizes.TryGetValue(game.Key, out var s) ? s : (Game: game.Bytes ?? 0, Saves: 0L);
        var listOnly = new RadioButton { Content = UiStrings.RemoveListOnly, GroupName = "remove", IsChecked = true };
        var delete = new RadioButton
        {
            Content = sizes.Game > 0 ? string.Format(UiStrings.RemoveDeleteFrees, Bytes(sizes.Game)) : UiStrings.RemoveDelete,
            GroupName = "remove",
            IsVisible = game.Available,
        };
        var path = new TextBlock { Text = game.Folder, TextWrapping = TextWrapping.Wrap, FontSize = 12, Margin = new Thickness(28, 0, 0, 0), IsVisible = false }
            .Use(TextBlock.ForegroundProperty, PlayerTheme.Keys.InkMuted);
        var saves = new CheckBox
        {
            Content = sizes.Saves > 0 ? string.Format(UiStrings.RemoveSavesSize, Bytes(sizes.Saves)) : UiStrings.RemoveSaves,
            Margin = new Thickness(28, 0, 0, 0),
            IsVisible = false,
        };
        var cancel = new Button { Content = UiStrings.Cancel };
        var go = new Button { Content = UiStrings.Remove };
        go.Classes.Add("accent");

        void Update()
        {
            bool deleting = delete.IsChecked == true;
            path.IsVisible = saves.IsVisible = deleting;
            go.Content = !deleting ? UiStrings.Remove : sizes.Game > 0 ? string.Format(UiStrings.DeleteSize, Bytes(sizes.Game)) : UiStrings.Delete;
        }
        listOnly.IsCheckedChanged += (_, _) => Update();
        delete.IsCheckedChanged += (_, _) => Update();
        cancel.Click += (_, _) => CloseOverlay();
        go.Click += async (_, _) =>
        {
            bool deleting = delete.IsChecked == true, withSaves = saves.IsChecked == true;
            CloseOverlay();
            if (!deleting)
            {
                GameLibrary.Remove(game.Key);
                Refresh();
                ShowToast(string.Format(UiStrings.Removed, game.Name), () =>
                {
                    GameLibrary.Restore(game);
                    Refresh(game.Key);
                });
                return;
            }
            Message = string.Format(UiStrings.Deleting, game.Name);
            string? error = await Task.Run(() => GameLibrary.Delete(game, withSaves));
            Message = error ?? "";
            Refresh();
            if (error == null)
                ShowToast(sizes.Game > 0 ? string.Format(UiStrings.DeletedFreed, game.Name, Bytes(sizes.Game)) : string.Format(UiStrings.Deleted, game.Name), null);
        };

        var buttons = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, HorizontalAlignment = HorizontalAlignment.Right, Margin = new Thickness(0, 6, 0, 0), Children = { cancel, go } };
        var dialog = new Border
        {
            CornerRadius = new CornerRadius(16),
            BorderThickness = new Thickness(1),
            Padding = new Thickness(20),
            MaxWidth = 520,
            Margin = new Thickness(16),
            HorizontalAlignment = HorizontalAlignment.Center,
            VerticalAlignment = VerticalAlignment.Center,
            Child = new StackPanel
            {
                Spacing = 10,
                Children =
                {
                    new TextBlock { Text = string.Format(UiStrings.RemoveTitle, game.Name), FontSize = 18, FontWeight = FontWeight.SemiBold, TextWrapping = TextWrapping.Wrap }
                        .Use(TextBlock.ForegroundProperty, PlayerTheme.Keys.Ink),
                    listOnly, delete, path, saves, buttons,
                },
            },
        }.Use(Border.BackgroundProperty, PlayerTheme.Keys.Surface)
         .Use(Border.BorderBrushProperty, PlayerTheme.Keys.Border);

        ShowOverlay(dialog);
    }

    private void ShowOverlay(Control dialog)
    {
        var shade = new Border { Background = new SolidColorBrush(Color.FromArgb(0x99, 0, 0, 0)) };
        shade.PointerPressed += (_, _) => CloseOverlay();
        _overlay.Children.Clear();
        _overlay.Children.Add(shade);
        _overlay.Children.Add(new ScrollViewer { Content = dialog, VerticalAlignment = VerticalAlignment.Center });
        _overlay.IsVisible = true;
    }

    private void CloseOverlay()
    {
        _overlay.IsVisible = false;
        _overlay.Children.Clear();
    }

    public void ShowToast(string text, Action? undo = null)
    {
        var row = new StackPanel
        {
            Orientation = Orientation.Horizontal,
            Spacing = 16,
            Children =
            {
                new TextBlock { Text = text, VerticalAlignment = VerticalAlignment.Center, TextWrapping = TextWrapping.Wrap, MaxWidth = 420 }
                    .Use(TextBlock.ForegroundProperty, PlayerTheme.Keys.Ink),
            },
        };
        if (undo != null)
        {
            var button = new Button { Content = UiStrings.Undo, Background = Brushes.Transparent }
                .Use(ForegroundProperty, PlayerTheme.Keys.HighlightText);
            button.Click += (_, _) => { _toast.IsVisible = false; undo(); };
            row.Children.Add(button);
        }
        _toast.Child = row;
        _toast.CornerRadius = new CornerRadius(12);
        _toast.BorderThickness = new Thickness(1);
        _toast.Padding = new Thickness(16, 8);
        _toast.Margin = new Thickness(16);
        _toast.HorizontalAlignment = HorizontalAlignment.Center;
        _toast.VerticalAlignment = VerticalAlignment.Bottom;
        _toast.Use(Border.BackgroundProperty, PlayerTheme.Keys.SurfaceHigh)
              .Use(Border.BorderBrushProperty, PlayerTheme.Keys.Border);
        _toast.IsVisible = true;
        _toastTimer?.Stop();
        _toastTimer = new DispatcherTimer { Interval = TimeSpan.FromSeconds(5) };
        _toastTimer.Tick += (_, _) => { _toastTimer?.Stop(); _toast.IsVisible = false; };
        _toastTimer.Start();
    }

    public void OpenSettings(SettingsPage page)
    {
        if (_page.Content is SettingsView) return;
        var settings = new SettingsView();
        settings.Closed += ShowHome;
        settings.LanguageChanged += () => LanguageChanged?.Invoke();
        settings.SettingsChanged += () => SettingsChanged?.Invoke();
        settings.Show(page);
        _page.Content = settings;
        Chosen(_railLibrary, false);
        Chosen(_railSettings, true);
        settings.Focusable = true;
        settings.Focus();
    }

    public void ShowHome()
    {
        if (_page.Content == _home) return;
        _page.Content = _home;
        Chosen(_railLibrary, true);
        Chosen(_railSettings, false);
        Refresh();
        Focus();
    }

    public bool CloseSettings()
    {
        if (_page.Content is not SettingsView settings) return false;
        settings.Close();
        return true;
    }

    public string Message
    {
        get => _message.Text ?? "";
        set { _message.Text = value; _message.IsVisible = value.Length > 0; }
    }

    private static Border IconBox(LibraryGame game, double size, Action<Color?> colour)
    {
        string letter = game.Name.Length > 0 ? game.Name[..1].ToUpperInvariant() : "?";
        var box = new Border
        {
            Width = size,
            Height = size,
            VerticalAlignment = VerticalAlignment.Center,
            Child = new Border
            {
                CornerRadius = new CornerRadius(size / 6),
                Child = new TextBlock
                {
                    Text = letter,
                    FontSize = size * 0.45,
                    FontWeight = FontWeight.Bold,
                    HorizontalAlignment = HorizontalAlignment.Center,
                    VerticalAlignment = VerticalAlignment.Center,
                }.Use(TextBlock.ForegroundProperty, PlayerTheme.Keys.HighlightText),
            }.Use(Border.BackgroundProperty, PlayerTheme.Keys.SurfaceHigh),
        };
        var task = GameIcons.Of(game.Available ? game.Exe : null);
        if (task.IsCompletedSuccessfully) Show(task.Result);
        else _ = ShowAsync();
        return box;

        async Task ShowAsync()
        {
            var res = await task;
            Dispatcher.UIThread.Post(() => Show(res));
        }

        void Show((Bitmap? Icon, Color? Colour) read)
        {
            if (read.Icon == null) return;
            box.Child = new Image { Source = read.Icon, Width = size, Height = size };
            colour(read.Colour);
        }
    }

    private static Button RailButton(Geometry icon, string name, string ink)
    {
        var button = new Button
        {
            Width = 48,
            Height = 48,
            Padding = new Thickness(12),
            CornerRadius = new CornerRadius(12),
            Background = Brushes.Transparent,
            HorizontalAlignment = HorizontalAlignment.Center,
            Content = new PathShape { Data = icon, Stretch = Stretch.Uniform }.Use(Shape.FillProperty, ink),
        };
        button.Classes.Add("rail");
        AutomationProperties.SetName(button, name);
        ToolTip.SetTip(button, name);
        return button;
    }

    private static Panel RailItem(Button button)
    {
        var mark = new Border
        {
            Width = 3,
            Height = 24,
            CornerRadius = new CornerRadius(0, 2, 2, 0),
            IsVisible = false,
            IsHitTestVisible = false,
            HorizontalAlignment = HorizontalAlignment.Left,
            VerticalAlignment = VerticalAlignment.Center,
        }.Use(Border.BackgroundProperty, PlayerTheme.Keys.Highlight);
        button.Tag = mark;
        return new Panel { Children = { button, mark } };
    }

    private static void Chosen(Button button, bool chosen)
    {
        if (chosen) button.Use(BackgroundProperty, PlayerTheme.Keys.SurfaceHigh);
        else button.Background = Brushes.Transparent;
        if (button.Tag is Control mark) mark.IsVisible = chosen;
    }

    private static TextBlock Fact(string text, bool trim = false) =>
        new TextBlock
        {
            Text = text,
            FontSize = 13,
            TextTrimming = trim ? TextTrimming.LeadingCharacterEllipsis : TextTrimming.None,
            TextWrapping = trim ? TextWrapping.NoWrap : TextWrapping.Wrap,
        }.Use(TextBlock.ForegroundProperty, PlayerTheme.Keys.InkMuted);

    private static T At<T>(T control, int column, int row = 0) where T : Control
    {
        Grid.SetColumn(control, column);
        Grid.SetRow(control, row);
        return control;
    }

    private static string Ago(DateTime when)
    {
        var past = DateTime.Now - when;
        if (past < TimeSpan.FromMinutes(1)) return UiStrings.AgoJustNow;
        if (past < TimeSpan.FromHours(1)) return past.Minutes == 1 ? UiStrings.AgoMinute : string.Format(UiStrings.AgoMinutes, past.Minutes);
        if (when.Date == DateTime.Today) return (int)past.TotalHours == 1 ? UiStrings.AgoHour : string.Format(UiStrings.AgoHours, (int)past.TotalHours);
        int days = (DateTime.Today - when.Date).Days;
        return days == 1 ? UiStrings.AgoYesterday : days < 7 ? string.Format(UiStrings.AgoDays, days) : string.Format(UiStrings.AgoDate, when.ToString("yyyy-MM-dd"));
    }

    private static string Duration(long seconds)
    {
        long minutes = seconds / 60, hours = minutes / 60;
        return hours == 0 ? string.Format(UiStrings.DurationMinutes, minutes)
            : minutes % 60 == 0 ? string.Format(UiStrings.DurationHours, hours) : string.Format(UiStrings.DurationHoursMinutes, hours, minutes % 60);
    }

    private static string Saves(long bytes) => bytes > 0 ? string.Format(UiStrings.SavesSize, Bytes(bytes)) : UiStrings.NoSavesYet;

    // ---- A newer release (AppUpdater, as OpenShiina tells it)

    private static bool s_lookedOnline;

    /// <summary>Once a run: the files an update left removed, a newer release told.</summary>
    private void LookOnline()
    {
        if (s_lookedOnline || !PlayerUiSettings.Load().CheckGitHub)
            return;
        s_lookedOnline = true;
        AppUpdater.CleanUp();
        _ = TellReleaseAsync();
    }

    private async Task TellReleaseAsync()
    {
        var release = await AppUpdater.CheckAsync();
        if (release == null || release.Version == PlayerUiSettings.Load().SkippedRelease)
            return;
        var notes = new TextBlock { Text = Shorter(release.Notes), TextWrapping = TextWrapping.Wrap, FontSize = 13 }.Use(TextBlock.ForegroundProperty, PlayerTheme.Keys.Ink);
        var status = new TextBlock { TextWrapping = TextWrapping.Wrap, IsVisible = false }.Use(TextBlock.ForegroundProperty, PlayerTheme.Keys.Ink);
        var skip = new Button { Content = UiStrings.UpdateSkip };
        var later = new Button { Content = UiStrings.UpdateLater };
        var update = new Button { Content = string.Format(UiStrings.UpdateNow, Bytes(release.PackageSize)) };
        update.Classes.Add("accent");
        skip.Click += (_, _) =>
        {
            var settings = PlayerUiSettings.Load();
            settings.SkippedRelease = release.Version;
            settings.Save();
            CloseOverlay();
        };
        later.Click += (_, _) => CloseOverlay();
        update.Click += async (_, _) =>
        {
            update.IsEnabled = later.IsEnabled = skip.IsEnabled = false;
            status.IsVisible = true;
            status.Text = string.Format(UiStrings.UpdateDownloading, Bytes(0), Bytes(release.PackageSize));
            var progress = new Progress<long>(n => status.Text = string.Format(UiStrings.UpdateDownloading, Bytes(n), Bytes(release.PackageSize)));
            bool installed;
            try
            {
                installed = await AppUpdater.InstallAsync(release, progress);
            }
            catch (Exception e) when (e is HttpRequestException or TaskCanceledException or IOException or InvalidDataException or UnauthorizedAccessException)
            {
                status.Text = string.Format(UiStrings.UpdateFailed, e.Message);
                update.IsEnabled = later.IsEnabled = skip.IsEnabled = true;
                return;
            }
            if (installed)
            {
                CloseOverlay();
                if (AppUpdater.InstallPackage == null)
                    QuitForUpdate?.Invoke();
                return;
            }
            // Android: installing from OpenNeXAS is to be allowed first (its settings page opened)
            if (AppUpdater.InstallPackage != null)
            {
                status.Text = UiStrings.UpdateAllowInstall;
                update.IsEnabled = later.IsEnabled = skip.IsEnabled = true;
                return;
            }
            // (a folder the player may not write in: the release's page)
            status.Text = UiStrings.UpdateByHand;
            if (TopLevel.GetTopLevel(this)?.Launcher is { } launcher)
                await launcher.LaunchUriAsync(new Uri(release.Page));
            later.IsEnabled = true;
        };
        var buttons = new WrapPanel { HorizontalAlignment = HorizontalAlignment.Right, Margin = new Thickness(0, 6, 0, 0), Children = { skip, later, update } };
        foreach (var b in buttons.Children)
            b.Margin = new Thickness(8, 0, 0, 8);
        var dialog = new Border
        {
            CornerRadius = new CornerRadius(16), BorderThickness = new Thickness(1), Padding = new Thickness(20),
            MaxWidth = 560, Margin = new Thickness(16),
            HorizontalAlignment = HorizontalAlignment.Center, VerticalAlignment = VerticalAlignment.Center,
            Child = new StackPanel
            {
                Spacing = 12,
                Children =
                {
                    new TextBlock { Text = string.Format(UiStrings.UpdateTitle, release.Version), FontSize = 18, FontWeight = FontWeight.SemiBold, TextWrapping = TextWrapping.Wrap }
                        .Use(TextBlock.ForegroundProperty, PlayerTheme.Keys.Ink),
                    new TextBlock { Text = string.Format(UiStrings.UpdateYouHave, AppVersion.Text), TextWrapping = TextWrapping.Wrap, FontSize = 13 }
                        .Use(TextBlock.ForegroundProperty, PlayerTheme.Keys.InkMuted),
                    new ScrollViewer { MaxHeight = 260, Content = notes },
                    status, buttons,
                },
            },
        }.Use(Border.BackgroundProperty, PlayerTheme.Keys.Surface).Use(Border.BorderBrushProperty, PlayerTheme.Keys.Border);
        ShowOverlay(dialog);
    }

    /// <summary>A release's notes for the dialog: the Markdown's marks left out, at most 30 lines.</summary>
    private static string Shorter(string notes)
    {
        var lines = notes.Replace("\r", "").Split('\n')
            .Select(l => l.Replace("**", "").Replace("`", "").TrimEnd())
            .Select(l => l.StartsWith("## ", StringComparison.Ordinal) ? l[3..] : l.StartsWith("- ", StringComparison.Ordinal) ? "• " + l[2..] : l)
            .ToList();
        return string.Join('\n', lines.Take(30)) + (lines.Count > 30 ? "\n…" : "");
    }

    private static string Bytes(long bytes)
    {
        string[] units = ["", "KB", "MB", "GB", "TB"];
        double value = bytes;
        int unit = 0;
        while (value >= 1024 && unit < units.Length - 1) { value /= 1024; unit++; }
        return unit == 0 ? string.Format(UiStrings.SizeBytes, bytes) : value >= 100 ? $"{value:F0} {units[unit]}" : $"{value:0.#} {units[unit]}";
    }

    private async Task OpenFolderAsync(string path)
    {
        try
        {
            await PlayerData.OpenFolderAsync(this, path);
        }
        catch (Exception ex)
        {
            Message = string.Format(UiStrings.CouldNotOpen, path, ex.Message);
        }
    }

    private static class Icons
    {
        public static readonly Geometry Library = Geometry.Parse("M3,4 H7 V20 H3 Z M9,4 H13 V20 H9 Z M15.2,4.9 L19,3.9 L23,19.4 L19.2,20.4 Z");
        public static readonly Geometry Add = Geometry.Parse("M11,4 H13 V11 H20 V13 H13 V20 H11 V13 H4 V11 H11 Z");
        public static readonly Geometry Settings = Geometry.Parse(
            "M3,6 H21 V7.5 H3 Z M3,11.25 H21 V12.75 H3 Z M3,16.5 H21 V18 H3 Z M6,4.5 H10 V9 H6 Z M14,9.75 H18 V14.25 H14 Z M8,15 H12 V19.5 H8 Z");
        public static readonly Geometry Play = Geometry.Parse("M6,3 L21,12 L6,21 Z");
        public static readonly Geometry More = Geometry.Parse("M3,12 A2,2 0 1 1 7,12 A2,2 0 1 1 3,12 Z M10,12 A2,2 0 1 1 14,12 A2,2 0 1 1 10,12 Z M17,12 A2,2 0 1 1 21,12 A2,2 0 1 1 17,12 Z");
    }
}
