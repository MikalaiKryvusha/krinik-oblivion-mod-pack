using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Imaging;
using System.Globalization;
using System.Linq;
using System.Runtime.InteropServices;
using System.Windows.Forms;

// Snow, petals or leaves in the window of the launcher, by themselves on the days KrinikOblivionSeasons.cs names. A flake is any of the three.
// [OWNER] 23 December 2026 17:06 Minsk, KUMM ideas/oblivion/38_launcher_snow.md: the wind and the density change by chance, quiet but beautiful.
//
// How it is drawn. `bits` is the picture of the window with the flakes in it. A step takes every flake out again by the pixels saved under
// it, moves it, puts it in and copies these small rectangles to the window. Nothing is invalidated: the window paints its background
// for the bounding box of a change, and flakes are everywhere. The buttons and panels are windows of their own, Windows clips them out.
// The high byte of a pixel of `bits` says how much of the wallpaper is open there, so a flake goes behind the logo and the letters.
//
// Efficient code, KUMM researches/efficient-code: trigger, a timer while the snow is seen · inputs, the picture of the window and the clock ·
// N, the pixels of at most Season.Count small flakes · static, the picture and the discs or shapes, built once per scale · budget, 4 ms a step at
// 300 % · measurement, KRINIK_LAUNCHER_PERF=1 writes mean and worst step. A minimized window has no timer running. [TESTED: 2026-12-23, KUMM testcases/tools/komp054_snow.py]
sealed class Snow : IDisposable
{
    const int STEP_MS = 15, LOOK_MS = 250, MANY = 130, PARTS = 4;
    readonly float margin;     // a flake turns up and leaves outside of the window

    [DllImport("user32.dll")] static extern IntPtr GetDC(IntPtr window);
    [DllImport("user32.dll")] static extern int ReleaseDC(IntPtr window, IntPtr dc);
    [DllImport("user32.dll")] static extern IntPtr WindowFromPoint(Point p);
    [DllImport("user32.dll")] static extern IntPtr GetAncestor(IntPtr window, uint kind);
    [DllImport("user32.dll")] static extern bool SystemParametersInfo(uint action, uint size, out int value, uint change);
    [DllImport("gdi32.dll")] static extern IntPtr CreateDIBSection(IntPtr dc, ref Header header, uint usage, out IntPtr bits, IntPtr section, uint offset);
    [DllImport("gdi32.dll")] static extern IntPtr CreateCompatibleDC(IntPtr dc);
    [DllImport("gdi32.dll")] static extern bool DeleteDC(IntPtr dc);
    [DllImport("gdi32.dll")] static extern IntPtr SelectObject(IntPtr dc, IntPtr thing);
    [DllImport("gdi32.dll")] static extern bool DeleteObject(IntPtr thing);
    [DllImport("gdi32.dll")] static extern bool BitBlt(IntPtr to, int x, int y, int w, int h, IntPtr from, int sx, int sy, uint how);
    [DllImport("gdi32.dll")] static extern bool GdiFlush();
    [DllImport("kernel32.dll", EntryPoint = "RtlMoveMemory")] static extern void CopyMemory(IntPtr to, IntPtr from, UIntPtr bytes);
    [StructLayout(LayoutKind.Sequential)]
    struct Header { public int Size, Width, Height; public short Planes, Bits; public int Compression, ImageSize, XPels, YPels, Used, Important; }
    const uint GA_ROOT = 2, SPI_GETCLIENTAREAANIMATION = 0x1042, SRCCOPY = 0x00CC0020;

    sealed class Flake
    {
        public float X, Y, Fall, Light, Wind, Sway, Period, Phase;
        public float Rank;          // 0 to 1: the density at which this flake is there
        public int Disc;            // its picture: depth, size, look
        public float Angle, Spin, Tilt, Flip, Own;   // a petal or a leaf turns in the picture and over, by a clock of its own that a storm speeds up
        public Rectangle Drawn;     // where it lies in the picture, empty: nowhere
        public int[] Under;         // the pixels it covers there
    }
    // A soft disc, drawn once for every quarter of a pixel, across and down. On whole pixels a slow flake would jerk.
    struct Disc { public int Side; public byte[][] Light; }

    readonly MetalWindow window;
    readonly Timer timer = new Timer();
    readonly Stopwatch clock = Stopwatch.StartNew();
    readonly Random random;
    readonly Noise noise;
    readonly Season season;
    readonly Flake[] flakes;
    readonly Rectangle[] before;
    readonly Disc[] discs;      // snow
    readonly Shape[] shapes;    // petals and leaves
    int[] row;                  // one row of a flake
    IntPtr bits, section, memory, stock;
    Bitmap picture;
    Size size;
    Rectangle inside;
    float zoom;
    int version = -1;
    double last, nextLook, time, start;
    bool moving, seen, broken;
    readonly bool still;

    // A stand names the day, the seed and a Windows without animations, or a snow that begins right before a storm:
    // KRINIK_LAUNCHER_SNOW=2026-12-31;7;still, 2026-12-31;7;storm
    static string[] Stand => (Environment.GetEnvironmentVariable("KRINIK_LAUNCHER_SNOW") ?? "").Split(';');
    public static Falling Today =>
        Season.On(DateTime.TryParseExact(Stand[0], "yyyy-MM-dd", CultureInfo.InvariantCulture, DateTimeStyles.None, out var day) ? day : DateTime.Now);

    public Snow(MetalWindow window)
    {
        this.window = window;
        season = Season.Of(Today);
        flakes = new Flake[season.Count];
        before = new Rectangle[season.Count];
        if (season.Kind == Falling.Snow) discs = new Disc[season.Sizes * season.Depths.Length];
        else shapes = new Shape[season.Sizes * season.Looks * season.Depths.Length];
        margin = season.Depths.Max(d => d.R1) + 1f;
        var stand = Stand;
        still = stand.Length > 2 && stand[2] == "still";
        random = new Random(stand.Length > 1 && int.TryParse(stand[1], out int seed) ? seed : Environment.TickCount);
        noise = new Noise(random);
        if (stand.Length > 2 && stand[2] == "storm")
        {
            for (double t = 0, best = 0; t < 1200; t += .5)
                if (Snowstorm(t) * Gale(t) > best) { best = Snowstorm(t) * Gale(t); time = Math.Max(0, t - 9); }
            start = time;
        }
        int at = 0;
        int looks = season.Sizes * season.Looks;
        for (int depth = 0; depth < season.Depths.Length; depth++)
            for (int n = depth == season.Depths.Length - 1 ? flakes.Length - at : (int)Math.Round(flakes.Length * season.Depths[depth].Share); n > 0; n--)
            {
                var flake = flakes[at] = new Flake { Disc = depth * looks };
                // An even spread of ranks inside each depth, so a thin snow still has all three depths.
                flake.Rank = Math.Min(1f, (n - Next(0f, 1f)) / (flakes.Length * season.Depths[depth].Share));
                Turn(flake);
                flake.Y = Next(0f, 1f) * window.ClientSize.Height / window.Zoom;   // at the start it has been snowing for a while
                at++;
            }
        timer.Tick += (s, e) => Tick();
        timer.Interval = STEP_MS;
        timer.Start();
    }

    float Next(float a, float b) => a + (float)random.NextDouble() * (b - a);

    // A flake at the upper edge, a little different from every other one.
    void Turn(Flake flake)
    {
        int looks = season.Sizes * season.Looks, depth = flake.Disc / looks;
        var d = season.Depths[depth];
        flake.Disc = depth * looks + random.Next(looks);
        flake.X = Next(-margin, window.ClientSize.Width / window.Zoom + margin);
        flake.Y = -margin;
        flake.Fall = Next(d.Fall0, d.Fall1);
        flake.Light = Next(d.Light0, d.Light1);
        flake.Wind = d.Wind * Next(.85f, 1.15f);
        flake.Sway = Next(season.Sway0, season.Sway1);
        flake.Period = Next(2.2f, 5f);
        flake.Phase = Next(0f, 6.28f);
        if (shapes == null) return;
        flake.Angle = Next(0f, 6.28f);
        flake.Spin = Next(.15f, .75f) * (random.Next(2) == 0 ? -1 : 1);
        flake.Tilt = Next(0f, 6.28f);
        flake.Flip = Next(.7f, 2.1f);
        flake.Own = 0f;
    }

    // The window goes to the taskbar and comes back.
    public void Pause(bool on)
    {
        if (broken || on == !timer.Enabled) return;
        if (on) timer.Enabled = false;
        else Wake();
    }

    // The window is in front again: the snow goes on with this very frame, not when the slow timer of a hidden window comes round. KUMM bug 277.
    public void Wake()
    {
        if (broken) return;
        nextLook = 0;
        timer.Interval = STEP_MS;
        timer.Enabled = true;
        Tick();
    }

    // Decoration never brings the launcher down: whatever goes wrong here ends the snow and stands in the log.
    void Tick()
    {
        try
        {
            double now = clock.Elapsed.TotalSeconds;
            float dt = (float)Math.Min(now - last, .1);   // after a pause the flakes go on from where they were
            last = now;
            if (now >= nextLook)
            {
                nextLook = now + 1;
                moving = !still && Animated();
                seen = window.SnowOpen && Seen();
                if (!seen) nextLook = 0;   // look again with every slow tick
                timer.Interval = !moving || !seen ? LOOK_MS : window.Busy ? 2 * STEP_MS : STEP_MS;   // half as often beside a download
            }
            // Windows without animations: the flakes stand still, a new picture gets them once.
            if (!seen || !moving && version == window.BackdropVersion) return;
            Step(moving ? dt : 0f);
        }
        catch (Exception ex)
        {
            broken = true;
            timer.Stop();
            MetalWindow.Log("The snow has stopped: " + ex);
        }
    }

    static bool Animated() => !SystemParametersInfo(SPI_GETCLIENTAREAANIMATION, 0, out int on, 0) || on != 0;

    // Twelve points of the window: when another window lies on all of them, nobody sees the snow. The window of a stand lies outside of every screen.
    bool Seen()
    {
        if (Frames.On) return true;
        for (int i = 0; i < 12; i++)
        {
            var p = window.PointToScreen(new Point((2 * (i % 4) + 1) * window.ClientSize.Width / 8, (2 * (i / 4) + 1) * window.ClientSize.Height / 6));
            if (GetAncestor(WindowFromPoint(p), GA_ROOT) == window.Handle) return true;
        }
        return false;
    }

    // --- One step

    readonly Stopwatch cost = new Stopwatch();
    double costSum, costWorst;
    int steps;

    // Public for the stand, which steps by its own clock.
    public void Step(float dt)
    {
        if (version != window.BackdropVersion) Rebuild();
        cost.Restart();
        for (int i = flakes.Length - 1; i >= 0; i--) { before[i] = flakes[i].Drawn; TakeOut(flakes[i]); }   // the last one in is the first one out
        Move(dt);
        // The snow fades in when the window opens.
        float density = Density(time), open = moving ? (float)Math.Min(1.0, (time - start) / 2) : 1f;
        foreach (var flake in flakes) PutIn(flake, Math.Min(1f, (density * 1.08f - flake.Rank) / .08f) * open);
        Show();
        double ms = cost.Elapsed.TotalMilliseconds;
        costSum += ms;
        costWorst = Math.Max(costWorst, ms);
        if (++steps < 200) return;
        MetalWindow.PerfNote("Snow.Step.Mean", costSum / steps);
        MetalWindow.PerfNote("Snow.Step.Worst", costWorst);
        costSum = costWorst = steps = 0;
    }

    // [OWNER] 23 December 2026 17:36 Minsk · «давай больше снега на максимальных снегопадах, и больше скорость ветра на максимальных бурях».
    // The ordinary snow goes from thin to thick and back in half a minute, 60 to 170 flakes. Now and then a slow wave rises above its mark, then
    // it storms: up to twice as many flakes, and a wind three times as strong. Thick snow and strong wind mostly come together, not always.
    float Density(double t) => season.Usual + season.Waves * noise.At((float)(t / 18), 7.5f, 0f) + season.Storm * Snowstorm(t);
    float Snowstorm(double t) => Above(Wave(t));
    float Gale(double t) => Above(.8f * Wave(t) + .45f * noise.At((float)(t / 23), 11.5f, 0f));
    float Wave(double t) => noise.At((float)(t / 28), 9.5f, 0f);
    static float Above(float wave) { float k = Math.Max(0f, Math.Min(1f, (wave - .25f) / .45f)); return k * k * (3 - 2 * k); }

    void Move(float dt)
    {
        time += dt;
        float t = (float)time, width = size.Width / zoom, height = size.Height / zoom;
        // One wind for the whole window out of a slow and a quick part, and gusts that belong to a place: neighbours drift alike.
        float all = 34f * noise.At(t / 11, 1.5f, 0f) + 14f * noise.At(t / 3.5f, 3.5f, 0f), gale = Gale(time), side = noise.At(t / 40, 13.5f, 0f);
        all += 90f * gale * side / (Math.Abs(side) + .12f);   // a storm blows from one side
        foreach (var flake in flakes)
        {
            float gust = (24f + 28f * gale) * noise.At(flake.X / 260, flake.Y / 260, t / 5), lift = noise.At(flake.X / 300 + 40, flake.Y / 300, t / 6);
            flake.X += dt * (flake.Wind * (all + gust) + flake.Sway * (float)Math.Cos(6.283f * t / flake.Period + flake.Phase));
            flake.Y += dt * flake.Fall * (1f + .18f * lift);
            flake.Own += dt * (1f + 1.5f * gale);
            if (flake.Y > height + margin) Turn(flake);
            else if (flake.X < -margin) flake.X += width + 2 * margin;
            else if (flake.X > width + margin) flake.X -= width + 2 * margin;
        }
    }

    void TakeOut(Flake flake)
    {
        var r = flake.Drawn;
        for (int y = 0; y < r.Height; y++) Marshal.Copy(flake.Under, y * r.Width, At(r.X, r.Y + y), r.Width);
        flake.Drawn = Rectangle.Empty;
    }

    // light: 0 to 1, how far this flake has faded in.
    void PutIn(Flake flake, float light)
    {
        int strength = (int)(256 * flake.Light * light);
        if (strength <= 0) return;
        if (shapes != null) { PutTurned(flake, (uint)strength); return; }
        var disc = discs[flake.Disc];
        int side = disc.Side;
        float left = flake.X * zoom - side / 2f, top = flake.Y * zoom - side / 2f;
        int x0 = (int)Math.Floor(left), y0 = (int)Math.Floor(top);
        var soft = disc.Light[(int)((top - y0) * PARTS) * PARTS + (int)((left - x0) * PARTS)];
        var r = Rectangle.Intersect(new Rectangle(x0, y0, side, side), inside);
        if (r.Width <= 0 || r.Height <= 0) return;
        flake.Drawn = r;
        for (int y = 0; y < r.Height; y++)
        {
            int under = y * r.Width, from = (r.Y + y - y0) * side + r.X - x0;
            var line = At(r.X, r.Y + y);
            Marshal.Copy(line, flake.Under, under, r.Width);
            for (int x = 0; x < r.Width; x++, from++)
            {
                uint p = (uint)flake.Under[under + x], free = p >> 24;
                uint a = soft[from] * (uint)strength * free >> 16;   // 0 to 254
                if (a == 0) { row[x] = (int)p; continue; }
                uint rb = p & 0xff00ff, g = p & 0xff00;
                rb += (0xff00ff - rb) * a >> 8 & 0xff00ff;
                g += (0xff00 - g) * a >> 8 & 0xff00;
                row[x] = (int)(free << 24 | rb & 0xff00ff | g & 0xff00);
            }
            Marshal.Copy(row, 0, line, r.Width);
        }
    }

    // A petal or a leaf, turned by Angle and seen from the side by Tilt: every pixel of its small box asks the drawn shape what lies there, softly
    // joined out of four neighbours. So the turn has no steps, and nothing but one picture per size and look is kept.
    void PutTurned(Flake flake, uint strength)
    {
        var shape = shapes[flake.Disc];
        // It rocks to and fro while it swings to the side, and slowly turns over.
        float swing = (float)Math.Sin(6.283f * time / flake.Period + flake.Phase), angle = flake.Angle + flake.Spin * flake.Own + .45f * swing;
        float narrow = (float)Math.Cos(flake.Tilt + flake.Flip * flake.Own), cos = (float)Math.Cos(angle), sin = (float)Math.Sin(angle);
        uint shade = (uint)(256 * ((narrow < 0 ? .72f : .80f) + .20f * Math.Abs(narrow)));   // its back is darker, from the side it catches less light
        if (Math.Abs(narrow) < .2f) narrow = narrow < 0 ? -.2f : .2f;
        float reach = shape.Radius + 1f, wide = reach * Math.Abs(narrow), cx = flake.X * zoom, cy = flake.Y * zoom;
        float ex = (float)Math.Sqrt(wide * cos * wide * cos + reach * sin * reach * sin), ey = (float)Math.Sqrt(wide * sin * wide * sin + reach * cos * reach * cos);
        int x0 = (int)Math.Floor(cx - ex), y0 = (int)Math.Floor(cy - ey);
        var r = Rectangle.Intersect(Rectangle.FromLTRB(x0, y0, (int)Math.Ceiling(cx + ex), (int)Math.Ceiling(cy + ey)), inside);
        if (r.Width <= 0 || r.Height <= 0) return;
        flake.Drawn = r;
        uint[] pixels = shape.Pixels;
        int[] covered = flake.Under, row = this.row;
        int side = shape.Side, end = side - 1 << 8;
        float ux = cos / narrow, uy = sin / narrow, middle = (side - 1) / 2f;
        int du = (int)(65536 * ux), dv = (int)(-65536 * sin);
        float steep = ux * ux + sin * sin, round = reach * reach;   // the shape lies inside a circle, here an oval: only its part of a row is asked
        for (int y = 0; y < r.Height; y++)
        {
            int under = y * r.Width;
            var line = At(r.X, r.Y + y);
            Marshal.Copy(line, covered, under, r.Width);
            float dx = r.X + .5f - cx, dy = r.Y + y + .5f - cy, u0 = ux * dx + uy * dy, v0 = cos * dy - sin * dx;
            float half = u0 * ux - v0 * sin, inner = half * half - steep * (u0 * u0 + v0 * v0 - round);
            if (inner <= 0) continue;
            inner = (float)Math.Sqrt(inner);
            int first = Math.Max(0, (int)((-half - inner) / steep)), last = Math.Min(r.Width - 1, (int)((-half + inner) / steep) + 1);
            if (first > last) continue;
            int u = (int)(65536 * (u0 + ux * first + middle)), v = (int)(65536 * (v0 - sin * first + middle));
            for (int x = first; x <= last; x++, u += du, v += dv)
            {
                uint p = (uint)covered[under + x];
                row[x] = (int)p;
                int a = u >> 8, b = v >> 8;   // 256 parts of a pixel
                if ((uint)a >= (uint)end || (uint)b >= (uint)end) continue;
                int from = (b >> 8) * side + (a >> 8);
                uint p00 = pixels[from], p10 = pixels[from + 1], p01 = pixels[from + side], p11 = pixels[from + side + 1];
                if ((p00 | p10 | p01 | p11) == 0) continue;
                uint fx = (uint)a & 255, fy = (uint)b & 255, k11 = fx * fy >> 8, k10 = fx - k11, k01 = fy - k11, k00 = 256 - fx - fy + k11;
                uint rb = ((p00 & 0xff00ff) * k00 + (p10 & 0xff00ff) * k10 + (p01 & 0xff00ff) * k01 + (p11 & 0xff00ff) * k11) >> 8 & 0xff00ff;
                uint ag = ((p00 >> 8 & 0xff00ff) * k00 + (p10 >> 8 & 0xff00ff) * k10 + (p01 >> 8 & 0xff00ff) * k01 + (p11 >> 8 & 0xff00ff) * k11) >> 8 & 0xff00ff;
                uint free = p >> 24, k = strength * free >> 8, rest = 256 - ((ag >> 16) * k >> 8), tone = shade * k >> 8;
                rb = (rb * tone >> 8 & 0xff00ff) + ((p & 0xff00ff) * rest >> 8 & 0xff00ff);
                uint g = ((ag & 255) * tone >> 8) + ((p >> 8 & 255) * rest >> 8);
                row[x] = (int)(free << 24 | rb & 0xff00ff | (g & 255) << 8);
            }
            Marshal.Copy(row, first, line + first * 4, last - first + 1);
        }
    }

    IntPtr At(int x, int y) => bits + (y * size.Width + x) * 4;

    // Copies what has changed to the window. Its children are clipped out by Windows (WS_CLIPCHILDREN). One copy for all of them, clipped to a
    // region, cost more: 2.4 against 1.9 ms on 23 December 2026, in turns on the same window at 300 % beside the running game.
    void Show()
    {
        var dc = GetDC(window.Handle);
        if (dc == IntPtr.Zero) return;
        int many = 0;
        foreach (var flake in flakes) if (!flake.Drawn.IsEmpty) many++;
        // A copy costs about 13 millionths of a second whatever its size, the whole window at 300 % as much as 130 of them.
        if (many > MANY) Copy(dc, new Rectangle(Point.Empty, size));
        else for (int i = 0; i < flakes.Length; i++)
        {
            Rectangle old = before[i], now = flakes[i].Drawn;
            if (!old.IsEmpty && old.IntersectsWith(now)) Copy(dc, Rectangle.Union(old, now));
            else { Copy(dc, old); Copy(dc, now); }
        }
        GdiFlush();   // the next step writes into the same memory
        ReleaseDC(window.Handle, dc);
    }

    void Copy(IntPtr dc, Rectangle r)
    {
        if (!r.IsEmpty) BitBlt(dc, r.X, r.Y, r.Width, r.Height, memory, r.X, r.Y, SRCCOPY);
    }

    // --- What stays the same from step to step

    // The picture of the window with the snow in it for its own WM_PAINT, null while the picture is an older one.
    public Bitmap Picture => version == window.BackdropVersion ? picture : null;

    void Rebuild()
    {
        using (MetalWindow.Perf("Snow.Rebuild"))
        {
            var (cache, edge, covered) = window.SnowGround();
            if (cache.Size != size)
            {
                Free();
                size = cache.Size;
                var header = new Header { Size = 40, Width = size.Width, Height = -size.Height, Planes = 1, Bits = 32 };
                section = CreateDIBSection(IntPtr.Zero, ref header, 0, out bits, IntPtr.Zero, 0);
                memory = CreateCompatibleDC(IntPtr.Zero);
                if (section == IntPtr.Zero || memory == IntPtr.Zero) throw new OutOfMemoryException("No picture for the snow, " + size);
                stock = SelectObject(memory, section);
                picture = new Bitmap(size.Width, size.Height, size.Width * 4, PixelFormat.Format32bppRgb, bits);
            }
            var all = new Rectangle(Point.Empty, size);
            inside = Rectangle.Inflate(all, -edge, -edge);
            var data = cache.LockBits(all, ImageLockMode.ReadOnly, PixelFormat.Format32bppPArgb);
            try
            {
                for (int y = 0; y < size.Height; y++) CopyMemory(At(0, y), data.Scan0 + y * data.Stride, (UIntPtr)(uint)(size.Width * 4));
            }
            finally { cache.UnlockBits(data); }
            foreach (var (at, bare) in covered) Close(at, bare);
            if (zoom != window.Zoom)
            {
                zoom = window.Zoom;
                int most = 0;
                int looks = season.Sizes * season.Looks;
                for (int i = 0; i < looks * season.Depths.Length; i++)
                {
                    var d = season.Depths[i / looks];
                    float radius = (d.R0 + (d.R1 - d.R0) * (i % looks / season.Looks) / (season.Sizes - 1)) * zoom;
                    if (shapes == null) discs[i] = Soft(radius); else shapes[i] = Shape.Draw(season.Kind, i % season.Looks, radius);
                    most = Math.Max(most, shapes == null ? discs[i].Side : shapes[i].Side + 2);
                }
                row = new int[most];
                foreach (var flake in flakes) flake.Under = new int[most * most];
            }
            foreach (var flake in flakes) flake.Drawn = Rectangle.Empty;   // the new picture has no flakes in it
            version = window.BackdropVersion;
        }
    }

    // Where the finished picture differs from the bare wallpaper something stands on it: the more it differs, the less a flake shows through.
    // A white letter on a white cloud differs little, but there a white flake cannot be seen either.
    void Close(Rectangle r, Bitmap bare)
    {
        var data = bare.LockBits(new Rectangle(Point.Empty, r.Size), ImageLockMode.ReadOnly, PixelFormat.Format32bppPArgb);
        try
        {
            int[] was = new int[r.Width], now = new int[r.Width];
            for (int y = 0; y < r.Height; y++)
            {
                Marshal.Copy(data.Scan0 + y * data.Stride, was, 0, r.Width);
                Marshal.Copy(At(r.X, r.Y + y), now, 0, r.Width);
                for (int x = 0; x < r.Width; x++)
                {
                    int a = was[x], b = now[x];
                    if (((a ^ b) & 0xffffff) == 0) continue;
                    int far = Math.Max(Math.Abs((a & 255) - (b & 255)), Math.Max(Math.Abs((a >> 8 & 255) - (b >> 8 & 255)), Math.Abs((a >> 16 & 255) - (b >> 16 & 255))));
                    now[x] = b & 0xffffff | Math.Max(0, 255 - 8 * far) << 24;
                }
                Marshal.Copy(now, 0, At(r.X, r.Y + y), r.Width);
            }
        }
        finally { bare.UnlockBits(data); }
    }

    // A round flake without an outline: bright in the middle, gone at the rim.
    static Disc Soft(float radius)
    {
        int side = 2 * (int)Math.Ceiling(radius) + 3;
        var disc = new Disc { Side = side, Light = new byte[PARTS * PARTS][] };
        for (int part = 0; part < disc.Light.Length; part++)
        {
            var light = disc.Light[part] = new byte[side * side];
            float cx = (side - 1) / 2f + (part % PARTS + .5f) / PARTS, cy = (side - 1) / 2f + (part / PARTS + .5f) / PARTS;
            for (int y = 0; y < side; y++)
                for (int x = 0; x < side; x++)
                {
                    float d = (float)Math.Sqrt((x - cx) * (x - cx) + (y - cy) * (y - cy)) / (radius + .5f), k = Math.Max(0f, Math.Min(1f, (1f - d) / .7f));
                    light[y * side + x] = (byte)(255 * k * k * (3 - 2 * k));
                }
        }
        return disc;
    }

    void Free()
    {
        picture?.Dispose();
        picture = null;
        if (memory != IntPtr.Zero) { SelectObject(memory, stock); DeleteDC(memory); }
        if (section != IntPtr.Zero) DeleteObject(section);
        memory = section = bits = IntPtr.Zero;
        size = Size.Empty;
        version = -1;
    }

    public void Dispose()
    {
        timer.Dispose();
        Free();
    }

    // Smooth chance: random values at whole numbers, softly joined in between, -1 to 1. The same place and time give the same value.
    sealed class Noise
    {
        readonly float[] value = new float[256];
        readonly int[] order = new int[256];

        public Noise(Random random)
        {
            for (int i = 0; i < 256; i++) { value[i] = (float)random.NextDouble() * 2 - 1; order[i] = i; }
            for (int i = 255; i > 0; i--) { int j = random.Next(i + 1); (order[i], order[j]) = (order[j], order[i]); }
        }

        float Corner(int x, int y, int z) => value[order[order[order[x & 255] + y & 255] + z & 255]];
        static float Ease(float k) => k * k * (3 - 2 * k);
        static float Mix(float a, float b, float k) => a + (b - a) * k;

        public float At(float x, float y, float z)
        {
            int xi = (int)Math.Floor(x), yi = (int)Math.Floor(y), zi = (int)Math.Floor(z);
            float u = Ease(x - xi), v = Ease(y - yi), w = Ease(z - zi);
            return Mix(Mix(Mix(Corner(xi, yi, zi), Corner(xi + 1, yi, zi), u), Mix(Corner(xi, yi + 1, zi), Corner(xi + 1, yi + 1, zi), u), v),
                       Mix(Mix(Corner(xi, yi, zi + 1), Corner(xi + 1, yi, zi + 1), u), Mix(Corner(xi, yi + 1, zi + 1), Corner(xi + 1, yi + 1, zi + 1), u), v), w);
        }
    }
}
