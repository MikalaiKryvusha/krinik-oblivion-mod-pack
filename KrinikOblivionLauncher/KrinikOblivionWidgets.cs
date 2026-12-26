// KrinikOblivionWidgets — части окна по макетам KUIPS design/mockups.html (KUMM plans/57; макеты приняты владельцем 2026-11-18 15:03, строки — коммит пака
// 95f8b52): список состояния и полоса прогресса столбика, плашка обновлений, переключатель языка, выбор копии игры. Числа — логические пиксели
// макета (окно 960×540 при 100 %), на экране умножаются на масштаб окна (Metal.Zoom; HOUSE_RULES правило 17). Каждая часть рисует себя сама поверх
// картины окна: фон под ней — кэш окна (прозрачный фон WinForms), поэтому меняющиеся числа перерисовывают только её, а не картину 4K. [NOT-TESTED]
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.Windows.Forms;

static class Look
{
    // Цифры: GDI+ не умеет включать табличные цифры шрифта (font-variant-numeric: tabular-nums макета), а у Segoe UI цифры табличные сами по себе —
    // меняющиеся числа строки не двигают (`[OWNER]` 2026-11-18 08:44 «чтобы НЕ ПРЫГАЛИ»). Поэтому строки состояния — Segoe UI, не Inter макета.
    public static readonly FontFamily Label = Family("Segoe UI Semibold", "Segoe UI"), Value = Family("Segoe UI", "Arial"), Serif = Family("Cambria", "Georgia");
    public static readonly ColorBlend GoldFace = Metal.GoldFace;

    public static FontFamily Family(string name, string fallback)
    {
        try { return new FontFamily(name); }
        catch (ArgumentException) { return new FontFamily(fallback); }
    }

    public static Color Rgba(int r, int g, int b, double a) => Color.FromArgb((int)Math.Round(a * 255), r, g, b);

    // Тень надписей .sh макета: 0 0 6px rgba(0,0,0,.85) и 0 1px 2px #000, поверх — буквы своими цветами.
    public static void Lettered(Graphics g, List<(GraphicsPath path, Color color)> runs, float s)
    {
        // Пустой текст даёт пустой контур, а GraphicsPath.AddPath на пустом контуре бросает ArgumentException («Недопустимый параметр»): стенд
        // 2026-11-18 15:42 — падение лаунчера в первые секунды на кадре экрана «notfound». Пустые контуры не рисуются. [NOT-TESTED]
        var drawn = runs.FindAll(r => r.path.PointCount > 0);
        if (drawn.Count == 0) return;
        runs = drawn;
        using (var all = new GraphicsPath())
        {
            foreach (var r in runs) all.AddPath(r.path, false);
            Lettering.Shadow(g, all, 0f, 0f, 6f * s, Color.FromArgb(217, 0, 0, 0));
            Lettering.Shadow(g, all, 0f, 1f * s, 2f * s, Color.Black);
        }
        g.SmoothingMode = SmoothingMode.AntiAlias;
        foreach (var r in runs) using (var b = new SolidBrush(r.color)) g.FillPath(b, r.path);
    }

    public static GraphicsPath Text(string text, FontFamily f, FontStyle style, float px, float x, float baseline, float spacing = 0f)
    {
        var p = new GraphicsPath();
        Lettering.Add(p, text, f, style, px, spacing, x, baseline);
        return p;
    }

    // Use the same scalable outlines on the title, prerequisite and action link.
    // DrawString can select embedded bitmap strikes at small Windows scales.
    public static void CenteredInk(Graphics g, Rectangle box, string text, FontFamily family, float px, Color ink, bool underline = false)
    {
        if (box.Width < 1 || box.Height < 1 || string.IsNullOrEmpty(text)) return;
        const FontStyle style = FontStyle.Regular;
        float width = Lettering.Advance(text, family, style, px);
        if (width > box.Width) { px *= box.Width / width; width = box.Width; }
        float left = box.Left + (box.Width - width) / 2;
        float y = box.Top + (box.Height - px * LineHeight(family, style)) / 2 + px * Ascent(family, style);
        using var shape = Text(text, family, style, px, left, y);
        using var brush = new SolidBrush(ink);
        g.SmoothingMode = SmoothingMode.AntiAlias;
        g.FillPath(brush, shape);
        if (underline) g.FillRectangle(brush, left, y + px * .18f, width, Math.Max(1f, px / 16));
    }

    public static float Ascent(FontFamily f, FontStyle st) => (float)f.GetCellAscent(st) / f.GetEmHeight(st);
    public static float LineHeight(FontFamily f, FontStyle st) => (float)f.GetLineSpacing(st) / f.GetEmHeight(st);
}

// Столбик под главной кнопкой: список состояния (.st — точка · подпись · значение, значения на одной вертикали) или полоса прогресса (.prog — что
// делается, полоса с процентами, под ней тот же список чисел).
sealed class StatePanel : Control
{
    public sealed class Row
    {
        public string Label, Value;
        public bool Warn, Path;
        public Row(string label, string value, bool warn = false, bool path = false) { Label = label; Value = value; Warn = warn; Path = path; }
    }

    const float ROW_PX = 12f, ROW_LINE = 1.25f, ROW_GAP = 3f, DOT_W = 8f, COL_GAP = 6f, META_PX = 11.5f, META_TOP = 1f;
    const float WHAT_PX = 14.5f, BAR_H = 26f, BAR_RIM = 2f, BAR_CUT = 5f, PROG_GAP = 6f;
    static readonly Color LabelInk = Metal.Html("#f7ecd6"), ValueInk = Metal.Html("#e2d4ba"), WarnInk = Metal.Html("#ffcf8a"), Dot = Metal.Html("#f2b85a"),
                          WhatInk = Metal.Html("#f6e4bc"), PercentInk = Metal.Html("#fff4dc");

    public string What { get; private set; }
    public int Percent { get; private set; }
    public readonly List<Row> Rows = new List<Row>();

    // Вид Обливиона (план 84, доводка 2026-12-12; лист design/round-two.css, числа листа × 0,75 = окно 960×540). Николай 2026-12-12 00:50–00:52 по
    // кадрам окна: «тутне по макету» (сведения об игре списком с точками) · «это не по макету» (полоса Conan). Дома — тёмная плашка .install-status:
    // градиент #1d1714 d9 → a6 на 55 % → прозрачный, название игры Georgia 600 15 px #f0dfc0, строки Segoe UI 12 px #f3e7d0 с тенью; во время дела —
    // бумажная панель .task-progress: рамка ivory 160 / 17 px, заголовок Georgia 600 18 px #412e1e и проценты справа, полоса 10 px (жёлоб #d3bea0,
    // кайма #816141, заливка #b28b4d → #805328), пояснение Segoe UI 13 px #4a3524. [NOT-TESTED]
    const float K = .75f;
    static readonly Bitmap Paper = KrinikOblivionLauncher.LoadBitmap("res.panel-ivory.png");
    static readonly FontFamily Georgia = Look.Family("Georgia", "Cambria");
    static readonly Color StatusTitle = Metal.Html("#f0dfc0"), StatusInk = Metal.Html("#f3e7d0"), PaperInk = Metal.Html("#412e1e"), NoteInk = Metal.Html("#4a3524"),
                          Track = Metal.Html("#d3bea0"), TrackRim = Metal.Html("#816141"), FillTop = Metal.Html("#b28b4d"), FillBottom = Metal.Html("#805328");
    static bool Sheet => Skin.On;
    // Название над строками плашки сведений (лист: «Oblivion Remastered»); null — без названия.
    public string Title;
    readonly List<(string text, float x, float baseline)> notes = new List<(string, float, float)>();
    float titleBase, padX;

    // Строки раскладки: текст, шрифт, цвет, x, базовая линия — в пикселях экрана, считаются при Measure.
    readonly List<(string text, FontFamily font, Color color, float x, float baseline, float px)> lines = new List<(string, FontFamily, Color, float, float, float)>();
    float barTop, whatBase, scale = 1f;

    public StatePanel()
    {
        SetStyle(ControlStyles.SupportsTransparentBackColor | ControlStyles.OptimizedDoubleBuffer | ControlStyles.AllPaintingInWmPaint |
                 ControlStyles.UserPaint | ControlStyles.ResizeRedraw, true);
        BackColor = Color.Transparent;
    }

    public bool Empty => What == null && Rows.Count == 0;

    // true — изменилась форма списка (окно раскладывает столбик заново); при любом изменении содержимого панель перерисовывается сама: окно её не трогает,
    // если её границы остались прежними (судья 2026-11-20, круг 5, находка 1: «ожидание выпусков» → «нет связи» — то же число строк, та же высота, и
    // панель держала старый текст до сворачивания окна). Без изменений сам Set не раскладывает и не перерисовывает панель (HOUSE_RULES 41); раскладку
    // столбика окно делает своим Relayout. [NOT-TESTED]
    public bool Set(string what, int percent, IList<Row> rows)
    {
        bool shape = (what == null) != (What == null) || rows.Count != Rows.Count;
        for (int i = 0; !shape && i < rows.Count; i++) shape = rows[i].Label != Rows[i].Label || (rows[i].Value ?? "").Length / 24 != (Rows[i].Value ?? "").Length / 24;
        bool same = !shape && what == What && Math.Max(0, Math.Min(100, percent)) == Percent;
        for (int i = 0; same && i < rows.Count; i++) same = rows[i].Value == Rows[i].Value && rows[i].Warn == Rows[i].Warn && rows[i].Path == Rows[i].Path;
        if (same) return false;
        What = what; Percent = Math.Max(0, Math.Min(100, percent));
        Rows.Clear(); Rows.AddRange(rows);
        if (Width > 0) { if (!shape) Measure(Width, scale); Invalidate(); MetalWindow.PerfMark("StatePanel.Invalidate"); }
        return shape;
    }

    public string TextForLog()
    {
        var parts = new List<string>();
        if (What != null) parts.Add(What + " " + Percent + " %");
        foreach (var r in Rows) parts.Add(r.Label == null ? r.Value : r.Label + ": " + r.Value);
        return string.Join(" · ", parts);
    }

    // Раскладка в ширину столбика; возвращает высоту.
    public int Measure(int width, float s)
    {
        if (Sheet) return MeasureSheet(width, s);
        scale = s;
        lines.Clear();
        float y = 0;
        if (What != null)
        {
            float wpx = WHAT_PX * s;
            whatBase = y + wpx * Look.Ascent(Look.Serif, FontStyle.Bold);
            y += wpx * Look.LineHeight(Look.Serif, FontStyle.Bold) + PROG_GAP * s;
            barTop = y;
            y += BAR_H * s;
            if (Rows.Count > 0) y += PROG_GAP * s + META_TOP * s;
        }
        float px = (What != null ? META_PX : ROW_PX) * s, line = px * ROW_LINE, asc = px * Look.Ascent(Look.Value, FontStyle.Regular);
        float labelW = 0;
        foreach (var r in Rows) if (r.Label != null) labelW = Math.Max(labelW, Lettering.Advance(r.Label + ":", Look.Label, FontStyle.Regular, px));
        float dotX = 0, labelX = (DOT_W + COL_GAP) * s, valueX = labelX + labelW + COL_GAP * s;
        for (int i = 0; i < Rows.Count; i++)
        {
            var r = Rows[i];
            Color ink = r.Warn ? WarnInk : ValueInk;
            float x = r.Label == null ? labelX : valueX, max = width - x;
            var wrapped = Wrap(r.Value ?? "", px, max, r.Path);
            float baseline = y + (line - px * 1.2f) / 2 + asc;
            lines.Add(("•", Look.Value, Dot, dotX, baseline, px));
            if (r.Label != null) lines.Add((r.Label + ":", Look.Label, r.Warn ? WarnInk : LabelInk, labelX, baseline, px));
            foreach (var w in wrapped) { lines.Add((w, Look.Value, ink, x, baseline, px)); baseline += line; }
            y += wrapped.Count * line + (i < Rows.Count - 1 ? ROW_GAP * s : 0);
        }
        Height = (int)Math.Ceiling(y);
        return Height;
    }

    // Путь рвётся только после «\» (макет 15:1x: имя папки посреди слова не рвётся), остальное — по пробелам.
    static List<string> Wrap(string text, float px, float max, bool path)
    {
        Func<string, float> w = t => Lettering.Advance(t, Look.Value, FontStyle.Regular, px);
        var res = new List<string>();
        string rest = text;
        while (rest.Length > 0 && w(rest) > max)
        {
            int cut = -1;
            for (int i = rest.Length - 1; i > 0; i--)
                if ((path ? rest[i - 1] == '\\' : rest[i - 1] == ' ') && w(rest.Substring(0, i).TrimEnd()) <= max) { cut = i; break; }
            if (cut < 0) break;
            res.Add(rest.Substring(0, cut).TrimEnd());
            rest = rest.Substring(cut);
        }
        res.Add(rest);
        return res;
    }

    // Раскладка вида Обливиона: плашка сведений (What == null) или бумажная панель дела. Строки с подписью в панели дела идут одной строкой через « · »,
    // как пояснение листа («2,1 из 5 ГБ · 24 МБ/с · прошло 1:30 · осталось 2:04»), строки без подписи — своими строками.
    int MeasureSheet(int width, float s)
    {
        scale = s;
        lines.Clear(); notes.Clear();
        float k = K * s, y;
        if (What != null)
        {
            padX = (17 + 6) * k;
            float inner = width - 2 * padX, hpx = 18 * k, npx = 13 * k;
            float line = npx * Look.LineHeight(Look.Value, FontStyle.Regular), asc = npx * Look.Ascent(Look.Value, FontStyle.Regular);
            y = (17 + 2) * k;
            whatBase = y + hpx * Look.Ascent(Georgia, FontStyle.Bold);
            y += hpx * Look.LineHeight(Georgia, FontStyle.Bold) + 8 * k;
            barTop = y;
            y += 10 * k;
            var texts = new List<string>();
            var labeled = Rows.FindAll(r => r.Label != null).ConvertAll(r => r.Label + ": " + r.Value);
            if (labeled.Count > 0) texts.Add(string.Join(" · ", labeled));
            foreach (var r in Rows) if (r.Label == null) texts.Add(r.Value ?? "");
            if (texts.Count > 0) y += 8 * k;
            foreach (var t in texts) foreach (var w in Wrap(t, npx, inner, false)) { notes.Add((w, padX, y + asc)); y += line; }
            // Внутренняя линия рамки бумаги стоит глубже края border-image листа: без запаса строка пояснения ложилась на неё (снимок 2026-12-12 00:58).
            y += (17 + 2 + 7) * k;
        }
        else
        {
            padX = 10 * k;
            float inner = width - 2 * padX, tpx = 15 * k, spx = 12 * k, line = spx * 1.25f, asc = spx * Look.Ascent(Look.Value, FontStyle.Regular);
            y = 8 * k;
            if (Title != null) { titleBase = y + tpx * Look.Ascent(Georgia, FontStyle.Bold); y += tpx * Look.LineHeight(Georgia, FontStyle.Bold) + 2 * k; }
            foreach (var r in Rows)
            {
                string text = r.Label == null ? r.Value ?? "" : r.Label + ": " + r.Value;
                foreach (var w in Wrap(text, spx, inner, r.Path)) { lines.Add((w, Look.Value, r.Warn ? WarnInk : StatusInk, padX, y + (line - spx * 1.2f) / 2 + asc, spx)); y += line; }
            }
            y += 8 * k;
        }
        Height = (int)Math.Ceiling(y);
        return Height;
    }

    protected override void OnPaintBackground(PaintEventArgs e)
    {
        base.OnPaintBackground(e);
        if (!Sheet || Width <= 0 || Height <= 0) return;
        var g = e.Graphics;
        if (What != null)
        {
            if (Paper != null) Skin.Nine(g, Paper, new RectangleF(0, 0, Width, Height), 1f, 160f, 17f * K * scale);
            return;
        }
        var back = Color.FromArgb(0x1d, 0x17, 0x14);
        using (var brush = new LinearGradientBrush(new RectangleF(-1, 0, Width + 2, Height), Color.Black, Color.Black, 0f))
        {
            brush.InterpolationColors = new ColorBlend
            {
                Colors = new[] { Color.FromArgb(0xd9, back), Color.FromArgb(0xa6, back), Color.FromArgb(0, back) },
                Positions = new[] { 0f, .55f, 1f },
            };
            g.FillRectangle(brush, ClientRectangle);
        }
    }

    void PaintSheet(Graphics g, float s)
    {
        float k = K * s;
        if (What == null)
        {
            DrawLines(g, s);
            if (Title != null)
                using (var p = Look.Text(Title, Georgia, FontStyle.Bold, 15 * k, padX, titleBase))
                    Look.Lettered(g, new List<(GraphicsPath, Color)> { (p, StatusTitle) }, s);
            return;
        }
        float hpx = 18 * k;
        string pc = Percent + "%";
        using (var b = new SolidBrush(PaperInk))
        using (var title = Look.Text(What, Georgia, FontStyle.Bold, hpx, padX, whatBase))
        using (var number = Look.Text(pc, Georgia, FontStyle.Bold, hpx, Width - padX - Lettering.Advance(pc, Georgia, FontStyle.Bold, hpx), whatBase))
        {
            g.FillPath(b, title);
            g.FillPath(b, number);
        }
        var bar = new RectangleF(padX, barTop, Width - 2 * padX, 10 * k);
        using (var b = new SolidBrush(Track)) g.FillRectangle(b, bar);
        if (Percent > 0)
        {
            var fill = new RectangleF(bar.X, bar.Y, bar.Width * Percent / 100f, bar.Height);
            using (var b = new LinearGradientBrush(RectangleF.Inflate(fill, 0, 1), FillTop, FillBottom, 90f)) g.FillRectangle(b, fill);
        }
        using (var pen = new Pen(TrackRim, Math.Max(1f, k))) g.DrawRectangle(pen, bar.X, bar.Y, bar.Width, bar.Height);
        using (var b = new SolidBrush(NoteInk))
            foreach (var n in notes)
                using (var p = Look.Text(n.text, Look.Value, FontStyle.Regular, 13 * k, n.x, n.baseline)) g.FillPath(b, p);
    }

    // Готовые строки списка: буквы с тенью (программное размытие — три прохода по каждому пикселю) рисуются один раз на строку и дальше копируются.
    // Ключ — всё, от чего строка зависит: текст, шрифт, цвет, место, кегль. При обновлении прогресса меняются две-три строки («Скачано», скорость,
    // время) — перерисовываются только они; строки, которых больше нет, уходят из кэша. До 2026-11-20 каждая перерисовка панели строила контуры и тени
    // всех строк заново: 19–33 мс на 300 % при каждом обновлении (баг 110; KUMM researches/efficient-code §0, §2.2). [NOT-TESTED]
    sealed class Glyphs { public Bitmap Image; public Point At; }
    readonly Dictionary<string, Glyphs> drawn = new Dictionary<string, Glyphs>();

    Glyphs Line(string text, FontFamily font, Color color, float x, float baseline, float px, float s)
    {
        string key = string.Join("\u0001", text, font.Name, color.ToArgb(), x, baseline, px, s);
        if (drawn.TryGetValue(key, out var ready)) return ready;
        Glyphs made = null;
        using (var p = Look.Text(text, font, FontStyle.Regular, px, x, baseline))
            if (p.PointCount > 0)
            {
                var b = p.GetBounds();
                int m = (int)Math.Ceiling(10 * s) + 4;   // размытие 6 px и сдвиг 1 px тени (Look.Lettered) с запасом
                int ax = (int)Math.Floor(b.X) - m, ay = (int)Math.Floor(b.Y) - m;
                var bmp = new Bitmap((int)Math.Ceiling(b.Right) + m - ax, (int)Math.Ceiling(b.Bottom) + m - ay, PixelFormat.Format32bppPArgb);
                using (var g = Graphics.FromImage(bmp))
                {
                    g.SmoothingMode = SmoothingMode.AntiAlias;
                    g.PixelOffsetMode = PixelOffsetMode.HighQuality;
                    g.TranslateTransform(-ax, -ay);
                    Look.Lettered(g, new List<(GraphicsPath, Color)> { (p, color) }, s);
                }
                made = new Glyphs { Image = bmp, At = new Point(ax, ay) };
            }
        drawn[key] = made;
        return made;
    }

    protected override void OnPaint(PaintEventArgs e) { using (MetalWindow.Perf(MetalWindow.InPicture ? "StatePanel.Print" : "StatePanel.OnPaint")) PaintNow(e); }

    void PaintNow(PaintEventArgs e)
    {
        var g = e.Graphics;
        g.SmoothingMode = SmoothingMode.AntiAlias;
        g.PixelOffsetMode = PixelOffsetMode.HighQuality;
        float s = scale;
        if (Sheet) { PaintSheet(g, s); return; }
        DrawLines(g, s);
        if (What == null) return;
        // «Что делается» — Cambria Bold, тень 1px 1px 0 #000 (.prog .what).
        using (var p = Look.Text(What, Look.Serif, FontStyle.Bold, WHAT_PX * s, 0, whatBase))
        {
            using (var sh = (GraphicsPath)p.Clone())
            using (var m = new Matrix())
            {
                m.Translate(s, s); sh.Transform(m);
                g.FillPath(Brushes.Black, sh);
            }
            using (var b = new SolidBrush(WhatInk)) g.FillPath(b, p);
        }
        DrawBar(g, new RectangleF(0, barTop, Width, BAR_H * s), s);
    }

    // Строки из кэша букв с тенью; строки, которых больше нет, уходят из кэша.
    void DrawLines(Graphics g, float s)
    {
        var used = new HashSet<Glyphs>();
        foreach (var l in lines)
        {
            var gl = Line(l.text, l.font, l.color, l.x, l.baseline, l.px, s);
            if (gl == null) continue;
            g.DrawImageUnscaled(gl.Image, gl.At);
            used.Add(gl);
        }
        var stale = new List<string>();
        foreach (var kv in drawn) if (kv.Value == null || !used.Contains(kv.Value)) stale.Add(kv.Key);
        foreach (var k in stale) { drawn[k]?.Image.Dispose(); drawn.Remove(k); }
    }

    // Полоса (.bar): металлическая окантовка, тёмный жёлоб, золотая заливка как лицо «Играть», проценты по центру светлым с чёрной обводкой.
    void DrawBar(Graphics g, RectangleF r, float s)
    {
        using (var path = Metal.Chamfer(r, BAR_CUT * s))
        using (var brush = new LinearGradientBrush(RectangleF.Inflate(r, 0, 1), Color.Black, Color.Black, 90f) { InterpolationColors = Metal.Rim })
            g.FillPath(brush, path);
        var trough = RectangleF.Inflate(r, -BAR_RIM * s, -BAR_RIM * s);
        using (var brush = new LinearGradientBrush(RectangleF.Inflate(trough, 0, 1), Metal.Html("#0b0805"), Metal.Html("#1f170e"), 90f))
            g.FillRectangle(brush, trough);
        using (var pen = new Pen(Color.FromArgb(204, 0, 0, 0), 2f * s)) g.DrawLine(pen, trough.Left, trough.Top + s, trough.Right, trough.Top + s);
        if (Percent > 0)
        {
            var fill = new RectangleF(trough.X, trough.Y, trough.Width * Percent / 100f, trough.Height);
            using (var brush = new LinearGradientBrush(RectangleF.Inflate(fill, 0, 1), Color.Black, Color.Black, 90f) { InterpolationColors = Metal.GoldFace })
                g.FillRectangle(brush, fill);
            using (var pen = new Pen(Metal.Html("#fff3c9"), Math.Max(1f, s))) g.DrawLine(pen, fill.Left, fill.Top + pen.Width / 2, fill.Right, fill.Top + pen.Width / 2);
        }
        string text = Percent + " %";
        float px = WHAT_PX * s, w = Lettering.Advance(text, Look.Serif, FontStyle.Bold, px);
        float baseline = r.Top + (r.Height - px * Look.LineHeight(Look.Serif, FontStyle.Bold)) / 2 + px * Look.Ascent(Look.Serif, FontStyle.Bold);
        using (var p = Look.Text(text, Look.Serif, FontStyle.Bold, px, r.Left + (r.Width - w) / 2, baseline))
        {
            using (var pen = new Pen(Color.Black, 2.4f * s) { LineJoin = LineJoin.Round }) g.DrawPath(pen, p);
            using (var b = new SolidBrush(PercentInk)) g.FillPath(b, p);
        }
    }
}

// Stronghold 5700075. A normal button keeps keyboard activation and is excluded from window drag.
sealed class ReleaseNotesButton : Button
{
    bool hover;
    public Color HoverColor { get; set; }
    public Feed.Release Release { get; set; }

    public ReleaseNotesButton()
    {
        SetStyle(ControlStyles.SupportsTransparentBackColor | ControlStyles.OptimizedDoubleBuffer |
                 ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint, true);
        SetStyle(ControlStyles.Opaque, false);
        FlatStyle = FlatStyle.Flat;
        FlatAppearance.BorderSize = 0;
        UseVisualStyleBackColor = false;
        BackColor = Color.Transparent;
        Cursor = Metal.Hand;
    }

    protected override void OnClick(EventArgs e)
    {
        var url = Feed.NotesUrl(Release);
        if (url != null) KrinikOblivionLauncher.Open(url);
        base.OnClick(e);
    }

    protected override void OnMouseEnter(EventArgs e) { hover = true; Invalidate(); base.OnMouseEnter(e); }
    protected override void OnMouseLeave(EventArgs e) { hover = false; Invalidate(); base.OnMouseLeave(e); }
    protected override void OnPaint(PaintEventArgs e)
    {
        bool highlight = hover || (Focused && ShowFocusCues);
        Look.CenteredInk(e.Graphics, ClientRectangle, Text, Font.FontFamily, Font.Size,
            highlight ? HoverColor : ForeColor, highlight);
    }
}

sealed class UpdatePlate : Control
{
    // At 100% the application is 960 x 540, three quarters of the KUIPS design.
    const float K = .75f, W = 325 * K, BUTTON_W = 220 * K, BUTTON_H = 44 * K, BUTTON_FONT = 16 * K,
                TEXT_PX = 17 * K, FRAME = 3f, CARD_H = 128 * K, GAP = 12 * K;
    readonly ReleaseNotesButton buildNotes = new ReleaseNotesButton(), launcherNotes = new ReleaseNotesButton();
    readonly List<Rectangle> cards = new List<Rectangle>();
    static readonly Color TextInk = Metal.Html("#f2e6cf"), NumberInk = Metal.Html("#ffd27e");
    public readonly MetalButton BuildButton = new MetalButton { Gold = true, Spacing = 0, Cursor = Metal.Hand }, LauncherButton = new MetalButton { Gold = true, Spacing = 0, Cursor = Metal.Hand };
    public Bitmap FrameH, FrameV;
    string buildText, buildNumber, launcherText, launcherNumber;
    float scale = 1f, buildBase, launcherBase;
    // Вид Обливиона (план 84, шаг 5а; Николай 2026-12-11 22:27 «не по макету плашка» · 22:28 «нет контурной обводки»): бумажная панель 0.2.0 с её
    // рамкой (.update-list > li макета: border-image ivory-dialog-panel 160 / 14px), тёмный текст #412e1e без тени, тёмная кнопка. [NOT-TESTED]
    static readonly Bitmap Paper = KrinikOblivionLauncher.LoadBitmap("res.panel-ivory.png");
    static readonly Color PaperInk = Metal.Html("#412e1e");
    static readonly FontFamily PaperType = Look.Family("Georgia", "Cambria");

    public UpdatePlate()
    {
        SetStyle(ControlStyles.SupportsTransparentBackColor | ControlStyles.OptimizedDoubleBuffer | ControlStyles.AllPaintingInWmPaint |
                 ControlStyles.UserPaint | ControlStyles.ResizeRedraw, true);
        BackColor = Color.Transparent;
        if (Paper != null) { BuildButton.Gold = false; LauncherButton.Gold = false; }
        Controls.AddRange(new Control[] { BuildButton, buildNotes, LauncherButton, launcherNotes });
        Visible = false;
    }

    // One feed record controls the title, button visibility and destination.
    public void Set(Feed.Release build, Feed.Release launcher)
    {
        buildText = build == null ? null : Ui.T("plate.build");
        launcherText = launcher == null ? null : Ui.T("plate.launcher");
        buildNumber = build?.Number.ToString();
        launcherNumber = launcher?.Number.ToString();
        Bind(BuildButton, buildNotes, build, buildText);
        Bind(LauncherButton, launcherNotes, launcher, launcherText);
        BuildButton.Enabled = BuildButton.Visible = build != null && launcher == null;
        if (build != null && launcher != null) buildNotes.AccessibleDescription = Ui.T("plate.requires");
        else buildNotes.AccessibleDescription = null;
        Visible = build != null || launcher != null;
        Invalidate();
    }

    void Bind(MetalButton button, ReleaseNotesButton notes, Feed.Release release, string format)
    {
        notes.Release = release;
        notes.Text = Ui.T("notes");
        notes.AccessibleName = release == null ? null : notes.Text + ". " + format.Replace("{0}", release.Number.ToString());
        notes.ForeColor = Paper == null ? TextInk : Metal.Html("#644527");
        notes.HoverColor = Paper == null ? NumberInk : Metal.Html("#35200d");
        notes.Visible = !string.IsNullOrWhiteSpace(release?.Tag);
        button.Visible = release != null;
    }

    public void Arrange(float s)
    {
        scale = s;
        cards.Clear();
        int w = (int)Math.Round(W * s), bh = (int)Math.Round(BUTTON_H * s), bw = (int)Math.Round(BUTTON_W * s);
        foreach (var (button, notes) in new[] { (LauncherButton, launcherNotes), (BuildButton, buildNotes) })
        {
            if (notes.Release == null) continue;
            int y = (int)Math.Round(cards.Count * (CARD_H + GAP) * s);
            cards.Add(new Rectangle(0, y, w, (int)Math.Round(CARD_H * s)));
            float baseline = y + 31f * K * s;
            if (button == BuildButton) buildBase = baseline; else launcherBase = baseline;
            if (button.Font.Unit != GraphicsUnit.Pixel || Math.Abs(button.Font.Size - BUTTON_FONT * s) > .01f)
                button.Font = new Font(PaperType, BUTTON_FONT * s, FontStyle.Bold, GraphicsUnit.Pixel);
            button.Bounds = new Rectangle((w - bw) / 2, y + (int)Math.Round(42 * K * s), bw, bh);
            if (notes.Font.Unit != GraphicsUnit.Pixel || Math.Abs(notes.Font.Size - 15 * K * s) > .01f)
                notes.Font = new Font(PaperType, 15 * K * s, FontStyle.Regular, GraphicsUnit.Pixel);
            int nw = (int)Math.Round(132 * K * s);
            notes.Bounds = new Rectangle((w - nw) / 2, button.Bottom, nw, (int)Math.Round(30 * K * s));
        }
        Size = new Size(w, cards.Count == 0 ? 0 : cards[cards.Count - 1].Bottom);
    }

    protected override void OnPaintBackground(PaintEventArgs e)
    {
        base.OnPaintBackground(e);
        var g = e.Graphics;
        if (Paper != null)
        {
            foreach (var card in cards) Skin.Nine(g, Paper, card, 1f, 160f, 14f * K * scale);
            return;
        }
        using (var b = new SolidBrush(Look.Rgba(12, 8, 4, .74))) g.FillRectangle(b, ClientRectangle);
        int f = Math.Max(1, (int)Math.Round(FRAME * scale));
        if (FrameH != null && FrameV != null)
            using (var ia = new ImageAttributes())
            {
                ia.SetWrapMode(WrapMode.TileFlipXY);
                g.DrawImage(FrameV, new Rectangle(0, 0, f, Height), 0, 0, FrameV.Width, FrameV.Height, GraphicsUnit.Pixel, ia);
                g.DrawImage(FrameV, new Rectangle(Width - f, 0, f, Height), 0, 0, FrameV.Width, FrameV.Height, GraphicsUnit.Pixel, ia);
                g.DrawImage(FrameH, new Rectangle(0, 0, Width, f), 0, 0, FrameH.Width, FrameH.Height, GraphicsUnit.Pixel, ia);
                g.DrawImage(FrameH, new Rectangle(0, Height - f, Width, f), 0, 0, FrameH.Width, FrameH.Height, GraphicsUnit.Pixel, ia);
            }
    }

    protected override void OnPaint(PaintEventArgs e)
    {
        var runs = new List<(GraphicsPath, Color)>();
        if (buildText != null) Line(runs, buildText, buildNumber, buildBase);
        if (launcherText != null) Line(runs, launcherText, launcherNumber, launcherBase);
        if (Paper != null)
        {
            e.Graphics.SmoothingMode = SmoothingMode.AntiAlias;
            foreach (var r in runs) using (var b = new SolidBrush(PaperInk)) e.Graphics.FillPath(b, r.Item1);
        }
        else Look.Lettered(e.Graphics, runs, scale);
        foreach (var r in runs) r.Item1.Dispose();
        if (buildText != null && launcherText != null && cards.Count == 2)
        {
            var box = BuildButton.Bounds;
            box.X = (int)Math.Round(16 * K * scale);
            box.Width = Width - 2 * box.X;
            using var divider = new Pen(Color.FromArgb(110, PaperInk), Math.Max(1f, K * scale));
            e.Graphics.DrawLine(divider, box.Left, box.Top, box.Right, box.Top);
            Look.CenteredInk(e.Graphics, box, Ui.T("plate.requires"), PaperType, 16 * K * scale,
                Paper == null ? TextInk : PaperInk);
        }
    }

    // Строка по центру: часть до {0}, номер золотом, часть после; перенос не нужен — самая длинная строка короче плашки (проверено кадрами).
    void Line(List<(GraphicsPath, Color)> runs, string format, string number, float baseline)
    {
        // Бумажная панель — Georgia, как .update-notices p макета (TC L11); у металла Conan — прежний Look.Value.
        var family = Paper != null ? PaperType : Look.Value;
        float px = TEXT_PX * scale;
        int at = format.IndexOf("{0}", StringComparison.Ordinal);
        string head = at >= 0 ? format.Substring(0, at) : format, tail = at >= 0 ? format.Substring(at + 3) : "";
        string num = at >= 0 ? number : "";
        Func<string, FontStyle, float> w = (t, st) => Lettering.Advance(t, family, st, px);
        float total = w(head, FontStyle.Regular) + w(num, FontStyle.Bold) + w(tail, FontStyle.Regular);
        float limit = Width - 30 * scale;
        if (total > limit) { px *= limit / total; total = limit; }
        float x = (Width - total) / 2;
        runs.Add((Look.Text(head, family, FontStyle.Regular, px, x, baseline), TextInk)); x += w(head, FontStyle.Regular);
        runs.Add((Look.Text(num, family, FontStyle.Bold, px, x, baseline), NumberInk)); x += w(num, FontStyle.Bold);
        runs.Add((Look.Text(tail, family, FontStyle.Regular, px, x, baseline), TextInk));
    }
}

// Выбор языка (.lang + .langlist макета, экран «language»): выпадающим списком, так как языков будет много (`[OWNER]` 2026-11-18 15:55, KUMM plans/57
// критерий 11). Закрытое поле — табличка высотой с кнопки окна: код текущего языка и стрелка вниз. Нажатие раскрывает под полем список поверх окна
// (правый край — по полю), каждый язык назван на нём самом, текущий отмечен золотой полосой слева; у открытого поля кант светлеет, стрелка смотрит
// вверх. Список закрывают выбор, повторное нажатие на поле, Esc, щелчок мимо и уход окна в фон. [NOT-TESTED]
sealed class LangSwitch : Control
{
    public const float H = 28f, PAD_L = 12f, PAD_R = 10f, GAP = 7f, CHEVRON = 10f, FONT = 13f, SPACING = .04f, RIM = 2.5f, LIST_TOP = 50f;
    public static readonly Ui.Lang[] Langs = (Ui.Lang[])Enum.GetValues(typeof(Ui.Lang));
    public event Action<Ui.Lang> Picked;
    public event Action Opened;
    public readonly LangList List;
    readonly ToolTip tip = new ToolTip();
    readonly OutsideClick outside;
    bool hover;

    public LangSwitch()
    {
        SetStyle(ControlStyles.SupportsTransparentBackColor | ControlStyles.OptimizedDoubleBuffer | ControlStyles.AllPaintingInWmPaint |
                 ControlStyles.UserPaint | ControlStyles.ResizeRedraw, true);
        SetStyle(ControlStyles.Selectable, false);
        BackColor = Color.Transparent;
        Cursor = Metal.Hand;
        AccessibleRole = AccessibleRole.ButtonDropDown;
        List = new LangList(this);
        outside = new OutsideClick(this);
    }

    public bool IsOpen => List.Visible;

    // Ширина — по самому широкому коду, чтобы поле не прыгало при смене языка.
    public static Size SizeAt(float s)
    {
        float code = 0;
        foreach (var l in Langs) code = Math.Max(code, Lettering.Width(Ui.Code(l).ToUpperInvariant(), Look.Serif, FontStyle.Bold, FONT * s, SPACING * FONT * s));
        return new Size((int)Math.Ceiling(2 * RIM * s + (PAD_L + GAP + CHEVRON + PAD_R) * s + code), (int)Math.Round(H * s));
    }

    // Имя для UI Automation у простого Control — текст его окна (AccessibleName она не читает: стенд 2026-11-18 15:5x, переключатель был безымянным).
    public void Retext()
    {
        tip.SetToolTip(this, Ui.T("caps.language")); AccessibleName = Text = Ui.T("caps.language");
        List.Retext();
        Invalidate();
    }

    public void Open()
    {
        if (IsOpen) return;
        List.Visible = true;
        List.BringToFront();
        Application.AddMessageFilter(outside);
        Invalidate();
        MetalWindow.Log("список языков открыт: " + List.TextForLog());
        Opened?.Invoke();
    }

    public void Close()
    {
        if (!IsOpen) return;
        Application.RemoveMessageFilter(outside);
        List.Visible = false;
        Invalidate();
        MetalWindow.Log("список языков закрыт");
    }

    public void Toggle() { if (IsOpen) Close(); else Open(); }

    // Выбор из списка: сначала список закрывается, потом язык меняется — окно перерисуется уже без списка.
    internal void Pick(Ui.Lang lang)
    {
        Close();
        Picked?.Invoke(lang);
    }

    protected override void OnMouseClick(MouseEventArgs e) { base.OnMouseClick(e); if (e.Button == MouseButtons.Left) Toggle(); }
    protected override void OnMouseEnter(EventArgs e) { base.OnMouseEnter(e); hover = true; Invalidate(); }
    protected override void OnMouseLeave(EventArgs e) { base.OnMouseLeave(e); hover = false; Invalidate(); }

    // Стенд: «щелчок» без мыши (BM_CLICK от click.ps1) раскрывает или закрывает список, как щелчок игрока.
    protected override void WndProc(ref Message m)
    {
        const int BM_CLICK = 0x00F5;
        if (m.Msg == BM_CLICK) { Toggle(); return; }
        base.WndProc(ref m);
    }

    protected override void Dispose(bool disposing)
    {
        if (disposing) Application.RemoveMessageFilter(outside);
        base.Dispose(disposing);
    }

    protected override void OnPaint(PaintEventArgs e)
    {
        var g = e.Graphics;
        float s = Metal.Zoom(this);
        Color top = hover && !IsOpen ? Metal.Html("#56412b") : Metal.Html("#3b2e21"), bottom = hover && !IsOpen ? Metal.Html("#231910") : Metal.Html("#161009");
        var face = Metal.Plaque(g, new Rectangle(0, 0, Width, Height), s, IsOpen ? Metal.GoldFace : Metal.Rim, top, bottom);
        string code = Ui.Code(Ui.Current).ToUpperInvariant();
        float px = FONT * s, sp = SPACING * px, x = face.Left + PAD_L * s;
        float baseline = face.Top + (face.Height - px * Look.LineHeight(Look.Serif, FontStyle.Bold)) / 2 + px * Look.Ascent(Look.Serif, FontStyle.Bold);
        using (var p = Look.Text(code, Look.Serif, FontStyle.Bold, px, x, baseline, sp))
        {
            using (var sh = (GraphicsPath)p.Clone())
            using (var m = new Matrix()) { m.Translate(s, s); sh.Transform(m); g.FillPath(Brushes.Black, sh); }
            using (var b = new SolidBrush(Metal.Html("#f6e4bc"))) g.FillPath(b, p);
        }
        // Стрелка — путь макета в квадрате 10 px: вниз M1.5 3.5 5 7 8.5 3.5, у открытого — вверх M1.5 6.5 5 3 8.5 6.5; золото сверху вниз, как значки кнопок окна.
        float cx = face.Right - (PAD_R + CHEVRON) * s, cy = face.Top + (face.Height - CHEVRON * s) / 2;
        Func<float, float, PointF> at = (u, v) => new PointF(cx + u * s, cy + v * s);
        var pts = IsOpen ? new[] { at(1.5f, 6.5f), at(5f, 3f), at(8.5f, 6.5f) } : new[] { at(1.5f, 3.5f), at(5f, 7f), at(8.5f, 3.5f) };
        using (var glyph = new LinearGradientBrush(new RectangleF(cx, cy - 1, CHEVRON * s, CHEVRON * s + 2), Metal.Html("#fbe9b6"), Metal.Html("#c98a44"), 90f))
        using (var pen = new Pen(glyph, Math.Max(1.5f, 2.2f * s)) { StartCap = LineCap.Round, EndCap = LineCap.Round, LineJoin = LineJoin.Round })
            g.DrawLines(pen, pts);
    }

    // Щелчок мимо поля и списка и Esc закрывают список; сообщение идёт дальше своим путём (щелчок по кнопке окна остаётся щелчком). [NOT-TESTED]
    sealed class OutsideClick : IMessageFilter
    {
        const int WM_KEYDOWN = 0x0100, WM_LBUTTONDOWN = 0x0201, WM_RBUTTONDOWN = 0x0204, WM_MBUTTONDOWN = 0x0207, WM_NCLBUTTONDOWN = 0x00A1, WM_NCRBUTTONDOWN = 0x00A4;
        readonly LangSwitch owner;
        public OutsideClick(LangSwitch o) { owner = o; }

        public bool PreFilterMessage(ref Message m)
        {
            if (!owner.IsOpen) return false;
            if (m.Msg == WM_KEYDOWN && ((Keys)(int)m.WParam & Keys.KeyCode) == Keys.Escape) { owner.Close(); return true; }
            if (m.Msg != WM_LBUTTONDOWN && m.Msg != WM_RBUTTONDOWN && m.Msg != WM_MBUTTONDOWN && m.Msg != WM_NCLBUTTONDOWN && m.Msg != WM_NCRBUTTONDOWN) return false;
            var c = Control.FromHandle(m.HWnd);
            while (c != null && c != owner && c != owner.List) c = c.Parent;
            if (c == null) owner.Close();
            return false;
        }
    }
}

// Раскрытый список языков (.langlist): 144 px, кант тем же металлом, что у табличек, тёмное лицо, строки 8 · 14 px. Строки — отдельные элементы с
// именем языка: так их находит и нажимает стенд (click.ps1 по имени), как кнопки окна. Тень drop-shadow макета не перенесена: прозрачный край
// элемента WinForms показывает только картину окна, а не соседние части, и тень резала бы плашку версии лаунчера (KUMM HOUSE_RULES правило 23).
sealed class LangList : Control
{
    public const float W = 144f, RIM = 2.5f, CUT = 6f, PAD_Y = 4f, ITEM_PAD_Y = 8f, ITEM_PAD_X = 20f, NAME_PX = 16f, LINE = 1.25f;
    readonly LangSwitch owner;
    readonly List<LangItem> items = new List<LangItem>();
    float scale = 1f;

    public LangList(LangSwitch o)
    {
        owner = o;
        SetStyle(ControlStyles.OptimizedDoubleBuffer | ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint | ControlStyles.ResizeRedraw, true);
        SetStyle(ControlStyles.Selectable, false);
        BackColor = Metal.Html("#120d08");
        AccessibleRole = AccessibleRole.List;
        foreach (var l in LangSwitch.Langs) { var it = new LangItem(this, l); items.Add(it); Controls.Add(it); }
        Visible = false;
    }

    internal float ListScale => scale;
    internal void Pick(Ui.Lang lang) => owner.Pick(lang);

    // У самого списка имени нет: имя «Язык окна» носит поле, и стенд (click.ps1 по имени, слева направо) нажимал бы список вместо поля.
    public void Retext() { foreach (var it in items) it.Retext(); }

    public string TextForLog() => string.Join(", ", items.ConvertAll(it => it.Text + (it.Lang == Ui.Current ? " (текущий)" : "")));   // ui-ok: the stand log reads it, the player never sees it

    public static float ItemH(float s) => (ITEM_PAD_Y * 2 + NAME_PX * LINE) * s;

    // Место — правым краем по полю, сверху на LIST_TOP логических пикселей окна.
    public void Arrange(float s, int fieldRight, int top)
    {
        scale = s;
        int w = (int)Math.Round(W * s), rim = (int)Math.Round(RIM * s), pad = (int)Math.Round(PAD_Y * s);
        float ih = ItemH(s);
        for (int i = 0; i < items.Count; i++)
            items[i].Bounds = new Rectangle(rim, rim + pad + (int)Math.Round(i * ih), w - 2 * rim, (int)Math.Round(ih));
        Bounds = new Rectangle(fieldRight - w, top, w, 2 * (rim + pad) + (int)Math.Round(items.Count * ih));
        Region?.Dispose();
        using (var path = Metal.Chamfer(new RectangleF(0, 0, Width, Height), CUT * s)) Region = new Region(path);
        Invalidate(true);
    }

    protected override void OnPaintBackground(PaintEventArgs e)
    {
        var g = e.Graphics;
        float s = scale;
        g.SmoothingMode = SmoothingMode.AntiAlias;
        g.PixelOffsetMode = PixelOffsetMode.HighQuality;
        var outer = new RectangleF(0, 0, Width, Height);
        using (var path = Metal.Chamfer(outer, CUT * s))
        using (var brush = new LinearGradientBrush(RectangleF.Inflate(outer, 0, 1), Color.Black, Color.Black, 90f) { InterpolationColors = Metal.Rim })
            g.FillPath(brush, path);
        var face = RectangleF.Inflate(outer, -RIM * s, -RIM * s);
        using (var path = Metal.Chamfer(face, Math.Max(1f, 4.5f * s)))
        using (var brush = new LinearGradientBrush(RectangleF.Inflate(face, 0, 1), Metal.Html("#30271f"), Metal.Html("#191510"), 90f))
            g.FillPath(brush, path);
    }
}

// Stronghold L17. The current language gets a gold bar. Each row remains a separate accessible control.
sealed class LangItem : Control
{
    public readonly Ui.Lang Lang;
    readonly LangList list;
    bool hover;

    public LangItem(LangList l, Ui.Lang lang)
    {
        list = l; Lang = lang;
        SetStyle(ControlStyles.SupportsTransparentBackColor | ControlStyles.OptimizedDoubleBuffer | ControlStyles.AllPaintingInWmPaint |
                 ControlStyles.UserPaint | ControlStyles.ResizeRedraw, true);
        SetStyle(ControlStyles.Selectable, false);
        BackColor = Color.Transparent;
        Cursor = Metal.Hand;
        AccessibleRole = AccessibleRole.ListItem;
        Retext();
    }

    public void Retext() { AccessibleName = Text = Ui.T("lang.name." + Ui.Code(Lang)); Invalidate(); }

    protected override void OnMouseClick(MouseEventArgs e) { base.OnMouseClick(e); if (e.Button == MouseButtons.Left) list.Pick(Lang); }
    protected override void OnMouseEnter(EventArgs e) { base.OnMouseEnter(e); hover = true; Invalidate(); }
    protected override void OnMouseLeave(EventArgs e) { base.OnMouseLeave(e); hover = false; Invalidate(); }

    protected override void WndProc(ref Message m)
    {
        const int BM_CLICK = 0x00F5;
        if (m.Msg == BM_CLICK) { list.Pick(Lang); return; }
        base.WndProc(ref m);
    }

    protected override void OnPaint(PaintEventArgs e)
    {
        var g = e.Graphics;
        float s = list.ListScale;
        g.SmoothingMode = SmoothingMode.AntiAlias;
        bool on = Ui.Current == Lang;
        if (hover)
            using (var b = new SolidBrush(Look.Rgba(242, 185, 90, .12))) g.FillRectangle(b, ClientRectangle);
        if (on)
            using (var b = new SolidBrush(Metal.Html("#e4b466"))) g.FillRectangle(b, 9 * s, (Height - 17 * s) / 2, 3 * s, 17 * s);
        float px = LangList.NAME_PX * s;
        float baseline = (Height - px * Look.LineHeight(NameFont, FontStyle.Bold)) / 2 + px * Look.Ascent(NameFont, FontStyle.Bold);
        using (var p = Look.Text(Text, NameFont, FontStyle.Bold, px, LangList.ITEM_PAD_X * s, baseline))
        using (var b = new SolidBrush(Metal.Html(on ? "#ffda8b" : "#ffedc5"))) g.FillPath(b, p);
    }

    static readonly FontFamily NameFont = Look.Family("Georgia", "Cambria");
}

// Выбор копии игры (.modal): поверх лаунчера — затемнение и табличка 640 px со списком копий; копий может быть сколько угодно, список прокручивается
// (`[OWNER]` 2026-11-18 08:37). Под затемнением — картина окна в той минуте, когда выбор открылся (снимок окна): окно под ним не нажимается.
sealed class ChooserOverlay : Control
{
    const float W = 640f, RIM = 3f, CUT = 8f, PAD_X = 22f, PAD_Y = 18f, GAP = 10f, TITLE_PX = 21f, TEXT_PX = 13f, TEXT_LINE = 1.35f, LIST_H = 236f;
    const float BTN_H = 44f, OK_W = 210f, CANCEL_W = 150f, BTN_GAP = 10f, BTN_TOP = 4f;
    public readonly CopyList List = new CopyList();
    public readonly MetalButton Ok = new MetalButton { Gold = true, Spacing = 0, Cursor = Metal.Hand }, Cancel = new MetalButton { Cursor = Metal.Hand };
    Bitmap picture;
    RectangleF box;
    float scale = 1f, titleBase;
    readonly List<(string text, float baseline)> textLines = new List<(string, float)>();
    public string Title = "", Text2 = "";

    public ChooserOverlay()
    {
        SetStyle(ControlStyles.OptimizedDoubleBuffer | ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint | ControlStyles.ResizeRedraw, true);
        Controls.Add(List);
        Controls.Add(Ok);
        Controls.Add(Cancel);
        Visible = false;
    }

    public void Open(Bitmap under) { picture?.Dispose(); picture = under; Visible = true; BringToFront(); }
    public void Close() { Visible = false; picture?.Dispose(); picture = null; }

    public void Arrange(Size client, float s)
    {
        scale = s;
        Bounds = new Rectangle(Point.Empty, client);
        float w = W * s, x = (client.Width - w) / 2, inner = w - 2 * (RIM + PAD_X) * s;
        float y = (RIM + PAD_Y) * s, tpx = TITLE_PX * s;
        titleBase = y + tpx * Look.Ascent(Look.Serif, FontStyle.Bold);
        y += tpx * 1.2f + GAP * s;
        float px = TEXT_PX * s, line = px * TEXT_LINE;
        textLines.Clear();
        foreach (var l in Lettering.Wrap(Text2, t => Lettering.Advance(t, Fonts.Body, FontStyle.Regular, px), inner))
        {
            textLines.Add((l, y + (line - px * 1.2f) / 2 + px * Look.Ascent(Fonts.Body, FontStyle.Regular)));
            y += line;
        }
        y += GAP * s;
        float listTop = y;
        y += LIST_H * s + GAP * s + BTN_TOP * s;
        float btnTop = y;
        y += BTN_H * s + PAD_Y * s + RIM * s;
        float h = y, top = (client.Height - h) / 2;
        box = new RectangleF(x, top, w, h);
        int left = (int)Math.Round(x + (RIM + PAD_X) * s);
        List.Bounds = new Rectangle(left, (int)Math.Round(top + listTop), (int)Math.Round(inner), (int)Math.Round(LIST_H * s));
        int okW = (int)Math.Round(OK_W * s), cW = (int)Math.Round(CANCEL_W * s), bh = (int)Math.Round(BTN_H * s), right = left + (int)Math.Round(inner);
        Ok.Bounds = new Rectangle(right - okW, (int)Math.Round(top + btnTop), okW, bh);
        Cancel.Bounds = new Rectangle(Ok.Left - (int)Math.Round(BTN_GAP * s) - cW, Ok.Top, cW, bh);
        foreach (var b in new[] { Ok, Cancel }) MetalWindow.SetPixelFont(b, 18.7f * s);
        List.Zoom = s;
        Invalidate(true);
    }

    protected override void OnPaintBackground(PaintEventArgs e)
    {
        var g = e.Graphics;
        if (picture != null) g.DrawImage(picture, 0, 0, picture.Width, picture.Height);
        using (var b = new SolidBrush(Look.Rgba(6, 4, 2, .66))) g.FillRectangle(b, ClientRectangle);
        g.SmoothingMode = SmoothingMode.AntiAlias;
        float s = scale;
        using (var shadow = new SolidBrush(Look.Rgba(0, 0, 0, .45))) using (var sp = Metal.Chamfer(new RectangleF(box.X, box.Y + 12 * s, box.Width, box.Height), CUT * s)) g.FillPath(shadow, sp);
        using (var path = Metal.Chamfer(box, CUT * s))
        using (var brush = new LinearGradientBrush(RectangleF.Inflate(box, 0, 1), Color.Black, Color.Black, 90f) { InterpolationColors = Metal.Rim })
            g.FillPath(brush, path);
        var inner = RectangleF.Inflate(box, -RIM * s, -RIM * s);
        using (var path = Metal.Chamfer(inner, 6 * s))
        using (var brush = new LinearGradientBrush(RectangleF.Inflate(inner, 0, 1), Metal.Html("#2c2218"), Metal.Html("#120d08"), 90f))
            g.FillPath(brush, path);
    }

    protected override void OnPaint(PaintEventArgs e)
    {
        var g = e.Graphics;
        float s = scale, x = box.X + (RIM + PAD_X) * s;
        using (var p = Look.Text(Title, Look.Serif, FontStyle.Bold, TITLE_PX * s, x, box.Y + titleBase))
        {
            using (var sh = (GraphicsPath)p.Clone()) using (var m = new Matrix()) { m.Translate(s, s); sh.Transform(m); g.FillPath(Brushes.Black, sh); }
            using (var b = new SolidBrush(Metal.Html("#ffd27e"))) g.FillPath(b, p);
        }
        using (var b = new SolidBrush(Metal.Html("#e2d4ba")))
            foreach (var (text, baseline) in textLines)
                using (var p = Look.Text(text, Fonts.Body, FontStyle.Regular, TEXT_PX * s, x, box.Y + baseline)) g.FillPath(b, p);
    }
}

// Список копий игры: строка — кружок выбора, «Conan Exiles 3.1.1 · без модов» и путь; выбранная — золотой полосой слева; колесо мыши листает.
sealed class CopyList : Control
{
    const float PAD_Y = 9f, PAD_X = 12f, RADIO_COL = 26f, NAME_PX = 14.5f, PATH_PX = 12f, SB = 10f;
    public sealed class Item { public string Name, State, Path; }
    public readonly List<Item> Items = new List<Item>();
    int selected;
    float zoom = 1f;
    public int Selected { get => selected; set { selected = value; Reveal(); } }
    public event Action Chosen;
    public float Zoom { get => zoom; set { if (zoom == value) return; zoom = value; Reveal(); } }
    int top;   // прокрутка, пиксели

    public CopyList()
    {
        SetStyle(ControlStyles.OptimizedDoubleBuffer | ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint | ControlStyles.ResizeRedraw | ControlStyles.Selectable, true);
        // Фон списка — лицо таблички (#2c2218 → #120d08) под rgba(0,0,0,.35) макета, сведённое к одному цвету: список — своё окно, прозрачность ему не нужна.
        BackColor = Metal.Html("#150f0a");
        Cursor = Metal.Hand;
    }

    float RowH => (PAD_Y * 2 + NAME_PX * 1.25f + PATH_PX * 1.25f) * Zoom;
    int Content => (int)Math.Ceiling(RowH * Items.Count);

    public void Scroll(int pixels) { top = Math.Max(0, Math.Min(Math.Max(0, Content - Height), top + pixels)); Invalidate(); }

    protected override void OnMouseWheel(MouseEventArgs e) { Scroll(-e.Delta * (int)RowH / 120); base.OnMouseWheel(e); }
    protected override void OnMouseDown(MouseEventArgs e) { int i = (int)((e.Y + top) / RowH); if (e.Button == MouseButtons.Left && i >= 0 && i < Items.Count) Selected = i; Focus(); base.OnMouseDown(e); }
    protected override void OnMouseDoubleClick(MouseEventArgs e)
    {
        base.OnMouseDoubleClick(e);
        int row = (int)((e.Y + top) / RowH);
        if (e.Button == MouseButtons.Left && ClientRectangle.Contains(e.Location) && row < Items.Count && row == Selected)
            Chosen?.Invoke();
    }
    protected override bool IsInputKey(Keys k) => k == Keys.Up || k == Keys.Down || base.IsInputKey(k);
    protected override void OnKeyDown(KeyEventArgs e)
    {
        if (e.KeyCode == Keys.Down && Selected < Items.Count - 1) Selected++;
        else if (e.KeyCode == Keys.Up && Selected > 0) Selected--;
        else if (e.KeyCode == Keys.Enter) { Chosen?.Invoke(); return; }
        else { base.OnKeyDown(e); return; }
    }

    void Reveal()
    {
        float y = Selected * RowH;
        if (y < top) top = (int)y;
        else if (y + RowH > top + Height) top = (int)Math.Ceiling(y + RowH - Height);
        Scroll(0);
    }

    protected override void OnPaint(PaintEventArgs e)
    {
        var g = e.Graphics;
        float s = Zoom, rh = RowH;
        g.SmoothingMode = SmoothingMode.AntiAlias;
        bool bar = Content > Height;
        float right = Width - (bar ? SB * s : 0);
        for (int i = 0; i < Items.Count; i++)
        {
            float y = i * rh - top;
            if (y > Height || y + rh < 0) continue;
            var it = Items[i];
            if (i == Selected)
            {
                using (var b = new LinearGradientBrush(new RectangleF(0, y, right, rh), Look.Rgba(242, 185, 90, .26), Look.Rgba(242, 185, 90, .08), 0f)) g.FillRectangle(b, 0, y, right, rh);
                using (var b = new SolidBrush(Metal.Html("#f2b85a"))) g.FillRectangle(b, 0, y, 3 * s, rh);
            }
            using (var pen = new Pen(Look.Rgba(201, 138, 68, .25), Math.Max(1f, s))) g.DrawLine(pen, 0, y + rh - 0.5f, right, y + rh - 0.5f);
            float cx = PAD_X * s + 6 * s, cy = y + PAD_Y * s + 3 * s + 6 * s;
            using (var pen = new Pen(Metal.Html("#d9a352"), 1.5f * s)) g.DrawEllipse(pen, cx - 6 * s, cy - 6 * s, 12 * s, 12 * s);
            if (i == Selected) using (var b = new SolidBrush(Metal.Html("#ffe7a8"))) g.FillEllipse(b, cx - 2.6f * s, cy - 2.6f * s, 5.2f * s, 5.2f * s);
            float x = (PAD_X + RADIO_COL) * s, npx = NAME_PX * s, ppx = PATH_PX * s;
            float nameBase = y + PAD_Y * s + npx * Look.Ascent(Look.Serif, FontStyle.Bold);
            using (var p = Look.Text(it.Name, Look.Serif, FontStyle.Bold, npx, x, nameBase)) using (var b = new SolidBrush(Metal.Html("#f6e4bc"))) g.FillPath(b, p);
            float nx = x + Lettering.Advance(it.Name, Look.Serif, FontStyle.Bold, npx);
            using (var p = Look.Text(" · " + it.State, Look.Serif, FontStyle.Regular, npx, nx, nameBase)) using (var b = new SolidBrush(Metal.Html("#d9bf94"))) g.FillPath(b, p);
            float pathBase = y + PAD_Y * s + npx * 1.25f + ppx * Look.Ascent(Fonts.Body, FontStyle.Regular);
            // Путь шире строки — видна его концовка за «…»: имя папки игры важнее начала пути, а обрезанное посреди слова место — шов (кадр 96 dpi, 15:5x).
            string shown = it.Path;
            float room = right - x - PAD_X * s;
            if (Lettering.Advance(shown, Fonts.Body, FontStyle.Regular, ppx) > room)
            {
                int cut = 0;
                while (cut < shown.Length - 1 && Lettering.Advance("…" + shown.Substring(cut), Fonts.Body, FontStyle.Regular, ppx) > room) cut++;
                int slash = shown.IndexOf('\\', cut);
                shown = "…" + shown.Substring(slash > 0 && slash < shown.Length - 1 ? slash : cut);
            }
            using (var p = Look.Text(shown, Fonts.Body, FontStyle.Regular, ppx, x, pathBase)) using (var b = new SolidBrush(Metal.Html("#cdbfa6"))) g.FillPath(b, p);
        }
        using (var pen = new Pen(Look.Rgba(201, 138, 68, .55), Math.Max(1f, s))) g.DrawRectangle(pen, 0, 0, Width - 1, Height - 1);
        if (bar)
        {
            float sx = right, th = Math.Max(20 * s, Height * (float)Height / Content), ty = (Height - th) * top / Math.Max(1, Content - Height);
            using (var b = new SolidBrush(Look.Rgba(0, 0, 0, .4))) g.FillRectangle(b, sx, 0, SB * s, Height);
            using (var b = new LinearGradientBrush(new RectangleF(sx, 0, SB * s, Height), Metal.Html("#d9a352"), Metal.Html("#8a5a2a"), 0f))
                g.FillRectangle(b, sx + 2 * s, ty + 2 * s, SB * s - 4 * s, th - 4 * s);
        }
    }
}

// Бумажное окно листа KUIPS «Имперская застава» поверх лаунчера — одно на все окна листа: «Установка сборки» и «Настройки сборки» (SetupDialog,
// KrinikOblivionSetup.cs), вопрос «Удаление сборки» (QuestionDialog ниже), «О сборке», вопрос о размере обновления. Облик — round-two.css: dialog::backdrop
// (вуаль #1e1411bb над картиной окна), dialog[data-surface="install"|"about"|"feedback"] («старая бумага» ivory-dialog-panel нарезкой на девять частей:
// 160 px картинки → рамка 22 CSS-px), dialog header (заголовок Georgia 26 px #412e1e, тёмная квадратная плашка «×» 42×30, под ними черта 1 px #9a744e
// через 11 px), .native-answers (ряд равных тёмных плашек 176×44 справа, промежуток 16, отступ сверху 18). Бумага стоит по центру окна (showModal
// браузера). Числа — CSS-пиксели кадра 1280×720 × K = 0.75 (окно 960×540) × масштаб Windows, как всё окно в виде Обливиона.
// Наследник задаёт ширину и поля бумаги (PanelWidth, PanelPad), раскладывает содержимое (Content: Place — часть окна, Text и Paragraph — надписи на
// подложке) и, если ряд не из равных плашек, свой ряд кнопок (Row). Esc и «×» закрывают окно (Cancel → событие Cancelled), щелчок по вуали мимо
// бумаги таскает лаунчер. Подложка (картина окна, вуаль, бумага, заголовок, надписи) рисуется один раз на раскладку и копируется куском под каждой частью.
// Шесть ответов (KUMM researches/efficient-code): событие — открытие окна, смена размера или масштаба лаунчера; входы — картина окна, масштаб, тексты;
// N — одна подложка на раскладку, щелчок перерисовывает только свою часть; постоянное — подложка; меняющееся — части наследника; бюджет — открытие и
// щелчок в один кадр, 16 мс на 300 %; замер — спаны «PaperDialog.Arrange» и «PaperDialog.Face» (KRINIK_LAUNCHER_PERF). [NOT-TESTED]
class PaperDialog : Control
{
    public const float K = .75f;
    const float BORDER = 22f, SLICE = 160f, TITLE_PX = 26f, HEADER_H = 30f, HEADER_PAD = 11f, DISMISS_W = 42f, DISMISS_H = 30f;
    public const float PLATE_W = 176f, PLATE_H = 44f, PLATE_GAP = 16f, PLATE_PX = 16f, ROW_TOP = 18f;

    public static readonly FontFamily Serif = Look.Family("Georgia", "Times New Roman"), Sans = Look.Family("Segoe UI", "Arial"),
                                      SansSemi = Look.Family("Segoe UI Semibold", "Segoe UI");
    public static readonly Color Ink = Metal.Html("#33251b"), TitleInk = Metal.Html("#412e1e"), FieldInk = Metal.Html("#322315"),
                                 FieldFace = Metal.Html("#f2e3bf"), FieldRim = Metal.Html("#896741"), NoteInk = Metal.Html("#533f30"),
                                 Accent = Metal.Html("#614023"), Chevron = Metal.Html("#493620");
    static readonly Color Veil = Hex("#1e1411bb"), Rule = Metal.Html("#9a744e");
    static readonly Bitmap Panel = KrinikOblivionLauncher.LoadBitmap("res.panel-ivory.png");

    // Цвет CSS «#rrggbb» или «#rrggbbaa».
    public static Color Hex(string h) => h.Length == 9 ? Color.FromArgb(Convert.ToInt32(h.Substring(7, 2), 16), Metal.Html(h.Substring(0, 7))) : Metal.Html(h);

    protected readonly CaptionButton Dismiss = new CaptionButton(true, "") { Glyph = .65f };
    // Ряд равных тёмных плашек (.native-answers): наследник кладёт сюда кнопки слева направо и сам добавляет их в Controls.
    protected readonly List<MetalButton> Buttons = new List<MetalButton>();
    Bitmap under, face;
    string faceKey;
    float zoom = 1f;
    RectangleF box, rule;
    readonly List<(GraphicsPath path, Color color)> letters = new List<(GraphicsPath, Color)>();
    readonly List<(string text, FontFamily family, FontStyle style, float px, float x, float baseline, Color color)> texts = new List<(string, FontFamily, FontStyle, float, float, float, Color)>();
    readonly List<(Control control, RectangleF rect)> places = new List<(Control, RectangleF)>();
    readonly List<(RectangleF rect, Color color)> rules = new List<(RectangleF, Color)>(), rulesShown = new List<(RectangleF, Color)>();

    public string Title = "";
    public float U => K * zoom;
    public bool IsOpen => Visible;
    public event Action Cancelled;

    protected virtual float PanelWidth => 568f;                                    // dialog[data-surface="install"]; «О сборке» — 552
    protected virtual (float top, float side, float bottom) PanelPad => (6f, 10f, 8f); // «О сборке» — (12, 18, 16)
    // Кнопка в фокусе после открытия: Enter нажимает её. По умолчанию — последняя кнопка ряда.
    protected virtual Control FirstFocus => Buttons.Count > 0 ? Buttons[Buttons.Count - 1] : null;

    public PaperDialog()
    {
        // Selectable: окно без кнопок («О сборке») берёт фокус само — Enter и пробел не доходят до кнопок лаунчера под вуалью, Esc закрывает окно.
        SetStyle(ControlStyles.OptimizedDoubleBuffer | ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint | ControlStyles.Selectable, true);
        Controls.Add(Dismiss);
        Dismiss.Click += (s, e) => Cancel();
        Visible = false;
    }

    // picture — картина окна лаунчера в эту минуту (подложка под вуалью; окно отдаёт её MetalWindow.Picture(этот диалог)), scale — его масштаб (Zoom).
    public void Open(Bitmap picture, float scale)
    {
        under?.Dispose();
        under = picture;
        zoom = scale;
        Visible = true;
        BringToFront();
        Arrange();
        (FirstFocus ?? this).Focus();
        MetalWindow.Log($"окно «{Title}» открыто");
    }

    // Лаунчер сменил размер или масштаб, пока окно открыто: новая подложка и раскладка заново. Закрытое окно картину не берёт.
    public void Rearrange(Bitmap picture, float scale)
    {
        if (!Visible) { picture?.Dispose(); return; }
        under?.Dispose();
        under = picture;
        zoom = scale;
        Arrange();
    }

    [System.Runtime.InteropServices.DllImport("gdi32.dll")]
    static extern int SetDIBitsToDevice(IntPtr dc, int x, int y, int width, int height, int sx, int sy,
        int first, int lines, IntPtr bits, int[] header, int usage);

    // Present the saved frame before exposing the individual controls. A 4K GDI+
    // DrawImageUnscaled conversion alone took over 70 ms. Window pixels are opaque.
    protected void RestoreUnderlay()
    {
        if (under == null || !IsHandleCreated || under.Size != ClientSize) return;
        using var graphics = CreateGraphics();
        if (under.PixelFormat == PixelFormat.Format32bppArgb)
        {
            var pixels = under.LockBits(ClientRectangle, ImageLockMode.ReadOnly, under.PixelFormat);
            try
            {
                if (pixels.Stride == Width * 4)
                {
                    // BITMAPINFOHEADER, top-down 32-bit BI_RGB with one plane.
                    int[] header = { 40, Width, -Height, (32 << 16) | 1, 0, 0, 0, 0, 0, 0 };
                    var dc = graphics.GetHdc();
                    try
                    {
                        if (SetDIBitsToDevice(dc, 0, 0, Width, Height, 0, 0, 0, Height, pixels.Scan0, header, 0) == Height) return;
                    }
                    finally { graphics.ReleaseHdc(dc); }
                }
            }
            finally { under.UnlockBits(pixels); }
        }
        graphics.DrawImageUnscaled(under, 0, 0);
    }

    public virtual void Close()
    {
        if (!Visible) return;
        Visible = false;
        under?.Dispose(); under = null;
        face?.Dispose(); face = null; faceKey = null;
        MetalWindow.Log($"окно «{Title}» закрыто");
    }

    // «×», Esc, «Нет» вопроса: окно закрывается без действия.
    public void Cancel()
    {
        Close();
        Cancelled?.Invoke();
    }

    // Esc: по умолчанию закрывает окно; наследник сначала закрывает своё раскрытое (список).
    protected virtual void Escape() => Cancel();

    protected override bool ProcessCmdKey(ref Message msg, Keys keyData)
    {
        if (keyData == Keys.Escape && Visible) { Escape(); return true; }
        // Tab ходит только по кнопкам открытого окна: фокус не уходит на кнопки лаунчера под вуалью (окно модальное, как showModal листа).
        if ((keyData & Keys.KeyCode) == Keys.Tab && Visible)
        {
            SelectNextControl(FindForm()?.ActiveControl, (keyData & Keys.Shift) == 0, true, true, true);
            return true;
        }
        return base.ProcessCmdKey(ref msg, keyData);
    }

    [System.Runtime.InteropServices.DllImport("user32.dll")] static extern bool ReleaseCapture();
    [System.Runtime.InteropServices.DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr hWnd, int msg, IntPtr wParam, IntPtr lParam);
    const int WM_NCLBUTTONDOWN = 0xA1, HTCAPTION = 2;

    protected override void OnMouseDown(MouseEventArgs e)
    {
        base.OnMouseDown(e);
        var form = FindForm();
        if (e.Button != MouseButtons.Left || box.Contains(e.Location) || form == null) return;
        ReleaseCapture();
        SendMessage(form.Handle, WM_NCLBUTTONDOWN, (IntPtr)HTCAPTION, IntPtr.Zero);
    }

    // --- раскладка: наследник зовёт эти три (Place, Caption, Paragraph) из Content и Row; координаты — от левого верхнего угла бумаги

    protected void Place(Control c, RectangleF r) => places.Add((c, r));
    // Тонкая черта на бумаге (разделитель разделов «О сборке», border-top .about-links): высота — 1 CSS-px, не тоньше пикселя экрана.
    protected void Separator(float x, float y, float width, Color color) => rules.Add((new RectangleF(x, y, width, Math.Max(1f, (float)Math.Round(U))), color));
    protected void Caption(string text, FontFamily f, FontStyle st, float px, float x, float baseline, Color color) => texts.Add((text, f, st, px, x, baseline, color));

    // Абзац с переносом по ширине: строки высотой px × line, буквы по центру строки. Возвращает низ абзаца.
    protected float Paragraph(string text, FontFamily f, float px, float line, float x, float y, float width, Color color)
    {
        float lh = px * line;
        foreach (var l in Lettering.Wrap(text ?? "", t => Lettering.Advance(t, f, FontStyle.Regular, px), width))
        {
            Caption(l, f, FontStyle.Regular, px, x, y + (lh - px * Look.LineHeight(f, FontStyle.Regular)) / 2 + px * Look.Ascent(f, FontStyle.Regular), color);
            y += lh;
        }
        return y;
    }

    // Содержимое между чертой заголовка и рядом кнопок: y — верх, width — ширина строки текста. Возвращает низ содержимого.
    protected virtual float Content(float x, float y, float width, float u) => y;

    // Ряд кнопок: равные тёмные плашки 176×44 справа налево с промежутком 16, сверху отступ 18; длинная надпись растит все плашки ряда одинаково.
    protected virtual float Row(float x, float y, float width, float u)
    {
        if (Buttons.Count == 0) return y;
        y += ROW_TOP * u;
        float px = PLATE_PX * u, w = PLATE_W * u;
        float Own(MetalButton b) => Lettering.Advance(b.Text, Serif, FontStyle.Bold, px) + 40f * u;
        foreach (var b in Buttons) w = Math.Max(w, Own(b));
        // Three equal plates are wider than the sheet: then each is as wide as its word, design/start.css, .failed-box.
        bool equal = Buttons.Count * w + (Buttons.Count - 1) * PLATE_GAP * u <= width;
        float bx = x + width;
        for (int i = Buttons.Count - 1; i >= 0; i--)
        {
            var b = Buttons[i];
            if (!equal) w = Own(b);
            b.Gold = false;
            MetalWindow.SetPixelFont(b, px);
            bx -= w;
            Place(b, new RectangleF(bx, y, w, PLATE_H * u));
            bx -= PLATE_GAP * u;
        }
        return y + PLATE_H * u;
    }

    // Раскладка по листу: ширина бумаги — PanelWidth, высота — по содержимому; бумага по центру окна.
    protected void Arrange()
    {
        if (under == null) return;
        using (MetalWindow.Perf("PaperDialog.Arrange"))
        {
            var size = under.Size;
            Bounds = new Rectangle(Point.Empty, size);
            places.Clear();
            texts.Clear();
            rules.Clear();
            var pad = PanelPad;
            float u = U, w = PanelWidth * u, inner = (PanelWidth - 2 * BORDER - 2 * pad.side) * u, lx = (BORDER + pad.side) * u;
            float y = (BORDER + pad.top) * u, tpx = TITLE_PX * u;
            Caption(Title, Serif, FontStyle.Bold, tpx, lx, y + (HEADER_H * u - tpx * Look.LineHeight(Serif, FontStyle.Bold)) / 2 + tpx * Look.Ascent(Serif, FontStyle.Bold), TitleInk);
            Place(Dismiss, new RectangleF(lx + inner - DISMISS_W * u, y, DISMISS_W * u, DISMISS_H * u));
            Dismiss.AccessibleName = Ui.T("caps.close");
            y += (HEADER_H + HEADER_PAD) * u;
            float ruleY = y, ruleH = Math.Max(1f, (float)Math.Round(u));
            y += ruleH;
            y = Content(lx, y, inner, u);
            y = Row(lx, y, inner, u);
            y += (pad.bottom + BORDER) * u;

            float bx = (float)Math.Round((size.Width - w) / 2f), by = (float)Math.Round((size.Height - y) / 2f);
            box = new RectangleF(bx, by, w, y);
            rule = new RectangleF(bx + lx, by + ruleY, inner, ruleH);
            foreach (var (c, r) in places) c.Bounds = Rectangle.Round(new RectangleF(r.X + bx, r.Y + by, r.Width, r.Height));
            foreach (var (p, _) in letters) p.Dispose();
            letters.Clear();
            foreach (var t in texts) letters.Add((Look.Text(t.text, t.family, t.style, t.px, t.x + bx, t.baseline + by), t.color));
            rulesShown.Clear();
            foreach (var (r, c) in rules) rulesShown.Add((new RectangleF(r.X + bx, r.Y + by, r.Width, r.Height), c));
            Arranged();
            faceKey = null;
            Invalidate(true);
        }
    }

    // После раскладки: места частей уже на окне (раскрытый список наследника встаёт под своё поле).
    protected virtual void Arranged() { }

    void EnsureFace()
    {
        string key = Width + "x" + Height + "|" + box + "|" + letters.Count;
        if (face != null && key == faceKey) return;
        using (MetalWindow.Perf("PaperDialog.Face"))
        {
            face?.Dispose();
            face = new Bitmap(Math.Max(1, Width), Math.Max(1, Height), PixelFormat.Format32bppPArgb);
            using (var g = Graphics.FromImage(face))
            {
                g.CompositingMode = CompositingMode.SourceCopy;
                if (under != null) g.DrawImage(under, new Rectangle(Point.Empty, under.Size), new Rectangle(Point.Empty, under.Size), GraphicsUnit.Pixel);
                g.CompositingMode = CompositingMode.SourceOver;
                using (var b = new SolidBrush(Veil)) g.FillRectangle(b, 0, 0, Width, Height);
                if (Panel != null) Skin.Nine(g, Panel, box, 1f, SLICE, BORDER * U);
                else using (var b = new SolidBrush(FieldFace)) g.FillRectangle(b, box);
                g.SmoothingMode = SmoothingMode.AntiAlias;
                g.PixelOffsetMode = PixelOffsetMode.HighQuality;
                using (var b = new SolidBrush(Rule)) g.FillRectangle(b, rule);
                foreach (var (r, c) in rulesShown) using (var b = new SolidBrush(c)) g.FillRectangle(b, r);
                foreach (var (p, c) in letters) using (var b = new SolidBrush(c)) g.FillPath(b, p);
            }
            faceKey = key;
        }
    }

    protected override void OnPaintBackground(PaintEventArgs e)
    {
        if (Width <= 0 || Height <= 0) return;
        EnsureFace();
        // ClipRectangle — в координатах окна и тогда, когда фон рисуется под прозрачной частью (Windows Forms сдвигает Graphics на её место).
        var part = Rectangle.Intersect(e.ClipRectangle, new Rectangle(Point.Empty, face.Size));
        if (part.Width > 0 && part.Height > 0) Metal.Blit(e.Graphics, face, part);
    }

    protected override void OnPaint(PaintEventArgs e) { }

    protected override void Dispose(bool disposing)
    {
        if (disposing) { under?.Dispose(); face?.Dispose(); foreach (var (p, _) in letters) p.Dispose(); }
        base.Dispose(disposing);
    }

    // Поле листа: бумага #f2e3bf в рамке 1 CSS-px #896741 (на 300 % — 2 px экрана).
    public static void Field(Graphics g, RectangleF r, float u)
    {
        using (var b = new SolidBrush(FieldFace)) g.FillRectangle(b, r);
        float t = Math.Max(1f, (float)Math.Round(u));
        using (var b = new SolidBrush(FieldRim))
        {
            g.FillRectangle(b, r.X, r.Y, r.Width, t);
            g.FillRectangle(b, r.X, r.Bottom - t, r.Width, t);
            g.FillRectangle(b, r.X, r.Y, t, r.Height);
            g.FillRectangle(b, r.Right - t, r.Y, t, r.Height);
        }
    }

    // Строка буквами-контурами (как все надписи окна, Lettering): x — левый край, буквы по центру высоты h от top.
    public static void Line(Graphics g, string text, FontFamily f, FontStyle st, float px, float x, float top, float h, Color color)
    {
        if (string.IsNullOrEmpty(text)) return;
        g.SmoothingMode = SmoothingMode.AntiAlias;
        float baseline = top + (h - px * Look.LineHeight(f, st)) / 2 + px * Look.Ascent(f, st);
        using (var p = Look.Text(text, f, st, px, x, baseline))
        using (var b = new SolidBrush(color)) g.FillPath(b, p);
    }
}

// Вопрос с двумя равными тёмными плашками (кадр stronghold-remove листа; round-two.js showRemoval): абзац 16 px с высотой строки 1.5, под ним «Да» и
// «Нет». По умолчанию в фокусе «Нет»: Enter отвечает «Нет», как у Conan и в окне 0.2.0 (HOUSE_RULES 26, KUMM TC L19); вопрос, где по умолчанию «Да»
// (размер обновления), просит yesDefault. «Да» закрывает окно и выполняет действие; «Нет», «×» и Esc — только закрывают. [NOT-TESTED]
sealed class QuestionDialog : PaperDialog
{
    const float TEXT_TOP = 16f, TEXT_PX = 16f, TEXT_LINE = 1.5f;
    readonly MetalButton yes = new MetalButton { Cursor = Metal.Hand }, no = new MetalButton { Cursor = Metal.Hand }, other = new MetalButton { Cursor = Metal.Hand };
    string question = "";
    Action onYes, onOther;
    bool yesDefault;

    public QuestionDialog()
    {
        Controls.Add(yes);
        Controls.Add(other);
        Controls.Add(no);
        yes.Click += (s, e) =>
        {
            var act = onYes;
            onYes = null;
            MetalWindow.Log($"окно «{Title}»: ответ «{yes.Text}»");
            Close();
            act?.Invoke();
        };
        no.Click += (s, e) => { MetalWindow.Log($"окно «{Title}»: ответ «{no.Text}»"); Cancel(); };
        other.Click += (s, e) => { var act = onOther; MetalWindow.Log($"окно «{Title}»: ответ «{other.Text}»"); Cancel(); act?.Invoke(); };
        Cancelled += () => onYes = onOther = null;
    }

    protected override Control FirstFocus => yesDefault ? yes : no;

    // otherText: a third answer between the two.
    public void Ask(Bitmap picture, float scale, string title, string text, string yesText, string noText, Action whenYes, bool yesIsDefault = false,
                    string otherText = null, Action whenOther = null)
    {
        Buttons.Clear();
        Buttons.Add(yes);
        if (otherText != null) { other.Text = otherText; Buttons.Add(other); }
        Buttons.Add(no);
        other.Visible = otherText != null;
        onOther = whenOther;
        Title = title;
        question = text;
        yes.Text = yesText;
        no.Text = noText;
        onYes = whenYes;
        yesDefault = yesIsDefault;
        Open(picture, scale);
    }

    protected override float Content(float x, float y, float width, float u) =>
        Paragraph(question, Sans, TEXT_PX * u, TEXT_LINE, x, y + TEXT_TOP * u, width, Ink);
}
