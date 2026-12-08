using System.Runtime.InteropServices;
using Avalonia;
using Avalonia.Media;
using Avalonia.Media.Imaging;
using Avalonia.Platform;

namespace OpenNeXAS.Player.UI;

/// <summary>
/// Caches each game .exe's icon bitmap and its vivid dominant hue for subtle card tinting.
/// </summary>
public static class GameIcons
{
    private static readonly Dictionary<string, Task<(Bitmap? Icon, Color? Colour)>> s_icons =
        new(OperatingSystem.IsWindows() || OperatingSystem.IsMacOS() ? StringComparer.OrdinalIgnoreCase : StringComparer.Ordinal);

    public static Task<(Bitmap? Icon, Color? Colour)> Of(string? exe)
    {
        if (string.IsNullOrEmpty(exe))
            return Task.FromResult<(Bitmap?, Color?)>((null, null));
        lock (s_icons)
        {
            if (!s_icons.TryGetValue(exe, out var task))
                s_icons[exe] = task = Task.Run(() => Read(exe));
            return task;
        }
    }

    private static (Bitmap?, Color?) Read(string exe)
    {
        try
        {
            if (!File.Exists(exe) || ExeIcon.Read(exe) is not { } ico)
                return (null, null);
            var bmp = new Bitmap(new MemoryStream(ico));
            return (bmp, ExtractDominantColour(bmp));
        }
        catch
        {
            return (null, null);
        }
    }

    private const int Hues = 12;

    private static unsafe Color? ExtractDominantColour(Bitmap bitmap)
    {
        try
        {
            int w = bitmap.PixelSize.Width, h = bitmap.PixelSize.Height;
            if (w <= 0 || h <= 0) return null;
            using var wb = new WriteableBitmap(new PixelSize(w, h), new Vector(96, 96), PixelFormat.Bgra8888, AlphaFormat.Unpremul);
            using var fb = wb.Lock();
            bitmap.CopyPixels(new PixelRect(0, 0, w, h), fb.Address, fb.RowBytes * h, fb.RowBytes);

            var weights = new double[Hues];
            var sums = new (double R, double G, double B)[Hues];
            int step = Math.Max(1, Math.Max(w, h) / 48);
            byte* basePtr = (byte*)fb.Address;

            for (int y = 0; y < h; y += step)
            {
                byte* row = basePtr + y * fb.RowBytes;
                for (int x = 0; x < w; x += step)
                {
                    byte b = row[x * 4], g = row[x * 4 + 1], r = row[x * 4 + 2], a = row[x * 4 + 3];
                    if (a < 128) continue;
                    int max = Math.Max(r, Math.Max(g, b)), min = Math.Min(r, Math.Min(g, b));
                    if (max < 40) continue;
                    double sat = (max - min) / (double)max;
                    if (sat < 0.2) continue;
                    double hue = HueOf(r, g, b, max, min);
                    int bucket = (int)(hue / (360.0 / Hues)) % Hues;
                    double weight = sat * sat * (max / 255.0);
                    weights[bucket] += weight;
                    sums[bucket].R += r * weight;
                    sums[bucket].G += g * weight;
                    sums[bucket].B += b * weight;
                }
            }

            int best = 0;
            for (int i = 1; i < Hues; i++)
                if (weights[i] > weights[best]) best = i;
            if (weights[best] < 0.5) return null;
            double wt = weights[best];
            return Color.FromRgb((byte)Math.Round(sums[best].R / wt), (byte)Math.Round(sums[best].G / wt), (byte)Math.Round(sums[best].B / wt));
        }
        catch
        {
            return null;
        }
    }

    private static double HueOf(int r, int g, int b, int max, int min)
    {
        double d = max - min;
        if (d <= 0) return 0;
        double h = max == r ? ((g - b) / d) % 6 : max == g ? (b - r) / d + 2 : (r - g) / d + 4;
        h *= 60.0;
        return h < 0 ? h + 360.0 : h;
    }
}
