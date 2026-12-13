using System.Runtime.InteropServices;
using Avalonia;
using Avalonia.Animation;
using Avalonia.Controls;
using Avalonia.Controls.ApplicationLifetimes;
using Avalonia.Controls.Documents;
using Avalonia.Controls.Presenters;
using Avalonia.Controls.Primitives;
using Avalonia.Controls.Shapes;
using Avalonia.Input;
using Avalonia.Layout;
using Avalonia.Markup.Xaml.MarkupExtensions;
using Avalonia.Media;
using Avalonia.Media.Imaging;
using Avalonia.Media.Transformation;
using Avalonia.Platform;
using Avalonia.Styling;
using Avalonia.Themes.Fluent;
using Avalonia.Threading;
using PathShape = Avalonia.Controls.Shapes.Path;

namespace OpenNeXAS.Player.UI;

/// <summary>
/// OpenNeXAS theme engine — distinct "Midnight Sky" cobalt/cyan identity (contrasting with
/// OpenShiina's crimson/gold), with 5 WCAG-AA palettes, dynamic resources, Fluent palette syncing,
/// tactile card styles, and Windows 10/11 DWM title bar coloring.
/// </summary>
public static class PlayerTheme
{
    public static class Keys
    {
        public const string Background = "OpenNeXAS.Background";
        public const string Surface = "OpenNeXAS.Surface";
        public const string SurfaceHigh = "OpenNeXAS.SurfaceHigh";
        public const string Border = "OpenNeXAS.Border";
        public const string Ink = "OpenNeXAS.Ink";
        public const string InkMuted = "OpenNeXAS.InkMuted";
        public const string Accent = "OpenNeXAS.Accent";
        public const string OnAccent = "OpenNeXAS.OnAccent";
        public const string Highlight = "OpenNeXAS.Highlight";
        public const string OnHighlight = "OpenNeXAS.OnHighlight";
        public const string HighlightText = "OpenNeXAS.HighlightText";
        public const string Danger = "OpenNeXAS.Danger";
        public const string WordmarkInk = "OpenNeXAS.WordmarkInk";
        public const string WordmarkAccent = "OpenNeXAS.WordmarkAccent";
    }

    private sealed record Palette(
        bool Dark, Color Background, Color Surface, Color SurfaceHigh, Color Border,
        Color Ink, Color InkMuted, Color Accent, Color OnAccent, Color Highlight,
        Color OnHighlight, Color HighlightText, Color Danger,
        Color WordmarkInk, Color WordmarkAccent);

    private static Color C(string hex) => Color.Parse(hex);

    // Midnight Sky: deep cobalt night (#0B1220) + slate cobalt cards (#131E33) + electric blue accent (#2563EB)
    // + luminous sky-cyan highlight (#38BDF8), guaranteeing >= 4.5:1 text contrast on all surfaces.
    private static Palette Of(AppTheme theme) => Resolve(theme) switch
    {
        AppTheme.SkyPaper => new(
            false, C("#EEF4FA"), C("#FFFFFF"), C("#DCE8F6"), C("#BBD0E6"),
            C("#0F1B2D"), C("#4B6280"), C("#2563EB"), C("#FFFFFF"),
            C("#0284C7"), C("#FFFFFF"), C("#0369A1"), C("#DC2626"),
            C("#0F1B2D"), C("#0284C7")),
        AppTheme.White => new(
            false, C("#F4F5F8"), C("#FFFFFF"), C("#E6E9F0"), C("#C9CFD9"),
            C("#181C24"), C("#555E6E"), C("#2563EB"), C("#FFFFFF"),
            C("#0284C7"), C("#FFFFFF"), C("#0369A1"), C("#DC2626"),
            C("#181C24"), C("#2563EB")),
        AppTheme.Graphite => new(
            true, C("#15171C"), C("#1F222A"), C("#2C313D"), C("#373D4C"),
            C("#ECEFF5"), C("#9EA6B6"), C("#3B82F6"), C("#FFFFFF"),
            C("#38BDF8"), C("#081321"), C("#38BDF8"), C("#F87171"),
            C("#ECEFF5"), C("#38BDF8")),
        _ => new( // MidnightSky
            true, C("#0B1220"), C("#131E33"), C("#1C2B47"), C("#243656"),
            C("#EDF4FF"), C("#8FA7C7"), C("#2563EB"), C("#FFFFFF"),
            C("#38BDF8"), C("#081321"), C("#38BDF8"), C("#F87171"),
            C("#EDF4FF"), C("#38BDF8")),
    };

    public static AppTheme Resolve(AppTheme theme) =>
        theme != AppTheme.System ? theme
        : Application.Current?.PlatformSettings?.GetColorValues().ThemeVariant == PlatformThemeVariant.Dark
            ? AppTheme.Graphite : AppTheme.White;

    public static IReadOnlyList<(AppTheme Theme, string Label, string Help)> Choices =>
    [
        (AppTheme.MidnightSky, UiStrings.ThemeMidnight, UiStrings.ThemeMidnightHelp),
        (AppTheme.SkyPaper, UiStrings.ThemeSkyPaper, UiStrings.ThemeSkyPaperHelp),
        (AppTheme.Graphite, UiStrings.ThemeGraphite, UiStrings.ThemeGraphiteHelp),
        (AppTheme.White, UiStrings.ThemeWhite, UiStrings.ThemeWhiteHelp),
        (AppTheme.System, UiStrings.ThemeSystem, UiStrings.ThemeSystemHelp),
    ];

    public static bool IsTouch => OperatingSystem.IsAndroid() || OperatingSystem.IsIOS();

    private static readonly ColorPaletteResources s_fluentDark = new(), s_fluentLight = new();
    private static Palette s_current = Of(AppTheme.MidnightSky);
    private static AppTheme s_requested = AppTheme.MidnightSky;
    private static bool s_following;

    public static FluentTheme Fluent()
    {
        var fluent = new FluentTheme();
        fluent.Palettes[ThemeVariant.Dark] = s_fluentDark;
        fluent.Palettes[ThemeVariant.Light] = s_fluentLight;
        return fluent;
    }

    public static void Apply(Application application, AppTheme theme)
    {
        s_requested = theme;
        if (!s_following && application.PlatformSettings is { } platform)
        {
            s_following = true;
            platform.ColorValuesChanged += (_, _) =>
                Dispatcher.UIThread.Post(() =>
                {
                    if (s_requested == AppTheme.System)
                        Apply(application, AppTheme.System);
                });
        }

        var p = s_current = Of(theme);
        var res = application.Resources;
        res[Keys.Background] = new SolidColorBrush(p.Background);
        res[Keys.Surface] = new SolidColorBrush(p.Surface);
        res[Keys.SurfaceHigh] = new SolidColorBrush(p.SurfaceHigh);
        res[Keys.Border] = new SolidColorBrush(p.Border);
        res[Keys.Ink] = new SolidColorBrush(p.Ink);
        res[Keys.InkMuted] = new SolidColorBrush(p.InkMuted);
        res[Keys.Accent] = new SolidColorBrush(p.Accent);
        res[Keys.OnAccent] = new SolidColorBrush(p.OnAccent);
        res[Keys.Highlight] = new SolidColorBrush(p.Highlight);
        res[Keys.OnHighlight] = new SolidColorBrush(p.OnHighlight);
        res[Keys.HighlightText] = new SolidColorBrush(p.HighlightText);
        res[Keys.Danger] = new SolidColorBrush(p.Danger);
        res[Keys.WordmarkInk] = new SolidColorBrush(p.WordmarkInk);
        res[Keys.WordmarkAccent] = new SolidColorBrush(p.WordmarkAccent);

        var f = p.Dark ? s_fluentDark : s_fluentLight;
        f.Accent = p.Accent;
        f.RegionColor = p.Background;
        f.BaseHigh = p.Ink;
        f.BaseMediumHigh = Fade(p.Ink, 0xCC);
        f.BaseMedium = Fade(p.Ink, 0x99);
        f.BaseMediumLow = Fade(p.Ink, 0x66);
        f.BaseLow = p.SurfaceHigh;
        f.AltHigh = p.Background;
        f.AltMediumHigh = Fade(p.Background, 0xCC);
        f.AltMedium = Fade(p.Background, 0x99);
        f.AltMediumLow = Fade(p.Background, 0x66);
        f.AltLow = Fade(p.Background, 0x33);
        f.ChromeLow = f.ChromeMediumLow = f.ChromeMedium = p.Surface;
        f.ChromeHigh = f.ChromeDisabledHigh = p.Border;
        f.ChromeDisabledLow = f.ChromeGray = p.InkMuted;
        f.ChromeAltLow = p.Ink;
        f.ChromeWhite = p.OnAccent;
        f.ChromeBlackHigh = f.ChromeBlackMedium = f.ChromeBlackMediumLow = p.Dark ? Colors.Black : p.Ink;
        f.ChromeBlackLow = p.Dark ? p.Ink : p.InkMuted;
        f.ListLow = p.Surface;
        f.ListMedium = p.SurfaceHigh;
        f.ErrorText = p.Dark ? C("#FCA5A5") : C("#DC2626");

        application.RequestedThemeVariant = p.Dark ? ThemeVariant.Dark : ThemeVariant.Light;
        if (application.ApplicationLifetime is IClassicDesktopStyleApplicationLifetime desktop)
            foreach (var w in desktop.Windows)
                TitleBar(w);
    }

    public static void Follow(Window window)
    {
        TitleBar(window);
        window.Opened += (_, _) =>
        {
            TitleBar(window);
            Dispatcher.UIThread.Post(() => TitleBar(window), DispatcherPriority.Background);
        };
    }

    public static void TitleBar(Window window)
    {
        if (!OperatingSystem.IsWindows() || window.TryGetPlatformHandle()?.Handle is not { } handle || handle == 0)
            return;
        var p = s_current;
        int dark = p.Dark ? 1 : 0;
        int caption = ColorRef(p.Background), text = ColorRef(p.Ink);
        _ = DwmSetWindowAttribute(handle, 20, ref dark, sizeof(int));
        _ = DwmSetWindowAttribute(handle, 35, ref caption, sizeof(int));
        _ = DwmSetWindowAttribute(handle, 36, ref text, sizeof(int));
        _ = SetWindowPos(handle, 0, 0, 0, 0, 0, 0x27);

        static int ColorRef(Color c) => c.R | (c.G << 8) | (c.B << 16);
    }

    [DllImport("dwmapi.dll")]
    private static extern int DwmSetWindowAttribute(IntPtr window, int attribute, ref int value, int size);

    [DllImport("user32.dll")]
    private static extern bool SetWindowPos(IntPtr window, IntPtr after, int x, int y, int width, int height, uint flags);

    private static Color Fade(Color c, byte alpha) => Color.FromArgb(alpha, c.R, c.G, c.B);

    public static T Use<T>(this T target, AvaloniaProperty property, string key) where T : AvaloniaObject
    {
        target.Bind(property, new DynamicResourceExtension(key));
        return target;
    }

    /// <summary>OpenNeXAS wordmark: "OpenNe" in ink + "XAS" in sky-cyan accent.</summary>
    public static TextBlock Wordmark(double size)
    {
        var mark = new TextBlock { FontWeight = FontWeight.Bold, FontSize = size, LetterSpacing = 0.5 };
        mark.Inlines!.Add(new Run("OpenNe").Use(TextElement.ForegroundProperty, Keys.WordmarkInk));
        mark.Inlines!.Add(new Run("XAS").Use(TextElement.ForegroundProperty, Keys.WordmarkAccent));
        return mark;
    }

    private static Bitmap? s_logoBitmap;

    /// <summary>OpenNeXAS 256px logo bitmap loaded from the embedded resource.</summary>
    public static Bitmap? LogoBitmap()
    {
        if (s_logoBitmap != null) return s_logoBitmap;
        using var stream = typeof(PlayerTheme).Assembly.GetManifestResourceStream("OpenNeXAS.Player.icon.png");
        if (stream == null) return null;
        return s_logoBitmap = new Bitmap(stream);
    }

    /// <summary>OpenNeXAS logo as an Avalonia desktop WindowIcon.</summary>
    public static WindowIcon? WindowIcon()
    {
        using var stream = typeof(PlayerTheme).Assembly.GetManifestResourceStream("OpenNeXAS.Player.icon.png");
        return stream == null ? null : new WindowIcon(stream);
    }

    /// <summary>Balanced OpenNeXAS hexagon-prism monogram badge for the navigation rail.</summary>
    public static Control LogoBadge(double size = 36)
    {
        if (LogoBitmap() is { } bmp)
        {
            return new Image
            {
                Source = bmp,
                Width = size,
                Height = size,
                HorizontalAlignment = HorizontalAlignment.Center,
            };
        }
        // Vector fallback matching the exact 180-deg symmetric 256x256 icon geometry.
        var hex = Geometry.Parse("M128,14 L226.7,71 V185 L128,242 L29.3,185 V71 Z");
        var nMark = Geometry.Parse("M78,182 V74 H102 L156,149 V74 H178 V182 H154 L100,107 V182 Z");
        return new Viewbox
        {
            Width = size,
            Height = size,
            HorizontalAlignment = HorizontalAlignment.Center,
            Child = new Canvas
            {
                Width = 256,
                Height = 256,
                Children =
                {
                    new PathShape { Data = hex }.Use(Shape.FillProperty, Keys.Accent),
                    new PathShape { Data = nMark }.Use(Shape.FillProperty, Keys.OnAccent),
                },
            },
        };
    }

    public static IBrush Tint(Color? colour, double amount)
    {
        var surface = s_current.Surface;
        if (colour is not { } c)
            return new SolidColorBrush(surface);
        byte Mix(byte from, byte to) => (byte)Math.Round(from + (to - from) * amount);
        return new SolidColorBrush(Color.FromRgb(Mix(surface.R, c.R), Mix(surface.G, c.G), Mix(surface.B, c.B)));
    }

    public static (Color Background, Color Surface, Color Ink, Color Accent, Color Highlight) Sample(AppTheme theme)
    {
        var p = Of(theme);
        return (p.Background, p.Surface, p.Ink, p.Accent, p.Highlight);
    }

    public static IEnumerable<IStyle> CardStyles()
    {
        var card = new Style(x => x.OfType<Button>().Class("card"))
        {
            Setters =
            {
                new Setter(TemplatedControl.BackgroundProperty, new DynamicResourceExtension(Keys.Surface)),
                new Setter(TemplatedControl.BorderBrushProperty, new DynamicResourceExtension(Keys.Border)),
                new Setter(TemplatedControl.BorderThicknessProperty, new Thickness(1)),
                new Setter(TemplatedControl.CornerRadiusProperty, new CornerRadius(12)),
                new Setter(Animatable.TransitionsProperty, new Transitions
                {
                    new TransformOperationsTransition { Property = Visual.RenderTransformProperty, Duration = TimeSpan.FromMilliseconds(100) },
                }),
            },
        };
        if (!IsTouch)
            card.Setters.Add(new Setter(InputElement.CursorProperty, new Cursor(StandardCursorType.Hand)));
        yield return card;

        yield return new Style(x => x.OfType<Button>().Class("card").Class(":pressed"))
        {
            Setters = { new Setter(Visual.RenderTransformProperty, TransformOperations.Parse("scale(0.98)")) },
        };
        yield return new Style(x => x.OfType<Button>().Class("card").Template().OfType<ContentPresenter>().Name("PART_ContentPresenter"))
        {
            Setters = { new Setter(Animatable.TransitionsProperty, EaseBrushes()) },
        };
        yield return new Style(x => x.OfType<Button>().Class("card").Class("chosen"))
        {
            Setters =
            {
                new Setter(TemplatedControl.BorderBrushProperty, new DynamicResourceExtension(Keys.Highlight)),
                new Setter(TemplatedControl.BorderThicknessProperty, new Thickness(2)),
            },
        };
        foreach (string state in new[] { ":pointerover", ":pressed" })
        {
            yield return new Style(x => x.OfType<Button>().Class("card").Class(state).Template().OfType<ContentPresenter>().Name("PART_ContentPresenter"))
            {
                Setters =
                {
                    new Setter(ContentPresenter.BackgroundProperty, new DynamicResourceExtension(Keys.SurfaceHigh)),
                    new Setter(ContentPresenter.BorderBrushProperty, new DynamicResourceExtension(Keys.Highlight)),
                },
            };
        }
    }

    public static Transitions EaseBrushes() =>
    [
        new BrushTransition { Property = ContentPresenter.BackgroundProperty, Duration = TimeSpan.FromMilliseconds(150) },
        new BrushTransition { Property = ContentPresenter.BorderBrushProperty, Duration = TimeSpan.FromMilliseconds(150) },
    ];
}
