// The start of the game as the player sees it: the window stays after «Играть» until the window of the game is there.
// [OWNER] 26 December 2026 22:14 Minsk, KUMM plans/84_EPIC_launcher060.md. The look is variant A of design/start.html, chosen at 22:29.
// Event: a press on «Играть», then the timer of the window. N: the processes and the windows of one game folder. Constant: the paper and the ring,
// drawn once for a size. Changing: the angle of the ring, 25 times a second, and only its own square is painted.
// [TESTED: 2026-12-26 · KUMM komp060_start.py S1 to S9 in both languages, komp060_plate.py, testcases/TC_komp060_start.md]
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;
using System.Windows.Forms;

// What a look at the processes and the windows of one game folder says about a start.
static class GameStart
{
    public enum Seen
    {
        Nothing,    // no process of the folder: the start is over without a game, or the next process has not come yet
        Loading,    // something runs, the player sees nothing of it
        Failed,     // the loader has given up and waits behind its box
        Shown       // the window of the game is on the screen
    }

    delegate bool Visit(IntPtr window, IntPtr data);
    [DllImport("user32.dll")] static extern bool EnumWindows(Visit visit, IntPtr data);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr window);
    [DllImport("user32.dll")] static extern bool IsIconic(IntPtr window);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr window, out int process);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetClassName(IntPtr window, StringBuilder name, int max);
    [DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] static extern bool SetForegroundWindow(IntPtr window);
    [DllImport("dwmapi.dll")] static extern int DwmGetWindowAttribute(IntPtr window, int what, out int value, int size);
    const int DWMWA_CLOAKED = 14;

    // The class every game window of Unreal Engine has. A splash, a console of a mod and a box of Windows have others.
    const string GameWindow = "UnrealWindow";

    public static Seen Look(string root, out IntPtr window)
    {
        window = IntPtr.Zero;
        bool any = false, failed = false;
        var games = new HashSet<int>();
        Komp.Running(root, (process, loader) =>
        {
            any = true;
            if (loader) failed |= FailedStart.Box(process.Id) != IntPtr.Zero;
            else games.Add(process.Id);
        });
        if (failed) return Seen.Failed;
        if (!any) return Seen.Nothing;
        var found = IntPtr.Zero;
        if (games.Count > 0)
            EnumWindows((w, _) =>
            {
                GetWindowThreadProcessId(w, out int owner);
                if (!games.Contains(owner) || !IsWindowVisible(w) || IsIconic(w) || Class(w) != GameWindow) return true;
                if (DwmGetWindowAttribute(w, DWMWA_CLOAKED, out int cloaked, sizeof(int)) == 0 && cloaked != 0) return true;
                found = w;
                return false;
            }, IntPtr.Zero);
        window = found;
        return found == IntPtr.Zero ? Seen.Loading : Seen.Shown;
    }

    // The game may take the front only from the program that made it, and that was the loader. So the launcher hands the front over itself, but only
    // when the player is still here: whoever has gone to another program meanwhile stays there.
    public static void HandOver(IntPtr from, IntPtr to)
    {
        if (GetForegroundWindow() == from) SetForegroundWindow(to);
    }

    static string Class(IntPtr window)
    {
        var text = new StringBuilder(64);
        GetClassName(window, text, text.Capacity);
        return text.ToString();
    }
}

// Cyrodiil.txt: one line for one start, Russian and English side by side.
static class Cyrodiil
{
    public static string[][] Lines()
    {
        using (var s = Assembly.GetExecutingAssembly().GetManifestResourceStream("res.Cyrodiil.txt"))
        using (var reader = new StreamReader(s, Encoding.UTF8))
            return reader.ReadToEnd().Split('\n').Select(line => line.Trim()).Where(line => line.Length > 0 && line[0] != '#')
                .Select(line => line.Split('|').Select(half => half.Trim()).ToArray()).Where(pair => pair.Length == 2).ToArray();
    }

    public static string[] Any() { var all = Lines(); return all[new Random().Next(all.Length)]; }
}

// The plate at the lower right: a running ring, «Запуск игры», the line and «Отмена». The numbers are the CSS pixels of design/start.css.
sealed class StartPlate : Control
{
    const float K = .75f, WIDTH = 480f, BORDER = 17f, PAD = 6f, PAD_LEFT = 8f, GAP = 16f, RING = 38f, TITLE_PX = 20f, TITLE_LINE = 1.2f,
                NOTE_PX = 14f, NOTE_LINE = 1.35f, NOTE_TOP = 4f, BUTTON_H = 44f, BUTTON_PAD = 22f, BUTTON_PX = 16f, TURN_SECONDS = 1.4f;
    static readonly Bitmap Paper = KrinikOblivionLauncher.LoadBitmap("res.panel-ivory.png");
    static readonly Color TitleInk = Metal.Html("#412e1e"), NoteInk = Metal.Html("#4a3524"), Groove = Color.FromArgb(51, 128, 97, 65);

    public readonly MetalButton Cancel = new MetalButton { Cursor = Metal.Hand };
    readonly System.Windows.Forms.Timer turn = new System.Windows.Forms.Timer { Interval = 40 };
    readonly Stopwatch clock = Stopwatch.StartNew();
    Bitmap paper, ring;
    RectangleF ringAt;
    string title = "", note = "", drawnKey;
    readonly List<(string text, float baseline)> notes = new List<(string, float)>();
    float titleBase, textX, u;

    public StartPlate()
    {
        SetStyle(ControlStyles.SupportsTransparentBackColor | ControlStyles.OptimizedDoubleBuffer | ControlStyles.AllPaintingInWmPaint |
                 ControlStyles.UserPaint, true);
        BackColor = Color.Transparent;
        Visible = false;
        Controls.Add(Cancel);
        turn.Tick += (s, e) => Invalidate(Rectangle.Ceiling(ringAt));
        VisibleChanged += (s, e) => turn.Enabled = Visible;
    }

    public string TextForLog => title + " · " + note;

    // true: the words have changed and the window has to lay the plate out again.
    public bool Say(string heading, string line, string button)
    {
        if (heading == title && line == note && button == Cancel.Text) return false;
        title = heading; note = line; Cancel.Text = button;
        Text = heading + ". " + line;   // for a screen reader, it is not painted
        return true;
    }

    // right and bottom: the corner of the window the plate stands in, in pixels of the screen.
    public void Arrange(float scale, int right, int bottom)
    {
        u = K * scale;
        MetalWindow.SetPixelFont(Cancel, BUTTON_PX * u);
        float button = Lettering.Advance(Cancel.Text, PaperDialog.Serif, FontStyle.Bold, BUTTON_PX * u) + 2 * BUTTON_PAD * u;
        float left = (BORDER + PAD_LEFT) * u, side = (BORDER + PAD) * u, width = WIDTH * u;
        textX = left + (RING + GAP) * u;
        float room = width - side - button - GAP * u - textX, npx = NOTE_PX * u;
        var lines = Lettering.Wrap(note, t => Lettering.Advance(t, PaperDialog.Sans, FontStyle.Regular, npx), room);
        float text = (TITLE_PX * TITLE_LINE + NOTE_TOP) * u + lines.Count * npx * NOTE_LINE, inner = Math.Max(text, BUTTON_H * u), height = inner + 2 * side;
        float y = side + (inner - text) / 2, tpx = TITLE_PX * u;
        titleBase = y + (tpx * TITLE_LINE - tpx * Look.LineHeight(PaperDialog.Serif, FontStyle.Bold)) / 2 + tpx * Look.Ascent(PaperDialog.Serif, FontStyle.Bold);
        y += (TITLE_PX * TITLE_LINE + NOTE_TOP) * u;
        notes.Clear();
        foreach (var line in lines)
        {
            notes.Add((line, y + npx * (NOTE_LINE - Look.LineHeight(PaperDialog.Sans, FontStyle.Regular)) / 2 + npx * Look.Ascent(PaperDialog.Sans, FontStyle.Regular)));
            y += npx * NOTE_LINE;
        }
        ringAt = new RectangleF((float)Math.Round(left), (float)Math.Round((height - RING * u) / 2), (float)Math.Ceiling(RING * u), (float)Math.Ceiling(RING * u));
        Cancel.Bounds = Rectangle.Round(new RectangleF(width - side - button, (height - BUTTON_H * u) / 2, button, BUTTON_H * u));
        int w = (int)Math.Round(width), h = (int)Math.Ceiling(height);
        Bounds = new Rectangle(right - w, bottom - h, w, h);
        Invalidate(true);
    }

    // The paper with its letters and the ring at rest, once for a size and a text.
    void Prepare()
    {
        string key = string.Join("|", Width, Height, u, title, note);
        if (paper != null && key == drawnKey) return;
        paper?.Dispose();
        paper = new Bitmap(Width, Height, PixelFormat.Format32bppPArgb);
        using (var g = Graphics.FromImage(paper))
        {
            Skin.Nine(g, Paper, new RectangleF(0, 0, Width, Height), 1f, 160f, BORDER * u);
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.PixelOffsetMode = PixelOffsetMode.HighQuality;
            using (var b = new SolidBrush(TitleInk))
            using (var p = Look.Text(title, PaperDialog.Serif, FontStyle.Bold, TITLE_PX * u, textX, titleBase)) g.FillPath(b, p);
            using (var b = new SolidBrush(NoteInk))
                foreach (var n in notes)
                    using (var p = Look.Text(n.text, PaperDialog.Sans, FontStyle.Regular, NOTE_PX * u, textX, n.baseline)) g.FillPath(b, p);
            using (var pen = new Pen(Groove, 5 * u)) g.DrawEllipse(pen, RectangleF.Inflate(ringAt, -2.5f * u, -2.5f * u));
        }
        if (ring == null || ring.Width != (int)ringAt.Width) { ring?.Dispose(); ring = Ring((int)ringAt.Width, 5.5f * u); }
        drawnKey = key;
    }

    // conic-gradient(#8a5a2600 0 18%, #8a5a26 78%, #5f3a17 100%) under a ring-shaped mask, soft by one pixel at both edges.
    static Bitmap Ring(int size, float thick)
    {
        var image = new Bitmap(size, size, PixelFormat.Format32bppArgb);
        float middle = (size - 1) / 2f, outer = size / 2f;
        for (int y = 0; y < size; y++)
            for (int x = 0; x < size; x++)
            {
                float dx = x - middle, dy = y - middle, r = (float)Math.Sqrt(dx * dx + dy * dy);
                float edge = Math.Min(Clamp(outer - r), Clamp(r - (outer - thick)));
                if (edge <= 0) continue;
                double part = Math.Atan2(dx, -dy) / (2 * Math.PI);
                if (part < 0) part++;
                float alpha = Clamp((float)(part - .18) / .60f), dark = Clamp((float)(part - .78) / .22f);
                image.SetPixel(x, y, Color.FromArgb((int)(255 * alpha * edge), Mix(0x8a, 0x5f, dark), Mix(0x5a, 0x3a, dark), Mix(0x26, 0x17, dark)));
            }
        return image;
        float Clamp(float v) => Math.Max(0f, Math.Min(1f, v));
        int Mix(int a, int b, float t) => (int)Math.Round(a + (b - a) * t);
    }

    protected override void OnPaint(PaintEventArgs e)
    {
        if (Width <= 0 || Height <= 0 || u <= 0) return;
        Prepare();
        var g = e.Graphics;
        g.DrawImage(paper, e.ClipRectangle, e.ClipRectangle, GraphicsUnit.Pixel);
        if (!ringAt.IntersectsWith(e.ClipRectangle)) return;
        var state = g.Save();
        g.InterpolationMode = InterpolationMode.HighQualityBilinear;
        g.PixelOffsetMode = PixelOffsetMode.HighQuality;
        g.TranslateTransform(ringAt.X + ringAt.Width / 2, ringAt.Y + ringAt.Height / 2);
        g.RotateTransform((float)(clock.Elapsed.TotalSeconds / TURN_SECONDS % 1 * 360));
        g.DrawImage(ring, -ringAt.Width / 2, -ringAt.Height / 2, ringAt.Width, ringAt.Height);
        g.Restore(state);
    }

    protected override void Dispose(bool disposing)
    {
        if (disposing) { turn.Dispose(); paper?.Dispose(); ring?.Dispose(); }
        base.Dispose(disposing);
    }
}
