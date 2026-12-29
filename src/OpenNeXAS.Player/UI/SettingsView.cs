using Avalonia;
using Avalonia.Animation;
using Avalonia.Automation;
using Avalonia.Controls;
using Avalonia.Controls.Presenters;
using Avalonia.Controls.Primitives;
using Avalonia.Input;
using Avalonia.Layout;
using Avalonia.Markup.Xaml.MarkupExtensions;
using Avalonia.Media;
using Avalonia.Platform.Storage;
using Avalonia.Styling;

namespace OpenNeXAS.Player.UI;

/// <summary>
/// OpenShiina-style Settings screen with section list on the left and grouped cards on the right.
/// </summary>
public sealed class SettingsView : UserControl
{
    private readonly PlayerUiSettings _settings = PlayerUiSettings.Load();
    private readonly ListBox _pages = new() { Background = Brushes.Transparent };
    private readonly TransitioningContentControl _page = new() { PageTransition = new CrossFade(TimeSpan.FromMilliseconds(120)) };
    private readonly ScrollViewer _scroll = new() { HorizontalScrollBarVisibility = ScrollBarVisibility.Disabled };
    private readonly ColumnDefinition _pagesColumn = new(200, GridUnitType.Pixel);
    private readonly StackPanel _header;
    private readonly TextBlock _title;

    private const double Wide = 230;

    public event Action? Closed;
    public event Action? LanguageChanged;
    public event Action? SettingsChanged;

    public SettingsView()
    {
        this.Use(BackgroundProperty, PlayerTheme.Keys.Background);
        Styles.AddRange(PlayerTheme.CardStyles());
        Styles.AddRange(PageListStyles());

        var back = new Button { Content = UiStrings.BackToLibrary, VerticalAlignment = VerticalAlignment.Center };
        back.Click += (_, _) => Close();

        _title = new TextBlock
        {
            Text = UiStrings.Settings,
            FontSize = 26,
            FontWeight = FontWeight.Bold,
            VerticalAlignment = VerticalAlignment.Center,
        }.Use(TextBlock.ForegroundProperty, PlayerTheme.Keys.Ink);

        var note = new TextBlock
        {
            Text = UiStrings.SettingsNote,
            FontSize = 12,
            VerticalAlignment = VerticalAlignment.Center,
            TextWrapping = TextWrapping.Wrap,
        }.Use(TextBlock.ForegroundProperty, PlayerTheme.Keys.InkMuted);

        _header = new StackPanel
        {
            Orientation = Orientation.Horizontal,
            Spacing = 16,
            Margin = new Thickness(24, 20, 24, 12),
            Children = { back, _title, note },
        };

        foreach (var page in Enum.GetValues<SettingsPage>())
        {
            var item = new ListBoxItem { Content = PageName(page) };
            item.Classes.Add("page");
            _pages.Items.Add(item);
        }
        _pages.SelectionChanged += (_, _) => ShowPage();
        _scroll.Content = _page;

        var body = new Grid { ColumnDefinitions = { _pagesColumn, new ColumnDefinition(GridLength.Star) } };
        _pages.Margin = new Thickness(16, 0, 8, 16);
        body.Children.Add(_pages);
        body.Children.Add(_scroll);
        Grid.SetColumn(_scroll, 1);

        var layout = new DockPanel { Children = { _header, body } };
        DockPanel.SetDock(_header, Dock.Top);
        Content = layout;

        SizeChanged += (_, e) =>
        {
            bool compact = e.NewSize.Width < 720 || e.NewSize.Height < 480;
            _pagesColumn.Width = new GridLength(compact ? 148 : 200);
            _header.Margin = compact ? new Thickness(16, 8, 16, 6) : new Thickness(24, 20, 24, 12);
            _title.FontSize = compact ? 20 : 26;
            note.IsVisible = e.NewSize.Width >= 560;
        };

        KeyDown += (_, e) =>
        {
            if (e.Key == Key.Escape)
            {
                Close();
                e.Handled = true;
            }
        };

        _pages.SelectedIndex = 0;
    }

    public void Close() => Closed?.Invoke();
    public void Show(SettingsPage page) => _pages.SelectedIndex = (int)page;

    private static string PageName(SettingsPage page) => page switch
    {
        SettingsPage.Appearance => UiStrings.PageAppearance,
        SettingsPage.Graphics => UiStrings.PageGraphics,
        SettingsPage.Controls => UiStrings.PageControls,
        _ => UiStrings.PageStorage,
    };

    private void ShowPage()
    {
        if (_pages.SelectedIndex < 0) return;
        var page = (SettingsPage)_pages.SelectedIndex;
        List<Control> groups = page switch
        {
            SettingsPage.Appearance => AppearanceGroups(),
            SettingsPage.Graphics => GraphicsGroups(),
            SettingsPage.Controls => ControlsGroups(),
            _ => StorageGroups(),
        };

        var content = new StackPanel { Spacing = 20, Margin = new Thickness(8, 0, 24, 24) };
        content.Children.AddRange(groups);
        _page.Content = new Grid
        {
            ColumnDefinitions = { new ColumnDefinition(GridLength.Star) { MaxWidth = 800 } },
            Children = { content },
        };
        _scroll.Offset = default;
    }

    private List<Control> AppearanceGroups()
    {
        var samples = new WrapPanel { Orientation = Orientation.Horizontal };
        var buttons = new List<(AppTheme Theme, Button Button)>();

        foreach (var (theme, label, help) in PlayerTheme.Choices)
        {
            var colours = PlayerTheme.Sample(theme);
            var picture = new Border
            {
                Height = 64,
                CornerRadius = new CornerRadius(8),
                Background = new SolidColorBrush(colours.Background),
                Padding = new Thickness(10),
                Child = new Grid
                {
                    ColumnDefinitions = new ColumnDefinitions("*,Auto"),
                    Children =
                    {
                        new Border
                        {
                            CornerRadius = new CornerRadius(6),
                            Background = new SolidColorBrush(colours.Surface),
                            Padding = new Thickness(8, 4),
                            HorizontalAlignment = HorizontalAlignment.Left,
                            VerticalAlignment = VerticalAlignment.Center,
                            Child = new TextBlock
                            {
                                Text = "Aa",
                                FontWeight = FontWeight.Bold,
                                FontSize = 18,
                                Foreground = new SolidColorBrush(colours.Ink),
                            },
                        },
                        At(new StackPanel
                        {
                            Spacing = 6,
                            VerticalAlignment = VerticalAlignment.Center,
                            Children =
                            {
                                new Border { Width = 36, Height = 12, CornerRadius = new CornerRadius(6), Background = new SolidColorBrush(colours.Accent) },
                                new Border { Width = 36, Height = 4, CornerRadius = new CornerRadius(2), Background = new SolidColorBrush(colours.Highlight) },
                            },
                        }, 1),
                    },
                },
            };

            if (theme == AppTheme.System)
            {
                Color light = PlayerTheme.Sample(AppTheme.White).Background;
                Color dark = PlayerTheme.Sample(AppTheme.Graphite).Background;
                picture.Background = new LinearGradientBrush
                {
                    StartPoint = new RelativePoint(0, 0, RelativeUnit.Relative),
                    EndPoint = new RelativePoint(1, 0, RelativeUnit.Relative),
                    GradientStops =
                    {
                        new GradientStop(light, 0), new GradientStop(light, 0.5),
                        new GradientStop(dark, 0.5), new GradientStop(dark, 1),
                    },
                };
            }

            var button = ChoiceCard(label, help, picture, 160);
            button.Click += (_, _) =>
            {
                if (_settings.Theme != theme)
                {
                    _settings.Theme = theme;
                    _settings.Save();
                    if (Application.Current is { } app)
                        PlayerTheme.Apply(app, theme);
                    SettingsChanged?.Invoke();
                }
                foreach (var (other, b) in buttons)
                    b.Classes.Set("chosen", other == theme);
            };
            button.Classes.Set("chosen", _settings.Theme == theme);
            buttons.Add((theme, button));
            samples.Children.Add(button);
        }

        var lang = Choice(UiStrings.Languages, _settings.Language, code =>
        {
            if (code == _settings.Language) return;
            _settings.Language = code;
            _settings.Save();
            UiStrings.Apply(code);
            LanguageChanged?.Invoke();
        });

        return
        [
            Group(UiStrings.GroupTheme, samples),
            Group(UiStrings.GroupLanguage, Row(UiStrings.Language, UiStrings.LanguageHelp, lang)),
        ];
    }

    private List<Control> GraphicsGroups()
    {
        var scaling = Choice(
            [(false, UiStrings.ScalingUniform), (true, UiStrings.ScalingFill)],
            _settings.StretchFill,
            v => { _settings.StretchFill = v; _settings.Save(); SettingsChanged?.Invoke(); });

        var filtering = Choice(
            [(false, UiStrings.FilteringSmooth), (true, UiStrings.FilteringCrisp)],
            _settings.CrispPixels,
            v => { _settings.CrispPixels = v; _settings.Save(); SettingsChanged?.Invoke(); });

        var fullscreen = Toggle(_settings.StartFullscreen,
            v => { _settings.StartFullscreen = v; _settings.Save(); SettingsChanged?.Invoke(); });

        var pacing = Choice(
            [(FramePacing.Game, UiStrings.PaceGame), (FramePacing.Display, UiStrings.PaceDisplay)],
            _settings.FramePacing,
            v => { _settings.FramePacing = v; _settings.Save(); SettingsChanged?.Invoke(); });

        var fps = Toggle(_settings.ShowFps,
            v => { _settings.ShowFps = v; _settings.Save(); SettingsChanged?.Invoke(); });

        var rows = new List<Control>
        {
            Row(UiStrings.Scaling, UiStrings.ScalingHelp, scaling),
            Row(UiStrings.Filtering, UiStrings.FilteringHelp, filtering),
        };
        // A phone's game is always full screen (and has no Alt+Enter / F11).
        if (!PlayerTheme.IsTouch)
            rows.Add(Row(UiStrings.StartFullscreen, UiStrings.StartFullscreenHelp, fullscreen));
        rows.Add(Row(UiStrings.FrameRate, UiStrings.FrameRateHelp, pacing));
        rows.Add(Row(UiStrings.ShowFps, UiStrings.ShowFpsHelp, fps));
        return [Group(UiStrings.GroupDisplay, rows.ToArray())];
    }

    private List<Control> ControlsGroups()
    {
        // Phones and tablets: the touch bar, not the keyboard.
        if (!PlayerTheme.IsTouch) return [Group(UiStrings.GroupShortcuts, KeyRows(UiStrings.Shortcuts))];
        var mode = Choice(
            [(false, UiStrings.TouchDirect), (true, UiStrings.TouchTouchpad)],
            _settings.Touchpad,
            v => { _settings.Touchpad = v; _settings.Save(); SettingsChanged?.Invoke(); });
        var speed = Choice(
            [(1.0, "1x"), (1.5, "1.5x"), (2.0, "2x"), (3.0, "3x")],
            _settings.TouchpadSpeed,
            v => { _settings.TouchpadSpeed = v; _settings.Save(); SettingsChanged?.Invoke(); });
        return
        [
            Group(UiStrings.TouchMode, Row(UiStrings.TouchMode, UiStrings.TouchModeHelp, mode), Row(UiStrings.TouchpadSpeed, UiStrings.TouchpadSpeedHelp, speed)),
            Group(UiStrings.GroupTouch, KeyRows(UiStrings.TouchControls)),
            Group(UiStrings.GroupTouchpad, KeyRows(UiStrings.TouchpadControls)),
        ];
    }

    private static Control[] KeyRows(IReadOnlyList<(string Key, string Desc)> list)
    {
        var rows = new List<Control>();
        foreach (var (key, desc) in list)
        {
            var badge = new Border
            {
                CornerRadius = new CornerRadius(6),
                Padding = new Thickness(10, 4),
                BorderThickness = new Thickness(1),
                Child = new TextBlock { Text = key, FontSize = 12.5, FontWeight = FontWeight.SemiBold }
                    .Use(TextBlock.ForegroundProperty, PlayerTheme.Keys.HighlightText),
            }.Use(Border.BackgroundProperty, PlayerTheme.Keys.SurfaceHigh)
             .Use(Border.BorderBrushProperty, PlayerTheme.Keys.Border);

            rows.Add(Row(desc, null, badge));
        }
        return rows.ToArray();
    }

    private List<Control> StorageGroups()
    {
        var open = new Button { Content = UiStrings.OpenFolder };
        open.Click += async (_, _) =>
        {
            try
            {
                await PlayerData.OpenFolderAsync(this, PlayerUiSettings.AppDataDir);
            }
            catch { }
        };

        var github = Toggle(_settings.CheckGitHub, v => { _settings.CheckGitHub = v; _settings.Save(); });
        var debug = Toggle(_settings.DebugLogs, v => { _settings.DebugLogs = v; _settings.Save(); });

        return
        [
            Group(UiStrings.GroupData, Row(UiStrings.SaveRoot, PlayerUiSettings.AppDataDir, open)),
            Group(UiStrings.GroupOnline, Row(UiStrings.CheckGitHub, UiStrings.CheckGitHubHelp, github)),
            Group(UiStrings.GroupDebug, Row(UiStrings.DebugLogs, UiStrings.DebugLogsHelp, debug)),
        ];
    }

    private static ToggleSwitch Toggle(bool value, Action<bool> changed)
    {
        var sw = new ToggleSwitch { IsChecked = value, OnContent = UiStrings.On, OffContent = UiStrings.Off };
        sw.IsCheckedChanged += (_, _) => changed(sw.IsChecked == true);
        return sw;
    }

    private static Control Group(string title, params Control[] rows)
    {
        var card = new StackPanel();
        for (int i = 0; i < rows.Length; i++)
        {
            if (i > 0)
                card.Children.Add(new Border { Height = 1, Margin = new Thickness(0, 12) }.Use(Border.BackgroundProperty, PlayerTheme.Keys.Border));
            card.Children.Add(rows[i]);
        }
        return new StackPanel
        {
            Spacing = 8,
            Children =
            {
                new TextBlock { Text = title.ToUpperInvariant(), FontSize = 12, FontWeight = FontWeight.SemiBold, LetterSpacing = 1.2, Margin = new Thickness(4, 0, 0, 0) }
                    .Use(TextBlock.ForegroundProperty, PlayerTheme.Keys.HighlightText),
                new Border { Padding = new Thickness(16, 14), CornerRadius = new CornerRadius(12), BorderThickness = new Thickness(1), Child = card }
                    .Use(Border.BackgroundProperty, PlayerTheme.Keys.Surface)
                    .Use(Border.BorderBrushProperty, PlayerTheme.Keys.Border),
            },
        };
    }

    private static Control Row(string title, string? help, Control control)
    {
        var text = new StackPanel
        {
            Spacing = 2,
            VerticalAlignment = VerticalAlignment.Center,
            Children = { new TextBlock { Text = title, FontSize = 14.5, TextWrapping = TextWrapping.Wrap }.Use(TextBlock.ForegroundProperty, PlayerTheme.Keys.Ink) },
        };
        if (!string.IsNullOrEmpty(help))
            text.Children.Add(Muted(help));
        control.VerticalAlignment = VerticalAlignment.Center;
        control.Margin = new Thickness(16, 0, 0, 0);
        AutomationProperties.SetName(control, title);
        return new Grid { ColumnDefinitions = new ColumnDefinitions("*,Auto"), MinHeight = PlayerTheme.IsTouch ? 56 : 44, Children = { text, At(control, 1) } };
    }

    private static ComboBox Choice<T>(IReadOnlyList<(T Value, string Label)> options, T current, Action<T> chosen)
    {
        var box = new ComboBox { Width = Wide };
        foreach (var (_, label) in options)
            box.Items.Add(new ComboBoxItem { Content = label });
        int idx = -1;
        for (int i = 0; i < options.Count; i++)
            if (EqualityComparer<T>.Default.Equals(options[i].Value, current)) { idx = i; break; }
        box.SelectedIndex = idx;
        box.SelectionChanged += (_, _) =>
        {
            if (box.SelectedIndex >= 0)
                chosen(options[box.SelectedIndex].Value);
        };
        return box;
    }

    private static Button ChoiceCard(string label, string help, Control? picture, double width)
    {
        var content = new StackPanel { Spacing = 6 };
        if (picture != null) content.Children.Add(picture);
        content.Children.Add(new TextBlock { Text = label, FontWeight = FontWeight.SemiBold }.Use(TextBlock.ForegroundProperty, PlayerTheme.Keys.Ink));
        content.Children.Add(Muted(help));
        var card = new Button
        {
            Width = width,
            Margin = new Thickness(0, 0, 10, 10),
            Padding = new Thickness(PlayerTheme.IsTouch ? 12 : 8),
            HorizontalContentAlignment = HorizontalAlignment.Stretch,
            VerticalAlignment = VerticalAlignment.Stretch,
            VerticalContentAlignment = VerticalAlignment.Top,
            Content = content,
        };
        card.Classes.Add("card");
        AutomationProperties.SetName(card, label);
        return card;
    }

    private static TextBlock Muted(string text) =>
        new TextBlock { Text = text, FontSize = 12.5, TextWrapping = TextWrapping.Wrap }.Use(TextBlock.ForegroundProperty, PlayerTheme.Keys.InkMuted);

    private static T At<T>(T control, int column) where T : Control
    {
        Grid.SetColumn(control, column);
        return control;
    }

    private static IEnumerable<IStyle> PageListStyles()
    {
        yield return new Style(x => x.OfType<ListBoxItem>().Class("page").Template().OfType<ContentPresenter>().Name("PART_ContentPresenter"))
        {
            Setters = { new Setter(Animatable.TransitionsProperty, PlayerTheme.EaseBrushes()) },
        };
        yield return new Style(x => x.OfType<ListBoxItem>().Class("page"))
        {
            Setters =
            {
                new Setter(TemplatedControl.CornerRadiusProperty, new CornerRadius(8)),
                new Setter(TemplatedControl.PaddingProperty, PlayerTheme.IsTouch ? new Thickness(16, 14) : new Thickness(14, 10)),
                new Setter(TemplatedControl.FontSizeProperty, 15.0),
                new Setter(MarginProperty, new Thickness(0, 2)),
            },
        };
        foreach (bool pointed in new[] { false, true })
        {
            yield return new Style(x => (pointed
                ? x.OfType<ListBoxItem>().Class("page").Class(":selected").Class(":pointerover")
                : x.OfType<ListBoxItem>().Class("page").Class(":selected"))
                .Template().OfType<ContentPresenter>().Name("PART_ContentPresenter"))
            {
                Setters =
                {
                    new Setter(ContentPresenter.BackgroundProperty, new DynamicResourceExtension(PlayerTheme.Keys.SurfaceHigh)),
                    new Setter(ContentPresenter.BorderBrushProperty, new DynamicResourceExtension(PlayerTheme.Keys.Highlight)),
                    new Setter(ContentPresenter.BorderThicknessProperty, new Thickness(3, 0, 0, 0)),
                    new Setter(ContentPresenter.ForegroundProperty, new DynamicResourceExtension(PlayerTheme.Keys.Ink)),
                },
            };
        }
    }
}
