using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.Linq;
using System.Runtime.InteropServices;

// What falls in the window of the launcher and when, by the date of the computer, both days included. KrinikOblivionSnow.cs moves and draws it.
// [OWNER] 23 December 2026 Minsk, KUMM ideas/oblivion/39_launcher_seasons.md: 17:06 snow from 20 December to 20 January · 17:50 white and pink
// petals of blossoming gardens from 20 March to 20 May · 17:51 yellow, orange and red leaves of maple, oak and birch from 20 September to 20 November.
enum Falling { None, Snow, Petals, Leaves }

// One depth of the picture: share of the flakes, radius, opacity and speed of the fall in pixels of the 960 x 540 window, how much of the wind it takes.
struct Depth
{
    public float Share, R0, R1, Light0, Light1, Fall0, Fall1, Wind;
    public Depth(float share, float r0, float r1, float light0, float light1, float fall0, float fall1, float wind)
    { Share = share; R0 = r0; R1 = r1; Light0 = light0; Light1 = light1; Fall0 = fall0; Fall1 = fall1; Wind = wind; }
}

sealed class Season
{
    public Falling Kind;
    public int Count;            // flakes at the peak of a storm
    public float Usual, Waves, Storm;   // the share of them on a quiet day, how far it goes up and down, what a storm adds
    public Depth[] Depths;
    public float Sway0, Sway1;   // how fast a flake swings to the side
    public int Sizes, Looks;     // sizes in a depth, looks of a size: colours, for leaves the kinds of the tree too

    public static readonly Season Snow = new Season
    {
        Kind = Falling.Snow, Count = 340, Usual = .34f, Waves = .16f, Storm = .50f, Sway0 = 3f, Sway1 = 9f, Sizes = 4, Looks = 1,
        Depths = new[]
        {
            new Depth(.48f, 1.1f, 1.7f, .40f, .60f, 27f, 34f, .45f),
            new Depth(.34f, 2.0f, 3.0f, .50f, .72f, 38f, 48f, .70f),
            new Depth(.18f, 3.6f, 5.4f, .55f, .80f, 54f, 67f, 1f),
        },
    };
    // A petal is light: it falls slowly and swings far.
    public static readonly Season Petals = new Season
    {
        Kind = Falling.Petals, Count = 160, Usual = .46f, Waves = .20f, Storm = .34f, Sway0 = 10f, Sway1 = 24f, Sizes = 2, Looks = 8,
        Depths = new[]
        {
            new Depth(.44f, 2.6f, 3.3f, .72f, .88f, 19f, 25f, .55f),
            new Depth(.36f, 4.0f, 5.0f, .85f, .97f, 26f, 34f, .80f),
            new Depth(.20f, 6.2f, 8.0f, .95f, 1f, 36f, 47f, 1.1f),
        },
    };
    public static readonly Season Leaves = new Season
    {
        Kind = Falling.Leaves, Count = 78, Usual = .46f, Waves = .20f, Storm = .34f, Sway0 = 12f, Sway1 = 30f, Sizes = 2, Looks = 9,
        Depths = new[]
        {
            new Depth(.44f, 5.2f, 6.4f, .78f, .92f, 25f, 33f, .50f),
            new Depth(.35f, 8.0f, 9.6f, .92f, 1f, 34f, 44f, .75f),
            new Depth(.21f, 11.5f, 14f, 1f, 1f, 46f, 60f, 1f),
        },
    };

    public static Falling On(DateTime day)
    {
        int d = day.Month * 100 + day.Day;
        return d >= 1220 || d <= 120 ? Falling.Snow : d >= 320 && d <= 520 ? Falling.Petals : d >= 920 && d <= 1120 ? Falling.Leaves : Falling.None;
    }

    public static Season Of(Falling kind) => kind == Falling.Petals ? Petals : kind == Falling.Leaves ? Leaves : Snow;
}

// A petal or a leaf, drawn once for a size: premultiplied pixels, the shape lies inside the circle of Radius around the middle, so it can be
// turned any way. [TESTED: 2026-12-23, KUMM testcases/tools/komp054_snow.py, check and sheet, and by the eye of Nikolai]
sealed class Shape
{
    public int Side;
    public float Radius;
    public uint[] Pixels;
    const int FINE = 4;   // drawn so many times larger and made small once, veins and teeth stay clean

    public static Shape Draw(Falling kind, int look, float radius)
    {
        int side = 2 * (int)Math.Ceiling(radius) + 3;
        var shape = new Shape { Side = side, Radius = radius, Pixels = new uint[side * side] };
        using (var large = new Bitmap(side * FINE, side * FINE, PixelFormat.Format32bppPArgb))
        using (var small = new Bitmap(side, side, PixelFormat.Format32bppPArgb))
        {
            using (var g = Graphics.FromImage(large))
            {
                g.SmoothingMode = SmoothingMode.AntiAlias;
                g.TranslateTransform(side * FINE / 2f, side * FINE / 2f);
                g.ScaleTransform(radius * FINE, radius * FINE);
                if (kind == Falling.Petals) Petal(g, look); else Leaf(g, look);
            }
            using (var g = Graphics.FromImage(small))
            using (var clean = new ImageAttributes())
            {
                clean.SetWrapMode(WrapMode.TileFlipXY);   // no dark rim out of the nothing beside the picture
                g.InterpolationMode = InterpolationMode.HighQualityBicubic;
                g.PixelOffsetMode = PixelOffsetMode.HighQuality;
                g.DrawImage(large, new Rectangle(0, 0, side, side), 0, 0, large.Width, large.Height, GraphicsUnit.Pixel, clean);
            }
            var data = small.LockBits(new Rectangle(0, 0, side, side), ImageLockMode.ReadOnly, PixelFormat.Format32bppPArgb);
            try
            {
                var row = new int[side];
                for (int y = 0; y < side; y++)
                {
                    Marshal.Copy(data.Scan0 + y * data.Stride, row, 0, side);
                    for (int x = 0; x < side; x++) shape.Pixels[y * side + x] = (uint)row[x];
                }
            }
            finally { small.UnlockBits(data); }
        }
        return shape;
    }

    static Color Rgb(int rgb, int a = 255) => Color.FromArgb(a, rgb >> 16 & 255, rgb >> 8 & 255, rgb & 255);

    // --- Petals. The base points down. Looks 0 to 3: white, blush, pink and rose with the notch of a cherry, 4 to 7 the same round as an apple's.
    static readonly (int rim, int heart, int line)[] Blossom =
        { (0xFFFFFF, 0xFFDCE6, 0xD99BB0), (0xFFF1F5, 0xF9BFD0, 0xCF7F9A), (0xFDD6E1, 0xF19DB8, 0xBF6485), (0xF9B9CC, 0xE5799D, 0xA84A70) };

    static void Petal(Graphics g, int look)
    {
        var (rim, heart, line) = Blossom[look % 4];
        float notch = look < 4 ? -.74f : -.90f;
        using (var path = new GraphicsPath())
        {
            path.AddBezier(0f, .92f, .40f, .90f, .82f, .26f, .68f, -.40f);
            path.AddBezier(.68f, -.40f, .58f, -.84f, .20f, -.99f, 0f, notch);
            path.AddBezier(0f, notch, -.20f, -.99f, -.58f, -.84f, -.68f, -.40f);
            path.AddBezier(-.68f, -.40f, -.82f, .26f, -.40f, .90f, 0f, .92f);
            path.CloseFigure();
            using (var fill = new LinearGradientBrush(new PointF(0, 1f), new PointF(0, -1f), Rgb(heart), Rgb(rim)))
            {
                fill.Blend = new Blend { Factors = new[] { 0f, .55f, 1f, 1f }, Positions = new[] { 0f, .35f, .75f, 1f } };
                g.FillPath(fill, path);
            }
            using (var vein = new Pen(Rgb(line, 60), .045f))
            {
                g.DrawBezier(vein, 0f, .80f, .02f, .40f, .03f, .05f, 0f, -.40f);
                g.DrawBezier(vein, 0f, .72f, .16f, .30f, .26f, .05f, .30f, -.38f);
                g.DrawBezier(vein, 0f, .72f, -.16f, .30f, -.26f, .05f, -.30f, -.38f);
            }
            using (var edge = new Pen(Rgb(line, 105), .06f)) g.DrawPath(edge, path);   // a white petal is seen on a white cloud too
        }
    }

    // --- Leaves. The stem points down. Looks 0 to 2 maple, 3 to 5 oak, 6 to 8 birch, each in yellow, orange and red.
    static readonly (int middle, int rim, int vein)[] Autumn = { (0xF6CE45, 0xD99A1C, 0x9A6A14), (0xF09A34, 0xCF5F17, 0x8A3C10), (0xDB4A2C, 0xA32218, 0x661010) };

    static void Leaf(Graphics g, int look)
    {
        var (middle, rim, vein) = Autumn[look % 3];
        int tree = look / 3;
        var outline = tree == 0 ? Maple() : tree == 1 ? Oak() : Birch();
        float foot = tree == 0 ? .24f : tree == 1 ? .66f : .56f, top = tree == 0 ? -.86f : -.80f;
        using (var path = new GraphicsPath())
        {
            if (tree == 1) path.AddClosedCurve(outline, .4f); else path.AddPolygon(outline);
            using (var stem = new Pen(Rgb(vein), .075f) { StartCap = LineCap.Round, EndCap = LineCap.Round })
                g.DrawBezier(stem, 0f, foot - .06f, .01f, foot + .12f, .05f, .80f, .10f, .95f);
            using (var fill = new PathGradientBrush(path) { CenterColor = Rgb(middle), SurroundColors = new[] { Rgb(rim) }, CenterPoint = new PointF(0f, tree == 0 ? -.05f : -.1f) })
            {
                fill.FocusScales = new PointF(.25f, .25f);
                g.FillPath(fill, path);
            }
            using (var thin = new Pen(Rgb(vein, 150), .04f))
            {
                g.DrawLine(thin, 0f, foot, 0f, top);
                foreach (var (y0, x1, y1) in Veins[tree])
                {
                    g.DrawLine(thin, 0f, y0, x1, y1);
                    g.DrawLine(thin, 0f, y0, -x1, y1);
                }
            }
            using (var edge = new Pen(Rgb(vein, 120), .035f) { LineJoin = LineJoin.Round }) g.DrawPath(edge, path);
        }
    }

    static readonly (float y0, float x1, float y1)[][] Veins =
    {
        new[] { (.20f, .68f, -.42f), (.20f, .44f, .18f), (-.30f, .20f, -.62f) },
        new[] { (.38f, .22f, .22f), (.10f, .32f, -.10f), (-.20f, .36f, -.42f), (-.48f, .20f, -.66f) },
        new[] { (.36f, .42f, .10f), (.10f, .36f, -.16f), (-.16f, .24f, -.40f), (-.40f, .12f, -.58f) },
    };

    static PointF[] Mirrored(IEnumerable<PointF> right)   // from the tip down the right side, back up the left one
    {
        var one = right.ToArray();
        return one.Concat(one.Reverse().Where(p => p.X != 0f).Select(p => new PointF(-p.X, p.Y))).ToArray();
    }

    static PointF[] Maple() => Mirrored(new[]
    {
        new PointF(0f, -1f), new PointF(.13f, -.72f), new PointF(.31f, -.80f), new PointF(.23f, -.36f), new PointF(.48f, -.64f), new PointF(.55f, -.51f),
        new PointF(.85f, -.52f), new PointF(.75f, -.29f), new PointF(.95f, -.14f), new PointF(.52f, .10f), new PointF(.60f, .32f), new PointF(.12f, .23f), new PointF(.03f, .26f),
    });

    // Round lobes, widest above the middle.
    static PointF[] Oak() => Mirrored(Enumerable.Range(0, 27).Select(i =>
    {
        double s = i / 26.0, body = .60 * Math.Pow(Math.Sin(Math.PI * Math.Pow(s, .74)), .72);
        return new PointF(i == 0 || i == 26 ? 0f : (float)(body * (.73 + .27 * Math.Cos(2 * Math.PI * (3.7 * s - .12)))), (float)(-.96 + 1.64 * s));
    }));

    // A drop with a sharp tip and small teeth, widest below the middle.
    static PointF[] Birch() => Mirrored(Enumerable.Range(0, 23).Select(i =>
    {
        double s = i / 22.0, body = .80 * Math.Pow(s, 1.05) * Math.Pow(Math.Max(0, 1 - Math.Pow(s, 4.2)), .62);
        return new PointF(i == 0 || i == 22 ? 0f : (float)(body + (i % 2 == 0 ? -.028 : .028)), (float)(-.97 + 1.54 * s));
    }));
}
