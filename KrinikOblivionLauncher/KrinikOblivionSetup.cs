// KrinikOblivionSetup — окна «Установка сборки» и «Настройки сборки» по листу KUIPS «Имперская застава», утверждённому Николаем 2026-12-11 22:59
// («в остальном макет хорош, утверждено»): папка игры с «Обзор…», язык сборки, вариант — строки с названием и пояснением; внизу «Установить сборку»,
// у настроек — «Удалить сборку» слева и «Применить» справа. Образец — github/design/round-two.js (showSetup, choices, profiles) и round-two.css
// (.dialog-form, .game-folder-field, .folder-browse, .select-field, .profiles, .profile, .dialog-buttons, dialog .primary). Бумага, заголовок, «×»,
// вуаль и раскладка по центру — общее бумажное окно PaperDialog (KrinikOblivionWidgets.cs). Числа — CSS-пиксели кадра 1280×720 × K × масштаб Windows.
// План 84, шаг 6; KUMM TC L18, L21, S6, S14. Николай 2026-12-12 00:47–00:48: «почему не сделан диалог?» · «мне нужне рабочий отполированный лаунчер по
// макетом с полным функционалом».
// Шесть ответов (KUMM researches/efficient-code): событие — открытие окна, щелчок по строке, полю или кнопке; входы — выбор игрока, пары «вариант,
// язык» карты раскладки, язык окна; N — щелчок по строке перерисовывает строки вариантов (две), выбор языка — поле и строки, раскладка заново только
// когда меняется набор строк; постоянное — подложка PaperDialog; бюджет — щелчок в один кадр, 16 мс на 300 %; замер — спаны «PaperDialog.*». [NOT-TESTED]
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Linq;
using System.Windows.Forms;

// Выбор игрока: папка игры, вариант (fixed · full) и язык сборки (ru · en) — коды профилей карты раскладки catalog.json.
sealed class SetupChoice
{
    public readonly string Folder, Target, Language, Voice;
    public SetupChoice(string folder, string target, string language, string voice = null) { Folder = folder; Target = target; Language = language; Voice = voice; }
}

sealed class SetupDialog : PaperDialog
{
    // Стенд: KRINIK_LAUNCHER_SNAPSHOT=<файл>;<dpi>;<окно> снимает лаунчер с открытым окном — setup, setup-list (раскрыт список языка), settings,
    // settings-list, remove (вопрос об удалении), about («О сборке»). У игрока этой переменной нет. [NOT-TESTED]
    public static readonly string SnapshotScreen = ReadSnapshotScreen();
    static string ReadSnapshotScreen()
    {
        var parts = (Environment.GetEnvironmentVariable("KRINIK_LAUNCHER_SNAPSHOT") ?? "").Split(';');
        return parts.Length > 2 && new[] { "setup", "setup-list", "settings", "settings-list", "remove", "about", "language" }.Contains(parts[2]) ? parts[2] : null;
    }

    // Варианты и языки — в порядке листа: исправленная ваниль, полная сборка; русский, английский.
    public static readonly string[] Targets = { "fixed", "full" }, Languages = { "ru", "en" };

    const float FORM_TOP = 16f, GAP = 16f, LABEL_PX = 13f, LABEL_GAP = 5f, FIELD_H = 36f, SELECT_H = 39f, BROWSE_GAP = 8f, BROWSE_PAD = 8f;
    const float LEGEND_PX = 14f, LEGEND_GAP = 7f, ROW_GAP = 7f;
    const float PRIMARY_MIN_W = 247f, PRIMARY_H = 49f, PRIMARY_PAD_X = 24f, PRIMARY_PAD_Y = 10f, PRIMARY_BORDER = 7f, PRIMARY_PX = 18f, PLATE_LINE = 1.18f;
    internal const float LIST_ITEM_H = 32f;   // раскрытый список языка: кадра в листе нет; строка — по полю выбора (14 px) с полями

    readonly PaperField folder = new PaperField();
    readonly PaperButton browse = new PaperButton();
    readonly PaperSelect language, voice;
    public bool SeparateVoice { get; private set; }
    public bool ChoosingVoice { get; private set; }
    public string Voice { get; private set; }
    internal string VoiceCode => Voice == "SynthVoiceRu" ? "ru" : "en";
    PaperSelect ActiveField => ChoosingVoice ? voice : language;
    internal string ItemLabel(string code) => ChoosingVoice ? VoiceLabel(code) : Ui.T("setup.lang." + code);
    // Whose Russian voices the chosen edition holds: Full speaks with those of GarikGrea from pack 0.4.3 on, Fixed Vanilla and older packs with
    // SynthVoiceRu. The catalogue keeps one id for both, launchers up to 0.5.1 accept no other.
    // [TESTED: 2026-12-23 · KUMM komp052_voice_name.py]
    ReleaseNumber pack;
    static readonly ReleaseNumber NEW_VOICES = ReleaseNumber.Parse("0.4.3-RC1");
    internal string VoiceLabel(string code) => code != "ru" ? Ui.T("setup.voice." + code) :
        Ui.F("setup.voice.ru", Target == "full" && pack != null && pack.CompareTo(NEW_VOICES) >= 0 ? "GarikGrea" : "SynthVoiceRu");
    readonly PaperList list;
    readonly List<ProfileRow> rows = new List<ProfileRow>();
    readonly MetalButton remove = new MetalButton { Cursor = Metal.Hand }, primary = new MetalButton { Cursor = Metal.Hand, Gold = true, Spacing = 0 };
    bool installing;
    List<(string id, string lang)> available = new List<(string, string)>();

    public string Target { get; private set; } = "full";
    public string Language { get; private set; } = "ru";
    public bool Installing => installing;   // окно открыто как «Установка сборки» (иначе — «Настройки сборки»)
    public event Action<SetupChoice> Submitted;
    readonly MetalButton verify = new MetalButton { Cursor = Metal.Hand, Spacing = 0 };
    public event Action<string> VerifyRequested;
    public event Action<string> RemoveRequested;
    // Выбор папки Windows: возвращает папку игры или null (игрок закрыл окно выбора). Проверку «это игра» делает лаунчер.
    public Func<string, string> Browse;

    protected override Control FirstFocus => primary;

    public SetupDialog()
    {
        language = new PaperSelect(this);
        voice = new PaperSelect(this, true);
        // Список живёт на самом окне лаунчера, как список языков окна (LangSwitch.List): дочерние окна диалога DrawToBitmap печатает в обратном
        // порядке, и строки вариантов закрывали раскрытый список на снимке (кадр 2026-12-12 01:15, журнал «список языка сборки раскрыт»).
        list = new PaperList(this);
        foreach (var t in Targets) { var r = new ProfileRow(this, t); rows.Add(r); Controls.Add(r); }
        Controls.Add(folder);
        Controls.Add(browse);
        Controls.Add(language);
        Controls.Add(voice);
        Controls.Add(remove);
        Controls.Add(verify);
        Controls.Add(primary);
        folder.TabIndex = 0;
        browse.TabIndex = 1;
        language.TabIndex = 2;
        voice.TabIndex = 3;
        for (int i = 0; i < rows.Count; i++) rows[i].TabIndex = 4 + i;
        remove.TabIndex = 4 + rows.Count;
        verify.TabIndex = remove.TabIndex + 1;
        primary.TabIndex = verify.TabIndex + 1;
        browse.Activated += () =>
        {
            CloseList();
            var picked = Browse?.Invoke(folder.Text);
            if (picked != null) { folder.Text = picked; folder.Invalidate(); MetalWindow.Log("окно «" + Title + "»: выбрана папка игры " + picked); }
        };
        verify.Click += (s,e) => { if (!ValidatedFolder()) return; string path = folder.Text; Close(); VerifyRequested?.Invoke(path); };
        remove.Click += (s, e) => { if (!ValidatedFolder()) return; string selected = folder.Text; Close(); RemoveRequested?.Invoke(selected); };
        primary.Click += (s, e) =>
        {
            if (!ValidatedFolder()) return;
            var choice = new SetupChoice(folder.Text, Target, Language, SeparateVoice ? Voice : null);
            MetalWindow.Log($"окно «{Title}»: нажата «{primary.Text}» — папка {choice.Folder}, вариант {choice.Target}, язык {choice.Language}");
            Close();
            Submitted?.Invoke(choice);
        };
    }

    bool ValidatedFolder()
    {
        var path = NormalizeFolder(folder.Text);
        if (path == null)
        {
            MessageBox.Show(FindForm(), Ui.F("pick.wrong",folder.Text),Title,MessageBoxButtons.OK,MessageBoxIcon.Information);
            folder.Edit.Focus();
            return false;
        }
        folder.Text = path;
        return true;
    }

    internal static string NormalizeFolder(string text)
    {
        try
        {
            string path = (text ?? "").Trim().Trim('"').Replace('/', '\\');
            if (path.Length < 3 || !(path[1] == ':' && path[2] == '\\' || path.StartsWith(@"\\"))) return null;
            path = System.IO.Path.GetFullPath(path);
            if (path.Length > System.IO.Path.GetPathRoot(path).Length) path = path.TrimEnd('\\');
            return Komp.IsGameFolder(path) ? path : null;
        }
        catch (Exception ex) when (ex is System.IO.IOException || ex is ArgumentException || ex is UnauthorizedAccessException ||
                                   ex is NotSupportedException || ex is System.IO.InvalidDataException) { return null; }
    }

    // install — «Установка сборки», иначе «Настройки сборки»; choices — пары «вариант, язык» карты раскладки (пусто — все четыре).
    // release — the pack this window installs or changes, it decides the name of the voices.
    public void OpenForm(bool install, Bitmap picture, float scale, string gameFolder, string target, string lang, List<(string id, string lang)> choices, string selectedVoice = null, bool remoteVoice = false, ReleaseNumber release = null)
    {
        installing = install;
        pack = release;
        Title = Ui.T(install ? "setup.title.install" : "setup.title.settings");
        available = choices != null && choices.Count > 0 ? choices : Targets.SelectMany(t => Languages.Select(l => (t, l))).ToList();
        folder.Text = gameFolder ?? "";
        Language = available.Any(c => c.lang == lang) ? lang : available[0].lang;
        SeparateVoice = available.Count == 8 || ((choices == null || choices.Count == 0) && remoteVoice);
        voice.Visible = SeparateVoice;
        Voice = selectedVoice == "original" || selectedVoice == "SynthVoiceRu" ? selectedVoice :
            (Language == "ru" ? "SynthVoiceRu" : "original");
        Target = target;
        FitTarget();
        CloseList();
        Open(picture, scale);
        MetalWindow.Log($"окно «{Title}»: папка {folder.Text}, вариант {Target}, язык {Language}; в карте — " + string.Join(", ", available.Select(c => c.id + " " + c.lang)));
    }

    public override void Close()
    {
        CloseList();
        base.Close();
    }

    protected override void Escape() { if (list.Visible) CloseList(); else Cancel(); }

    protected override void OnMouseDown(MouseEventArgs e)
    {
        CloseList();
        base.OnMouseDown(e);
    }

    // Вариант, которого нет на выбранном языке, заменяется первым доступным — как filterProfiles листа.
    void FitTarget()
    {
        if (!available.Contains((Target, Language))) Target = available.First(c => c.lang == Language).id;
    }

    internal bool Has(string target) => available.Contains((target, Language));
    internal IEnumerable<string> LanguagesShown => Languages.Where(l => available.Any(c => c.lang == l));
    string RowSet => string.Join("|", Targets.Where(Has));

    internal void PickTarget(string target)
    {
        CloseList();
        if (target == Target || !Has(target)) return;
        Target = target;
        foreach (var r in rows) r.Invalidate();
        voice.Invalidate();
        MetalWindow.Log($"окно «{Title}»: вариант {target}");
    }

    internal void PickLanguage(string lang)
    {
        CloseList();
        if (lang == Language) return;
        string before = RowSet;
        Language = lang;
        FitTarget();
        MetalWindow.Log($"окно «{Title}»: язык {lang}, вариант {Target}");
        // Набор строк вариантов на новом языке тот же — перерисовать поле и строки; другой — окно меняет высоту, раскладка заново.
        if (RowSet != before) Arrange();
        else { language.Invalidate(); voice.Invalidate(); foreach (var r in rows) r.Invalidate(); }
    }

    // The popup has one owner at a time. Selecting a voice never changes the text language.
    public void PickItem(string code)
    {
        if (!ChoosingVoice) { PickLanguage(code); return; }
        Voice = code == "ru" ? "SynthVoiceRu" : "original";
        CloseList();
        voice.Invalidate();
    }

    public void ToggleList(bool chooseVoice)
    {
        if (list.Visible && ChoosingVoice == chooseVoice) CloseList();
        else OpenList(chooseVoice);
    }

    void PlaceList()
    {
        var field = ActiveField;
        list.Arrange(new Rectangle(field.Left + Left, field.Top + Top, field.Width, field.Height), U);
    }

    public void OpenList(bool chooseVoice = false)
    {
        if (!Visible || Parent == null || chooseVoice && !SeparateVoice) return;
        ChoosingVoice = chooseVoice;
        PendingCode = ChoosingVoice ? VoiceCode : Language;
        if (list.Parent != Parent) Parent.Controls.Add(list);
        PlaceList();
        list.Visible = true;
        list.BringToFront();
        ActiveField.Invalidate();
    }

    internal string PendingCode { get; private set; }

    internal bool ListKey(bool forVoice, Keys key)
    {
        if (key == Keys.Tab || key == (Keys.Shift | Keys.Tab)) { CloseList(); return false; }
        if (key != Keys.Enter && key != Keys.Space && key != Keys.Down && key != Keys.Up) return false;
        if (!list.Visible || ChoosingVoice != forVoice) OpenList(forVoice);
        else if (key == Keys.Enter || key == Keys.Space) PickItem(PendingCode);
        else
        {
            var codes = forVoice ? Languages : LanguagesShown.ToArray();
            int i = Array.IndexOf(codes, PendingCode) + (key == Keys.Down ? 1 : -1);
            if (i >= 0 && i < codes.Length) { PendingCode = codes[i]; list.Invalidate(true); }
        }
        return true;
    }

    void CloseList()
    {
        list.Visible = false;
        ActiveField.Invalidate();
    }

    protected override void Arranged()
    {
        if (list.Visible) PlaceList();
        if (!folder.Edit.Focused) folder.Edit.ScrollToCaret();
    }

    // .dialog-form: подпись и поле папки, подпись и поле языка, «Вариант сборки» и строки вариантов; промежутки 16.
    protected override float Content(float x, float y, float width, float u)
    {
        y += FORM_TOP * u;
        float lpx = LABEL_PX * u, labelLine = lpx * Look.LineHeight(Sans, FontStyle.Regular), labelAsc = lpx * Look.Ascent(Sans, FontStyle.Regular);
        Caption(Ui.T("setup.folder"), Sans, FontStyle.Regular, lpx, x, y + labelAsc, Ink);
        y += labelLine + LABEL_GAP * u;
        browse.Text = Ui.T("setup.browse");
        float bw = Lettering.Advance(browse.Text, Sans, FontStyle.Regular, lpx) + (2 * BROWSE_PAD + 2) * u;
        Place(folder, new RectangleF(x, y, width - bw - BROWSE_GAP * u, FIELD_H * u));
        Place(browse, new RectangleF(x + width - bw, y, bw, FIELD_H * u));
        y += (FIELD_H + GAP) * u;

        float fieldWidth = SeparateVoice ? (width - 12f * u) / 2 : width;
        language.Text = Ui.T(SeparateVoice ? "setup.text" : "setup.language");
        Caption(language.Text, Sans, FontStyle.Regular, lpx, x, y + labelAsc, Ink);
        float right = x + width - fieldWidth;
        if (SeparateVoice)
        {
            voice.Text = Ui.T("setup.voice");
            Caption(voice.Text, Sans, FontStyle.Regular, lpx, right, y + labelAsc, Ink);
        }
        y += labelLine + LABEL_GAP * u;
        Place(language, new RectangleF(x, y, fieldWidth, SELECT_H * u));
        if (SeparateVoice) Place(voice, new RectangleF(right, y, fieldWidth, SELECT_H * u));
        y += (SELECT_H + GAP) * u;

        float gpx = LEGEND_PX * u;
        Caption(Ui.T("setup.variant"), SansSemi, FontStyle.Regular, gpx, x, y + gpx * Look.Ascent(SansSemi, FontStyle.Regular), Ink);
        y += gpx * Look.LineHeight(SansSemi, FontStyle.Regular) + LEGEND_GAP * u;
        bool first = true;
        foreach (var r in rows)
        {
            bool shown = Has(r.Id);   // своим флагом: Control.Visible читается ложью, пока диалог скрыт
            r.Visible = shown;
            if (!shown) continue;
            if (!first) y += ROW_GAP * u;
            first = false;
            float h = r.Prepare(width, u);
            Place(r, new RectangleF(x, y, width, h));
            y += h;
        }
        return y;
    }

    // .dialog-buttons: бумажная главная справа (не уже 247, высота 49, 18 px), у настроек — тёмная «Удалить сборку» слева по центру ряда. У главной
    // рамка 7 px прозрачна (.plate border 7px, border-image: none), а картинка кнопки лежит под полями (background-origin: padding-box): кнопка окна —
    // это поле без рамки, иначе бумажная плашка выходит на 7 px шире и выше листа (снимок 2026-12-12 01:11). [NOT-TESTED]
    protected override float Row(float x, float y, float width, float u)
    {
        y += GAP * u;
        primary.Text = Ui.T(installing ? "btn.install" : "setup.apply");
        MetalWindow.SetPixelFont(primary, PRIMARY_PX * u);
        float pw = Math.Max((installing ? PRIMARY_MIN_W : 144f) * u, Lettering.Advance(primary.Text, Serif, FontStyle.Bold, PRIMARY_PX * u) + 2 * (PRIMARY_PAD_X + PRIMARY_BORDER) * u);
        // Высота — как у браузера листа: строка 18 × 1.18 и поля .plate 10 + 10 и рамка 7 + 7 = 55.2 больше min-height 49.
        float ph = Math.Max(PRIMARY_H, PRIMARY_PX * PLATE_LINE + 2 * (PRIMARY_PAD_Y + PRIMARY_BORDER));
        float inset = PRIMARY_BORDER * u;
        Place(primary, new RectangleF(x + width - pw + inset, y + inset, pw - 2 * inset, ph * u - 2 * inset));
        verify.Visible = remove.Visible = !installing;
        if (!installing)
        {
            remove.Text = Ui.T("btn.uninstall");
            MetalWindow.SetPixelFont(remove, PLATE_PX * u);
            float rw = Lettering.Advance(remove.Text, Serif, FontStyle.Bold, PLATE_PX * u) + 40f * u;
            Place(remove, new RectangleF(x, y + (ph - PLATE_H) / 2 * u, rw, PLATE_H * u));
            verify.Text = Ui.T("setup.verify");
            MetalWindow.SetPixelFont(verify, PLATE_PX * u);
            Place(verify, new RectangleF(x + rw + 8 * u, y + (ph - PLATE_H) / 2 * u, width - rw - pw - 9 * u, PLATE_H * u));
        }
        return y + ph * u;
    }
}

// Часть бумажного окна: фон — подложка окна под ней (прозрачный фон Windows Forms), щелчок и BM_CLICK стенда (click.ps1) — одно действие.
abstract class PaperPart : Control
{
    protected bool Hover;
    protected PaperPart(bool interactive = true)
    {
        SetStyle(ControlStyles.SupportsTransparentBackColor | ControlStyles.OptimizedDoubleBuffer | ControlStyles.AllPaintingInWmPaint |
                 ControlStyles.UserPaint | ControlStyles.ResizeRedraw, true);
        SetStyle(ControlStyles.Selectable, interactive);
        TabStop = interactive;
        BackColor = Color.Transparent;
    }

    protected virtual float U
    {
        get { for (var c = Parent; c != null; c = c.Parent) if (c is PaperDialog d) return d.U; return 1f; }
    }

    protected virtual void Activate() { }
    protected abstract void PaintPart(PaintEventArgs e);
    protected sealed override void OnPaint(PaintEventArgs e)
    {
        PaintPart(e);
        if (Focused) ControlPaint.DrawFocusRectangle(e.Graphics, Rectangle.Inflate(ClientRectangle, -2, -2));
    }
    protected override void OnGotFocus(EventArgs e) { base.OnGotFocus(e); Invalidate(); }
    protected override void OnLostFocus(EventArgs e) { base.OnLostFocus(e); Invalidate(); }
    protected override bool ProcessCmdKey(ref Message msg, Keys key)
    {
        if (TabStop && (key == Keys.Enter || key == Keys.Space)) { Activate(); return true; }
        return base.ProcessCmdKey(ref msg, key);
    }

    protected override void OnMouseClick(MouseEventArgs e) { base.OnMouseClick(e); if (e.Button == MouseButtons.Left) Activate(); }
    protected override void OnMouseEnter(EventArgs e) { base.OnMouseEnter(e); Hover = true; Invalidate(); }
    protected override void OnMouseLeave(EventArgs e) { base.OnMouseLeave(e); Hover = false; Invalidate(); }

    protected override void WndProc(ref Message m)
    {
        const int BM_CLICK = 0x00F5;
        if (m.Msg == BM_CLICK) { Activate(); return; }
        base.WndProc(ref m);
    }
}

// Keep the paper border while native editing owns selection, clipboard, caret and IME.
sealed class PaperField : PaperPart
{
    internal readonly TextBox Edit = new TextBox { BorderStyle = BorderStyle.None, BackColor = PaperDialog.FieldFace,
        ForeColor = PaperDialog.FieldInk, AutoSize = true, MaxLength = 32767 };
    Font owned;
    public PaperField() : base(false) { Controls.Add(Edit); }
    public override string Text
    {
        get => Edit?.Text ?? "";
        set
        {
            if (Edit == null) return;
            Edit.Text = value ?? "";
            Edit.Select(0,0);
            if (Edit.IsHandleCreated) Edit.ScrollToCaret();
        }
    }

    protected override void OnLayout(LayoutEventArgs e)
    {
        base.OnLayout(e);
        if (Edit == null) return;
        float px = 13f * U;
        if (owned == null || Math.Abs(owned.Size - px) > .01f)
        {
            var previous = owned;
            Edit.Font = owned = new Font(PaperDialog.Sans, px, FontStyle.Regular, GraphicsUnit.Pixel);
            previous?.Dispose();
        }
        int pad = (int)Math.Round(9f * U);
        Edit.Bounds = new Rectangle(pad, (Height - Edit.PreferredHeight) / 2, Math.Max(1,Width - 2*pad),Edit.PreferredHeight);
        Edit.AccessibleName = Ui.T("setup.folder");
    }
    protected override void PaintPart(PaintEventArgs e) => PaperDialog.Field(e.Graphics, ClientRectangle, U);
    protected override void Dispose(bool disposing) { base.Dispose(disposing); if (disposing) owned?.Dispose(); }
}

// «Обзор…» (.folder-browse): то же поле, надпись по центру.
sealed class PaperButton : PaperPart
{
    public event Action Activated;
    public PaperButton() { Cursor = Metal.Hand; AccessibleRole = AccessibleRole.PushButton; }
    protected override void Activate() => Activated?.Invoke();

    protected override void PaintPart(PaintEventArgs e)
    {
        var g = e.Graphics;
        float u = U, px = 13f * u;
        PaperDialog.Field(g, new RectangleF(0, 0, Width, Height), u);
        if (Hover) using (var b = new SolidBrush(Color.FromArgb(40, 255, 255, 255))) g.FillRectangle(b, 0, 0, Width, Height);
        float tw = Lettering.Advance(Text, PaperDialog.Sans, FontStyle.Regular, px);
        PaperDialog.Line(g, Text, PaperDialog.Sans, FontStyle.Regular, px, (Width - tw) / 2, 0, Height, PaperDialog.FieldInk);
    }
}

// Язык сборки (.select-field): поле 39 px, значение 14 px с полем 7 px, нарисованная стрелка листа — квадрат 8 px с правой и нижней гранями 2 px
// #493620, повёрнутый на 45°, в 16 px от правого края и на 20 % выше середины (Николай 2026-12-11 22:59 «что с шевронами»: стрелка браузера не
// показывается нигде). Имя для стенда — подпись поля («Язык сборки»); щелчок раскрывает список под самим полем.
sealed class PaperSelect : PaperPart
{
    readonly SetupDialog dialog;
    readonly bool voice;
    public PaperSelect(SetupDialog d, bool isVoice = false) { dialog = d; voice = isVoice; Cursor = Metal.Hand; AccessibleRole = AccessibleRole.ComboBox; }
    protected override void Activate() => dialog.ToggleList(voice);
    protected override bool ProcessCmdKey(ref Message msg, Keys key) =>
        dialog.ListKey(voice, key) || base.ProcessCmdKey(ref msg, key);

    protected override void PaintPart(PaintEventArgs e)
    {
        var g = e.Graphics;
        float u = U;
        PaperDialog.Field(g, new RectangleF(0, 0, Width, Height), u);
        PaperDialog.Line(g, voice ? dialog.VoiceLabel(dialog.VoiceCode) : Ui.T("setup.lang." + dialog.Language), PaperDialog.Sans, FontStyle.Regular, 14f * u, 8f * u, 0, Height, PaperDialog.FieldInk);
        DrawChevron(g, Width - 20f * u, Height / 2f - 1.6f * u, u);
    }

    // Средние линии граней квадрата 8 px (рамка 2 px внутри него), повёрнутого на 45°: (−4.95, −0.71) → (0, 4.24) → (4.95, −0.71) от центра.
    internal static void DrawChevron(Graphics g, float cx, float cy, float u)
    {
        g.SmoothingMode = SmoothingMode.AntiAlias;
        using (var pen = new Pen(PaperDialog.Chevron, 2f * u) { LineJoin = LineJoin.Miter })
            g.DrawLines(pen, new[] { new PointF(cx - 4.95f * u, cy - .71f * u), new PointF(cx, cy + 4.24f * u), new PointF(cx + 4.95f * u, cy - .71f * u) });
    }
}

// Раскрытый список языка: под своим полем, той же ширины, той же бумагой и рамкой; текущий язык — полоса 3 px слева и тон темнее бумаги (тот же знак
// текущего, что у списка языков окна, .language-options). Строки — отдельные части с именем языка: их находит и нажимает стенд.
sealed class PaperList : Control
{
    readonly SetupDialog dialog;
    readonly List<PaperItem> items = new List<PaperItem>();

    public PaperList(SetupDialog d)
    {
        dialog = d;
        SetStyle(ControlStyles.OptimizedDoubleBuffer | ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint | ControlStyles.ResizeRedraw, true);
        SetStyle(ControlStyles.Selectable, false);
        BackColor = PaperDialog.FieldFace;
        AccessibleRole = AccessibleRole.List;
        foreach (var l in SetupDialog.Languages) { var it = new PaperItem(d, l); items.Add(it); Controls.Add(it); }
        Visible = false;
    }

    public void Arrange(Rectangle field, float u)
    {
        int t = Math.Max(1, (int)Math.Round(u)), ih = (int)Math.Round(SetupDialog.LIST_ITEM_H * u), y = t;
        foreach (var it in items)
        {
            // Видимость строки — своим флагом: Control.Visible строки читается ложью, пока сам список ещё скрыт (так список выходил высотой 4 px).
            bool shown = dialog.ChoosingVoice || dialog.LanguagesShown.Contains(it.Code);
            it.Visible = shown;
            if (!shown) continue;
            it.Text = it.AccessibleName = dialog.ItemLabel(it.Code);
            it.Bounds = new Rectangle(t, y, field.Width - 2 * t, ih);
            y += ih;
        }
        Bounds = new Rectangle(field.X, field.Bottom - t, field.Width, y + t);
        Invalidate(true);
    }

    protected override void OnPaintBackground(PaintEventArgs e) => PaperDialog.Field(e.Graphics, new RectangleF(0, 0, Width, Height), dialog.U);
}

sealed class PaperItem : PaperPart
{
    readonly SetupDialog dialog;
    public readonly string Code;
    public PaperItem(SetupDialog d, string code) : base(false) { dialog = d; Code = code; Cursor = Metal.Hand; AccessibleRole = AccessibleRole.ListItem; }
    protected override float U => dialog.U;   // список стоит на окне лаунчера, не в диалоге
    protected override void Activate() => dialog.PickItem(Code);

    protected override void PaintPart(PaintEventArgs e)
    {
        var g = e.Graphics;
        float u = U;
        bool on = dialog.PendingCode == Code;
        if (on || Hover) using (var b = new SolidBrush(PaperDialog.Hex(on ? "#e1c995" : "#ead6a8"))) g.FillRectangle(b, 0, 0, Width, Height);
        if (on) using (var b = new SolidBrush(PaperDialog.Accent)) g.FillRectangle(b, 0, 0, 3f * u, Height);
        PaperDialog.Line(g, Text, PaperDialog.Sans, FontStyle.Regular, 14f * u, 8f * u, 0, Height, PaperDialog.FieldInk);
    }
}

// Строка варианта (.profile): рамка 1 px, кружок выбора 14 px, название — Georgia 17 px, пояснение — 11 px с переносом; выбранная — светлее (#fff0c460,
// рамка #745236), прочая — чуть темнее бумаги (#35251a1f, рамка #846947aa). Имя для стенда — название варианта; щелчок по строке выбирает её.
sealed class ProfileRow : PaperPart
{
    const float PAD_Y = 10f, PAD_X = 11f, RADIO = 14f, RADIO_GAP = 9f, NAME_PX = 17f, NOTE_PX = 11f, NAME_GAP = 2f;
    readonly SetupDialog dialog;
    public readonly string Id;
    List<string> noteLines = new List<string>();

    public ProfileRow(SetupDialog d, string id) { dialog = d; Id = id; Cursor = Metal.Hand; AccessibleRole = AccessibleRole.RadioButton; }
    protected override void Activate() => dialog.PickTarget(Id);

    // Высота строки при ширине width: рамки, поля, строка названия, отступ и строки пояснения, перенесённого по ширине текста.
    public float Prepare(float width, float u)
    {
        Text = AccessibleName = Ui.T("setup." + Id);
        float npx = NOTE_PX * u, copy = width - (2 + 2 * PAD_X + RADIO + RADIO_GAP) * u;
        noteLines = Lettering.Wrap(Ui.T("setup." + Id + ".note"), t => Lettering.Advance(t, PaperDialog.Sans, FontStyle.Regular, npx), copy);
        return (2 + 2 * PAD_Y + NAME_GAP) * u + NAME_PX * u * Look.LineHeight(PaperDialog.Serif, FontStyle.Bold)
               + noteLines.Count * npx * Look.LineHeight(PaperDialog.Sans, FontStyle.Regular);
    }

    protected override void PaintPart(PaintEventArgs e)
    {
        var g = e.Graphics;
        float u = U, t = Math.Max(1f, (float)Math.Round(u));
        bool on = dialog.Target == Id;
        using (var b = new SolidBrush(PaperDialog.Hex(on ? "#fff0c460" : "#35251a1f"))) g.FillRectangle(b, 0, 0, Width, Height);
        using (var b = new SolidBrush(PaperDialog.Hex(on ? "#745236" : "#846947aa")))
        {
            g.FillRectangle(b, 0, 0, Width, t); g.FillRectangle(b, 0, Height - t, Width, t);
            g.FillRectangle(b, 0, 0, t, Height); g.FillRectangle(b, Width - t, 0, t, Height);
        }
        // Кружок выбора — как у браузера листа с accent-color #614023: белый круг в серой кайме; выбранный — кайма и точка цвета акцента.
        g.SmoothingMode = SmoothingMode.AntiAlias;
        float r = RADIO / 2f * u, cx = (1 + PAD_X) * u + r, cy = Height / 2f;
        using (var b = new SolidBrush(Color.White)) g.FillEllipse(b, cx - r, cy - r, 2 * r, 2 * r);
        using (var pen = new Pen(on ? PaperDialog.Accent : Metal.Html("#767676"), (on ? 1.6f : 1f) * u))
            g.DrawEllipse(pen, cx - r + pen.Width / 2, cy - r + pen.Width / 2, 2 * r - pen.Width, 2 * r - pen.Width);
        if (on) using (var b = new SolidBrush(PaperDialog.Accent)) g.FillEllipse(b, cx - 3.3f * u, cy - 3.3f * u, 6.6f * u, 6.6f * u);

        float x = (1 + PAD_X + RADIO + RADIO_GAP) * u, y = (1 + PAD_Y) * u, npx = NAME_PX * u, nline = npx * Look.LineHeight(PaperDialog.Serif, FontStyle.Bold);
        PaperDialog.Line(g, Text, PaperDialog.Serif, FontStyle.Bold, npx, x, y, nline, PaperDialog.Ink);
        y += nline + NAME_GAP * u;
        float px = NOTE_PX * u, line = px * Look.LineHeight(PaperDialog.Sans, FontStyle.Regular);
        foreach (var l in noteLines) { PaperDialog.Line(g, l, PaperDialog.Sans, FontStyle.Regular, px, x, y, line, PaperDialog.NoteInk); y += line; }
    }
}

// «О сборке» по кадру stronghold-about листа (round-two.js showAbout; round-two.css dialog[data-surface="about"], .about-author, .about-links): бумага 552
// с полями 12 · 18 · 16, имя автора Georgia 20 px, под ним «Автор Krinik Oblivion Mod Pack» 13 px #533f30, ниже три раздела под тонкими чертами
// (#a38a6555): подпись Georgia 16 px #382719 и ссылка 14 px #573616 с подчёркиванием. Адреса — BuildInfo.AuthorLinks (одна копия на лаунчер); у почты
// видна сама почта, у страниц — полный адрес, как на кадре. Кнопок нет: окно закрывают «×» и Esc. Николай 2026-12-12 01:07 «а диалоги о сборке». [NOT-TESTED]
sealed class AboutDialog : PaperDialog
{
    // Restore the visible surface immediately. Let Windows paint exposed controls
    // normally instead of synchronously invalidating the whole window a second time.
    public override void Close()
    {
        if (!Visible) return;
        foreach (Control child in Controls) child.Visible = false;
        RestoreUnderlay();
        base.Close();
        foreach (Control child in Controls) child.Visible = true;
    }

    const float AUTHOR_TOP = 16f, NAME_PX = 20f, AUTHOR_LINE = 1.5f, ROLE_PX = 13f, NAME_GAP = 3f, LINKS_TOP = 17f;
    const float SECTION_PAD = 9f, TERM_PX = 16f, TERM_LINE = 1.2f, TERM_GAP = 4f, LINK_PX = 14f, STRUT_PX = 16f;
    static readonly Color TermInk = Metal.Html("#382719"), SectionRule = Hex("#a38a6555");
    readonly List<PaperLink> links = new List<PaperLink>();
    // Игрок нажал ссылку: адрес (mailto: или https:) открывает лаунчер — почтовой программой или браузером Windows.
    public event Action<string> LinkOpened;

    protected override float PanelWidth => 552f;
    protected override (float top, float side, float bottom) PanelPad => (12f, 18f, 16f);

    public AboutDialog()
    {
        foreach (var l in BuildInfo.AuthorLinks)
        {
            var p = new PaperLink { Url = l.Url, Text = l.Url.StartsWith("mailto:", StringComparison.OrdinalIgnoreCase) ? l.Label : l.Url };
            p.Activated += () => LinkOpened?.Invoke(p.Url);
            links.Add(p);
            Controls.Add(p);
        }
    }

    public void Show(Bitmap picture, float scale)
    {
        Title = Ui.T("about.title");
        Open(picture, scale);
    }

    protected override float Content(float x, float y, float width, float u)
    {
        y += AUTHOR_TOP * u;
        // Имя — font: 600 20px Georgia: сокращение font сбрасывает высоту строки к normal (1.136), а не к 1.5 абзаца.
        float npx = NAME_PX * u, nline = npx * Look.LineHeight(Serif, FontStyle.Bold);
        Caption(Ui.T("about.author"), Serif, FontStyle.Bold, npx, x, y + npx * Look.Ascent(Serif, FontStyle.Bold), Ink);
        y += nline + NAME_GAP * u;
        y = Paragraph(Ui.T("about.role"), Sans, ROLE_PX * u, AUTHOR_LINE, x, y, width, NoteInk);
        y += LINKS_TOP * u;
        // Строка ссылки — строка dd: её высоту и базовую линию задаёт шрифт окна 16 px (normal), ссылка 14 px стоит на той же базовой линии.
        float tpx = TERM_PX * u, tline = tpx * TERM_LINE, spx = STRUT_PX * u, dline = spx * Look.LineHeight(Sans, FontStyle.Regular), lpx = LINK_PX * u;
        for (int i = 0; i < links.Count; i++)
        {
            Separator(x, y, width, SectionRule);
            y += Math.Max(1f, (float)Math.Round(u)) + SECTION_PAD * u;
            Caption(Ui.LinkText(BuildInfo.AuthorLinks[i].Text), Serif, FontStyle.Bold, tpx, x, y + (tline - tpx * Look.LineHeight(Serif, FontStyle.Bold)) / 2 + tpx * Look.Ascent(Serif, FontStyle.Bold), TermInk);
            y += tline + TERM_GAP * u;
            float lw = Math.Min(width, Lettering.Advance(links[i].Text, Sans, FontStyle.Regular, lpx) + 2 * u);
            links[i].Baseline = spx * Look.Ascent(Sans, FontStyle.Regular);
            Place(links[i], new RectangleF(x, y, lw, dline + 2f * u));
            y += dline + SECTION_PAD * u;
        }
        return y;
    }
}

// Ссылка на бумаге (.about-links a): 14 px #573616, подчёркивание в 3 px под базовой линией; под мышью — темнее. Имя для стенда — текст ссылки.
sealed class PaperLink : PaperPart
{
    public string Url;
    public float Baseline;   // базовая линия от верха части (её ставит окно по строке своего шрифта)
    public event Action Activated;
    public PaperLink() { Cursor = Metal.Hand; AccessibleRole = AccessibleRole.Link; }
    protected override void Activate() => Activated?.Invoke();

    protected override void PaintPart(PaintEventArgs e)
    {
        var g = e.Graphics;
        float u = U, px = 14f * u, t = Math.Max(1f, (float)Math.Round(u));
        var ink = Hover ? Metal.Html("#2e1a08") : Metal.Html("#573616");
        g.SmoothingMode = SmoothingMode.AntiAlias;
        using (var p = Look.Text(Text, PaperDialog.Sans, FontStyle.Regular, px, 0, Baseline))
        using (var b = new SolidBrush(ink)) g.FillPath(b, p);
        float w = Lettering.Advance(Text, PaperDialog.Sans, FontStyle.Regular, px);
        using (var b = new SolidBrush(ink)) g.FillRectangle(b, 0, (float)Math.Round(Baseline + 3f * u - t / 2), w, t);
    }
}
