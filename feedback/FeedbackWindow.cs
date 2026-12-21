// FeedbackWindow — окно отзыва KOMP по листу KUIPS (design/round-two.js showFeedback, кадр design/flow-map/screens-stronghold/stronghold-feedback.webp).
// Николай 2026-12-11 23:07: «чтобы отзыв написать - 5 кнопок - НОНСЕНС!!!»; 23:14 — его предложение: почтовая программа с шаблоном и архивом журналов;
// 2026-12-12 00:50 по кадру прежнего окна (кнопки и поле наезжали друг на друга, значок Windows): «это дерьмо ты так и не починил, чини!».
// Окно: бумага с рамкой, заголовок, поле, одна кнопка «Написать письмо», строка состояния. Кнопка собирает журналы игры в архив и открывает письмо
// автору через Simple MAPI (MAPISendMailW) с архивом во вложении; без почтовой программы с MAPI — письмо по ссылке mailto и Проводник с выделенным
// архивом. Код — C# 5: программа отзыва для обеих точек входа (pack/build-manager.py, /langversion:5). Картинки бумаги и плашки —
// ресурсы сборки res.panel-ivory.png и res.plate-primary.png (pack/build-manager.py). Числа — пиксели листа (CSS),
// на экране умножаются на css: в лаунчере 0,75 × масштаб окна, в программе меню — DPI / 96. [NOT-TESTED]
using System;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Threading;
using System.Windows.Forms;

namespace Krinik.Feedback
{
    internal sealed class FeedbackWindow : Form
    {
        const string AUTHOR_MAIL = "kotkrinik@yandex.ru";
        // Раскладка по кадру листа (CSS-пиксели окна 600 px): поля 30, заголовок Georgia 28, черта, подсказка 14, поле 131, кнопка 278×49, строка
        // состояния — место трёх строк 13 px (окно не меняет высоту, когда меняется текст строки).
        const float W = 600f, H = 410f, LEFT = 30f, BORDER = 22f, TITLE_TOP = 22f, TITLE_PX = 28f, RULE_Y = 62f, PROMPT_TOP = 76f, PROMPT_PX = 14f,
                    NOTE_Y = 102f, NOTE_H = 131f, BUTTON_Y = 256f, BUTTON_W = 278f, BUTTON_H = 49f, BUTTON_PX = 24f, STATUS_Y = 334f, STATUS_PX = 13f,
                    STATUS_LINE = 1.45f;
        static readonly Color Paper = Color.FromArgb(0xef, 0xe2, 0xc4), Ink = Color.FromArgb(0x41, 0x2e, 0x1e), PromptInk = Color.FromArgb(0x3d, 0x2c, 0x1c),
                              Rule = Color.FromArgb(0x9c, 0x7a, 0x4c), Field = Color.FromArgb(0xf2, 0xe3, 0xbf), FieldRim = Color.FromArgb(0x89, 0x67, 0x41),
                              FieldInk = Color.FromArgb(0x32, 0x23, 0x15);
        static readonly Bitmap PaperImage = LoadImage("res.panel-ivory.png"), PlateImage = LoadImage("res.plate-primary.png");

        readonly TextBox note = new TextBox { Multiline = true, ScrollBars = ScrollBars.None, BorderStyle = BorderStyle.None, MaxLength = 8000, AcceptsReturn = true };
        readonly PlateButton send = new PlateButton(), close = new PlateButton();
        static readonly Bitmap SquareImage = LoadImage("res.plate-square.png");
        [DllImport("user32.dll")] static extern bool ReleaseCapture();
        [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr window, int message, IntPtr wParam, IntPtr lParam);
        readonly bool en;
        readonly string game, saved, launcherLog, version, gameVersion;
        readonly float u;
        string status;
        Font titleFont, promptFont, statusFont;

        string T(string ru, string english) { return en ? english : ru; }

        // cssScale — экранных пикселей на пиксель листа; 0 — по DPI экрана. gameShown — версия игры, как её показывает лаунчер; null — неизвестна.
        public FeedbackWindow(string gameRoot, string savedDir, string log, string build, bool english, float cssScale = 0f, string gameShown = null)
        {
            en = english; game = gameRoot; saved = savedDir; launcherLog = log; version = build; gameVersion = gameShown;
            using (var g = Graphics.FromHwnd(IntPtr.Zero)) u = cssScale > 0f ? cssScale : g.DpiX / 96f;
            SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.UserPaint | ControlStyles.ResizeRedraw, true);
            AutoScaleMode = AutoScaleMode.None;
            // Модальный диалог листа, а не окно Windows с заголовком (Николай 2026-12-12 01:22: «модальный диалог отзыва?»): бумага без рамки
            // Windows, тёмная плашка «×» справа от заголовка, окно тащится за бумагу; лаунчер под ним затемнён (KrinikOblivionLauncher.cs, feedback.Click).
            FormBorderStyle = FormBorderStyle.None;
            MaximizeBox = false; MinimizeBox = false; ShowInTaskbar = cssScale <= 0f;
            StartPosition = cssScale > 0f ? FormStartPosition.CenterParent : FormStartPosition.CenterScreen;
            Text = T("Отзыв о сборке", "Mod pack feedback") + " — Krinik Oblivion Mod Pack";
            try { Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath); } catch (ArgumentException) { } catch (IOException) { }
            BackColor = Paper;
            ClientSize = new Size(Px(W), Px(H));
            if (PaperImage != null) Region = PaperRegion(ClientSize, Px(BORDER));
            titleFont = new Font("Georgia", TITLE_PX * u, FontStyle.Bold, GraphicsUnit.Pixel);
            promptFont = new Font("Segoe UI", PROMPT_PX * u, FontStyle.Regular, GraphicsUnit.Pixel);
            statusFont = new Font("Segoe UI", STATUS_PX * u, FontStyle.Regular, GraphicsUnit.Pixel);
            int pad = Px(8f);
            note.Font = new Font("Segoe UI", 14f * u, FontStyle.Regular, GraphicsUnit.Pixel);
            note.BackColor = Field; note.ForeColor = FieldInk;
            note.Bounds = new Rectangle(Px(LEFT) + pad, Px(NOTE_Y) + pad, Px(W - 2 * LEFT) - 2 * pad, Px(NOTE_H) - 2 * pad);
            Controls.Add(note);
            send.Text = T("Написать письмо", "Write an email");
            send.Image = PlateImage;
            send.Font = new Font("Georgia", BUTTON_PX * u, FontStyle.Bold, GraphicsUnit.Pixel);
            send.Bounds = new Rectangle(Px(W - LEFT - BUTTON_W), Px(BUTTON_Y), Px(BUTTON_W), Px(BUTTON_H));
            send.Click += (s, e) => Compose();
            Controls.Add(send);
            // «×» листа: тёмная квадратная плашка 40×30 справа на строке заголовка (кадр stronghold-about).
            close.Image = SquareImage; close.Text = "×"; close.Light = true;
            close.Font = new Font("Segoe UI Symbol", 20f * u, FontStyle.Bold, GraphicsUnit.Pixel);
            close.Bounds = new Rectangle(Px(W - LEFT - 40f), Px(TITLE_TOP + 4f), Px(40f), Px(30f));
            close.Click += (s, e) => Close();
            Controls.Add(close);
            MouseDown += (s, e) => { if (e.Button == MouseButtons.Left) { ReleaseCapture(); SendMessage(Handle, 0xA1, (IntPtr)2, IntPtr.Zero); } };
            status = T("Если почтовая программа не прикрепит архив с журналами игры, вы найдёте его на рабочем столе.",
                       "If your mail app cannot attach the game logs, you can find the archive on your desktop.");
            KeyPreview = true;
            KeyDown += (s, e) => { if (e.KeyCode == Keys.Escape) Close(); };
            FormClosing += (s, e) =>
            {
                if (!send.Enabled && e.CloseReason == CloseReason.UserClosing)
                {
                    e.Cancel = true;
                    SetStatus(T("Дождитесь окончания сбора журналов. Если письмо уже открыто, закройте его окно.",
                                "Wait for log collection to finish. If a mail draft is open, close it first."));
                }
            };
            Shown += (s, e) => note.Focus();
        }

        int Px(float v) { return (int)Math.Round(v * u); }

        protected override void Dispose(bool disposing)
        {
            if (disposing) { titleFont.Dispose(); promptFont.Dispose(); statusFont.Dispose(); }
            base.Dispose(disposing);
        }

        // Clip the opaque WinForms background to the actual nine-slice border, including the cutouts.
        static Region PaperRegion(Size size, int border)
        {
            using (var mask = new Bitmap(size.Width, size.Height))
            using (var path = new GraphicsPath())
            {
                using (var g = Graphics.FromImage(mask))
                    Nine(g, PaperImage, new Rectangle(Point.Empty, size), 160, border);
                for (int y = 0; y < size.Height; y++)
                {
                    int left = 0, right = size.Width - 1;
                    while (left < border && mask.GetPixel(left, y).A < 128) left++;
                    if (left == border && mask.GetPixel(size.Width / 2, y).A < 128) continue;
                    while (right >= size.Width - border && mask.GetPixel(right, y).A < 128) right--;
                    path.AddRectangle(new Rectangle(left, y, right - left + 1, 1));
                }
                return new Region(path);
            }
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.TextRenderingHint = System.Drawing.Text.TextRenderingHint.AntiAliasGridFit;
            if (PaperImage != null) Nine(g, PaperImage, new Rectangle(0, 0, ClientSize.Width, ClientSize.Height), 160, Px(BORDER));
            int left = Px(LEFT), width = Px(W - 2 * LEFT);
            using (var b = new SolidBrush(Ink)) g.DrawString(T("Отзыв о сборке", "Mod pack feedback"), titleFont, b, left - Px(2f), Px(TITLE_TOP));
            using (var pen = new Pen(Rule, Math.Max(1f, u))) g.DrawLine(pen, left, Px(RULE_Y), left + width, Px(RULE_Y));
            using (var b = new SolidBrush(PromptInk))
                g.DrawString(T("Напишите отзыв, поделитесь идеями или сообщите об ошибке.", "Write a review, share an idea or report a problem."),
                             promptFont, b, left - Px(1f), Px(PROMPT_TOP));
            var field = new Rectangle(left, Px(NOTE_Y), width, Px(NOTE_H));
            using (var b = new SolidBrush(Field)) g.FillRectangle(b, field);
            using (var pen = new Pen(FieldRim, Math.Max(1f, 1.5f * u))) g.DrawRectangle(pen, field);
            var line = new RectangleF(left, Px(STATUS_Y), width, STATUS_PX * STATUS_LINE * 3 * u + 2);
            using (var b = new SolidBrush(Ink)) g.DrawString(status, statusFont, b, line);
        }

        void SetStatus(string text) { status = text; Invalidate(new Rectangle(0, Px(STATUS_Y), ClientSize.Width, Px(STATUS_PX * STATUS_LINE * 3) + 4)); }

        // При нажатии собираем архив журналов и открываем письмо. Сбор и письмо идут в своём потоке STA: MAPISendMail держит поток, пока
        // открыто окно письма, а окно отзыва остаётся живым.
        void Compose()
        {
            send.Enabled = false;
            SetStatus(T("Сбор журналов игры…", "Collecting the game logs…"));
            string text = note.Text;
            var worker = new Thread(() =>
            {
                string zip = null, result;
                try
                {
                    var report = FeedbackReport.Collect(game, saved, launcherLog, version);
                    var desktop = Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory);
                    if (string.IsNullOrEmpty(desktop)) throw new IOException(T("Рабочий стол недоступен.", "Desktop unavailable."));
                    zip = Path.Combine(desktop, "KOMP-feedback-" + DateTime.Now.ToString("yyyyMMdd-HHmmss-fff") + ".zip");
                    report.Save(zip, text);
                    result = Send(text, report, zip);
                }
                catch (Exception ex) { result = T("Архив журналов не собран: ", "The log archive was not collected: ") + ex.Message; }
                try { BeginInvoke((Action)(() => { SetStatus(result); send.Enabled = true; })); } catch (InvalidOperationException) { }
            });
            worker.IsBackground = true;
            worker.SetApartmentState(ApartmentState.STA);
            worker.Start();
        }

        string Subject(FeedbackReport report)
        {
            return T("Отзыв о Krinik Oblivion Mod Pack", "Krinik Oblivion Mod Pack feedback")
                + (string.IsNullOrEmpty(report.PackVersion) ? "" : " " + report.PackVersion);
        }

        // Сведения о сборке игрока под его текстом (Николай 2026-12-12 01:15: «сразу подставляй нужные данные о клиенте и его сборке»): сборка из
        // журнала раскладки, версия игры от лаунчера, версия лаунчера, Windows и что с журналами. Папки и имя пользователя в письмо не идут.
        string Details(FeedbackReport report, string zip, bool attached)
        {
            var lines = new System.Text.StringBuilder();
            string profile = report.Profile == "full" ? T("полная", "Full") : report.Profile == "fixed" ? T("исправленная ваниль", "Fixed Vanilla") : null;
            string language = report.Language == "ru" ? T("русский", "Russian") : report.Language == "en" ? T("английский", "English") : null;
            string pack = report.PackVersion == null
                        ? (report.HasReceipt ? T("версия неизвестна", "version unknown") : T("не установлена", "not installed"))
                        : report.PackVersion + (profile != null ? " · " + profile : "") + (language != null ? " · " + language : "");
            lines.Append("—\n");
            lines.Append(T("Сборка: Krinik Oblivion Mod Pack ", "Mod pack: Krinik Oblivion Mod Pack ")).Append(pack).Append('\n');
            if (!string.IsNullOrEmpty(gameVersion)) lines.Append(T("Игра: Oblivion Remastered ", "Game: Oblivion Remastered ")).Append(gameVersion).Append('\n');
            string launcher = launcherLog == null ? null : Environment.GetEnvironmentVariable("KOMP_FEEDBACK_LAUNCHER");
            lines.Append(string.IsNullOrEmpty(launcher) ? T("Программа отзыва: ", "Feedback tool: ") : T("Лаунчер: ", "Launcher: ")).Append(string.IsNullOrEmpty(launcher) ? version : launcher).Append('\n');
            lines.Append("Windows: ").Append(Environment.OSVersion.Version.ToString()).Append(Environment.Is64BitOperatingSystem ? " x64" : "").Append('\n');
            string name = Path.GetFileName(zip);
            lines.Append(attached
                ? T("К письму приложен архив с журналами игры «" + name + "».", "The game logs are attached as " + name + ".")
                : T("Архив с журналами игры «" + name + "» находится на вашем рабочем столе. Пожалуйста, приложите этот файл к отчёту.",
                    "The game log archive " + name + " is on your desktop. Please attach it to your report."));
            return lines.ToString();
        }

        string Send(string text, FeedbackReport report, string zip)
        {
            int code = Mapi.Send(AUTHOR_MAIL, Subject(report), text + "\n\n" + Details(report, zip, true), zip);
            Log("отзыв: Simple MAPI " + (code == Mapi.NO_CLIENT ? "пропущен: почтовая программа по умолчанию не названа" : "вернул " + code) + ", архив " + zip);
            if (code == Mapi.SUCCESS) return T("Почтовая программа открыла письмо Кринику с журналами игры во вложении. Спасибо за отзыв!",
                                                "Your mail program opened an email to Krinik with the game logs attached. Thank you for the feedback!");
            if (code == Mapi.USER_ABORT) return T("Письмо закрыто без отправки. Нажмите «Написать письмо», чтобы открыть его снова.",
                                                  "The email was closed without sending. Press «Write an email» to open it again.");
            // Почтовой программы с MAPI нет: письмо по ссылке mailto (текст до 1500 знаков, полный — в архиве) и архив в Проводнике.
            string body = (text.Length <= 1500 ? text : text.Substring(0, 1500) + "\n\n" + T("В архиве сохранён полный текст отзыва.", "The full text is in the archive."))
                        + "\n\n" + Details(report, zip, false);
            bool mailOpened = Open("mailto:" + AUTHOR_MAIL + "?subject=" + Uri.EscapeDataString(Subject(report)) + "&body=" + Uri.EscapeDataString(body));
            Open("explorer.exe", "/select,\"" + zip + "\"");
            return mailOpened
                ? T("Пожалуйста, приложите к письму архив «" + Path.GetFileName(zip) + "» с рабочего стола.",
                    "Please attach " + Path.GetFileName(zip) + " from your desktop to the email.")
                : T("Напишите Кринику на " + AUTHOR_MAIL + " и приложите к письму архив «" + Path.GetFileName(zip) + "» с рабочего стола.",
                    "Email Krinik at " + AUTHOR_MAIL + " and attach " + Path.GetFileName(zip) + " from your desktop.");
        }

        static bool Open(string file, string args = null)
        {
            try
            {
                var p = args == null ? Process.Start(new ProcessStartInfo(file) { UseShellExecute = true }) : Process.Start(file, args);
                if (p != null) p.Dispose();
                return true;
            }
            catch (System.ComponentModel.Win32Exception) { return false; }
        }

        // Журнал лаунчера, если окно живёт в нём (KrinikOblivionLauncher.log во временной папке); программа меню журнала не ведёт.
        static void Log(string line)
        {
            try { File.AppendAllText(Path.Combine(Path.GetTempPath(), "KrinikOblivionLauncher.log"), DateTime.Now.ToString("s") + " [feedback] " + line + Environment.NewLine); }
            catch (IOException) { } catch (UnauthorizedAccessException) { }
        }

        static Bitmap LoadImage(string name)
        {
            try
            {
                using (var s = Assembly.GetExecutingAssembly().GetManifestResourceStream(name))
                    return s == null ? null : new Bitmap(s);
            }
            catch (ArgumentException) { return null; }
        }

        // Девять частей картинки: углы как есть, края и середина растянуты (border-image листа: slice 160, ширина рамки border).
        static void Nine(Graphics g, Bitmap img, Rectangle d, int slice, int border)
        {
            g.InterpolationMode = InterpolationMode.HighQualityBicubic;
            g.PixelOffsetMode = PixelOffsetMode.HighQuality;
            border = Math.Min(border, Math.Min(d.Width, d.Height) / 2);
            int[] sx = { 0, slice, img.Width - slice, img.Width }, sy = { 0, slice, img.Height - slice, img.Height };
            int[] dx = { d.Left, d.Left + border, d.Right - border, d.Right }, dy = { d.Top, d.Top + border, d.Bottom - border, d.Bottom };
            using (var ia = new ImageAttributes())
            {
                ia.SetWrapMode(WrapMode.TileFlipXY);
                for (int r = 0; r < 3; r++)
                    for (int c = 0; c < 3; c++)
                    {
                        var dest = Rectangle.FromLTRB(dx[c], dy[r], dx[c + 1], dy[r + 1]);
                        if (dest.Width > 0 && dest.Height > 0)
                            g.DrawImage(img, dest, sx[c], sy[r], sx[c + 1] - sx[c], sy[r + 1] - sy[r], GraphicsUnit.Pixel, ia);
                    }
            }
        }
    }

    // Светлая плашка листа (.primary: картинка во всю кнопку, 100 % × 100 %), надпись по центру; наведение светлее, нажатие темнее.
    internal sealed class PlateButton : Control
    {
        public Bitmap Image;
        // Light — светлая надпись на тёмной плашке («×»); иначе тёмная на светлой («Написать письмо»).
        public bool Light;
        bool hover, down;

        public PlateButton()
        {
            SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.UserPaint | ControlStyles.SupportsTransparentBackColor | ControlStyles.Selectable, true);
            BackColor = Color.Transparent;
            Cursor = Cursors.Hand;
            TabStop = true;
        }

        protected override void OnMouseEnter(EventArgs e) { hover = true; Invalidate(); base.OnMouseEnter(e); }
        protected override void OnMouseLeave(EventArgs e) { hover = false; down = false; Invalidate(); base.OnMouseLeave(e); }
        protected override void OnMouseDown(MouseEventArgs e) { down = true; Invalidate(); base.OnMouseDown(e); }
        protected override void OnMouseUp(MouseEventArgs e) { down = false; Invalidate(); base.OnMouseUp(e); }
        protected override void OnEnabledChanged(EventArgs e) { Invalidate(); base.OnEnabledChanged(e); }
        protected override void OnTextChanged(EventArgs e) { Invalidate(); base.OnTextChanged(e); }
        protected override void OnKeyDown(KeyEventArgs e) { if (e.KeyCode == Keys.Enter || e.KeyCode == Keys.Space) OnClick(EventArgs.Empty); base.OnKeyDown(e); }

        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            g.InterpolationMode = InterpolationMode.HighQualityBicubic;
            g.PixelOffsetMode = PixelOffsetMode.HighQuality;
            g.TextRenderingHint = System.Drawing.Text.TextRenderingHint.AntiAliasGridFit;
            float light = !Enabled ? .75f : down ? .92f : hover ? 1.06f : 1f;
            if (Image != null)
                using (var ia = new ImageAttributes())
                {
                    ia.SetWrapMode(WrapMode.TileFlipXY);
                    if (light != 1f) ia.SetColorMatrix(new ColorMatrix { Matrix00 = light, Matrix11 = light, Matrix22 = light });
                    g.DrawImage(Image, ClientRectangle, 0, 0, Image.Width, Image.Height, GraphicsUnit.Pixel, ia);
                }
            using (var b = new SolidBrush(Light ? Color.FromArgb(0xf1, 0xe4, 0xcb) : Enabled ? Color.FromArgb(0x2e, 0x1f, 0x12) : Color.FromArgb(0x6e, 0x5d, 0x4a)))
            using (var f = new StringFormat { Alignment = StringAlignment.Center, LineAlignment = StringAlignment.Center })
                g.DrawString(Text, Font, b, new RectangleF(0, -Height * .03f, Width, Height), f);
        }
    }

    // Simple MAPI (MAPISendMailW, Windows 8 и новее): письмо в почтовой программе по умолчанию — адрес, тема, текст, одно вложение; окно письма
    // открывает сама почтовая программа (MAPI_DIALOG), вход — её же окном (MAPI_LOGON_UI).
    internal static class Mapi
    {
        public const int SUCCESS = 0, USER_ABORT = 1;
        const int MAPI_LOGON_UI = 0x1, MAPI_DIALOG = 0x8, MAPI_TO = 1;

        [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
        sealed class MapiMessageW
        {
            public uint Reserved; public string Subject; public string NoteText; public string MessageType; public string DateReceived; public string ConversationId;
            public uint Flags; public IntPtr Originator; public uint RecipCount; public IntPtr Recips; public uint FileCount; public IntPtr Files;
        }

        [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
        sealed class MapiRecipDescW { public uint Reserved; public uint RecipClass; public string Name; public string Address; public uint EidSize; public IntPtr EntryId; }

        [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
        sealed class MapiFileDescW { public uint Reserved; public uint Flags; public uint Position; public string PathName; public string FileName; public IntPtr FileType; }

        [DllImport("mapi32.dll", CharSet = CharSet.Unicode, EntryPoint = "MAPISendMailW")]
        static extern int MAPISendMailW(IntPtr session, IntPtr uiParam, MapiMessageW message, uint flags, uint reserved);

        public const int NO_CLIENT = -2;

        // Почтовая программа по умолчанию для Simple MAPI названа в реестре: Clients\Mail (пользователь, затем машина). Без неё MAPISendMailW
        // выводит окно Windows «С запрошенным действием не связана программа электронной почты» (стенд 2026-12-12 01:12, машина владельца:
        // значение пусто, mailto — у приложения Магазина), поэтому её вызов пропускается и окно отзыва идёт запасным путём.
        static bool ClientRegistered()
        {
            foreach (var root in new[] { Microsoft.Win32.Registry.CurrentUser, Microsoft.Win32.Registry.LocalMachine })
                try
                {
                    using (var key = root.OpenSubKey(@"Software\Clients\Mail"))
                    {
                        var name = key == null ? null : key.GetValue("") as string;
                        if (!string.IsNullOrEmpty(name)) return true;
                    }
                }
                catch (System.Security.SecurityException) { }
                catch (UnauthorizedAccessException) { }
            return false;
        }

        // Код MAPI; -1 — mapi32.dll или MAPISendMailW нет; NO_CLIENT — почтовая программа по умолчанию не названа.
        public static int Send(string to, string subject, string text, string attachment)
        {
            if (!ClientRegistered()) return NO_CLIENT;
            IntPtr recip = IntPtr.Zero, file = IntPtr.Zero;
            try
            {
                recip = Marshal.AllocHGlobal(Marshal.SizeOf(typeof(MapiRecipDescW)));
                Marshal.StructureToPtr(new MapiRecipDescW { RecipClass = MAPI_TO, Name = to, Address = "SMTP:" + to }, recip, false);
                file = Marshal.AllocHGlobal(Marshal.SizeOf(typeof(MapiFileDescW)));
                Marshal.StructureToPtr(new MapiFileDescW { Position = uint.MaxValue, PathName = attachment, FileName = Path.GetFileName(attachment) }, file, false);
                var message = new MapiMessageW { Subject = subject, NoteText = text, RecipCount = 1, Recips = recip, FileCount = 1, Files = file };
                return MAPISendMailW(IntPtr.Zero, IntPtr.Zero, message, MAPI_LOGON_UI | MAPI_DIALOG, 0);
            }
            catch (DllNotFoundException) { return -1; }
            catch (EntryPointNotFoundException) { return -1; }
            finally
            {
                if (recip != IntPtr.Zero) { Marshal.DestroyStructure(recip, typeof(MapiRecipDescW)); Marshal.FreeHGlobal(recip); }
                if (file != IntPtr.Zero) { Marshal.DestroyStructure(file, typeof(MapiFileDescW)); Marshal.FreeHGlobal(file); }
            }
        }
    }
}
