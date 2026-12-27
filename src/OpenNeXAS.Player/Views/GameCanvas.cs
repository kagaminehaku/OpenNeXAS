using System.Globalization;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.Json;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Media;
using Avalonia.Media.Fonts;
using Avalonia.Media.Imaging;
using Avalonia.Platform;
using OpenNeXAS.Interop;

namespace OpenNeXAS.Player.Views;

/// <summary>
/// Draws the C++ game's draw list (nexas_game_draw): sprites from a texture cache (files decoded
/// once, with their image effect applied by nexas_core), fills, laid-out text runs, and picture
/// groups for screen transitions (a fade, or a rule wipe blended by nexas_core). It does no layout
/// or animation of its own: every position and opacity comes from the game.
/// </summary>
public sealed class GameCanvas : Control
{
    /// <summary>The size of the open game's picture (its System.dat): 800 x 600, 1280 x 720 in later games.</summary>
    public static int ScreenWidth { get; private set; } = 800;
    public static int ScreenHeight { get; private set; } = 600;

    // MS Gothic on Windows; common Japanese-capable fallbacks on Linux / Android. The core lays
    // text out in MS Gothic's cells (half-width Latin, full-width kana and kanji), so Gothics with
    // the same half-width Latin come first: "Noto Sans CJK JP" has proportional Latin.
    private const string Fallbacks = "MS Gothic, Hiragino Kaku Gothic ProN, Hiragino Sans, Noto Sans Mono CJK JP, IPAGothic, TakaoGothic, VL Gothic, "
        + "Yu Gothic UI, Noto Sans CJK JP, Noto Sans JP, Droid Sans Fallback, sans-serif";
    private FontFamily MessageFont = new(Fallbacks);

    // Bundled game fonts. Baldr Sky: System.dat column 13 is the font face ("BaldrSkyCustom") and
    // the game folder ships BaldrSkyCustom.dat (TrueType, internal family BaldrSkyCustom, Medium,
    // 403 Latin/Latin-ext glyphs, no kana/kanji). The Windows launcher adds BaldrSkyCustom.ttf
    // with AddFontResourceA (BaldrSky.exe .patch 0xbc1222 / 0xbc1243); the Dive1 exe itself only
    // asks CreateFontA(..., SHIFTJIS_CHARSET 0x80, ..., 0x833c2c) at 0x61aa23, where 0x833c2c is
    // System.dat column 13 (copied by 0x58d81e from the loaded System.dat string at 0x9d2ae8).
    // Avalonia's system font manager does not see files beside the .pac archives, so load the
    // bundled TrueType file into a font collection of its own; keep the fallbacks for the glyphs
    // it does not cover (kana/kanji).
    // Majikoi! Love Me Seriously! ships its font as MotoyaLMaruM.ttf, for the player to install. Fan
    // translations bring one too: the Spanish patch of Majikoi A-1 has its accented letters in the
    // place of the half-width katakana of GrisaiaCustom, in a file with another name. So every font
    // file beside the archives is known by its family, and can be picked in the game's config.
    private const string FolderFontKey = "fonts:OpenNeXAS.GameFolder";
    private FolderFontCollection? _folderFonts;
    private bool _latinFont;

    /// <summary>The config's font type (the core's "font" request); the fallbacks stay behind it.</summary>
    public void SetFont(string name)
    {
        string family = string.IsNullOrEmpty(name) ? Fallbacks : name + ", " + Fallbacks;
        if (_folderFonts?.Has(name) == true)
            family = FolderFontKey + "#" + name + ", " + Fallbacks;
        MessageFont = new FontFamily(family);
        _glyphs.Clear();
        _outlines.Clear();
        _cellMetrics.Clear();
        InvalidateVisual();
    }

    /// <summary>The families of the font files in the game's folder.</summary>
    public IReadOnlyList<string> FolderFonts => _folderFonts?.Names ?? [];

    /// <summary>The font System.dat names.</summary>
    public string ProgramFont { get; private set; } = "";

    /// <summary>The game's program asks for Western fonts (ProgramText::latin in the core).</summary>
    public bool LatinFont => _latinFont;

    // Called once on open, before any saved "font" event overrides the default.
    public void LoadGameFont(string folder)
    {
        _latinFont = false;
        ProgramFont = "";
        RemoveFolderFonts();
        if (_game == null) return;
        try
        {
            using var doc = JsonDocument.Parse(_game.Call("{\"Op\":\"Profile\"}"));
            var profile = doc.RootElement;
            _latinFont = profile.TryGetProperty("LatinFont", out var latin) && latin.ValueKind == JsonValueKind.True;
            ProgramFont = profile.GetProperty("Font").GetString() ?? "";
            var files = Directory.EnumerateFiles(folder)
                .Where(f => Path.GetExtension(f).ToLowerInvariant() is ".ttf" or ".otf" or ".ttc").Order().ToList();
            if (ProgramFont.Length > 0 && Path.GetFileName(ProgramFont) == ProgramFont)
                files.Insert(0, Path.Combine(folder, ProgramFont + ".dat"));
            files.RemoveAll(f => !IsFontFile(f));
            if (files.Count == 0) return;
            var fonts = new FolderFontCollection(new Uri(FolderFontKey), files);
            FontManager.Current.AddFontCollection(fonts);
            if (fonts.Names.Count == 0)
            {
                FontManager.Current.RemoveFontCollection(fonts.Key);
                return;
            }
            _folderFonts = fonts;
            if (fonts.Has(ProgramFont)) SetFont(ProgramFont);
        }
        catch (Exception ex)
        {
            Console.Error.WriteLine("[font] game folder: " + ex.Message);
        }
    }

    private void RemoveFolderFonts()
    {
        if (_folderFonts == null) return;
        _folderFonts = null;
        MessageFont = new FontFamily(Fallbacks);
        FontManager.Current.RemoveFontCollection(new Uri(FolderFontKey));
    }

    private static bool IsFontFile(string path)
    {
        try
        {
            using var stream = File.OpenRead(path);
            Span<byte> head = stackalloc byte[4];
            if (stream.Read(head) < 4) return false;
            uint tag = (uint)(head[0] << 24 | head[1] << 16 | head[2] << 8 | head[3]);
            return tag is 0x00010000u or 0x74727565u or 0x4F54544Fu or 0x74746366u; // TrueType 1.0, 'true', 'OTTO', 'ttcf'
        }
        catch { return false; }
    }

    // Avalonia 11's reference assembly hides IFontManagerImpl's members, but the runtime interface
    // exposes TryCreateGlyphTypeface(Stream, FontSimulations, out IGlyphTypeface); this is how
    // EmbeddedFontCollection itself creates faces from font files. The collection only supplies the
    // families of the game's folder; anything missing falls through to the normal fallbacks.
    private sealed class FolderFontCollection(Uri key, IReadOnlyList<string> files) : IFontCollection
    {
        private readonly List<FontFamily> _families = [];
        private readonly List<string> _names = [];
        private readonly Dictionary<string, (IGlyphTypeface Regular, IGlyphTypeface Bold)> _faces = new(StringComparer.OrdinalIgnoreCase);
        private static readonly MethodInfo? s_create = typeof(IFontManagerImpl).GetMethod(
            "TryCreateGlyphTypeface", BindingFlags.Public | BindingFlags.Instance, null,
            [typeof(Stream), typeof(FontSimulations), typeof(IGlyphTypeface).MakeByRefType()], null);

        public Uri Key { get; } = key;
        public int Count => _families.Count;
        public FontFamily this[int index] => _families[index];
        public IReadOnlyList<string> Names => _names;
        public bool Has(string name) => _faces.ContainsKey(name);

        public void Initialize(IFontManagerImpl fontManager)
        {
            if (s_create == null) return;
            foreach (string file in files)
            {
                byte[] data;
                try { data = File.ReadAllBytes(file); }
                catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
                {
                    Console.Error.WriteLine($"[font] cannot read {file}: {ex.Message}");
                    continue;
                }
                var regular = Create(fontManager, data, FontSimulations.None) ?? Create(fontManager, data, FontSimulations.Bold);
                if (regular == null) continue;
                var bold = Create(fontManager, data, FontSimulations.Bold) ?? regular;
                string name = regular.FamilyName;
                if (string.IsNullOrEmpty(name) || name.Contains(',') || !_faces.TryAdd(name, (regular, bold))) continue;
                _names.Add(name);
                _families.Add(new FontFamily(name));
            }
        }

        private static IGlyphTypeface? Create(IFontManagerImpl fontManager, byte[] data, FontSimulations simulations)
        {
            try
            {
                using var stream = new MemoryStream(data, writable: false);
                object?[] args = [stream, simulations, null];
                return s_create!.Invoke(fontManager, args) is true ? args[2] as IGlyphTypeface : null;
            }
            catch { return null; }
        }

        public bool TryGetGlyphTypeface(string familyName, FontStyle style, FontWeight weight, FontStretch stretch,
            out IGlyphTypeface glyphTypeface)
        {
            glyphTypeface = null!;
            if (!_faces.TryGetValue(familyName, out var face)) return false;
            glyphTypeface = weight >= FontWeight.Bold ? face.Bold : face.Regular;
            return true;
        }

        public bool TryMatchCharacter(int codepoint, FontStyle style, FontWeight weight, FontStretch stretch,
            string? familyName, CultureInfo? culture, out Typeface match)
        {
            match = default;
            return false;
        }

        public IEnumerator<FontFamily> GetEnumerator() => _families.GetEnumerator();
        System.Collections.IEnumerator System.Collections.IEnumerable.GetEnumerator() => GetEnumerator();
        public void Dispose()
        {
            foreach (var (regular, bold) in _faces.Values)
            {
                if (!ReferenceEquals(regular, bold)) bold.Dispose();
                regular.Dispose();
            }
            _faces.Clear();
        }
    }

    private NativeGame? _game;
    private readonly Dictionary<int, Bitmap?> _textures = new();
    private readonly Queue<int> _nmvTextureIds = new();
    private readonly Dictionary<(string Text, double Size, bool Bold), (Geometry? Geometry, double Em)> _glyphs = new();
    private readonly Dictionary<bool, (double EmRatio, double Ascent)> _cellMetrics = new();

    // The engine asks CreateFontA for a positive height, a cell height: GDI makes the em that
    // height × unitsPerEm / (usWinAscent + usWinDescent) and tmAscent height × usWinAscent / that
    // sum (OS/2; the typeface's own ascent and descent when it has none).
    private (double EmRatio, double Ascent) CellMetrics(Typeface typeface)
    {
        bool bold = typeface.Weight >= FontWeight.Bold;
        if (_cellMetrics.TryGetValue(bold, out var m)) return m;
        m = (1, 0.8);
        try
        {
            var glyphs = typeface.GlyphTypeface;
            double upem = glyphs.Metrics.DesignEmHeight;
            double asc = -glyphs.Metrics.Ascent, desc = glyphs.Metrics.Descent;
            const uint Os2 = ('O' << 24) | ('S' << 16) | ('/' << 8) | '2';
            if (glyphs.TryGetTable(Os2, out var os2) && os2.Length >= 78)
            {
                asc = (os2[74] << 8) | os2[75];
                desc = (os2[76] << 8) | os2[77];
            }
            if (upem > 0 && asc + desc > 0) m = (upem / (asc + desc), asc / (asc + desc));
        }
        catch (InvalidOperationException) { }
        _cellMetrics[bold] = m;
        return m;
    }
    private readonly Dictionary<int, Group> _groups = new();

    private sealed class Group
    {
        public required RenderTargetBitmap Picture;
        public byte[]? Pixels;          // premultiplied BGRA of Picture, for transition frames
        public WriteableBitmap? Wiped;  // the frame computed for the current cut
        public byte[]? Scratch;
        public int Cut = -1;
    }

    public GameCanvas()
    {
        Width = ScreenWidth;
        Height = ScreenHeight;
        ClipToBounds = true;
    }

    public NativeGame? Game
    {
        get => _game;
        set
        {
            _game = value;
            if (value != null) ReadScreenSize(value);
            ClearCaches();
            RemoveFolderFonts();
        }
    }

    private void ReadScreenSize(NativeGame game)
    {
        using var profile = JsonDocument.Parse(game.Call("{\"Op\":\"Profile\"}"));
        if (!profile.RootElement.TryGetProperty("Width", out var w) || !profile.RootElement.TryGetProperty("Height", out var h)) return;
        if (w.GetInt32() <= 0 || h.GetInt32() <= 0) return;
        Width = ScreenWidth = w.GetInt32();
        Height = ScreenHeight = h.GetInt32();
    }

    public void ClearCaches()
    {
        _textures.Clear();
        _nmvTextureIds.Clear();
        _glyphs.Clear();
        _outlines.Clear();
        _groups.Clear();
    }

    public override void Render(DrawingContext context)
    {
        foreach (var b in _tinted) b.Dispose(); // the last frame's 0x2000 pictures
        _tinted.Clear();
        context.FillRectangle(Brushes.Black, new Rect(0, 0, ScreenWidth, ScreenHeight));
        if (_game == null) return;
        var (items, strings) = _game.Draw();
        var seen = new HashSet<int>();
        DrawItems(context, items, strings, worldOnly: false, seen);
        foreach (int stale in _groups.Keys.Where(k => !seen.Contains(k)).ToList()) _groups.Remove(stale);
    }

    /// <summary>The game world only (no window or menus), for save thumbnails and screenshots.</summary>
    public RenderTargetBitmap? RenderWorld()
    {
        if (_game == null) return null;
        var bitmap = new RenderTargetBitmap(new PixelSize(ScreenWidth, ScreenHeight));
        using (var ctx = bitmap.CreateDrawingContext())
        {
            ctx.FillRectangle(Brushes.Black, new Rect(0, 0, ScreenWidth, ScreenHeight));
            var (items, strings) = _game.Draw();
            DrawItems(ctx, items, strings, worldOnly: true, null);
        }
        return bitmap;
    }

    private void DrawItems(DrawingContext ctx, ReadOnlySpan<DrawItem> items, ReadOnlySpan<byte> strings, bool worldOnly, HashSet<int>? seen)
    {
        for (int i = 0; i < items.Length; i++)
        {
            ref readonly var item = ref items[i];
            if (worldOnly && (item.Flags & DrawKinds.FlagWorld) == 0) continue;
            switch (item.Kind)
            {
                case DrawKinds.Sprite: DrawSprite(ctx, item); break;
                case DrawKinds.SpriteQuad: DrawSpriteQuad(ctx, item); break;
                case DrawKinds.Fill: DrawFill(ctx, item); break;
                case DrawKinds.Text: DrawText(ctx, item, strings); break;
                case DrawKinds.GroupBegin:
                {
                    int end = i + 1, depth = 1;
                    for (; end < items.Length; end++)
                    {
                        if (items[end].Kind == DrawKinds.GroupBegin) depth++;
                        else if (items[end].Kind == DrawKinds.GroupEnd && --depth == 0) break;
                    }
                    seen?.Add(item.Texture);
                    DrawGroup(ctx, item, items[(i + 1)..Math.Min(end, items.Length)], strings);
                    i = end;
                    break;
                }
                case DrawKinds.MaskBegin:
                {
                    int end = i + 1;
                    while (end < items.Length && items[end].Kind != DrawKinds.MaskEnd) end++;
                    if (Texture(item.Texture) is { } shape && item.W > 0 && item.H > 0)
                    {
                        var size = shape.PixelSize;
                        var brush = new ImageBrush(shape)
                        {
                            Stretch = Stretch.Fill,
                            SourceRect = new RelativeRect(item.Sw < 0 ? new Rect(0, 0, size.Width, size.Height)
                                : new Rect(item.Sx, item.Sy, item.Sw, item.Sh), RelativeUnit.Absolute),
                            DestinationRect = new RelativeRect(item.X, item.Y, item.W, item.H, RelativeUnit.Absolute),
                            Opacity = Math.Clamp(item.Opacity, 0, 1),
                        };
                        using (ctx.PushOpacityMask(brush, new Rect(0, 0, ScreenWidth, ScreenHeight)))
                            DrawItems(ctx, items[(i + 1)..end], strings, worldOnly, seen);
                    }
                    i = end;
                    break;
                }
            }
        }
    }

    private static IDisposable? PushItemClip(DrawingContext ctx, in DrawItem item) =>
        item.ClipW > 0 ? ctx.PushClip(new Rect(item.ClipX, item.ClipY, item.ClipW, item.ClipH)) : null;

    private static IDisposable? Rotate(DrawingContext ctx, in DrawItem item) =>
        item.Angle != 0
            ? ctx.PushTransform(Matrix.CreateTranslation(-item.Ox, -item.Oy) *
                                Matrix.CreateRotation(item.Angle * Math.PI / 180) *
                                Matrix.CreateTranslation(item.Ox, item.Oy))
            : null;

    private void DrawSprite(DrawingContext ctx, in DrawItem item)
    {
        bool opaqueBlit = item.Aux == 1 || item.Aux == 0x10 || item.Aux == 0x20;
        if ((!opaqueBlit && item.Opacity <= 0) || item.W <= 0 || item.H <= 0) return;
        var bitmap = Texture(item.Texture);
        if (bitmap == null) return;
        var size = bitmap.PixelSize;
        var src = item.Sw < 0
            ? new Rect(0, 0, size.Width, size.Height)
            : new Rect(item.Sx, item.Sy, item.Sw, item.Sh).Intersect(new Rect(0, 0, size.Width, size.Height));
        if (src.Width <= 0 || src.Height <= 0) return;
        using var clip = PushItemClip(ctx, item);
        using var rotate = Rotate(ctx, item);
        var dest = new Rect(item.X, item.Y, item.W, item.H);
        double v = Math.Min(1.0, item.Opacity);
        // aux = the exe's blit flag (draw.h): how the picture meets the screen at opacity v.
        switch (item.Aux)
        {
            case 1: // exe blit 0 (0x517298): the picture at full strength, its own alpha kept, v ignored
                ctx.DrawImage(bitmap, src, dest);
                return;
            case 0x10: // colour × v, the picture's alpha kept (0x51737c)
            case 0x20: // whitened by v, the picture's alpha kept (pixel shader 0x632d10)
                DrawFadeTint(ctx, EnsureWriteable(item.Texture, bitmap), src, dest, item.Aux == 0x20, v);
                return;
            case 0x100: // added at v
                DrawPlus(ctx, bitmap, src, dest, v);
                return;
            case 0x200: // subtracted: max(0, dst - src × v) (0x517b2f: invert, add, invert)
                DrawSubtract(ctx, bitmap, src, dest, v);
                return;
            case 0x100000: // alpha v, then added at v
                using (ctx.PushOpacity(v)) ctx.DrawImage(bitmap, src, dest);
                DrawPlus(ctx, bitmap, src, dest, v);
                return;
            case 0x2000: // added (ONE, ONE): the picture × item.Color (0xRRGGBB), nothing when black
                DrawAddTinted(ctx, EnsureWriteable(item.Texture, bitmap), src, dest, item.Color);
                return;
        }
        using var opacity = item.Opacity < 1 ? ctx.PushOpacity(item.Opacity) : (IDisposable?)null;
        ctx.DrawImage(bitmap, src, dest);
    }

    // A sprite on four corners (a 3D turn): the source rectangle mapped onto the quad by the
    // projective transform of the unit square (Heckbert), scaled to the rectangle's size.
    private void DrawSpriteQuad(DrawingContext ctx, in DrawItem item)
    {
        bool opaqueBlit = item.Aux == 1 || item.Aux == 0x10 || item.Aux == 0x20;
        if (!opaqueBlit && item.Opacity <= 0) return;
        var bitmap = Texture(item.Texture);
        if (bitmap == null) return;
        var size = bitmap.PixelSize;
        var src = item.Sw < 0
            ? new Rect(0, 0, size.Width, size.Height)
            : new Rect(item.Sx, item.Sy, item.Sw, item.Sh).Intersect(new Rect(0, 0, size.Width, size.Height));
        if (src.Width <= 0 || src.Height <= 0) return;
        double x0 = item.Q0x, y0 = item.Q0y, x1 = item.Q1x, y1 = item.Q1y, x2 = item.Q2x, y2 = item.Q2y, x3 = item.Q3x, y3 = item.Q3y;
        double dx1 = x1 - x2, dx2 = x3 - x2, dx3 = x0 - x1 + x2 - x3;
        double dy1 = y1 - y2, dy2 = y3 - y2, dy3 = y0 - y1 + y2 - y3;
        double g = 0, h = 0;
        if (Math.Abs(dx3) > 1e-9 || Math.Abs(dy3) > 1e-9)
        {
            double den = dx1 * dy2 - dx2 * dy1;
            if (Math.Abs(den) < 1e-12) return;
            g = (dx3 * dy2 - dx2 * dy3) / den;
            h = (dx1 * dy3 - dx3 * dy1) / den;
        }
        var quad = new Matrix(x1 - x0 + g * x1, y1 - y0 + g * y1, g,
                              x3 - x0 + h * x3, y3 - y0 + h * y3, h,
                              x0, y0, 1);
        using var clip = PushItemClip(ctx, item);
        using var transform = ctx.PushTransform(Matrix.CreateScale(1 / src.Width, 1 / src.Height) * quad);
        var dest = new Rect(0, 0, src.Width, src.Height);
        double v = Math.Min(1.0, item.Opacity);
        switch (item.Aux)
        {
            case 1:
                ctx.DrawImage(bitmap, src, dest);
                return;
            case 0x10:
            case 0x20:
                DrawFadeTint(ctx, EnsureWriteable(item.Texture, bitmap), src, dest, item.Aux == 0x20, v);
                return;
            case 0x100:
                DrawPlus(ctx, bitmap, src, dest, v);
                return;
            case 0x200:
                DrawSubtract(ctx, bitmap, src, dest, v);
                return;
            case 0x100000:
                using (ctx.PushOpacity(v)) ctx.DrawImage(bitmap, src, dest);
                DrawPlus(ctx, bitmap, src, dest, v);
                return;
            case 0x2000:
                DrawAddTinted(ctx, EnsureWriteable(item.Texture, bitmap), src, dest, item.Color);
                return;
        }
        using var opacity = item.Opacity < 1 ? ctx.PushOpacity(item.Opacity) : (IDisposable?)null;
        ctx.DrawImage(bitmap, src, dest);
    }

    // The exe's blit 0x2000 (0x5177c0: SRCBLEND / DESTBLEND ONE, texture × diffuse = the colour):
    // each pixel of the picture times the colour, added to the screen. Made per draw from the
    // texture's pixels; it only ever covers the save list item under the pointer.
    private readonly List<WriteableBitmap> _tinted = new();

    private WriteableBitmap EnsureWriteable(int textureId, Bitmap bitmap)
    {
        if (bitmap is WriteableBitmap wb) return wb;
        var converted = new WriteableBitmap(bitmap.PixelSize, bitmap.Dpi, PixelFormat.Bgra8888, AlphaFormat.Premul);
        using (var fb = converted.Lock())
            bitmap.CopyPixels(fb, AlphaFormat.Premul);
        if (textureId != MovieTextureId && _textures.TryGetValue(textureId, out var cur) && ReferenceEquals(cur, bitmap))
        {
            _textures[textureId] = converted;
            bitmap.Dispose();
        }
        return converted;
    }

    // Exe blit 0x10 (darken: rgb × v) and 0x20 (whiten: lerp(rgb, 255, v)), preserving premultiplied alpha.
    private unsafe void DrawFadeTint(DrawingContext ctx, WriteableBitmap wb, Rect src, Rect dest, bool toWhite, double v)
    {
        double clamped = Math.Clamp(v, 0.0, 1.0);
        if (toWhite ? clamped <= 0.001 : clamped >= 0.999)
        {
            ctx.DrawImage(wb, src, dest);
            return;
        }
        int sx = Math.Clamp((int)src.X, 0, wb.PixelSize.Width);
        int sy = Math.Clamp((int)src.Y, 0, wb.PixelSize.Height);
        int w = Math.Min((int)src.Width, wb.PixelSize.Width - sx);
        int h = Math.Min((int)src.Height, wb.PixelSize.Height - sy);
        if (w <= 0 || h <= 0) return;
        uint iv = (uint)Math.Round(clamped * 255.0);
        var tinted = new WriteableBitmap(new PixelSize(w, h), new Vector(96, 96), PixelFormat.Bgra8888, AlphaFormat.Premul);
        using (var from = wb.Lock())
        using (var to = tinted.Lock())
        {
            for (int y = 0; y < h; ++y)
            {
                byte* s = (byte*)from.Address + (sy + y) * from.RowBytes + sx * 4;
                byte* d = (byte*)to.Address + y * to.RowBytes;
                if (toWhite)
                {
                    for (int x = 0; x < w; ++x, s += 4, d += 4)
                    {
                        uint a = s[3];
                        d[0] = (byte)(s[0] + (a > s[0] ? (a - s[0]) * iv / 255 : 0));
                        d[1] = (byte)(s[1] + (a > s[1] ? (a - s[1]) * iv / 255 : 0));
                        d[2] = (byte)(s[2] + (a > s[2] ? (a - s[2]) * iv / 255 : 0));
                        d[3] = (byte)a;
                    }
                }
                else
                {
                    for (int x = 0; x < w; ++x, s += 4, d += 4)
                    {
                        d[0] = (byte)(s[0] * iv / 255);
                        d[1] = (byte)(s[1] * iv / 255);
                        d[2] = (byte)(s[2] * iv / 255);
                        d[3] = s[3];
                    }
                }
            }
        }
        ctx.DrawImage(tinted, new Rect(0, 0, w, h), dest);
        _tinted.Add(tinted);
    }

    private unsafe void DrawAddTinted(DrawingContext ctx, WriteableBitmap wb, Rect src, Rect dest, uint color)
    {
        uint r = (color >> 16) & 0xFF, g = (color >> 8) & 0xFF, b = color & 0xFF;
        if ((r | g | b) == 0) return;
        int sx = Math.Clamp((int)src.X, 0, wb.PixelSize.Width);
        int sy = Math.Clamp((int)src.Y, 0, wb.PixelSize.Height);
        int w = Math.Min((int)src.Width, wb.PixelSize.Width - sx);
        int h = Math.Min((int)src.Height, wb.PixelSize.Height - sy);
        if (w <= 0 || h <= 0) return;
        var tinted = new WriteableBitmap(new PixelSize(w, h), new Vector(96, 96), PixelFormat.Bgra8888, AlphaFormat.Premul);
        using (var from = wb.Lock())
        using (var to = tinted.Lock())
        {
            for (int y = 0; y < h; ++y)
            {
                byte* s = (byte*)from.Address + (sy + y) * from.RowBytes + sx * 4;
                byte* d = (byte*)to.Address + y * to.RowBytes;
                for (int x = 0; x < w; ++x, s += 4, d += 4)
                {
                    byte nb = (byte)(s[0] * b / 255), ng = (byte)(s[1] * g / 255), nr = (byte)(s[2] * r / 255);
                    d[0] = nb; d[1] = ng; d[2] = nr;
                    d[3] = Math.Max(nb, Math.Max(ng, nr));
                }
            }
        }
        using (ctx.PushRenderOptions(new RenderOptions { BitmapBlendingMode = BitmapBlendingMode.Plus }))
            ctx.DrawImage(tinted, new Rect(0, 0, w, h), dest);
        _tinted.Add(tinted);
    }

    private static void DrawPlus(DrawingContext ctx, Bitmap bitmap, Rect src, Rect dest, double v)
    {
        using var mode = ctx.PushRenderOptions(new RenderOptions { BitmapBlendingMode = BitmapBlendingMode.Plus });
        using var opacity = ctx.PushOpacity(v);
        ctx.DrawImage(bitmap, src, dest);
    }

    private WriteableBitmap? _whitePixel;

    private WriteableBitmap WhitePixel()
    {
        if (_whitePixel != null) return _whitePixel;
        _whitePixel = new WriteableBitmap(new PixelSize(1, 1), new Vector(96, 96), PixelFormat.Bgra8888, AlphaFormat.Premul);
        using var fb = _whitePixel.Lock();
        Marshal.WriteInt32(fb.Address, unchecked((int)0xFFFFFFFF));
        return _whitePixel;
    }

    // Exe blit 0x200 (0x517b2f): invert destination (Difference with white), add src × v, invert again.
    private void DrawSubtract(DrawingContext ctx, Bitmap bitmap, Rect src, Rect dest, double v)
    {
        var white = WhitePixel();
        var unit = new Rect(0, 0, 1, 1);
        using (ctx.PushRenderOptions(new RenderOptions { BitmapBlendingMode = BitmapBlendingMode.Difference }))
            ctx.DrawImage(white, unit, dest);
        DrawPlus(ctx, bitmap, src, dest, v);
        using (ctx.PushRenderOptions(new RenderOptions { BitmapBlendingMode = BitmapBlendingMode.Difference }))
            ctx.DrawImage(white, unit, dest);
    }

    private void DrawFill(DrawingContext ctx, in DrawItem item)
    {
        using var clip = PushItemClip(ctx, item);
        using var rotate = Rotate(ctx, item);
        var rect = new Rect(item.X, item.Y, item.W, item.H);
        Color col = Argb(item.Color);
        double v = Math.Clamp(item.Opacity, 0.0, 1.0);
        // Exe blit modes for solid-color CScriptObject (Aozora 0x031): 1 = opaque (ignore v),
        // 0x10 = darken (RGB * v), 0x20 = whiten (lerp to white by v), 0x100 = Plus, 0x200 = Subtract.
        if (item.Aux == 1)
        {
            ctx.FillRectangle(new SolidColorBrush(col), rect);
            return;
        }
        if (item.Aux == 0x10)
        {
            var c = Color.FromArgb(col.A, (byte)(col.R * v), (byte)(col.G * v), (byte)(col.B * v));
            ctx.FillRectangle(new SolidColorBrush(c), rect);
            return;
        }
        if (item.Aux == 0x20)
        {
            var c = Color.FromArgb(col.A,
                (byte)(col.R + (255 - col.R) * v),
                (byte)(col.G + (255 - col.G) * v),
                (byte)(col.B + (255 - col.B) * v));
            ctx.FillRectangle(new SolidColorBrush(c), rect);
            return;
        }
        var brush = new SolidColorBrush(col, v);
        if (item.Aux == 0x100)
        {
            using (ctx.PushRenderOptions(new RenderOptions { BitmapBlendingMode = BitmapBlendingMode.Plus }))
                ctx.FillRectangle(brush, rect);
            return;
        }
        if (item.Aux == 0x200)
        {
            var white = WhitePixel();
            var unit = new Rect(0, 0, 1, 1);
            using (ctx.PushRenderOptions(new RenderOptions { BitmapBlendingMode = BitmapBlendingMode.Difference }))
                ctx.DrawImage(white, unit, rect);
            using (ctx.PushRenderOptions(new RenderOptions { BitmapBlendingMode = BitmapBlendingMode.Plus }))
                ctx.FillRectangle(brush, rect);
            using (ctx.PushRenderOptions(new RenderOptions { BitmapBlendingMode = BitmapBlendingMode.Difference }))
                ctx.DrawImage(white, unit, rect);
            return;
        }
        ctx.FillRectangle(brush, rect);
    }

    private static Color Argb(uint v) => Color.FromArgb((byte)(v >> 24), (byte)(v >> 16), (byte)(v >> 8), (byte)v);

    // The core's half_width (text_layout.cpp): ASCII, half-width katakana, ¥ and ‾ take half a cell.
    // With a Latin font the core hands the half-width katakana over as U+00A1..U+00DF.
    private bool HalfWidth(int c) => c < 0x80 || (c >= 0xFF61 && c <= 0xFF9F) || c == 0xA5 || c == 0x203E
                                     || (_latinFont && c is >= 0xA1 and <= 0xDF);

    // The outline of a run as an area to fill, made once instead of stroking the glyphs in every frame.
    // The pixels are the same; the backlog, all text, draws in 12 ms instead of 16 (800 x 600, desktop CPU).
    private readonly Dictionary<(string Text, double Size, bool Bold, float Outline), Geometry> _outlines = new();

    private Geometry OutlineOf((string Text, double Size, bool Bold) run, Geometry geometry, float outline)
    {
        var key = (run.Text, run.Size, run.Bold, outline);
        if (_outlines.TryGetValue(key, out var area)) return area;
        if (_outlines.Count > 256) _outlines.Clear(); // a screen has some 100 runs
        area = geometry.GetWidenedGeometry(new Pen(Brushes.Black, outline * 2, lineJoin: PenLineJoin.Round));
        return _outlines[key] = area;
    }

    // A text run as the engine draws it: glyphs Sy high condensed to Sx wide, a dark outline, and
    // a vertical gradient over the run.
    private void DrawText(DrawingContext ctx, in DrawItem item, ReadOnlySpan<byte> strings)
    {
        if (item.Length <= 0 || item.Texture < 0 || item.Texture + item.Length > strings.Length) return;
        string text = Encoding.UTF8.GetString(strings.Slice(item.Texture, item.Length));
        bool bold = (item.Flags & DrawKinds.FlagBold) != 0;
        var key = (text, (double)item.Sy, bold);
        if (!_glyphs.TryGetValue(key, out var run))
        {
            if (_glyphs.Count > 2048) _glyphs.Clear();
            var typeface = new Typeface(MessageFont, FontStyle.Normal, bold ? FontWeight.Bold : FontWeight.Normal);
            var (emRatio, ascent) = CellMetrics(typeface);
            double em = item.Sy * emRatio;
            // The exe (0x467917) puts each GetGlyphOutline bitmap at the cell's top + tmAscent -
            // gmptGlyphOrigin.y, so the baseline sits tmAscent below the cell's top.
            double baseline = Math.Round(item.Sy * ascent);
            // Each glyph in its own cell, as the core laid the run out (text_layout half_width):
            // a full cell is em wide before the Sx/em scale, a half-width one half that. The
            // font's own advances would make a fully shown line narrower than the same line
            // drawn glyph by glyph while it types (issue #2: fonts that are not monospaced).
            var cells = new GeometryGroup { FillRule = FillRule.NonZero };
            double pen = 0;
            foreach (var rune in text.EnumerateRunes())
            {
                string ch = rune.ToString();
                double cell = HalfWidth(rune.Value) ? em / 2 : em;
                var formatted = new FormattedText(ch, CultureInfo.CurrentCulture, FlowDirection.LeftToRight, typeface, em, Brushes.White);
                if (formatted.BuildGeometry(new Point(0, baseline - formatted.Baseline)) is { } glyph)
                {
                    // A font whose advance is not the cell's (proportional Latin): a wider glyph is
                    // condensed to the cell, a narrower one centred in it, so letters neither run
                    // into each other nor leave gaps. MS Gothic's advances are the cells: unchanged.
                    double advance = formatted.WidthIncludingTrailingWhitespace, k = 1, dx = 0;
                    if (advance > cell + 0.01) k = cell / advance;
                    else if (advance > 0 && advance < cell - 0.01) dx = (cell - advance) / 2;
                    glyph.Transform = new MatrixTransform(Matrix.CreateScale(k, 1) * Matrix.CreateTranslation(pen + dx, 0));
                    cells.Children.Add(glyph);
                }
                pen += cell;
            }
            run = (cells.Children.Count > 0 ? cells : null, em);
            _glyphs[key] = run;
        }
        var geometry = run.Geometry;
        if (geometry == null) return;

        IBrush fill = (item.Flags & DrawKinds.FlagGradient) != 0
            ? new LinearGradientBrush
            {
                StartPoint = new RelativePoint(0, 0, RelativeUnit.Relative),
                EndPoint = new RelativePoint(0, 1, RelativeUnit.Relative),
                GradientStops = { new GradientStop(Argb(item.Color), 0.1), new GradientStop(Argb(item.Color2), 0.9) }
            }
            : new SolidColorBrush(Argb(item.Color));
        using var clip = PushItemClip(ctx, item);
        using var opacity = item.Opacity < 1 ? ctx.PushOpacity(item.Opacity) : (IDisposable?)null;
        double tx = item.X, ty = item.Y;
        if ((item.Flags & DrawKinds.FlagInkCentre) != 0)
        {
            // The ink box (with the outline when drawn) centred on (X, Y), its size halved toward
            // zero as the exe does (CConfigString 0x45bf17).
            double kx = item.Sx / run.Em, o = (item.Flags & DrawKinds.FlagNoOutline) == 0 ? item.Outline : 0;
            var b = geometry.Bounds;
            double left = b.Left * kx - o, top = b.Top - o;
            int w = (int)Math.Ceiling(b.Right * kx + o - left), h = (int)Math.Ceiling(b.Bottom + o - top);
            tx = item.X - w / 2 - left;
            ty = item.Y - h / 2 - top;
        }
        using (ctx.PushTransform(Matrix.CreateScale(item.Sx / run.Em, 1) * Matrix.CreateTranslation(tx, ty)))
        {
            if ((item.Flags & DrawKinds.FlagNoOutline) == 0 && item.Outline > 0)
                ctx.DrawGeometry(new SolidColorBrush(Argb(item.Color3)), null, OutlineOf(key, geometry, item.Outline));
            ctx.DrawGeometry(fill, null, geometry);
        }
    }

    // A transition: its picture (the group's items) drawn once into a bitmap. Without aux it is
    // drawn faded over the live screen; with aux the core computes each frame from it (and from
    // the picture of the group named by Length, for a crossfade) as the exe draws the transition.
    private void DrawGroup(DrawingContext ctx, in DrawItem begin, ReadOnlySpan<DrawItem> items, ReadOnlySpan<byte> strings)
    {
        if (!_groups.TryGetValue(begin.Texture, out var group))
        {
            var picture = new RenderTargetBitmap(new PixelSize(ScreenWidth, ScreenHeight));
            using (var pctx = picture.CreateDrawingContext())
            {
                pctx.FillRectangle(Brushes.Black, new Rect(0, 0, ScreenWidth, ScreenHeight));
                DrawItems(pctx, items, strings, worldOnly: false, null);
            }
            _groups[begin.Texture] = group = new Group { Picture = picture };
        }
        if (begin.Aux == 0 || _game == null)
        {
            if (begin.Opacity <= 0) return; // a picture kept only for another group
            using (ctx.PushOpacity(Math.Clamp(begin.Opacity, 0, 1)))
                ctx.DrawImage(group.Picture, new Rect(0, 0, ScreenWidth, ScreenHeight));
            return;
        }
        Pixels(group);
        byte[]? second = begin.Length != 0 && _groups.TryGetValue(begin.Length, out var other) ? Pixels(other) : null;
        if (group.Cut != begin.Aux2)
        {
            group.Cut = begin.Aux2;
            group.Scratch ??= new byte[group.Pixels!.Length];
            group.Wiped ??= new WriteableBitmap(new PixelSize(ScreenWidth, ScreenHeight), new Vector(96, 96),
                PixelFormat.Bgra8888, AlphaFormat.Premul);
            _game.TransitionBlend(begin.Aux, begin.Aux2, group.Pixels, second, group.Scratch);
            using var buf = group.Wiped.Lock();
            Marshal.Copy(group.Scratch, 0, buf.Address, group.Scratch.Length);
        }
        ctx.DrawImage(group.Wiped!, new Rect(0, 0, ScreenWidth, ScreenHeight));
    }

    private static byte[] Pixels(Group group)
    {
        if (group.Pixels != null) return group.Pixels;
        group.Pixels = new byte[ScreenWidth * ScreenHeight * 4];
        // Use CopyPixels(ILockedFramebuffer, AlphaFormat) into a Bgra8888 target so Skia
        // converts Android's platform-native Rgba8888 RenderTargetBitmap into BGRA instead
        // of dumping raw RGBA bytes and swapping R/B channels.
        using var tmp = new WriteableBitmap(new PixelSize(ScreenWidth, ScreenHeight), new Vector(96, 96),
            PixelFormat.Bgra8888, AlphaFormat.Premul);
        using (var fb = tmp.Lock())
        {
            group.Picture.CopyPixels(fb, AlphaFormat.Premul);
            for (int y = 0; y < ScreenHeight; y++)
                Marshal.Copy(fb.Address + y * fb.RowBytes, group.Pixels, y * ScreenWidth * 4, ScreenWidth * 4);
        }
        return group.Pixels;
    }

    // --- Textures ---

    // The movie's picture (texture id 1 << 30, Game::MovieTexture): copied from the core when it changes.
    private const int MovieTextureId = 1 << 30;
    private WriteableBitmap? _movie;
    private int _movieSerial = -1;

    private Bitmap? MovieTexture()
    {
        if (_game == null || !_game.MovieFrame(out var bgra, out int w, out int h, out int serial)) return null;
        if (_movie == null || _movie.PixelSize.Width != w || _movie.PixelSize.Height != h)
        {
            _movie?.Dispose();
            _movie = new WriteableBitmap(new PixelSize(w, h), new Vector(96, 96), PixelFormat.Bgra8888, AlphaFormat.Premul);
            _movieSerial = -1;
        }
        if (serial != _movieSerial)
        {
            using var fb = _movie.Lock();
            unsafe
            {
                for (int y = 0; y < h; y++)
                    Buffer.MemoryCopy((byte*)bgra + (long)y * w * 4, (byte*)fb.Address + (long)y * fb.RowBytes, fb.RowBytes, w * 4);
            }
            _movieSerial = serial;
        }
        return _movie;
    }

    private Bitmap? Texture(int id)
    {
        if (id == MovieTextureId) return MovieTexture();
        if (_textures.TryGetValue(id, out var cached)) return cached;
        Bitmap? bitmap = null;
        try
        {
            bitmap = LoadTexture(id);
        }
        catch (Exception ex)
        {
            Console.Error.WriteLine($"[texture {id}] {ex.Message}");
        }
        _textures[id] = bitmap;
        return bitmap;
    }

    private Bitmap? LoadTexture(int id)
    {
        if (_game == null) return null;
        using var doc = JsonDocument.Parse(_game.Texture(id));
        var info = doc.RootElement;
        if (info.ValueKind != JsonValueKind.Object) return null;
        bool keyed = info.TryGetProperty("Keyed", out var k) && k.ValueKind == JsonValueKind.True;
        byte[]? data;
        if (info.TryGetProperty("Path", out var path))
        {
            // Files on disk (save thumbnails) carry "|version" so a rewritten file is reloaded.
            string p = path.GetString() ?? "";
            int bar = p.LastIndexOf('|');
            if (bar >= 0) p = p[..bar];
            data = File.Exists(p) ? File.ReadAllBytes(p) : null;
        }
        else
        {
            string arc = info.GetProperty("Archive").GetString() ?? "";
            data = _game.ReadFile(arc, info.GetProperty("File").GetString() ?? "");
            if (arc == "@nmv")
            {
                _nmvTextureIds.Enqueue(id);
                while (_nmvTextureIds.Count > 96)
                {
                    int oldId = _nmvTextureIds.Dequeue();
                    if (_textures.Remove(oldId, out var oldBmp)) oldBmp?.Dispose();
                }
            }
        }
        if (data == null) return null;
        var bitmap = Decode(data, keyed);
        if (bitmap == null) return null;

        var e = info.GetProperty("Effect");
        int flags = e.GetProperty("Flags").GetInt32() & ~0x40000;
        byte[]? maskData = null;
        if (info.TryGetProperty("MaskArchive", out var ma) && info.TryGetProperty("MaskFile", out var mf))
            maskData = _game.ReadFile(ma.GetString() ?? "", mf.GetString() ?? "");
        byte[]? patchData = null;
        int patchX = 0, patchY = 0;
        if (info.TryGetProperty("PatchArchive", out var pa) && info.TryGetProperty("PatchFile", out var pf))
        {
            patchData = _game.ReadFile(pa.GetString() ?? "", pf.GetString() ?? "");
            if (info.TryGetProperty("PatchX", out var px)) patchX = px.GetInt32();
            if (info.TryGetProperty("PatchY", out var py)) patchY = py.GetInt32();
        }
        if (flags == 0 && maskData == null && patchData == null) return bitmap;
        var size = bitmap.PixelSize;
        var result = new WriteableBitmap(size, bitmap.Dpi, PixelFormat.Bgra8888, AlphaFormat.Premul);
        using (var fb = result.Lock())
        {
            bitmap.CopyPixels(fb, AlphaFormat.Premul);
            if (patchData != null)
            {
                var decodedPatch = NativeImage.Decode(patchData, blackIsTransparent: true);
                if (decodedPatch != null)
                {
                    var (pbgra, pw, ph) = decodedPatch.Value;
                    unsafe
                    {
                        byte* dstBase = (byte*)fb.Address;
                        for (int py = 0; py < ph; ++py)
                        {
                            int dy = patchY + py;
                            if (dy < 0 || dy >= size.Height) continue;
                            byte* dstRow = dstBase + dy * fb.RowBytes;
                            int srcRowOff = py * pw * 4;
                            for (int px = 0; px < pw; ++px)
                            {
                                int dx = patchX + px;
                                if (dx < 0 || dx >= size.Width) continue;
                                int so = srcRowOff + px * 4;
                                if (pbgra[so + 3] == 0) continue;
                                byte* d = dstRow + dx * 4;
                                d[0] = pbgra[so];
                                d[1] = pbgra[so + 1];
                                d[2] = pbgra[so + 2];
                                d[3] = 255;
                            }
                        }
                    }
                }
            }
            if (maskData != null)
                NativeImage.ApplyMask(fb.Address, size.Width, size.Height, fb.RowBytes, maskData);
            if (flags != 0)
                NativeImage.ApplyEffect(fb.Address, size.Width, size.Height, fb.RowBytes, flags,
                    e.GetProperty("V1").GetInt32(), e.GetProperty("V2").GetInt32(), e.GetProperty("V3").GetInt32());
        }
        bitmap.Dispose();
        return result;
    }

    /// <summary>PNG / BMP through the UI toolkit; GRP and keyed BMP patches through nexas_core.</summary>
    public static Bitmap? Decode(byte[] data, bool blackIsTransparent)
    {
        var native = NativeImage.Decode(data, blackIsTransparent);
        if (native == null)
        {
            try
            {
                using var ms = new MemoryStream(data);
                return new Bitmap(ms);
            }
            catch
            {
                return null;
            }
        }
        var (bgra, w, h) = native.Value;
        var result = new WriteableBitmap(new PixelSize(w, h), new Vector(96, 96), PixelFormat.Bgra8888, AlphaFormat.Premul);
        using (var buf = result.Lock())
            for (int y = 0; y < h; y++)
                Marshal.Copy(bgra, y * w * 4, buf.Address + y * buf.RowBytes, w * 4);
        return result;
    }
}
