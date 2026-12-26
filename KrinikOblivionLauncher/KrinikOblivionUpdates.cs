// KrinikOblivionUpdates — лента выпусков сборки и лаунчера, самообновление лаунчера и обновление сборки (KUMM plan 54; разведка
// KUMM researches/conan-launcher-updates/README.md). Слово владельца 2026-11-17 14:40: «Лаунчер, заметив новую версию сборки в релизах GH должен
// показывать плашку, что вышла новая версия. И должна появляться кнопка [Обновить сборку]» · «Когда будут выходить релизы по чисто лаунчеру, то будет
// кнопка [Обновить лаунчер] - чтобы это обновление не требовало скачки многих гигабайт всей сборки, а только легике файлы самого лаунчера».
// Лента — GitHub Releases публичного репозитория сборки (BuildInfo.FeedRepo): выпуски сборки — метки vX.Y.Z, выпуски лаунчера — launcher-vX.Y.Z
// (их публикуют с --latest=false, чтобы «Latest» на GitHub оставался за сборкой). Об игроке не уходит ничего: один анонимный GET публичного адреса.
// Каждый скачанный файл сверяется по SHA-256 с полем digest выпуска (GitHub пишет его у каждого файла выпуска).
// [NOT-TESTED]
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Linq;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Net;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Web.Script.Serialization;
using System.Windows.Forms;

// Ход длинного дела для полосы прогресса окна (KUMM plans/57, критерий 7): фон пишет этап и числа, окно читает их по своему таймеру и само считает
// скорость и оставшееся время (Meter). Скачанное прежними запусками в скорость не входит: SessionStart — байты на начало этого запуска. [NOT-TESTED]
sealed class Job
{
    // Copy — лаунчер копирует файлы прежней сборки в новую там, где жёсткая ссылка невозможна (FAT32, exFAT, другой том; KrinikOblivionDelta.cs).
    // Clean: the setup files of earlier versions go (KrinikOblivionOldPacks.cs).
    public enum Stage { Search, Download, Verify, Unpack, Remove, Install, Launcher, Copy, Recover, Clean }
    public volatile Stage Now;
    public volatile bool Update;            // обновление поставленной сборки (полоса «Обновление сборки до …»), а не первая установка
    public string Version = "";             // версия сборки или лаунчера, о которой идёт речь
    long done, total, sessionStart = -1;
    public long Done => Interlocked.Read(ref done);
    public long Total => Interlocked.Read(ref total);
    public long SessionStart => Interlocked.Read(ref sessionStart);
    public volatile int ModsDone, ModsTotal;
    public readonly Stopwatch Clock = Stopwatch.StartNew();
    public void Set(long d, long t)
    {
        Interlocked.Exchange(ref done, d);
        Interlocked.Exchange(ref total, t);
        Interlocked.CompareExchange(ref sessionStart, d, -1);
    }
    public void Enter(Stage s, long d = 0, long t = 0) { Now = s; Interlocked.Exchange(ref sessionStart, -1); Set(d, t); }
    public int Percent
    {
        get
        {
            long size = Total;
            return size > 0 ? (int)Math.Min(100, Done * 100 / size) : 0;
        }
    }
}

// Скорость и оставшееся время, как у wget и tqdm (разведка §2.5): выборка счётчика по таймеру окна, скорость — экспонента с α 0,3 за секунду,
// оставшееся время пересчитывается не чаще раза в секунду; 5 с без новых байтов — «ожидание данных». [NOT-TESTED]
sealed class Meter
{
    const double ALPHA_PER_SECOND = 0.3, STALL_SECONDS = 5, ETA_REFRESH_SECONDS = 1;
    double ema = -1, lastT = -1, lastMove = -1, etaAt = -1;
    long lastBytes = -1;
    public double? Speed { get; private set; }
    public TimeSpan? Left { get; private set; }

    public void Reset() { ema = lastT = lastMove = etaAt = -1; lastBytes = -1; Speed = null; Left = null; }

    public void Sample(long bytes, long total, double t)
    {
        if (lastBytes < 0 || bytes < lastBytes) { lastBytes = bytes; lastT = lastMove = t; return; }
        double dt = t - lastT;
        if (dt <= 0) return;
        double rate = (bytes - lastBytes) / dt;
        if (bytes > lastBytes) lastMove = t;
        double a = 1 - Math.Pow(1 - ALPHA_PER_SECOND, dt);
        ema = ema < 0 ? rate : ema + a * (rate - ema);
        lastBytes = bytes; lastT = t;
        if (t - lastMove >= STALL_SECONDS || ema <= 0) { Speed = null; Left = null; etaAt = -1; return; }
        Speed = ema;
        if (etaAt < 0 || t - etaAt >= ETA_REFRESH_SECONDS) { Left = TimeSpan.FromSeconds(Math.Max(0, total - bytes) / ema); etaAt = t; }
    }
}

static class Feed
{
    public sealed class Asset { public string Name, Url, Sha256; public long Size; }
    // GameVersion / GameCl — для какой игры собрана сборка: строка-метка в тексте выпуска (комментарий HTML, на странице выпуска не видна)
    // «<!-- krinik-game: 3.1.1 CL-383549 -->» (разведка §3: список выпусков уже несёт текст, лишнего запроса нет). Выпуск без метки ни к одной игре
    // не подходит. [NOT-TESTED]
    public sealed class Release
    {
        // Pieces: the list names for every piece the earlier release where it lies (format 3). Published are the releases to look in.
        public bool VoiceChoices, Cumulative, Pieces;
        public Release Basis;
        public IReadOnlyList<Release> Published;
        public byte[] CheckedInventory;
        public bool CheckingInventory, RejectedInventory, Unsupported;
        // The number of the earlier release that lacks a piece now.
        public string MissingSource;
        public string Refusal => Unsupported ? Ui.T("u.operations")
                               : MissingSource != null ? Ui.F("u.source.gone", Number, MissingSource) : Ui.T("u.offer.unavailable");
        public void Refuse(Exception why)
        {
            RejectedInventory = true;
            Unsupported = why is Delta.UnsupportedOperations;
            MissingSource = (why as Delivery.SourceGone)?.Lacking;
        }
        public string Tag, Page, GameVersion, GameFingerprint, BaseDigest;
        public ReleaseNumber Number;
        public readonly List<Asset> Assets = new List<Asset>();
        public bool HasInventory => VoiceChoices || Cumulative || Assets.Any(a => a.Name == Inventory);
        public string Inventory => Cumulative ? Delta.PATCH : Delta.MANIFEST;
    }
    public sealed class Answer
    {
        public Release Build, Launcher;
        public readonly List<Release> Builds = new List<Release>();
        // Prefer the newest release for the detected runtime, otherwise offer
        // the newest marked release with a warning. Keep exact feed lookups separate.
        public Release Offer(GameCopy game)
        {
            if (!game.GameImage) return BuildFor(game.Fingerprint);
            var version = game.Version;
            Release preferred = null, latest = null;
            foreach (var r in Builds)
            {
                if (r.GameVersion == null || !Komp.IsDigest(r.GameFingerprint)) continue;
                if (latest == null || r.Number > latest.Number) latest = r;
                if (r.GameVersion == version && (preferred == null || r.Number > preferred.Number)) preferred = r;
            }
            return preferred ?? latest;
        }

        public Release BuildFor(string fingerprint)
        {
            Release best = null;
            if (!string.IsNullOrEmpty(fingerprint)) foreach (var r in Builds)
                if (string.Equals(r.GameFingerprint, fingerprint, StringComparison.OrdinalIgnoreCase) && (best == null || r.Number > best.Number)) best = r;
            return best;
        }
    }
    // Метка игры в тексте выпуска KOMP: «<!-- krinik-game: 1.512.105.0 sha256:<отпечаток исполняемого файла игры> -->».
    static readonly Regex GAME_MARK = new Regex(@"krinik-game:\s*(?<v>\d+(?:\.\d+){1,3})\s+sha256:(?<fp>[0-9a-fA-F]{64})", RegexOptions.CultureInvariant | RegexOptions.IgnoreCase);

    const string BUILD_PREFIX = "v", LAUNCHER_PREFIX = "launcher-v";
    // 2: one base, the X.Y.0 of the series, pinned by the digest of its list. 3: any earlier releases, each piece has its own digest in the list.
    // A launcher skips a number it does not know, so an old one never sees a pack it cannot read and asks for its own update.
    static readonly Regex SERIES = new Regex(@"<!-- krinik-series: (?<n>2|3) game:(?<v>\d+(?:\.\d+){1,3}) sha256:(?<fp>[0-9a-f]{64})(?: base:(?<pin>[0-9a-f]{64}))? -->", RegexOptions.CultureInvariant);
    // Лента — подсказка, а не условие запуска: окно открывается сразу, ответ ждём не дольше этого.
    const int FEED_TIMEOUT_MS = 5000;
    // Скачивание частей сборки: на медленной сети одна операция чтения может идти долго, но не минуту без единого байта.
    const int DOWNLOAD_TIMEOUT_MS = 60000;
    const int BUFFER = 1 << 20;
    // Адрес тестовой ленты (_config/launcher/test/feed.mjs); у игрока этой переменной нет.
    const string FEED_VARIABLE = "KRINIK_LAUNCHER_FEED";
    public const string AGENT = "KrinikOblivionLauncher";

    // Plan 147. Preserve the exact compatible tag, including RC spelling.
    // GitHub release headings can lack IDs. The text fragment targets the visible heading.
    public static string NotesUrl(Release release)
    {
        if (string.IsNullOrWhiteSpace(release?.Tag)) return null;
        var heading = Ui.Current == Ui.Lang.Ru ? "Русский" : "English";
        return "https://github.com/" + BuildInfo.FeedRepo + "/releases/tag/" + Uri.EscapeDataString(release.Tag)
             + "#" + Uri.EscapeDataString(heading.ToLowerInvariant()) + ":~:text=" + Uri.EscapeDataString(heading);
    }

    public static string Url
    {
        get
        {
            var v = Environment.GetEnvironmentVariable(FEED_VARIABLE);
            // 100 — предел GitHub на страницу: выпуски лаунчера занимают места в списке, и при 30 сборки для старых версий игры выпадали бы из ленты
            // (судья 2026-11-18, риск 10).
            return string.IsNullOrEmpty(v) ? "https://api.github.com/repos/" + BuildInfo.FeedRepo + "/releases?per_page=100" : v;
        }
    }

    // Без ответа ленты «Что нового» сборки ведёт сюда: GitHub сам перенаправляет на выпуск с меткой «Latest», а это всегда сборка.
    public static string LatestBuildPage => "https://github.com/" + BuildInfo.FeedRepo + "/releases/latest";

    static HttpWebRequest Request(string url, int timeout)
    {
        // GitHub отдаёт только TLS 1.2 и новее, а сборка без атрибута целевой платформы получает умолчания .NET 4.0 без TLS 1.2 (разведка §3).
        ServicePointManager.SecurityProtocol |= SecurityProtocolType.Tls12;
        var r = (HttpWebRequest)WebRequest.Create(url);
        r.UserAgent = AGENT + "/" + BuildInfo.LauncherVersion; // GitHub отклоняет запрос без User-Agent
        r.Timeout = r.ReadWriteTimeout = timeout;
        return r;
    }

    // Ответ сервера с кодом ошибки (408, 429, 5xx, 4xx) держит своё соединение, пока его не закрыть, а у .NET Framework их по умолчанию два на сервер:
    // после двух таких ответов следующее «Продолжить скачивание» ждало бы таймаута в 60 с (судья 2026-11-20, круг 3, находка 6). Закрывает его каждый
    // запрос ленты сам, у своего GetResponse: в круге 3 закрывали два внешних catch в BuildUpdate.Run, а проверка хвоста архива и самообновление
    // оставались открытыми (судья 2026-11-20, круг 4, находка 2). Повторное закрытие безвредно. [NOT-TESTED]
    public static void CloseResponse(Exception ex) { if (ex is WebException w) w.Response?.Close(); }

    static HttpWebResponse Respond(HttpWebRequest req)
    {
        try { return (HttpWebResponse)req.GetResponse(); }
        catch (WebException ex) { CloseResponse(ex); throw; }
    }

    // Последняя часть архива — правда ли последняя: части — побайтовая нарезка одного zip, и в конце ЦЕЛОГО архива лежит запись конца каталога
    // (сигнатура PK\5\6, у Zip64 — она же после локатора). Хвост 64 КБ по Range до скачивания 13 ГБ: нет записи — в выпуске не хватает частей
    // (план 54 «smaller» п. 3, кейс B5′). true — запись есть; false — нет; null — сервер не отдал кусок (не 206) — проверить нечем. [NOT-TESTED]
    const int EOCD_TAIL = 65557;   // 22 байта записи + до 65 535 байт комментария архива
    public static bool? HasZipEnd(string url, long size)
    {
        var req = Request(url, DOWNLOAD_TIMEOUT_MS);
        long from = Math.Max(0, size - EOCD_TAIL);
        req.AddRange(from);
        using (var resp = Respond(req))
        {
            if (resp.StatusCode != HttpStatusCode.PartialContent) return null;
            var ms = new MemoryStream();
            using (var s = resp.GetResponseStream()) s.CopyTo(ms);
            var b = ms.ToArray();
            for (int i = b.Length - 22; i >= 0; i--)
                if (b[i] == 0x50 && b[i + 1] == 0x4B && b[i + 2] == 0x05 && b[i + 3] == 0x06) return true;
            return false;
        }
    }

    public static Answer Read()
    {
        var source = new Uri(Url);
        var page = source;
        var pages = new List<string>();
        var clock = Stopwatch.StartNew();
        while (true)
        {
            int remaining = FEED_TIMEOUT_MS - (int)clock.ElapsedMilliseconds;
            if (remaining <= 0 || pages.Count >= 20) throw new InvalidDataException("Incomplete release feed");
            var req = Request(page.AbsoluteUri, remaining);
            req.Accept = "application/vnd.github+json";
            using var resp = Respond(req);
            using var reader = new StreamReader(resp.GetResponseStream(), Encoding.UTF8);
            string json = reader.ReadToEnd().Trim();
            if (!json.StartsWith("[") || !json.EndsWith("]")) throw new InvalidDataException("Invalid release feed");
            if (json.Length > 2 && !string.IsNullOrWhiteSpace(json.Substring(1,json.Length-2)))
                pages.Add(json.Substring(1,json.Length-2));
            string links = resp.Headers["Link"] ?? "";
            var next = Regex.Match(links, "<([^>]+)>;\\s*rel=\"next\"");
            if (!next.Success) return Parse("[" + string.Join(",", pages) + "]");
            var url = new Uri(next.Groups[1].Value);
            if (url.GetLeftPart(UriPartial.Path) != source.GetLeftPart(UriPartial.Path) || page == url)
                throw new InvalidDataException("Unexpected release page");
            page = url;
        }
    }

    // Из списка выпусков — новейшая сборка и новейший лаунчер; черновики и предварительные выпуски не считаются.
    public static Answer Parse(string json)
    {
        var answer = new Answer();
        if (!(new JavaScriptSerializer { MaxJsonLength = int.MaxValue }.DeserializeObject(json) is object[] list)) return answer;
        foreach (var item in list)
        {
            if (!(item is Dictionary<string, object> d) || Flag(d, "draft") || Flag(d, "prerelease")) continue;
            string tag = Str(d, "tag_name");
            bool launcher = tag.StartsWith(LAUNCHER_PREFIX, StringComparison.OrdinalIgnoreCase);
            string number = launcher ? tag.Substring(LAUNCHER_PREFIX.Length) : tag.StartsWith(BUILD_PREFIX, StringComparison.OrdinalIgnoreCase) ? tag.Substring(BUILD_PREFIX.Length) : null;
            var version = ParseVersion(number);
            if (version == null) continue;
            var release = new Release { Tag = tag, Page = Str(d, "html_url"), Number = version };
            // The release can advertise the selector before the first download.
            // Only the verified catalog may actually select and install a variant.
            release.VoiceChoices = Str(d, "body").Contains("<!-- krinik-voice: independent -->");
            string body = Str(d, "body");
            var mark = GAME_MARK.Match(body);
            if (!launcher && body.IndexOf("krinik-series:", StringComparison.OrdinalIgnoreCase) >= 0)
            {
                var markers = SERIES.Matches(body);
                // A future or malformed pack must not hide an independent launcher fix.
                if (mark.Success || markers.Count != 1 || version.Rc != 0 || tag != "v" + version ||
                    Regex.Matches(body, "krinik-series:", RegexOptions.IgnoreCase).Count != 1) continue;
                mark = markers[0];
                release.Pieces = mark.Groups["n"].Value == "3";
                if (mark.Groups["pin"].Success == release.Pieces || (!release.Pieces && version.Patch == 0)) continue;
                release.BaseDigest = release.Pieces ? null : mark.Groups["pin"].Value;
                release.Cumulative = release.VoiceChoices = true;
            }
            if (mark.Success)
            {
                release.GameFingerprint = mark.Groups["fp"].Value.ToLowerInvariant();
                release.GameVersion = mark.Groups["v"].Value;
                Games.Learn(release.GameFingerprint, release.GameVersion);
            }
            if (d.TryGetValue("assets", out var assets) && assets is object[] files)
                foreach (var f in files)
                    if (f is Dictionary<string, object> a)
                    {
                        string digest = Str(a, "digest");
                        if ((launcher || a.ContainsKey("state")) && Str(a,"state") != "uploaded") continue;
                        if (!a.TryGetValue("size", out var size) || !(size is int || size is long)) continue;
                        release.Assets.Add(new Asset
                        {
                            Name = Str(a, "name"), Url = Str(a, "browser_download_url"), Size = Convert.ToInt64(size, CultureInfo.InvariantCulture),
                            Sha256 = digest.StartsWith("sha256:", StringComparison.OrdinalIgnoreCase) ? digest.Substring(7).ToLowerInvariant() : ""
                        });
                    }
            if (launcher) { if (answer.Launcher == null || version > answer.Launcher.Number) answer.Launcher = release; }
            else
            {
                answer.Builds.Add(release);
                if (answer.Build == null || version > answer.Build.Number) answer.Build = release;
            }
        }
        foreach (var target in answer.Builds.Where(x => x.Cumulative))
        {
            if (target.Pieces) { target.Published = answer.Builds; continue; }
            string required = $"v{target.Number.Major}.{target.Number.Minor}.0";
            var bases = answer.Builds.Where(x => x.Tag == required && !x.Cumulative &&
                x.GameFingerprint == target.GameFingerprint && x.Assets.Count(a => a.Name == Delta.MANIFEST) == 1).ToList();
            if (bases.Count == 1 && bases[0].Assets.Any(a => a.Name == Delta.MANIFEST && a.Sha256 == target.BaseDigest) &&
                target.Assets.Count(a => a.Name == Delta.PATCH && Komp.IsDigest(a.Sha256)) == 1)
                target.Basis = bases[0];
        }
        return answer;
    }

    // Fetch metadata only. Revalidate it against the current release and base even on cache hits.
    internal static byte[] CheckInventory(Release target, byte[] cached)
    {
        if (!target.HasInventory || !Delivery.Available(target)) throw new InvalidDataException("Unavailable patch");
        var file = target.Assets.Single(a => a.Name == target.Inventory);
        if (file.Size > 32L * 1024 * 1024) throw new InvalidDataException("Oversized inventory");
        if (cached == null || cached.Length != file.Size || Komp.HashBytes(cached) != file.Sha256)
        {
            using var response = Respond(Request(file.Url, FEED_TIMEOUT_MS));
            using var stream = response.GetResponseStream();
            using var reader = new BinaryReader(stream);
            cached = reader.ReadBytes((int)file.Size + 1);
            if (cached.Length != file.Size || Komp.HashBytes(cached) != file.Sha256)
                throw new InvalidDataException("Inventory identity mismatch");
        }
        var inventory = Delta.Parse(Encoding.UTF8.GetString(cached).TrimStart('\uFEFF'));
        if (inventory.Tag != target.Tag || inventory.Root != Delta.Stem(target.Number) ||
            ParseVersion(inventory.Version) != target.Number) throw new InvalidDataException("Wrong inventory");
        Delivery.Resolve(target, inventory);
        return cached;
    }

    static bool Flag(Dictionary<string, object> d, string key) => d.TryGetValue(key, out var v) && v is bool b && b;
    static string Str(Dictionary<string, object> d, string key) => d.TryGetValue(key, out var v) && v is string s ? s : "";

    // Номер выпуска с порядком кандидатов RC1 < RC2 < … < окончательный (KrinikOblivionVersion.cs). До 2026-11-18 хвост «-rc1» отбрасывался — 0.9.1-RC1
    // и 0.9.1 были одним номером.
    public static ReleaseNumber ParseVersion(string text) => ReleaseNumber.Parse(text);

    public static bool Newer(ReleaseNumber feed, string current)
    {
        var mine = ParseVersion(current);
        return feed != null && mine != null && feed > mine;
    }

    // Скачивание с докачкой: часть файла уже есть — просим остаток (Range); сервер прислал файл целиком (200) — пишем заново.
    public static void Download(string url, string file, long size, Action<long> progress, Func<bool> cancelled, Action<long> restart = null)
    {
        long have = File.Exists(file) ? new FileInfo(file).Length : 0;
        if (have > size) { File.Delete(file); have = 0; }
        if (have == size && size > 0) { progress(have); return; }
        var req = Request(url, DOWNLOAD_TIMEOUT_MS);
        if (have > 0) req.AddRange(have);
        HttpWebResponse answer;
        try { answer = (HttpWebResponse)req.GetResponse(); }
        catch (WebException ex) when (have > 0 && ex.Response is HttpWebResponse bad && bad.StatusCode == HttpStatusCode.RequestedRangeNotSatisfiable)
        {
            // 416 — сервер не отдаёт остаток с этого места: повтор того же Range получил бы тот же 416, и «Продолжить скачивание» не выводило бы
            // игрока из ошибки (судья 2026-11-18, круг 2, находка 8). Скачанная часть удаляется, файл качается целиком. [NOT-TESTED]
            bad.Close();
            MetalWindow.Log($"{Path.GetFileName(file)}: сервер не отдал остаток с байта {have} (416), часть удалена и скачивается целиком");
            restart?.Invoke(have);
            File.Delete(file);
            Download(url, file, size, progress, cancelled);
            return;
        }
        // Остальные ответы с ошибкой закрываются здесь, до выхода из Download (у ответа 416 выше статус ещё читается, поэтому он не идёт через Respond).
        catch (WebException ex) { CloseResponse(ex); throw; }
        using (var resp = answer)
        {
            bool partial = resp.StatusCode == HttpStatusCode.PartialContent;
            // A server returned a whole object as 206 for a one-byte remainder. Reject a
            // mismatched range before opening the destination so the valid prefix survives.
            string range = string.Format(CultureInfo.InvariantCulture, "bytes {0}-{1}/{2}", have, size - 1, size);
            if (partial && !string.Equals(resp.Headers["Content-Range"], range, StringComparison.OrdinalIgnoreCase))
                throw new WebException("Unexpected Content-Range: " + resp.Headers["Content-Range"]);
            long expected = partial ? size - have : size;
            if (resp.ContentLength >= 0 && resp.ContentLength != expected)
                throw new WebException("Unexpected response length: " + resp.ContentLength);
            if (!partial && have > 0) restart?.Invoke(have);
            long done = partial ? have : 0;
            using (var src = resp.GetResponseStream())
            using (var dst = new FileStream(file, partial ? FileMode.Append : FileMode.Create, FileAccess.Write, FileShare.None, BUFFER))
            {
                var buf = new byte[BUFFER];
                int n;
                while (true)
                {
                    // Сбой ЧТЕНИЯ — это сеть (обрыв, сброс соединения): WebException, окно предложит «Продолжить скачивание»; сбой ЗАПИСИ (полный диск)
                    // остаётся IOException и называется игроку как ошибка (plans/57, критерий 8). [NOT-TESTED]
                    if (done == size) break;
                    try { n = src.Read(buf, 0, (int)Math.Min(buf.Length, size - done)); }
                    catch (IOException ex) { throw new WebException("connection lost: " + ex.Message, ex); }   // в журнал; игрок видит v.net.stop
                    if (n <= 0) break;
                    if (cancelled()) throw new OperationCanceledException();
                    dst.Write(buf, 0, n);
                    done += n;
                    progress(done);
                }
            }
        }
        long got = new FileInfo(file).Length;
        if (got != size) throw new WebException($"downloaded {got} of {size} bytes: {Path.GetFileName(file)}");   // в журнал; игрок видит v.net.stop
    }

    public static string Sha256(string file, Action<long> progress, Func<bool> cancelled)
    {
        // SHA256Cng (System.Core): на этом ПК в разы быстрее SHA256.Create() .NET Framework (управляемая реализация), а сверка прежних сборок читает
        // до 13,7 ГБ (разведка KUMM researches/conan-launcher-delta-update §5, шаг 2). [NOT-TESTED]
        using (var sha = new SHA256Cng())
        using (var fs = new FileStream(file, FileMode.Open, FileAccess.Read, FileShare.Read, BUFFER))
        {
            var buf = new byte[BUFFER];
            long done = 0;
            int n;
            while ((n = fs.Read(buf, 0, buf.Length)) > 0)
            {
                if (cancelled()) throw new OperationCanceledException();
                sha.TransformBlock(buf, 0, n, null, 0);
                done += n;
                progress?.Invoke(done);
            }
            sha.TransformFinalBlock(buf, 0, 0);
            var hex = new StringBuilder(64);
            foreach (var b in sha.Hash) hex.Append(b.ToString("x2"));
            string digest = hex.ToString();
            Digests.Keep(fs, digest);
            return digest;
        }
    }

    public static string Size(long bytes) => Ui.Size(bytes);
}

// Версия сборки, рядом с которой лежит лаунчер: архив сборки кладёт pack\modpack.json в свой корень. После самообновления exe несёт версию сборки,
// с которой его собрали, а не ту, что лежит рядом, поэтому сначала читаем файл; нет файла — версия, вшитая при сборке.
// Так же — всё, что окно говорит о сборке и игре: версия игры, заметки Steam к ней, имя руководства и деинсталлятора (KUMM plan 54 blocker 3, epic 55 B3:
// лаунчер, обновившийся сам, показывал бы игру и руководство той сборки, с которой его скомпилировали). [NOT-TESTED]
static class Bundle
{
    static readonly Dictionary<string, Dictionary<string, object>> cache = new Dictionary<string, Dictionary<string, object>>(StringComparer.OrdinalIgnoreCase);

    // Окно читает манифест в своём потоке, обновление сборки — в потоке пула: словарь под замком (судья 2026-11-17).
    static Dictionary<string, object> Manifest(string here)
    {
        lock (cache) if (cache.TryGetValue(here, out var known)) return known;
        Dictionary<string, object> d = null;
        // У KOMP сведения о сборке — карта раскладки catalog.json в корне папки сборки: release — номер сборки, gameVersion — версия игры.
        var file = Path.Combine(here, "catalog.json");
        try
        {
            if (File.Exists(file))
                d = new JavaScriptSerializer { MaxJsonLength = int.MaxValue }.DeserializeObject(File.ReadAllText(file, Encoding.UTF8)) as Dictionary<string, object>;
        }
        catch (Exception ex) when (ex is IOException || ex is UnauthorizedAccessException || ex is ArgumentException || ex is InvalidOperationException)
        {
            MetalWindow.Log("catalog.json не прочитан: " + ex.Message);
        }
        lock (cache) cache[here] = d;
        return d;
    }

    // Папку переписала распаковка — прочитанное из неё раньше больше не правда.
    public static void Forget(string here) { lock (cache) cache.Remove(here); }

    static string Str(Dictionary<string, object> d, string key) => d != null && d.TryGetValue(key, out var v) && v is string s && s.Length > 0 ? s : null;
    static Dictionary<string, object> Obj(Dictionary<string, object> d, string key) => d != null && d.TryGetValue(key, out var v) ? v as Dictionary<string, object> : null;

    public static string PackVersion(string here) => Str(Manifest(here), "release") ?? BuildInfo.PackVersion;
    // Версия ИМЕННО из папки, без вшитой запасной: распакованный архив проверяется по себе, а не по exe. null — в папке нет манифеста с версией.
    public static string PackVersionIn(string dir) => Str(Manifest(dir), "release");
    public static string GameVersion(string here) => Str(Manifest(here), "gameVersion") ?? BuildInfo.GameVersion;
    // Так же без вшитой запасной: игра, для которой собрана сборка в этой папке (папка Krinik_* в игре, Games.InstalledVersion). null — манифест её не называет.
    public static string GameVersionIn(string dir) => Str(Manifest(dir), "gameVersion");
    public static string GameNotes(string here) => Str(Obj(Manifest(here), "launcher"), "gameNotes") ?? BuildInfo.GameNotes;
}

// Консоли, которые запустил этот лаунчер (установщик, деинсталлятор): пока жива хоть одна, обновление не начинается — две установки в одну папку
// сломали бы журнал отката (KUMM plan 54 blocker 4, epic 55 B4). Обновление само держит именованный мьютекс: второй открытый лаунчер не начнёт своё. [NOT-TESTED]
static class Children
{
    static readonly List<Process> live = new List<Process>();
    public static void Track(Process p) { if (p == null) return; lock (live) live.Add(p); }
    public static bool AnyAlive
    {
        get
        {
            lock (live)
            {
                live.RemoveAll(p => { try { if (p.HasExited) { p.Dispose(); return true; } return false; } catch (InvalidOperationException) { return true; } });
                return live.Count > 0;
            }
        }
    }

    static Mutex updating;
    // Брать и отпускать — в одном потоке (у мьютекса Windows есть хозяин-поток): окно берёт его по нажатию и отпускает в ui().
    public static bool TakeUpdate()
    {
        if (updating == null) updating = new Mutex(false, @"Local\KrinikOblivionLauncherUpdate");
        MetalWindow.Log("Update lock request on thread " + Thread.CurrentThread.ManagedThreadId);
        try { return updating.WaitOne(0); }
        catch (AbandonedMutexException) { return true; }   // прежний владелец умер посреди обновления — мьютекс наш
    }
    public static void ReleaseUpdate()
    {
        if (updating == null) return;
        try { updating.ReleaseMutex(); MetalWindow.Log("Update lock released on thread " + Thread.CurrentThread.ManagedThreadId); }
        catch (ApplicationException ex) { MetalWindow.Log("Update lock release failed on thread " + Thread.CurrentThread.ManagedThreadId + ": " + ex.Message); }
    }
}

// «Обновить лаунчер»: скачать exe выпуска рядом с собой, сверить SHA-256, переименовать себя в .old (Windows не даёт перезаписать запущенный exe,
// но даёт его переименовать), поставить новый на своё место, запустить его и выйти. Новый убирает .old, только когда показал окно: до этого .old —
// единственный рабочий лаунчер (судья 2026-11-17: выпуск, падающий при старте, иначе стёр бы запасной и умер сам).
// С 2026-11-17 (epic 55 B2, разведка researches/conan-launcher-modern-practice §1.1 — Chromium «qualify, then activate»): прежний лаунчер не уходит, пока
// новый не докажет, что жив. Новый запускается с «--after-update <pid прежнего>», через 3 с после показа окна поднимает именованное событие; нет события
// за 30 с или новый вышел раньше — прежний гасит новый, возвращает себя на место и остаётся открытым. .old удаляется только на ВТОРОМ обычном запуске
// нового (коммит), а счётчик незавершённых запусков (<exe>.starting) возвращает прежний, если новый дважды не дожил до спокойного окна (антивирус убил
// его уже после сигнала — Firefox, startup crash counter). [NOT-TESTED]
static class SelfUpdate
{
    const string ASSET = "KrinikOblivionLauncher.exe", OLD = ".old", NEW = ".new", MARK = ".starting", BAD = ".bad", AFTER = "--after-update";
    const int CLEAN_TRIES = 20, CLEAN_PAUSE_MS = 500;
    const int READY_MS = 30000, READY_POLL_MS = 200, SETTLE_MS = 3000, MAX_UNFINISHED = 2;
    // Окно «живо» через столько мс после показа; стенд (live.mjs, кейс быстрого закрытия) растягивает его, чтобы закрытие окна заведомо пришло раньше
    // таймера. У игрока этой переменной нет.
    const string SETTLE_VARIABLE = "KRINIK_LAUNCHER_SETTLE_MS";
    static int afterPid;
    // Уже «жив»: таймер, закрытие окна игроком и начатое самообновление делают это один раз (1 — сделано или больше не нужно).
    static int settled;
    static bool shown;
    // Возврат на прежний лаунчер встал на полпути (Begin): этот запуск не коммитит обновление, .old и счётчик остаются, следующий запуск пробует возврат
    // снова. Судья B7, круг 2 (R7): иначе через 3 с этот же процесс удалял .old у лаунчера, которого счётчик дважды признал негодным. [NOT-TESTED]
    static bool keepOld;
    // Ошибка в окне (Application.ThreadException): окно «живым» больше не считается. Судья B7, круг 2 (R1): окно ошибки .NET крутит свой цикл сообщений,
    // и таймер «жив» срабатывал прямо за ним, прежний лаунчер уходил без отката. [NOT-TESTED]
    static volatile bool crashed;

    static string ReadyName(int pid) => @"Local\KrinikOblivionLauncherReady-" + pid;
    static void TryDelete(string f) { try { if (File.Exists(f)) File.Delete(f); } catch (Exception ex) when (ex is IOException || ex is UnauthorizedAccessException) { } }
    static int SettleMs => int.TryParse(Environment.GetEnvironmentVariable(SETTLE_VARIABLE), out var ms) && ms > 0 && ms < READY_MS ? ms : SETTLE_MS;

    // Из Main до окна. true — этот процесс уступил место прежнему лаунчеру и должен выйти.
    public static bool Begin(string[] args)
    {
        for (int i = 0; i + 1 < args.Length; i++)
            if (args[i] == AFTER && int.TryParse(args[i + 1], out var p) && p > 0 &&
                EventWaitHandle.TryOpenExisting(ReadyName(p), out var ready))
            {
                ready.Dispose();
                afterPid = p;
                break;
            }
        string self = Application.ExecutablePath, old = self + OLD, mark = self + MARK;
        if (!File.Exists(old)) { TryDelete(mark); return false; }
        int count = 0;
        try { if (File.Exists(mark)) int.TryParse(File.ReadAllText(mark).Trim(), out count); } catch (Exception ex) when (ex is IOException || ex is UnauthorizedAccessException) { }
        if (count >= MAX_UNFINISHED && afterPid == 0)
        {
            MetalWindow.Log($"новый лаунчер {count} раз не дожил до спокойного окна — возвращаю прежний");
            try
            {
                TryDelete(self + BAD);
                File.Replace(old, self, self + BAD);
                TryDelete(mark);
                LauncherInstance.StartSuccessor(new ProcessStartInfo(self) { WorkingDirectory = Path.GetDirectoryName(self), UseShellExecute = false });
                return true;
            }
            catch (Exception ex)
            {
                MetalWindow.Log("возврат прежнего лаунчера не удался: " + ex);
                // Возврат встал на полпути (прежний занят антивирусом, нет права записи): место exe не должно остаться пустым — ярлык игрока ведёт сюда.
                // Новый — обратно на своё место, .old не трогаем: он ещё единственный запасной (судья 2026-11-17, epic 55 B7 п. 3). [NOT-TESTED]
                if (!File.Exists(self) && File.Exists(self + BAD))
                    try { File.Move(self + BAD, self); MetalWindow.Log("новый лаунчер вернулся на своё место, прежний остался рядом как " + Path.GetFileName(old)); }
                    catch (Exception back) when (back is IOException || back is UnauthorizedAccessException) { MetalWindow.Log("и новый на место не вернулся: " + back.Message); }
                keepOld = true;
            }
        }
        try { File.WriteAllText(mark, (count + 1).ToString()); } catch (Exception ex) when (ex is IOException || ex is UnauthorizedAccessException) { }
        return false;
    }

    // Из Shown окна: через 3 с — «жив»: ждущему прежнему лаунчеру — сигнал, на обычном запуске — коммит (прежний exe прочь).
    public static void Settled()
    {
        shown = true;
        var t = new System.Windows.Forms.Timer { Interval = SettleMs };
        t.Tick += (s, e) => { t.Stop(); t.Dispose(); Settle("окно живо"); };
        t.Start();
    }

    // Из FormClosed: показанное окно закрыли раньше таймера (крестик, Alt+F4, «Играть», «Снять задачу» диспетчера) — окно ответило на закрытие, это тоже
    // «жив». Судья 2026-11-17 (epic 55 B7 п. 1): «Играть» в первые 3 с считалось падением — прежний лаунчер откатывал обновление, а два быстрых закрытия при
    // лежащем .old возвращали прежний. Падение FormClosed не зовёт; окно ошибки .NET закрывает форму через Application.Exit — ApplicationExitCall сюда не
    // пускается. Стенд 2026-11-17 22:06: WM_CLOSE извне приходит как TaskManagerClosing, не UserClosing — первый вариант фильтра его отбросил. [NOT-TESTED]
    public static void Closed(CloseReason reason)
    {
        if (shown && reason != CloseReason.ApplicationExitCall) Settle("окно закрыто игроком");
    }

    // Из Application.ThreadException (KrinikOblivionLauncher.Main): ошибка в окне. Признак ставится ДО окна сообщения — его цикл сообщений иначе успел бы
    // отдать таймер «жив». Процесс выходит с кодом 1: ждущий прежний лаунчер видит выход без сигнала и откатывает обновление, на обычном запуске
    // остаётся счётчик незавершённых запусков. [NOT-TESTED]
    public static void Crash(Exception ex)
    {
        // Судья B7, круг 3 (R1): выход — только пока окно ещё не «живо» (первые 3 с, случай самообновления). Позже ошибка кнопки (нет программы для
        // PDF, антивирус не дал запустить .cmd) не закрывает лаунчер посреди установки или удаления: сообщение, и работа продолжается. [NOT-TESTED]
        if (Interlocked.CompareExchange(ref settled, 0, 0) == 1)
        {
            MetalWindow.Log("ошибка в окне лаунчера, окно продолжает работу: " + ex);
            try { MessageBox.Show(Application.OpenForms.Count > 0 ? Application.OpenForms[0] : null, Ui.F("box.error", ex.Message), Ui.T("caption"), MessageBoxButtons.OK, MessageBoxIcon.Warning); }
            catch (Exception) { }
            return;
        }
        crashed = true;
        MetalWindow.Log("ошибка в окне лаунчера: " + ex);
        try
        {
            MessageBox.Show(Application.OpenForms.Count > 0 ? Application.OpenForms[0] : null, Ui.F("box.error.exit", ex.Message), Ui.T("caption"), MessageBoxButtons.OK, MessageBoxIcon.Error);
        }
        catch (Exception) { }
        Environment.Exit(1);
    }

    // Место exe пусто (оба переименования возврата не удались, Begin): к спокойному окну блокировка антивируса обычно снята — вернуть exe на место
    // ещё раз; не вышло — сказать игроку, какой файл переименовать. Судья B7, круг 2 (R5). [NOT-TESTED]
    static void RestoreSlot()
    {
        string self = Application.ExecutablePath;
        if (File.Exists(self)) return;
        foreach (var from in new[] { self + BAD, self + OLD })
        {
            if (!File.Exists(from)) continue;
            try { File.Move(from, self); MetalWindow.Log("место лаунчера снова занято: " + Path.GetFileName(from) + " → " + Path.GetFileName(self)); return; }
            catch (Exception ex) when (ex is IOException || ex is UnauthorizedAccessException) { MetalWindow.Log("место лаунчера не занять из " + Path.GetFileName(from) + ": " + ex.Message); }
        }
        // Судья, круг 3 (C2): назвать файл, который действительно лежит рядом (.bad мог забрать антивирус). [NOT-TESTED]
        string spare = File.Exists(self + BAD) ? self + BAD : self + OLD;
        MessageBox.Show(Ui.F("box.slot", Path.GetDirectoryName(self), Path.GetFileName(spare), Path.GetFileName(self)), Ui.T("caption"), MessageBoxButtons.OK, MessageBoxIcon.Warning);
    }

    static void Settle(string why)
    {
        if (crashed) return;
        if (Interlocked.Exchange(ref settled, 1) == 1) return;
        if (afterPid == 0 && keepOld)
        {
            RestoreSlot();
            MetalWindow.Log(why + ", но возврат на прежний лаунчер встал на полпути: " + Path.GetFileName(Application.ExecutablePath + OLD) + " остаётся запасным, следующий запуск попробует возврат снова");
            return;
        }
        TryDelete(Application.ExecutablePath + MARK);
        if (afterPid == 0)
        {
            if (File.Exists(Application.ExecutablePath + OLD)) MetalWindow.Log(why + " — прежний лаунчер больше не нужен");
            CleanOld();
            return;
        }
        try
        {
            if (EventWaitHandle.TryOpenExisting(ReadyName(afterPid), out var h)) using (h) { h.Set(); MetalWindow.Log(why + " — сигнал прежнему лаунчеру " + afterPid); }
            else MetalWindow.Log(why + ", но прежний лаунчер " + afterPid + " уже не ждёт сигнала");
        }
        catch (Exception ex) { MetalWindow.Log("сигнал прежнему лаунчеру не ушёл: " + ex.Message); }
    }

    // Коммит самообновления: прежний exe (и брошенный .bad) — прочь.
    public static void CleanOld()
    {
        string self = Application.ExecutablePath, old = self + OLD;
        // Места exe нет (возврат встал на полпути) — .old сейчас единственный рабочий лаунчер: не трогать (судья 2026-11-17, epic 55 B7 п. 3).
        if (!File.Exists(self)) { MetalWindow.Log("на месте лаунчера пусто — " + Path.GetFileName(old) + " не удаляю"); return; }
        TryDelete(self + BAD);
        if (!File.Exists(old)) return;
        // Обычно прежний давно вышел — одна попытка сразу (окно может закрываться: потоки пула умрут вместе с процессом); не вышло — ещё несколько в фоне.
        try { File.Delete(old); MetalWindow.Log("удалён прежний лаунчер " + old); return; }
        catch (Exception ex) when (ex is IOException || ex is UnauthorizedAccessException) { }
        ThreadPool.QueueUserWorkItem(_ =>
        {
            for (int i = 0; i < CLEAN_TRIES; i++)
            {
                Thread.Sleep(CLEAN_PAUSE_MS);
                try { File.Delete(old); MetalWindow.Log("удалён прежний лаунчер " + old); return; }
                catch (IOException) { }
                catch (UnauthorizedAccessException) { }
            }
            MetalWindow.Log("прежний лаунчер не удалился: " + old);
        });
    }

    // Работает в фоне. null — новый лаунчер запущен; иначе — текст для игрока, прежний лаунчер остаётся на месте. Ход — в job (полоса окна).
    internal static Feed.Asset LauncherAsset(Feed.Release release)
    {
        string versioned = "KrinikOblivionLauncher_" + release.Number + ".exe";
        return release.Assets.Find(a => string.Equals(a.Name, versioned, StringComparison.OrdinalIgnoreCase))
            ?? release.Assets.Find(a => string.Equals(a.Name, ASSET, StringComparison.OrdinalIgnoreCase));
    }

    public static string Run(Feed.Release release, Job job)
    {
        var asset = LauncherAsset(release);
        if (asset == null) return Ui.F("s.no.asset", release.Number, "KrinikOblivionLauncher_" + release.Number + ".exe");
        if (string.IsNullOrEmpty(asset.Sha256)) return Ui.F("s.no.digest", asset.Name);
        string self = Application.ExecutablePath, fresh = self + NEW, old = self + OLD;
        // Возврат на прежний лаунчер встал на полпути (keepOld): .old — единственный запасной, его нельзя стирать ради ещё одного нового лаунчера, который
        // ничем себя не доказал (судья, круг 3, R2). Сначала нужен перезапуск: следующий запуск попробует вернуть прежний. [NOT-TESTED]
        if (keepOld) return Ui.T("s.keep.old");
        job.Version = release.Number.ToString();
        job.Enter(Job.Stage.Launcher, 0, asset.Size);
        // Нажатое «Обновить лаунчер» — тоже «жив», и сделать это нужно ДО подмены exe: поздний таймер этого процесса иначе стёр бы счётчик запусков уже
        // нового лаунчера (имя файла то же), а ждущий прежний не получил бы сигнала. [NOT-TESTED]
        Settle("обновление лаунчера начато");
        try
        {
            // Старый .new от прежней попытки мог совпасть с выпуском по размеру — тогда докачка его пропустила бы и сумма не сошлась бы (судья).
            if (File.Exists(fresh)) File.Delete(fresh);
            // A failed self-update never resumes a partial executable. Refuse predictable
            // capacity failures before making a request and discard incomplete bytes on a late failure.
            long free = BuildUpdate.AvailableSpace(self);
            if (free >= 0 && free < asset.Size)
                return Ui.F("box.space", Path.GetPathRoot(self).TrimEnd('\\'), Ui.Size(asset.Size), Ui.Size(free));
            try { Feed.Download(asset.Url, fresh, asset.Size, done => job.Set(done, asset.Size), () => false); }
            catch { TryDelete(fresh); throw; }
            if (Feed.Sha256(fresh, null, () => false) != asset.Sha256)
            {
                File.Delete(fresh);
                MetalWindow.Log("лаунчер " + release.Number + ": контрольная сумма не совпала, прежний оставлен");
                return Ui.T("s.digest.bad");
            }
            // The release digest identifies the bytes, independently of their embedded version.
            var identity = FileVersionInfo.GetVersionInfo(fresh);
            if (identity.FileDescription != "Krinik Oblivion Launcher" || identity.ProductName != "Krinik Oblivion Mod Pack" ||
                Feed.ParseVersion(identity.ProductVersion) != release.Number)
            {
                TryDelete(fresh);
                return Ui.F("s.wrong.version", release.Number);
            }
            if (File.Exists(old)) File.Delete(old);
            File.Replace(fresh, self, old);
            int me = Process.GetCurrentProcess().Id;
            using (var ready = new EventWaitHandle(false, EventResetMode.ManualReset, ReadyName(me)))
            {
                Process proc;
                try
                {
                    proc = LauncherInstance.StartSuccessor(new ProcessStartInfo(self, AFTER + " " + me) { WorkingDirectory = Path.GetDirectoryName(self), UseShellExecute = false });
                }
                catch (Exception start)
                {
                    // Новый не запустился (антивирус, запрет запуска, испорченный файл): прежний — обратно на место, новый — прочь.
                    MetalWindow.Log("новый лаунчер не запустился, откат: " + start);
                    return RollBack(self, old, fresh, Ui.F("s.not.started", release.Number, start.Message));
                }
                bool alive = false;
                for (int waited = 0; waited < READY_MS; waited += READY_POLL_MS)
                {
                    if (ready.WaitOne(READY_POLL_MS)) { alive = true; break; }
                    if (proc == null || proc.HasExited) break;
                }
                // Новый мог поднять сигнал и выйти (игрок нажал «Играть») между двумя проверками цикла: событие ручное, оно так и стоит (судья 2026-11-17).
                if (!alive) alive = ready.WaitOne(0);
                if (!alive)
                {
                    // Запустился, но окна не показал (упал в окне, убит, завис): гасим его и возвращаем себя — прежний остаётся открытым.
                    int? code = null;
                    try { if (proc != null && !proc.HasExited) { proc.Kill(); proc.WaitForExit(5000); } if (proc != null && proc.HasExited) code = proc.ExitCode; }
                    catch (Exception ex) when (ex is InvalidOperationException || ex is System.ComponentModel.Win32Exception) { }
                    MetalWindow.Log($"новый лаунчер {release.Number} не показал окно за {READY_MS / 1000} с (код {code?.ToString() ?? "—"}), откат");
                    return RollBack(self, old, fresh, Ui.F("s.no.window", release.Number));
                }
            }
            MetalWindow.Log("лаунчер обновлён до " + release.Number + ": " + self);
            return null;
        }
        catch (Exception ex)
        {
            MetalWindow.Log("самообновление: " + ex);
            // Сначала — вернуть прежний exe, если его место пусто (и при запрете записи тоже: судья, круг 2), потом — советы.
            if (!File.Exists(self) && File.Exists(old)) return RollBack(self, old, fresh, Ui.F("s.failed.back", ex.Message));
            if (ex is UnauthorizedAccessException) return Ui.F("s.no.write", Path.GetDirectoryName(self));
            return Ui.F("s.failed", ex.Message);
        }
    }

    // The original executable still runs from .old. ReplaceFile needs write access
    // to its source, whereas a same-volume rename needs only rename access.
    [System.Runtime.InteropServices.DllImport("kernel32.dll", CharSet = System.Runtime.InteropServices.CharSet.Unicode, SetLastError = true)]
    static extern bool MoveFileEx(string from, string to, int flags);
    static string RollBack(string self, string old, string fresh, string said)
    {
        try
        {
            const int ReplaceExisting = 1, WriteThrough = 8;
            if (!MoveFileEx(old, self, ReplaceExisting | WriteThrough))
                throw new System.ComponentModel.Win32Exception(System.Runtime.InteropServices.Marshal.GetLastWin32Error());
            try { File.Delete(fresh); } catch (IOException) { } catch (UnauthorizedAccessException) { }
            return said;
        }
        catch (Exception ex)
        {
            MetalWindow.Log("откат не удался: " + ex);
            return Ui.F("s.rollback.failed", Path.GetFileName(old), Path.GetFileName(self));
        }
    }

    public static int Percent(long done, long total) => total > 0 ? (int)(done * 100 / total) : 0;
}

// Pack installation and updates share KompInstall. Releases advertising independent
// voices require a verified manifest. The launcher obtains the catalogue before planning
// content and uses the installed receipt directly even when several releases were skipped.
// A target catalogue must carry all applicable one-time configuration rules.
// [TESTED: 2026-12-20 · komp110_extension.py, direct upgrades skipping 1–3 releases]
sealed class BuildUpdate
{
    // Запас на диске сверх частей и распакованной сборки: игра и Windows тоже пишут на этот диск.
    const long RESERVE = 2L << 30;
    // Только наши архивы: имя с «Krinik_» и без точек — «.» или «..» вместо имени увели бы распаковку в саму папку игры или выше (судья 2026-11-17).
    static readonly Regex PART = new Regex(@"^(?<stem>Krinik_[A-Za-z0-9_]+)\.zip\.(?<n>\d{3})$", RegexOptions.CultureInvariant);
    static readonly Regex MOD_LINE = new Regex(@"^\s+\[(ok|warn|FAIL)\]\s+(?<rest>.+)$", RegexOptions.CultureInvariant);
    static readonly string[] GAME_PROCESSES = Komp.GameProcesses;
    const long FREE_UNKNOWN = -1;

    public Feed.Release Release;            // null — ставится распакованная рядом сборка (Local)
    public string GameDir, Stem, PartsDir, BundleDir, Local;
    public bool Beside;
    public readonly List<Feed.Asset> Parts = new List<Feed.Asset>();
    public long Total, Have, Free;
    public string Version => Release != null ? Release.Number.ToString() : Bundle.PackVersionIn(Local) ?? "";
    // Тот же признак, что у Games.Describe: деинсталлятор И журнал раскатки (KUMM bugs/115). Один деинсталлятор — остаток законченного удаления, и
    // обновление по нему считало сборку стоящей: путь по списку без старой сборки, место без модов (судья 2026-11-21, круг 4, находка 1). [NOT-TESTED]
    // Сборка стоит, пока в игре журнал раскладки KOMP (.komp\installation.json). Вариант и язык, которые выбрал игрок (окно установки); при обновлении
    // null — берутся из журнала поставленной сборки. [NOT-TESTED]
    public bool Installed => Games.HasInstallation(GameDir);
    public string Target, Language, Voice;
    // Чем кончилась остановка: «net» — оборвалась связь (окно предлагает «Продолжить скачивание»), «user» — игрок нажал «Отменить».
    public string Stop;
    // Дело прошло отказы до начала (игра запущена, окно установки открыто, запретная папка): только тогда ошибка пишет метку «error» в папку частей.
    // Отказ до начала скачивания папку частей не трогает (регрессия 2026-11-18 18:55: «every part is kept after the refusal — 90 of 89»). [NOT-TESTED]
    public bool Started;
    // Метка причины остановки в папке частей (net / user / error); её читает окно (Launcher.StopReason) и на следующем запуске.
    public const string STOP_MARK = ".krinik_stop";
    // Ready applies to legacy full archives. A selected bundle can lack other profiles.
    public bool Ready;
    // Release metadata supplies the manifest URL and digest.
    public Feed.Asset ManifestAsset;
    // Legacy downloads may resume archive parts. Selected delivery always uses the manifest.
    public bool ByManifest => ManifestAsset != null;
    internal string ExpectedGame;
    string expectedRecipe;
    public bool Settings { get; private set; }
    public bool VerifyInstalled;
    public RepairAudit Audit { get; private set; }
    // The settings files of the player that this installation puts aside, for the question of the window. Their copies go into RepairAudit.BackupDir.
    public string[] PutAside { get; private set; } = new string[0];
    public bool Choice => Local != null && expectedRecipe != null;
    public long RequiredSpace { get; private set; }
    public string Here; // Additional source beside the running launcher, possibly outside the game.
    // Игрок ответил «Нет» на вопрос с настоящим размером скачивания: не ошибка и не остановка — окно просто возвращается к прежнему экрану.
    public const string DECLINED = "\u0001declined";
    // Сколько места ещё нужно: недокачанное + распаковка + копия модов в игру, когда прежней сборки нет (её снятие иначе освобождает примерно столько же)
    // + запас. Папка, оставшаяся от остановленной распаковки, перепишется целиком (судья B7, круг 2, R4). По списку файлов размер известен только после
    // сверки с прежними сборками: здесь запас, настоящая проверка места — в RunByManifest. [NOT-TESTED]
    // The same holds for a pack folder on the disk: Run counts its files one by one and leaves out those it can link.
    public long Need => Local != null || ByManifest && !Ready ? RESERVE
                                      : (Ready ? 0 : (Beside ? 0 : Total - Have) + Total) + (Installed ? 0 : Total) + RESERVE;
    public bool FreeKnown => Free != FREE_UNKNOWN;
    // Карта раскладки сборки KOMP лежит в корне папки сборки (план 84, «Как устроено», п. 4).
    string Manifest => Path.Combine(BundleDir, "catalog.json");
    string Marker => Path.Combine(BundleDir, "pack", ".krinik_unpacked");
    // Метка разложенной папки сборки: тег, размер и — у выпуска со списком файлов — дайджест этого списка. Перевыпуск под тем же номером с другими
    // файлами (2026-12-12 01:44: в 0.3.0 добавлен мод меню в «Исправленную ваниль») давал прежнюю метку, и лаунчер ставил сборку из старой папки
    // без скачивания: «архив 0.3.0 уже распакован — скачивание и распаковка пропущены». С дайджестом метка расходится, и сборка собирается по новому
    // списку: совпавшие файлы берутся из папки, скачиваются только изменённые. [NOT-TESTED]
    string MarkerText => Release.Tag + "|" + Total + (ManifestAsset != null ? "|" + ManifestAsset.Sha256 : "");
    bool Unpacked
    {
        get
        {
            try
            {
                return File.Exists(Manifest) && File.Exists(Marker)
                    && File.ReadAllText(Marker).Trim() == MarkerText && Feed.ParseVersion(Bundle.PackVersionIn(BundleDir)) == Release.Number;
            }
            catch (Exception ex) when (ex is IOException || ex is UnauthorizedAccessException) { return false; }
        }
    }

    // A surviving download marker allows recovery after the payload directory was removed.
    public static string LocalBundle(string here) =>
        (Directory.Exists(Path.Combine(here, "payload")) || File.Exists(Path.Combine(here, "pack", ".krinik_unpacked"))) &&
        File.Exists(Path.Combine(here, "catalog.json")) && Feed.ParseVersion(Bundle.PackVersionIn(here)) != null ?
            Path.GetFullPath(here).TrimEnd('\\') : null;

    public static BuildUpdate PrepareLocal(string gameDir, string here, string target, string language) =>
        PrepareLocalVoice(gameDir, here, target, language, null);

    public static BuildUpdate PrepareLocalVoice(string gameDir, string here, string target, string language, string voice)
    {
        var local = LocalBundle(here) ?? throw new InvalidDataException(Ui.T("setup.no.map"));
        return LocalChoice(KompPlanner.Load(local), gameDir, target, language, voice);
    }

    static BuildUpdate LocalChoice(KompPlanner planner, string gameDir, string target, string language, string voice)
    {
        var local = planner.BundleDir;
        var u = new BuildUpdate { GameDir = gameDir, Local = local, BundleDir = local, Target = target, Language = language, Voice = voice };
        // Earlier catalogues pair speech with text. Keep that resolved choice through installation.
        // [TESTED: 2026-12-20 · komp110_extension.py, legacy Fixed EN to RU and back]
        u.Voice = planner.Profile(target, language, voice).Voice;
        u.ReadFree();
        return u;
    }


    // A settings change stays on the installed recipe even when a newer release exists.
    public static BuildUpdate PrepareChoice(Feed.Answer feed, string fingerprint, string gameDir, string map, string here,
                                            string target, string language, string voice, bool settings)
    {
        // InstalledMap can match the receipt even after both marker and payload disappear.
        // Discover the remaining sources during planning. Run checks the receipt again.
        if (map == null) throw new InvalidDataException(Ui.T("setup.no.map"));
        var planner = KompPlanner.Load(map);
        var u = LocalChoice(planner, gameDir, target, language, voice);
        u.Here = here;
        u.Settings = settings;
        u.ExpectedGame = fingerprint;
        u.expectedRecipe = planner.RecipeId;
        var r = feed?.Builds.Find(x => x.VoiceChoices && x.Number == Feed.ParseVersion(planner.Release) &&
                                          !string.IsNullOrEmpty(fingerprint) && planner.MatchesRelease(x));
        if (r != null)
        {
            u.Release = r;
            u.Stem = Delta.Stem(r.Number);
            u.ManifestAsset = r.Assets.Find(a => a.Name == r.Inventory && Komp.IsDigest(a.Sha256) && a.Url.StartsWith("http", StringComparison.OrdinalIgnoreCase));
        }
        return u;
    }

    public static BuildUpdate Prepare(Feed.Release release, string gameDir, string here, out string why)
    {
        why = null;
        if (gameDir == null) { why = Ui.T("u.no.game"); return null; }
        if (release.Cumulative && !Delivery.Available(release)) { why = Ui.T("u.base.invalid"); return null; }
        if (Games.Never(gameDir)) { why = Ui.T("u.never"); return null; }
        var u = new BuildUpdate { Release = release, GameDir = Path.GetFullPath(gameDir).TrimEnd('\\') };
        foreach (var a in release.Assets)
        {
            var m = PART.Match(a.Name);
            if (!m.Success) continue;
            if (u.Stem == null) u.Stem = m.Groups["stem"].Value;
            if (m.Groups["stem"].Value == u.Stem) u.Parts.Add(a);
        }
        u.Parts.Sort((x, y) => string.CompareOrdinal(x.Name, y.Name));
        for (int i = 0; i < u.Parts.Count; i++)
            if (u.Parts[i].Name != $"{u.Stem}.zip.{i + 1:000}" || u.Parts[i].Sha256.Length == 0 || !u.Parts[i].Url.StartsWith("http", StringComparison.OrdinalIgnoreCase))
            { u.Stem = null; break; }
        // Список файлов выпуска — с дайджестом GitHub, иначе ему нельзя верить. Выпуск без частей архива (или с частями не по порядку) со списком
        // файлов годится: корень сборки — по номеру выпуска, как его режет make_release.sh. [NOT-TESTED]
        u.ManifestAsset = release.Assets.Find(a => a.Name == release.Inventory && Komp.IsDigest(a.Sha256) && a.Url.StartsWith("http", StringComparison.OrdinalIgnoreCase));
        if (release.HasInventory && (u.ManifestAsset == null || !Delivery.Available(release))) { why = Ui.F("u.delta.bad.list", release.Number); return null; }
        if (u.ManifestAsset != null) { u.Stem = Delta.Stem(release.Number); u.Parts.Clear(); }
        if (u.Stem == null || (u.Parts.Count == 0 && u.ManifestAsset == null)) { why = Ui.F("u.no.archive", release.Number); return null; }
        u.BundleDir = Path.Combine(u.GameDir, u.Stem);
        if (string.Equals(Path.GetFullPath(u.BundleDir).TrimEnd('\\'), Path.GetFullPath(here).TrimEnd('\\'), StringComparison.OrdinalIgnoreCase))
        { why = Ui.F("u.over.self", release.Number); return null; }
        // Все части выпуска рядом с лаунчером, каждая своего размера, — их скачал игрок: качать нечего (критерий 4).
        // Пустой список частей (выпуск только со списком файлов) — не «все части рядом»: TrueForAll пустого списка дал бы true.
        u.Beside = u.Parts.Count > 0 && u.Parts.TrueForAll(p => { var f = Path.Combine(here, p.Name); return File.Exists(f) && new FileInfo(f).Length == p.Size; });
        u.PartsDir = u.Beside ? Path.GetFullPath(here).TrimEnd('\\') : Path.Combine(Delta.DownloadRoot(u.GameDir), u.Stem + "_parts");
        foreach (var p in u.Parts)
        {
            u.Total += p.Size;
            var f = Path.Combine(u.PartsDir, p.Name);
            if (File.Exists(f)) u.Have += Math.Min(p.Size, new FileInfo(f).Length);
        }
        Bundle.Forget(u.BundleDir);
        u.Ready = !u.ByManifest && u.Unpacked;
        u.Here = Path.GetFullPath(here).TrimEnd('\\');
        // Выпуск без частей архива здесь всегда идёт по списку: список у него есть (выше), Beside требует частей, Have считает части (судья, круг 5, NIT 3:
        // прежняя проверка «список годится лишь для обновления» стала недостижимой).
        u.ReadFree();
        return u;
    }

    internal static long AvailableSpace(string path)
    {
        try { return new DriveInfo(Path.GetPathRoot(path)).AvailableFreeSpace; }
        catch (Exception ex) when (ex is ArgumentException || ex is IOException || ex is UnauthorizedAccessException)
        { MetalWindow.Log(ex.Message); return FREE_UNKNOWN; }
    }

    void ReadFree() => Free = AvailableSpace(GameDir);

    public long CacheSpace { get; private set; }

    // Downloads and the installation journal reside on the game volume. Expanded files and
    // immutable copies go to the bundle volume. A hard link cannot cross that boundary.
    // [TESTED: 2026-12-20 · CheckSpace, two drive roots and simulated low space]
    string CheckSpace(Delta.Plan plan, string destination, long gameBytes)
    {
        string gameDrive = Path.GetPathRoot(GameDir), cacheDrive = Path.GetPathRoot(destination);
        bool separate = !string.Equals(gameDrive, cacheDrive, StringComparison.OrdinalIgnoreCase);
        bool links = !separate && plan.Fetch.Count != 0 && Delta.LinksOn(destination);
        long cacheBytes = plan.CopyBytes + plan.RewriteBytes(links);
        CacheSpace = separate ? cacheBytes : 0;
        RequiredSpace = gameBytes + (separate ? 0 : cacheBytes);
        ReadFree();
        if (FreeKnown && Free < RequiredSpace)
            return Ui.F("box.space", gameDrive.TrimEnd('\\'), Ui.Size(RequiredSpace), Ui.Size(Free));
        if (CacheSpace > 0)
        {
            long available = AvailableSpace(destination);
            if (available != FREE_UNKNOWN && available < CacheSpace)
                return Ui.F("box.space", cacheDrive.TrimEnd('\\'), Ui.Size(CacheSpace), Ui.Size(available));
        }
        return null;
    }

    public static bool GameRunning()
    {
        foreach (var name in GAME_PROCESSES)
        {
            var ps = Process.GetProcessesByName(name);
            bool any = ps.Length > 0;
            foreach (var p in ps) p.Dispose();
            if (any) return true;
        }
        return false;
    }

    // Обрыв связи — не ошибка сборки: части сохраняются, окно предлагает «Продолжить скачивание». Переполненный диск — ошибка, о нём говорится.
    // Ответ сервера с кодом 4xx (403 — предел запросов, 404 — файла нет) — не обрыв: докачка его не исправит, и цикл «Продолжить скачивание» шёл бы
    // без конца (судья 2026-11-18, риск 11). 5xx — сбой на стороне сервера, его переживает повтор, как обрыв; так же 408 (сервер не дождался запроса)
    // и 429 (слишком много запросов): они проходят сами (судья 2026-11-18, круг 2, находка 8). 416 сюда не доходит: Feed.Download на него удаляет часть
    // и качает её целиком. [NOT-TESTED]
    static bool NetFailure(Exception ex)
    {
        if (!(ex is WebException w)) return false;
        if (w.Status != WebExceptionStatus.ProtocolError) return true;
        if (!(w.Response is HttpWebResponse r)) return false;
        int code = (int)r.StatusCode;
        return code >= 500 || code == 408 || code == 429;
    }

    // Работает в фоне. null — сборка стоит; иначе — текст для игрока. stoppable(false) — дальше остановить
    // нельзя: снятие и установка сборки идут до конца (судья: «Остановить» после распаковки ничего не останавливал). press — подпись кнопки, которую
    // игрок нажмёт ещё раз.
    // confirm — вопрос игроку с настоящим размером скачивания (байты, файлы) после сверки файлов; null — не спрашивать (первая установка).
    // confirm(bytes, files, whole): whole — вопрос о скачивании архива целиком (переход на части), иначе — о скачивании по списку файлов.
    public string Run(Job job, Func<bool> cancelled, Action<bool> stoppable, string press, Func<long, int, bool, bool> confirm = null)
    {
        string viaList = null;
        job.Version = Version;
        try
        {
            // До первой скачанной части: игра или окно установки, открытое этим лаунчером, — обновление не начинается (epic 55 B4, кейсы B8′, B9′).
            // Запретная папка (never.txt) сборку не получает ни из ленты, ни из архива рядом (судья 2026-11-18, находка 1).
            if (Games.Never(GameDir)) return Ui.T("u.never");
            Komp.CloseFailedStart(GameDir);
            if (GameRunning()) return Ui.F("u.game.running", press);
            if (Children.AnyAlive) return Ui.F("u.console", press);
            using var transfer = Local == null || ByManifest ? LockTransfer(GameDir) : null;
            if (File.Exists(Komp.At(GameDir, Komp.Pending))) return Ui.T("i.recover.first");
            var previous = KompPlanner.ReadJournal(GameDir);
            if (previous != null && Feed.ParseVersion(previous.Version) > Feed.ParseVersion(Version))
                return Ui.T("i.changed");
            if (Local == null) RecoverBundle(BundleDir);
            Started = true;
            // Прежняя причина остановки стирается только здесь, после отказов: стёртая до них (в RunJob), она пропадала и на отказе — игрок остановил
            // скачивание, запустил игру, нажал «Продолжить скачивание», и экран «Вы остановили скачивание» сменялся «не закончил скачивание» (судья
            // 2026-11-18, круг 2, находка 5). [NOT-TESTED]
            if (PartsDir != null && !Beside)
                try { File.Delete(Path.Combine(PartsDir, STOP_MARK)); } catch (Exception ex) when (ex is IOException || ex is UnauthorizedAccessException) { }
            if (Local != null)
            {
                var local = KompPlanner.Load(Local);
                if (expectedRecipe != null && !Komp.Matches(expectedRecipe, local.RecipeId)) return Ui.T("setup.no.map");
                if (Settings && !MatchesInstallation(local)) return Ui.T("setup.no.map");
                var payload = local.Payload(Target, Language, Voice).ToArray();
                var installed = KompPlanner.ReadJournal(GameDir);
                var verify = new HashSet<string>(StringComparer.Ordinal);
                if (VerifyInstalled)
                {
                    if (!Settings || installed == null || installed.Profile != Target || installed.Language != Language ||
                        (installed.Voice != null && installed.Voice != Voice) || confirm == null)
                        return Ui.T("i.changed");
                    Audit = local.Verify(GameDir, installed, job, cancelled);
                    if (Audit.Clean) return null;
                    payload = payload.Where(a => Audit.Files.ContainsKey(a.Path)).ToArray();
                    foreach (var entry in payload) verify.Add(entry.Sha256);
                    RequiredSpace = checked(Audit.StageBytes + Audit.BackupBytes + RESERVE);
                }
                else
                {
                    string refusal = Refusal(local, installed, job, cancelled);
                    if (refusal != null) return refusal;
                    RequiredSpace = KompPlanner.StagingBytes(GameDir, Local, payload, installed, verify) + RESERVE;
                }
                ReadFree();
                if (FreeKnown && Free < RequiredSpace)
                    return Ui.F("box.space", Path.GetPathRoot(GameDir).TrimEnd('\\'), Ui.Size(RequiredSpace), Ui.Size(Free));
                if (Choice)
                {
                    var sources = Delta.FromCatalog(local.Release, payload);
                    var reuse = Delta.MakePlan(sources, GameDir, Local, Here, job, cancelled, installed, verify);
                    if (reuse.Fetch.Count != 0 && ByManifest)
                    {
                        viaList = RunByManifest(job, cancelled, press, confirm, reuse);
                        if (viaList != null) return viaList;
                    }
                    else
                    {
                        string downloads = Delta.DownloadRoot(GameDir);
                        if (reuse.Fetch.Count != 0)
                        {
                            downloads = OfflineUnits(reuse, local, payload, cancelled);
                            if (downloads == null) return Ui.T("v.net.stop");
                        }
                        var lowSpace = CheckSpace(reuse, Local, RequiredSpace);
                        if (lowSpace != null) return lowSpace;
                        if (confirm != null && !confirm(0, 0, false)) return DECLINED;
                        if (reuse.Seed.Count != 0 || reuse.Fetch.Count != 0)
                            Delta.Assemble(reuse, null, Local, job, cancelled, press, downloads);
                    }
                }
            }
            else if (Ready)
                MetalWindow.Log($"архив {Release.Number} уже распакован в {BundleDir} — скачивание и распаковка пропущены");
            else if (ByManifest)
            {
                viaList = RunByManifest(job, cancelled, press, confirm);
                if (viaList != null) return viaList;
            }
            else
            {
                // Only an archive-only release may take this path. An invalid manifest must fail closed.
                if (!Beside)
                {
                    var last = Parts[Parts.Count - 1];
                    job.Enter(Job.Stage.Download, Have, Total);
                    bool? whole = null;
                    try { whole = Feed.HasZipEnd(last.Url, last.Size); }
                    catch (Exception ex) when (ex is WebException || ex is IOException) { MetalWindow.Log("хвост архива не прочитан: " + ex.Message); }
                    if (whole == false) return Ui.F("u.tail", Release.Number, last.Name);
                    MetalWindow.Log(whole == true ? "хвост архива проверен: последняя часть завершает архив" : "хвост архива не проверен: сервер не отдал кусок по Range");
                    Directory.CreateDirectory(PartsDir);
                }
                else
                {
                    job.Enter(Job.Stage.Verify, 0, Total);
                    MetalWindow.Log($"части выпуска {Release.Number} лежат рядом с лаунчером: {PartsDir} — скачивание пропущено");
                }
                var files = new List<string>();
                long before = 0;
                for (int i = 0; i < Parts.Count; i++)
                {
                    var p = Parts[i];
                    var file = Path.Combine(PartsDir, p.Name);
                    long at = before;
                    for (int attempt = 1; ; attempt++)
                    {
                        if (!Beside) Feed.Download(p.Url, file, p.Size, done => job.Set(at + done, Total), cancelled);
                        string sum = Feed.Sha256(file, Beside ? (Action<long>)(done => job.Set(at + done, Total)) : null, cancelled);
                        if (sum == p.Sha256) break;
                        if (Beside) return Ui.F("u.beside.bad", p.Name, Release.Number);
                        File.Delete(file);
                        MetalWindow.Log($"{p.Name}: контрольная сумма не совпала, попытка {attempt}");
                        if (attempt == 2) return Ui.F("u.twice", p.Name, press);
                    }
                    before += p.Size;
                    job.Set(before, Total);
                    files.Add(file);
                }
                Unpack(files, job, cancelled);
                // Сборка встала частями после негодного списка: папки .staging этой версии и прежних попыток больше не нужны (судья 2026-11-21, круг 2). [NOT-TESTED]
            }
            // Вместо установщика PowerShell Conan — карта раскладки KOMP в корне папки сборки (catalog.json, план 84 «Как устроено» п. 4).
            if (!File.Exists(Manifest)) return Ui.F("u.no.installer", BundleDir);
            var planner = KompPlanner.Load(BundleDir);
            // Сборка обязана быть той версией, что в метке выпуска: иначе лаунчер снова увидит «новую» сборку и обновление пойдёт по кругу.
            if (expectedRecipe != null && !Komp.Matches(expectedRecipe, planner.RecipeId)) return Ui.T("setup.no.map");
            if (Settings && !MatchesInstallation(planner)) return Ui.T("setup.no.map");
            string inside = planner.Release ?? "";
            if (Release != null && !planner.MatchesRelease(Release)) return Ui.F("u.delta.bad.list", Release.Number);
            if (Release != null && Feed.ParseVersion(inside) != Release.Number) return Ui.F("u.wrong.version", Release.Number, inside);
            // Последние отказы — ДО удаления частей: отказ «игра запущена» или «Отменить» после стёртых частей лгал бы «скачанное сохранено» (судья
            // 2026-11-17, epic 55 B7 п. 2). Синхронно и с последней проверкой: нажатое в этот миг «Отменить» не пропадает перед снятием сборки (судья, круг 2).
            if (GameRunning()) return Release != null ? Ui.F("u.game.running.ready", press, Release.Number) : Ui.F("u.game.running", press);
            stoppable(false);
            if (cancelled()) throw new OperationCanceledException();
            // Распакованная и узнанная сборка — скачанные части больше не нужны: удаляем до установки (пик места меньше на весь архив; план 54
            // «smaller» п. 2, epic 55 B5). Части рядом с лаунчером — файлы игрока, их лаунчер не трогает.
            if (Local == null && !Beside) DeleteParts();
            // Раскладка по карте одной транзакцией (KrinikOblivionInstall.cs): прерванная прошлая раскладка сначала откатывается; вариант и язык — выбор
            // игрока, при обновлении — из журнала поставленной сборки; заменённые файлы чистой игры уходят в .komp\originals, журнал — .komp\installation.json.
            var install = new KompInstall(planner);
            var state = planner.Inspect(GameDir);
            if (state.Status == "interrupted") { MetalWindow.Log("прерванная раскладка: откат"); state = install.Recover(state); }
            if (ExpectedGame != null && !Komp.Matches(ExpectedGame, state.Fingerprint) ||
                (previous == null) != (state.Installed == null) ||
                previous != null && Komp.WriteInstalled(previous) != Komp.WriteInstalled(state.Installed))
                return Ui.T("i.changed");
            if (state.Status == "unsupported") return Ui.T("u.unsupported");
            if (state.Status == "incomplete" && state.Installed == null) return Ui.T("i.bad.receipt");
            string target = Target ?? state.Installed?.Profile ?? "full", lang = Language ?? state.Installed?.Language ?? (Ui.Current == Ui.Lang.Ru ? "ru" : "en");
            var requestedVoice = Voice ?? (Language == null ? state.Installed?.Voice : null);
            job.Enter(Job.Stage.Install);
            job.ModsDone = job.ModsTotal = 0;
            var clock = Stopwatch.StartNew();
            var plan = install.InstallChoice(state, target, lang, requestedVoice,
                (d, t) => { job.ModsTotal = t; job.ModsDone = d; }, Audit);
            if (!plan.Applicable)
            {
                var c = plan.Operations.First(o => o.Kind == "conflict");
                MetalWindow.Log("раскладка невозможна: " + c.Path + " — " + c.Reason);
                return Ui.F("u.conflict", c.Path, c.Reason);
            }
            Voice = plan.Voice;
            MetalWindow.Log($"сборка {Version} ({target} {lang}) разложена из {BundleDir} за {clock.ElapsedMilliseconds} мс: операций {plan.Operations.Length}");
            return null;
        }
        catch (OperationCanceledException) { Stop = "user"; MetalWindow.Log("обновление остановлено игроком"); return Ui.T(Installed ? "u.stopped" : "u.stopped.install"); }
        catch (Exception ex) when (NetFailure(ex)) { Feed.CloseResponse(ex); Stop = "net"; MetalWindow.Log("связь оборвалась, скачанное сохранено: " + ex.Message); return Ui.T("v.net.stop"); }
        catch (Exception ex)
        {
            Feed.CloseResponse(ex);
            MetalWindow.Log("обновление сборки: " + ex);
            return Ui.F("u.failed", ex.Message);
        }
    }

    // A hand-unpacked bundle may have no marker. Keep the approved transfer source with
    // the downloads so a restart after the last response can unpack without the feed.
    // [TESTED: 2026-12-20 · komp110_extension.py, offline ZIP extraction without a marker]
    string SourcePin => Path.Combine(Delta.DownloadRoot(GameDir), expectedRecipe + ".source");

    void PinSource()
    {
        var file = SourcePin;
        if (File.Exists(file) && File.ReadAllText(file) == MarkerText) return;
        File.WriteAllText(file + ".tmp", MarkerText);
        if (File.Exists(file)) File.Replace(file + ".tmp", file, null);
        else File.Move(file + ".tmp", file);
    }

    string OfflineUnits(Delta.Plan plan, KompPlanner planner, KompArtifact[] payload, Func<bool> cancelled)
    {
        string pin = File.Exists(SourcePin) ? SourcePin : Marker;
        if (!File.Exists(pin)) return null;
        var fields = File.ReadAllText(pin).Trim().Split('|');
        if (fields.Length < 3 || !Komp.IsDigest(fields[2])) return null;
        string folder = Path.Combine(Delta.DownloadRoot(GameDir), fields[2]);
        string file = Path.Combine(folder, Delta.MANIFEST);
        if (!File.Exists(file) || !Komp.Matches(Feed.Sha256(file, null, cancelled), fields[2])) return null;
        var manifest = Delta.Parse(File.ReadAllText(file, Encoding.UTF8));
        if (manifest.Tag != fields[0] || manifest.Version != planner.Release) return null;
        var selected = Delta.Select(manifest, payload);
        if (!Komp.Matches(selected.Files[0].Sha256, planner.RecipeId)) return null;
        plan.Bind(selected);
        foreach (var u in plan.Units.Values)
        {
            if (!Delta.SafeUnitName(u.Asset)) return null;
            var part = new FileInfo(Path.Combine(folder, u.Asset));
            if (!part.Exists || part.Length != u.Size || Feed.Sha256(part.FullName, null, cancelled) != u.Sha256) return null;
        }
        return folder;
    }

    // Said before the question and before the first byte: a file the installer would refuse, by its name and with the way out. It also learns which
    // settings of the player will be put aside. null: nothing stands in the way as far as sizes and times tell.
    // [TESTED: 2026-12-24 · KUMM komp_updates_install.py, U20 to U24, komp056_window.py, N1 and N3]
    string Refusal(KompPlanner planner, KompInstalled saved, Job job, Func<bool> cancelled)
    {
        int read = 0;
        var clock = Stopwatch.StartNew();
        string Read(string file)
        {
            read++;
            long size = new FileInfo(file).Length;
            job.Enter(Job.Stage.Verify, 0, size);
            return Feed.Sha256(file, done => job.Set(done, size), cancelled);
        }
        var plan = planner.Foresee(GameDir, saved, Target, Language, Voice, Read);
        PutAside = plan.Where(o => o.Seen != null && o.Kind != "own").Select(o => o.Path).ToArray();
        MetalWindow.Log($"look before the download: {plan.Length} files in {clock.ElapsedMilliseconds} ms, read {read}, put aside {PutAside.Length}, " +
                        $"kept {plan.Count(o => o.Kind == "own")}");
        var conflict = plan.FirstOrDefault(o => o.Kind == "conflict");
        if (conflict == null) return null;
        MetalWindow.Log("раскладка невозможна, скачивание не начато: " + conflict.Path + " — " + conflict.Reason);
        return Ui.F("u.conflict", conflict.Path, conflict.Reason);
    }

    bool MatchesInstallation(KompPlanner planner)
    {
        var saved = KompPlanner.ReadJournal(GameDir);
        return saved != null && saved.Version == planner.Release &&
               (!Komp.IsDigest(saved.RecipeId) || Komp.Matches(saved.RecipeId, planner.RecipeId));
    }

    string RunByManifest(Job job, Func<bool> cancelled, string press, Func<long, int, bool, bool> confirm, Delta.Plan reuse = null)
    {
        string staging = Komp.At(GameDir, ".komp/downloads/" + Stem + Delta.STAGING), dl = Path.Combine(staging, Delta.DL), file = Path.Combine(dl, Delta.MANIFEST);
        bool selective = Release.VoiceChoices;
        if (selective)
        {
            if (!Komp.IsDigest(ManifestAsset.Sha256)) return Ui.F("u.delta.bad.list", Release.Number);
            dl = Path.Combine(Delta.DownloadRoot(GameDir), ManifestAsset.Sha256);
            file = Path.Combine(dl, Delta.MANIFEST);
        }
        Directory.CreateDirectory(dl);
        if (selective && Release.CheckedInventory != null && !File.Exists(file))
            File.WriteAllBytes(file, Release.CheckedInventory);
        try
        {
            for (int attempt = 1; ; attempt++)
            {
                if (selective && File.Exists(file) && Feed.Sha256(file, null, cancelled) == ManifestAsset.Sha256) break;
                if (File.Exists(file)) File.Delete(file);
                job.Enter(Job.Stage.Download, 0, ManifestAsset.Size);
                Feed.Download(ManifestAsset.Url, file, ManifestAsset.Size, d => job.Set(d, ManifestAsset.Size), cancelled);
                if (Feed.Sha256(file, null, cancelled) == ManifestAsset.Sha256) break;
                MetalWindow.Log($"{Delta.MANIFEST}: контрольная сумма не совпала, попытка {attempt}");
                // Список, дважды не сошедшийся с дайджестом, — тот же случай, что ассет: при частях архива — части (судья, круг 3, RISK 2).
                if (attempt == 2) return Unusable(staging, dl, file, Ui.F("u.delta.twice", Delta.MANIFEST, press));
            }
        }
        catch (WebException ex) when (!NetFailure(ex)) { Feed.CloseResponse(ex); return Unusable(staging, dl, file, Ui.F("u.failed", ex.Message)); }
        Delta.Manifest m = null;
        string bad = null;
        try { m = Delta.Parse(File.ReadAllText(file, Encoding.UTF8)); }
        catch (Delta.UnsupportedOperations) { return Unusable(staging, dl, file, Ui.T("u.operations")); }
        catch (Exception ex) when (ex is InvalidDataException || ex is ArgumentException || ex is InvalidOperationException || ex is FormatException
                                   || ex is OverflowException || ex is InvalidCastException)
        { MetalWindow.Log("список файлов выпуска не прочитан: " + ex.Message); bad = Ui.F("u.delta.bad.list", Release.Number); }
        if (bad == null && !string.Equals(m.Root, Stem, StringComparison.OrdinalIgnoreCase)) bad = Ui.F("u.delta.root", Release.Number, m.Root);
        if (bad == null && Feed.ParseVersion(m.Version) != Release.Number) bad = Ui.F("u.wrong.version", Release.Number, m.Version);
        if (bad != null) return Unusable(staging, dl, file, bad);
        // Resolve once, after authenticating the target manifest. The same origins
        // must serve the catalog, the estimate and every subsequent transfer.
        Feed.Release sources;
        try { sources = Delivery.Resolve(Release, m); }
        catch (Delivery.SourceGone ex) { return ex.Message; }
        // Папка этой версии без метки «распаковано целиком» (попытка по архиву) — тоже прежняя сборка: её годные файлы сверка возьмёт ссылками, а сама
        // папка уходит только после сборки .staging, не до вопроса игроку (судья, R6). [NOT-TESTED]
        KompInstalled saved = null;
        long installBytes = Installed ? 0 : m.Total;
        var verify = new HashSet<string>(StringComparer.Ordinal);
        bool extend = false;
        if (selective)
        {
            if (m.Tag != Release.Tag) return Ui.F("u.delta.bad.list", Release.Number);
            var meta = Delta.Select(m, Array.Empty<KompArtifact>());
            var recipe = meta.Files[0];
            if (expectedRecipe != null && !Komp.Matches(expectedRecipe, recipe.Sha256)) return Ui.T("setup.no.map");
            expectedRecipe = recipe.Sha256;
            extend = File.Exists(Manifest) && Feed.Sha256(Manifest, null, cancelled) == recipe.Sha256;
            if (Local != null && !extend) return Ui.T("setup.no.map");
            if (extend) staging = BundleDir;
            else
            {
                Directory.CreateDirectory(staging);
                var bootstrap = Delta.MakePlan(meta, GameDir, staging, Here, job, cancelled,
                                               verify: new HashSet<string>(StringComparer.Ordinal) { recipe.Sha256 });
                var invalid = Delta.UnfitAsset(bootstrap, sources);
                if (invalid != null) return invalid;
                Delta.Assemble(bootstrap, sources, staging, job, cancelled, press, dl);
            }
            var catalogue = KompPlanner.Load(staging);
            m.CheckRecipe(catalogue);
            if (!catalogue.MatchesRelease(Release) || !Komp.Matches(catalogue.RecipeId, expectedRecipe) || Feed.ParseVersion(catalogue.Release) != Release.Number)
                return Ui.F("u.delta.bad.list", Release.Number);
            var current = catalogue.Inspect(GameDir, startup: true);
            if (current.Status == "interrupted") current = new KompInstall(catalogue).Recover(current);
            if (current.Status == "unsupported" || current.Status == "invalid") return Ui.T("u.unsupported");
            if (current.Status == "incomplete" && current.Installed == null) return Ui.T("i.bad.receipt");
            saved = current.Installed;
            Target = Target ?? saved?.Profile ?? "full";
            if (Language == null) Voice = Voice ?? saved?.Voice;
            Language = Language ?? saved?.Language ?? (Ui.Current == Ui.Lang.Ru ? "ru" : "en");
            string refusal = Local == null ? Refusal(catalogue, saved, job, cancelled) : null;   // Run has asked already for a pack folder on the disk.
            if (refusal != null) return refusal;
            var payload = catalogue.Payload(Target, Language, Voice).ToArray();
            if (Audit != null) payload = payload.Where(a => Audit.Files.ContainsKey(a.Path)).ToArray();
            m = Delta.Select(m, payload);
            installBytes = Audit == null ? KompPlanner.StagingBytes(GameDir, staging, payload, saved, verify) :
                checked(Audit.StageBytes + Audit.BackupBytes);
        }
        if (reuse != null) reuse.Bind(m);
        var plan = reuse ?? Delta.MakePlan(m, GameDir, staging, Here, job, cancelled, saved, verify);
        // Каждый ассет плана — до вопроса и до первого скачивания: есть в выпуске, того же размера, его дайджест GitHub равен хешу списка. Иначе ни одно
        // скачивание не сойдётся, а сверка внутри цикла скачивания тратила всё, что скачано до этого ассета, и второй вопрос игроку (судья, круг 4, находка 2).
        string unfit = Delta.UnfitAsset(plan, sources);
        if (unfit != null) return selective ? unfit : Unusable(staging, dl, file, unfit);
        // Charge partial units by remaining bytes. Revalidate complete units before discounting them.
        long have = 0;
        foreach (var u in plan.Units.Values)
        {
            var f = new FileInfo(Path.Combine(dl, u.Asset));
            if (!f.Exists) continue;
            // A complete but corrupt unit cannot reduce the offer or trigger an unconfirmed replacement.
            if (f.Length > u.Size || (f.Length == u.Size && Feed.Sha256(f.FullName, null, cancelled) != u.Sha256))
                f.Delete();
            else have += f.Length;
        }
        var lowSpace = CheckSpace(plan, staging, plan.Bytes - have + installBytes + RESERVE);
        MetalWindow.Log($"space: game {RequiredSpace}, separate cache {CacheSpace}, download {plan.Bytes - have}, install {installBytes}, copies {plan.CopyBytes}");
        if (lowSpace != null) { if (!selective) Tidy(staging, dl, file); return lowSpace; }
        // An update or a selected profile also needs confirmation with a completely local payload.
        bool ask = selective || Installed || plan.Fetch.Count > 0;
        if (confirm != null && ask && !confirm(plan.Bytes - have, plan.Fetch.Count, false))
        {
            if (!selective) Tidy(staging, dl, file);
            MetalWindow.Log("игрок отказался от обновления после сверки файлов");
            return DECLINED;
        }
        // If a server restarts a partial transfer or a hash retry needs another copy,
        // ask again with the revised transfer total before writing the replacement.
        // [TESTED: 2026-12-20 · komp110_extension.py, revised offers for HTTP 200 and 416]
        long approved = plan.Bytes - have;
        void Restart(long extra)
        {
            approved += extra;
            if (selective && confirm != null && !confirm(approved, plan.Fetch.Count, false))
                throw new OperationCanceledException();
        }
        if (selective) PinSource();
        try { Delta.Assemble(plan, sources, staging, job, cancelled, press, selective ? dl : null, Restart); }
        catch (Delta.Mismatch ex) { return selective ? ex.Message : Unusable(staging, dl, file, ex.Message); }
        catch (WebException ex) when (!NetFailure(ex))
        {
            Feed.CloseResponse(ex);
            var reason = Ui.F("u.failed", ex.Message);
            return selective ? reason : Unusable(staging, dl, file, reason);
        }
        if (extend)
        {
            if (Local == null && !File.Exists(Marker))
            {
                Directory.CreateDirectory(Path.GetDirectoryName(Marker));
                File.WriteAllText(Marker, MarkerText + "|selected");
            }
            return null;
        }
        string marker = Path.Combine(staging, "pack", ".krinik_unpacked");
        Directory.CreateDirectory(Path.GetDirectoryName(marker));
        File.WriteAllText(marker, MarkerText + (selective ? "|selected" : ""));
        CommitBundle(staging, BundleDir);
        Delta.ForgetOtherStaging(GameDir, staging);
        Bundle.Forget(BundleDir);
        MetalWindow.Log($"сборка {Release.Number} собрана по списку файлов в {BundleDir}: скачано {Ui.Size(plan.Bytes)}");
        return null;
    }

    // A published inventory cannot be bypassed by retrying the same release as a ZIP.
    string Unusable(string staging, string dl, string file, string why)
    {
        Tidy(staging, dl, file);
        return why;
    }

    static void Tidy(string staging, string dl, string file)
    {
        try
        {
            if (File.Exists(file)) File.Delete(file);
            if (Directory.Exists(dl) && Directory.GetFileSystemEntries(dl).Length == 0) Directory.Delete(dl);
            if (Directory.Exists(staging) && Directory.GetFileSystemEntries(staging).Length == 0) Directory.Delete(staging);
        }
        catch (Exception ex) when (ex is IOException || ex is UnauthorizedAccessException) { MetalWindow.Log("папка обновления не убрана: " + ex.Message); }
    }

    // Уборка частей — не условие успеха (судья 2026-11-17). Все части выпуска по именам: после пропущенной загрузки (Ready) в папке могут лежать
    // части прошлой попытки.
    void DeleteParts()
    {
        if (!Directory.Exists(PartsDir)) return;
        foreach (var p in Parts)
        {
            var f = Path.Combine(PartsDir, p.Name);
            try { if (File.Exists(f)) File.Delete(f); } catch (Exception ex) when (ex is IOException || ex is UnauthorizedAccessException) { MetalWindow.Log("часть не удалилась: " + ex.Message); }
        }
        try { Directory.Delete(PartsDir); } catch (Exception ex) when (ex is IOException || ex is UnauthorizedAccessException) { MetalWindow.Log("папка частей осталась: " + ex.Message); }
    }

    // Части — один zip, разрезанный по байтам (make_volumes.sh): читаем их одним потоком, без склеенной копии на диске. Метка «распаковано целиком» —
    // pack\.krinik_unpacked: удаляется первой и пишется последней (судья B7, круг 2, R2). [NOT-TESTED]
    internal static FileStream LockTransfer(string gameDir)
    {
        string path = Komp.At(gameDir, ".komp/downloads/operation.lock");
        Directory.CreateDirectory(Path.GetDirectoryName(path));
        return new FileStream(path, FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None, 1, FileOptions.DeleteOnClose);
    }

    static string PendingSwap(string target) => Komp.At(Path.GetDirectoryName(target),
        ".komp/downloads/" + Path.GetFileName(target) + ".pending");

    // Resume an interrupted directory switch before retrying this release. The journal
    // stores a random suffix only. Never read a path to move from the journal.
    internal static void RecoverBundle(string target)
    {
        string journal = PendingSwap(target);
        if (!File.Exists(journal)) return;
        if (!Directory.Exists(target))
        {
            if (!Guid.TryParseExact(File.ReadAllText(journal), "N", out var suffix))
                throw new InvalidDataException(Ui.T("i.undo.bad"));
            string previous = target + ".previous-" + suffix.ToString("N");
            Delta.MoveDir(previous, target);
            Bundle.Forget(target);
        }
        File.Delete(journal);
    }

    // A folder matching a release name can contain a player's own files.
    // Preserve it beside the new bundle. Hold the transfer lock for the entire job.
    internal static void CommitBundle(string staged, string target)
    {
        RecoverBundle(target);
        string journal = null;
        if (Directory.Exists(target))
        {
            string suffix = Guid.NewGuid().ToString("N");
            journal = PendingSwap(target);
            Directory.CreateDirectory(Path.GetDirectoryName(journal));
            using (var stream = new FileStream(journal, FileMode.CreateNew, FileAccess.Write, FileShare.None))
            {
                byte[] bytes = Encoding.ASCII.GetBytes(suffix);
                stream.Write(bytes, 0, bytes.Length);
                stream.Flush(true);
            }
            string previous = target + ".previous-" + suffix;
            Delta.MoveDir(target, previous);
            MetalWindow.Log("прежняя папка сохранена: " + previous);
        }
        try { Delta.MoveDir(staged, target); }
        catch
        {
            if (journal != null) RecoverBundle(target);
            throw;
        }
        Bundle.Forget(target);
        if (journal != null) File.Delete(journal);
    }

    void Unpack(List<string> parts, Job job, Func<bool> cancelled)
    {
        var temp = Path.Combine(Delta.DownloadRoot(GameDir), "unpack-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(temp);
        try
        {
            string staged = Path.Combine(temp, Stem);
            Extract(parts, job, cancelled, temp, staged);
            if (!File.Exists(Path.Combine(staged, "catalog.json"))) throw new InvalidDataException(Ui.F("u.no.installer", staged));
            CommitBundle(staged, BundleDir);
        }
        finally
        {
            try { Delta.DeleteDir(temp); }
            catch (Exception ex) when (ex is IOException || ex is UnauthorizedAccessException)
            { MetalWindow.Log("временная папка распаковки осталась: " + ex.Message); }
        }
    }

    void Extract(List<string> parts, Job job, Func<bool> cancelled, string temp, string staged)
    {
        string root = Path.GetFullPath(staged).TrimEnd('\\') + "\\", manifest = Path.Combine(staged, "catalog.json"), marker = Path.Combine(staged, "pack", ".krinik_unpacked");
        if (File.Exists(marker)) File.Delete(marker);
        if (File.Exists(manifest)) File.Delete(manifest);
        using (var all = new ConcatStream(parts))
        using (var zip = new ZipArchive(all, ZipArchiveMode.Read))
        {
            long total = 0, done = 0;
            foreach (var e in zip.Entries) total += e.Length;
            job.Enter(Job.Stage.Unpack, 0, total);
            var buf = new byte[1 << 20];
            ZipArchiveEntry last = null;
            Action<ZipArchiveEntry, string> write = (e, target) =>
            {
                Directory.CreateDirectory(Path.GetDirectoryName(target));
                // Удалить, потом создать: файл сборки, собранной по списку файлов, может быть жёсткой ссылкой на файл прежней сборки, и запись поверх
                // (FileMode.Create усекает тот же файл) изменила бы и прежнюю сборку (судья 2026-11-21, R3). [NOT-TESTED]
                if (File.Exists(target)) File.Delete(target);
                using (var src = e.Open())
                using (var dst = new FileStream(target, FileMode.Create, FileAccess.Write, FileShare.None, buf.Length))
                {
                    int n;
                    while ((n = src.Read(buf, 0, buf.Length)) > 0)
                    {
                        if (cancelled()) throw new OperationCanceledException();
                        dst.Write(buf, 0, n);
                        done += n;
                        job.Set(done, total);
                    }
                }
            };
            foreach (var e in zip.Entries)
            {
                // Всё в архиве — внутри его папки сборки: путь наружу (..\) — испорченный архив, распаковка встаёт.
                string target = Path.GetFullPath(Path.Combine(temp, e.FullName.Replace('/', '\\')));
                if (!(target.TrimEnd('\\') + "\\").StartsWith(root, StringComparison.OrdinalIgnoreCase))
                    throw new InvalidDataException(Ui.F("u.bad.path", e.FullName));   // текст игроку — через u.failed, на языке окна (судья 2026-11-18)
                if (e.FullName.EndsWith("/")) { Directory.CreateDirectory(target); continue; }
                if (string.Equals(target, manifest, StringComparison.OrdinalIgnoreCase)) { last = e; continue; }
                write(e, target);
            }
            if (last != null) write(last, manifest);
        }
        Directory.CreateDirectory(Path.GetDirectoryName(marker));
        File.WriteAllText(marker, MarkerText);
    }

}

// Части архива одним потоком только для чтения: ZipArchive нужен поток с переходом по месту (каталог zip лежит в конце последней части).
sealed class ConcatStream : Stream
{
    readonly FileStream[] files;
    readonly long[] starts;
    readonly long length;
    long position;

    public ConcatStream(IList<string> paths)
    {
        files = new FileStream[paths.Count];
        starts = new long[paths.Count];
        try
        {
            for (int i = 0; i < paths.Count; i++)
            {
                files[i] = new FileStream(paths[i], FileMode.Open, FileAccess.Read, FileShare.Read, 1 << 16);
                starts[i] = length;
                length += files[i].Length;
            }
        }
        catch { Dispose(true); throw; }
    }

    public override bool CanRead => true;
    public override bool CanSeek => true;
    public override bool CanWrite => false;
    public override long Length => length;
    public override long Position { get => position; set => position = value; }

    public override int Read(byte[] buffer, int offset, int count)
    {
        if (position >= length || count <= 0) return 0;
        int i = files.Length - 1;
        while (i > 0 && starts[i] > position) i--;
        var f = files[i];
        long inside = position - starts[i];
        f.Position = inside;
        int n = f.Read(buffer, offset, (int)Math.Min(count, f.Length - inside));
        position += n;
        return n;
    }

    public override long Seek(long offset, SeekOrigin origin)
    {
        position = origin == SeekOrigin.Begin ? offset : origin == SeekOrigin.Current ? position + offset : length + offset;
        if (position < 0) throw new IOException(Ui.T("u.bad.archive"));
        return position;
    }

    public override void Flush() { }
    public override void SetLength(long value) => throw new NotSupportedException();
    public override void Write(byte[] buffer, int offset, int count) => throw new NotSupportedException();

    protected override void Dispose(bool disposing)
    {
        if (disposing) foreach (var f in files) f?.Dispose();
        base.Dispose(disposing);
    }
}
