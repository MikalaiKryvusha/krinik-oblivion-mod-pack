// KrinikOblivionGames — где на компьютере лежит Oblivion Remastered, какой он версии и что в нём стоит. Перенесено из лаунчера Conan
// (KrinikConanGames.cs, KUMM plans/57 phase 2) по плану 84, шаг 3: порядок поиска тот же — папка лаунчера и три уровня выше → папка, выбранная игроком
// раньше (State) → Steam (реестр, оба libraryfolders.vdf, appmanifest_2623190.acf) → на каждом несъёмном диске X:\Games и стандартные папки → обход
// диска на 4 уровня в пределах 15 с. Копия игры — папка, где лежат OblivionRemastered.exe и
// OblivionRemastered\Binaries\Win64\OblivionRemastered-Win64-Shipping.exe.
// The runtime string is embedded in the game's read-only data, even without a Windows
// version resource. Keep the SHA-256 for identity and known versions across releases.
// Стенд подменяет диски (KRINIK_LAUNCHER_SEARCH_ROOTS) и папку Steam (KRINIK_LAUNCHER_STEAM). У игрока этих переменных нет. [NOT-TESTED]
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Text;
using System.Text.RegularExpressions;
using Microsoft.Win32;

// Своя папка лаунчера: %LOCALAPPDATA%\KrinikOblivionLauncher (её не чистит «Очистка диска»; судья epic 55 B8, круг 3, R4). Стенд подменяет её
// переменной KRINIK_LAUNCHER_STATE_DIR и не трогает папки владельца (EXP-0560). Ошибка папки — лаунчер работает без памяти, а не падает.
static class State
{
    public static string Dir()
    {
        var dir = Environment.GetEnvironmentVariable("KRINIK_LAUNCHER_STATE_DIR");
        if (string.IsNullOrEmpty(dir)) dir = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "KrinikOblivionLauncher");
        Directory.CreateDirectory(dir);
        return dir;
    }

    public static string Read(string name)
    {
        try { var f = Path.Combine(Dir(), name); return File.Exists(f) ? File.ReadAllText(f, Encoding.UTF8).Trim() : null; }
        catch (Exception ex) when (ex is IOException || ex is UnauthorizedAccessException || ex is NotSupportedException || ex is ArgumentException) { return null; }
    }

    public static void Write(string name, string text)
    {
        try { File.WriteAllText(Path.Combine(Dir(), name), text, new UTF8Encoding(false)); }
        catch (Exception ex) when (ex is IOException || ex is UnauthorizedAccessException || ex is NotSupportedException || ex is ArgumentException)
        { MetalWindow.Log("папка состояния лаунчера: " + name + " не записан: " + ex.Message); }
    }
}

enum CopyKind { Clean, Krinik, OtherMods, Interrupted, InvalidJournal }

sealed class GameCopy
{
    public string Dir;              // полный путь без «\» в конце
    public string Fingerprint;      // SHA-256 исполняемого файла игры; null — не прочитан
    public CopyKind Kind;
    public string BuildVersion;     // стоит сборка Krinik — её версия, если её папка лежит в игре; иначе null
    // Игра, ДЛЯ КОТОРОЙ собрана поставленная сборка: launcher.gameVersion манифеста её папки Krinik_* в игре; null — манифест его не называет. Шапка
    // берёт номер игры отсюда, а не у найденной копии (судья 2026-11-18, круг 2, находка 3: Funcom обновил игру до 3.2.0 — шапка складывалась в
    // «0.9.1 для 3.2.0», хотя 0.9.1 собрана для 3.1.1). [NOT-TESTED]
    public string BuildGame;
    public bool GameImage;
    public string Version => Games.VersionOf(Fingerprint);
    public string Exe => Path.Combine(Dir, Games.GAME_EXE);
}

static class Games
{
    public const string GAME_EXE = "OblivionRemastered.exe";
    const string SHIPPING = @"OblivionRemastered\Binaries\Win64\OblivionRemastered-Win64-Shipping.exe";
    const string STEAM_APP = "2623190";
    // Лаунчер распакован в игру или в папку сборки внутри неё (руководство: «распакуйте архив в папку игры»): столько уровней вверх.
    const int UP_LEVELS = 3;
    const int WALK_DEPTH = 4, WALK_BUDGET_MS = 15000;
    const int STEAM_FULLY_INSTALLED = 4;
    const string CHOSEN_FILE = "game.txt";
    const string ROOTS_VARIABLE = "KRINIK_LAUNCHER_SEARCH_ROOTS", STEAM_VARIABLE = "KRINIK_LAUNCHER_STEAM";

    // Отпечаток исполняемого файла игры → версия игры. Источник — каталог KOMP 0.1.0 (executableSha256, gameVersion 1.512.105.0, build 237883) и
    // журнал стенда разработчика (launch.fingerprint, 2026-12-11 19:58). Новые версии лаунчер узнаёт из выпусков на GitHub (метка krinik-game в тексте
    // выпуска, Feed.Parse) — Learn.
    static readonly Dictionary<string, string> known = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase)
    {
        { "bb14a12bc70888904c026126efa143b97411f064e04577157a13c12e4110b8a0", "1.512.105.0" }
    };

    public static void Learn(string fingerprint, string version) { if (!string.IsNullOrEmpty(fingerprint) && !string.IsNullOrEmpty(version)) lock (known) known[fingerprint] = version; }
    public static string VersionOf(string fingerprint) { lock (known) return fingerprint != null && known.TryGetValue(fingerprint, out var v) ? v : null; }

    // Ход поиска для полосы окна: фон пишет, окно читает по таймеру.
    public sealed class Progress { public volatile int DrivesDone, DrivesTotal; public volatile string Drive = ""; public volatile bool SteamPending; }

    const string FINGERPRINTS_FILE = "fingerprints.txt";

    // Отпечаток игры: SHA-256 исполняемого файла (160 МБ, ≈ 0,3 с через SHA256Cng). Describe зовётся на каждом Refresh окна, поэтому отпечаток
    // запоминается по (путь, размер, время записи) в памяти и в папке состояния (fingerprints.txt: строка «ключ|отпечаток»); прочитанный файл другого
    // размера или времени — пересчёт. Эффективность: один хеш на копию игры за всю жизнь её исполняемого файла. [NOT-TESTED]
    static string FingerprintKey(string shipping)
    {
        try
        {
            var fi = new FileInfo(shipping);
            return fi.Exists ? shipping.ToLowerInvariant() + "|" + fi.Length + "|" + fi.LastWriteTimeUtc.Ticks : null;
        }
        catch (Exception ex) when (ex is IOException || ex is UnauthorizedAccessException) { return null; }
    }

    internal static bool HasCachedFingerprint(string dir, string expected)
    {
        var key = FingerprintKey(Path.Combine(dir, SHIPPING));
        lock (scanned) return key != null && scanned.TryGetValue(key, out var digest) && Komp.Matches(expected, digest);
    }

    public static string ReadFingerprint(string dir)
    {
        var shipping = Path.Combine(dir, SHIPPING);
        string key = FingerprintKey(shipping);
        if (key == null) return null;
        lock (scanned)
        {
            if (scanned.Count == 0) LoadFingerprints();
            if (scanned.TryGetValue(key, out var known)) return known;
        }
        string found;
        try { found = Feed.Sha256(shipping, null, () => false); }
        catch (Exception ex) when (ex is IOException || ex is UnauthorizedAccessException) { MetalWindow.Log("отпечаток игры не прочитан: " + ex.Message); return null; }
        lock (scanned)
        {
            scanned[key] = found;
            var lines = new StringBuilder();
            foreach (var kv in scanned) lines.Append(kv.Key).Append('|').Append(kv.Value).Append('\n');
            State.Write(FINGERPRINTS_FILE, lines.ToString());
        }
        return found;
    }

    // Issue 1. The signed distribution and another copy of the same runtime can differ.
    // Read at most the first MiB of .rdata once per distinct file. Unknown versions
    // remain installable. A truncated image or an unreadable file is a separate failure.
    static readonly HashSet<string> images = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
    static readonly Regex Runtime = new Regex(@"Release\0[A-Z][a-z]{2} [ 0-9][0-9] [0-9]{4}\0([0-9]{1,5}(?:\.[0-9]{1,5}){3})\0", RegexOptions.CultureInvariant);

    internal static bool GameImage(string dir, string digest)
    {
        if (!Komp.IsDigest(digest)) return false;
        lock (images) if (images.Contains(digest)) return true;
        try
        {
            using var file = File.OpenRead(Path.Combine(dir, SHIPPING));
            using var reader = new BinaryReader(file);
            if (reader.ReadUInt16() != 0x5a4d) return false;
            file.Position = 0x3c;
            long pe = reader.ReadUInt32();
            file.Position = pe;
            if (reader.ReadUInt32() != 0x4550 || reader.ReadUInt16() != 0x8664) return false;
            int count = reader.ReadUInt16();
            if (count < 1 || count > 96) return false;
            file.Position = pe + 20;
            int optional = reader.ReadUInt16();
            file.Position = pe + 24;
            if (reader.ReadUInt16() != 0x20b) return false;
            long start = 0;
            int length = 0;
            bool code = false;
            for (int i = 0; i < count; i++)
            {
                long section = pe + 24 + optional + 40 * i;
                file.Position = section;
                string name = Encoding.ASCII.GetString(reader.ReadBytes(8)).TrimEnd('\0');
                file.Position = section + 16;
                long size = reader.ReadUInt32(), offset = reader.ReadUInt32();
                if (offset + size > file.Length) return false;
                if (name == ".text" && size > 0) code = true;
                if (name == ".rdata") { start = offset; length = (int)Math.Min(size, 1024 * 1024); }
            }
            if (!code || length == 0) return false;
            file.Position = start;
            var data = reader.ReadBytes(length);
            var text = Encoding.Unicode.GetString(data);
            // A renamed x64 program is not a game. The engine also embeds its
            // project name independently of the localized version string.
            if (!text.Contains("AltarExceptionHandler\0") && !Encoding.ASCII.GetString(data).Contains("OblivionRemastered\0")) return false;
            var match = Runtime.Match(text);
            if (match.Success) Learn(digest, match.Groups[1].Value);
            lock (images) if (images.Add(digest))
                MetalWindow.Log("Game SHA256=" + digest + " version=" + (VersionOf(digest) ?? "unknown"));
            return true;
        }
        catch (Exception e) when (e is IOException || e is UnauthorizedAccessException) { return false; }
    }

    static void LoadFingerprints()
    {
        var text = State.Read(FINGERPRINTS_FILE);
        if (string.IsNullOrEmpty(text)) return;
        foreach (var line in text.Split('\n'))
        {
            int cut = line.LastIndexOf('|');
            if (cut > 0 && Komp.IsDigest(line.Substring(cut + 1))) scanned[line.Substring(0, cut)] = line.Substring(cut + 1);
        }
    }

    static readonly Dictionary<string, string> scanned = new Dictionary<string, string>(StringComparer.Ordinal);
    internal static bool IsGame(string dir) =>
        File.Exists(Path.Combine(dir, GAME_EXE)) && File.Exists(Path.Combine(dir, SHIPPING)) && SteamReady(dir);

    // Check the owning library again for remembered paths and manual picks.
    // Never retain an incomplete status after Steam finishes a download.
    internal static bool SteamReady(string dir)
    {
        var folder = new DirectoryInfo(dir);
        var common = folder.Parent;
        if (!Komp.Matches(common?.Name, "common") || !Komp.Matches(common.Parent?.Name, "steamapps")) return true;
        return !PendingSteamInstall(common.Parent.FullName, folder.Name);
    }

    static bool PendingSteamInstall(string steamApps, string folder = null)
    {
        var file = Path.Combine(steamApps, "appmanifest_" + STEAM_APP + ".acf");
        if (!File.Exists(file)) return false;
        var acf = Vdf.Read(file);
        if (acf == null || !acf.TryGetValue("AppState", out var value) || !(value is Dictionary<string,object> app) ||
            !app.TryGetValue("installdir", out var path) || !(path is string name)) return false;
        if (folder != null && !Komp.Matches(name, folder)) return false;
        return !app.TryGetValue("StateFlags", out var flags) || !int.TryParse(flags as string, out int state) ||
            (state & STEAM_FULLY_INSTALLED) == 0;
    }

    static string Norm(string dir)
    {
        try { return Path.GetFullPath(dir).TrimEnd('\\'); }
        catch (Exception ex) when (ex is ArgumentException || ex is NotSupportedException || ex is PathTooLongException || ex is System.Security.SecurityException) { return null; }
    }

    // Что стоит в копии: журнал KOMP (.komp\installation.json) — сборка Krinik стоит, её номер в журнале; чужие моды — файлы в Paks\~mods или загрузчик
    // OBSE без нашего журнала; иначе чистая игра. Журнал пишет и убирает только раскладка KOMP (KrinikOblivionInstall.cs). [NOT-TESTED]
    public static GameCopy Describe(string dir, string unused = null)
    {
        var c = new GameCopy { Dir = dir, Fingerprint = ReadFingerprint(dir) };
        c.GameImage = GameImage(dir, c.Fingerprint);
        try
        {
            if (File.Exists(Path.Combine(dir, Komp.Pending)))
            {
                c.Kind = CopyKind.Interrupted;
                return c;
            }
            var journal = InstalledJournal(dir);
            if (journal != null || File.Exists(JournalOf(dir)))
            {
                c.Kind = UsableJournal(journal) ? CopyKind.Krinik : CopyKind.InvalidJournal;
                c.BuildVersion = journal?.Version;
                c.BuildGame = journal?.TargetGame ?? VersionOf(journal?.Launch?.Fingerprint);
                return c;
            }
            string mods = Path.Combine(dir, "OblivionRemastered", "Content", "Paks", "~mods");
            bool other = Directory.Exists(mods) && Directory.EnumerateFileSystemEntries(mods).GetEnumerator().MoveNext();
            if (!other) other = File.Exists(Path.Combine(dir, "OblivionRemastered", "Binaries", "Win64", "obse64_loader.exe"));
            c.Kind = other ? CopyKind.OtherMods : CopyKind.Clean;
        }
        catch (Exception ex) when (ex is IOException || ex is UnauthorizedAccessException) { MetalWindow.Log("копия игры не разобрана: " + dir + ": " + ex.Message); }
        return c;
    }

    // Номер поставленной сборки — из журнала KOMP; журнал не читается — номер неизвестен (окно покажет «сборка стоит» без номера).
    static bool UsableJournal(KompInstalled receipt) =>
        receipt != null && (receipt.Profile == "full" || receipt.Profile == "fixed") &&
        !string.IsNullOrEmpty(receipt.Version) && receipt.Files != null && receipt.Files.Length > 0 &&
        Array.TrueForAll(receipt.Files, f => f != null && !string.IsNullOrEmpty(f.Path) && Komp.IsDigest(f.Sha256));

    // A previous receipt can still be present during a partially committed switch.
    internal static string PlayEntry(string root) => PlayStart(root)?.FileName;

    internal static ProcessStartInfo PlayStart(string root)
    {
        if (File.Exists(Path.Combine(root, Komp.Pending))) return null;
        var receipt = InstalledJournal(root);
        if (!UsableJournal(receipt)) return null;
        string entry = receipt.Launch?.Entry;
        // TEMP_MIGRATION 2026-12-28 | launcher 0.6.0 | from installation receipts without launch | infer the Full loader or game entry until reinstall | remove when all supported receipts declare their entry
        if (receipt.Launch == null)
        {
            // Legacy receipts predate explicit launch instructions.
            const string loader = "OblivionRemastered/Binaries/Win64/obse64_loader.exe";
            entry = receipt.Profile == "full" && Array.Exists(receipt.Files, f => Komp.Matches(f.Path, loader))
                ? loader : Komp.Bootstrap;
        }
        if (!Komp.Matches(entry, Komp.Bootstrap))
        {
            if (string.IsNullOrEmpty(entry) || !entry.EndsWith(".exe", StringComparison.OrdinalIgnoreCase) ||
                !Array.Exists(receipt.Files, f => Komp.Matches(f.Path, entry))) return null;
            Komp.CheckArtifactPath(entry);
        }
        string exe = Komp.At(root, entry);
        if (!File.Exists(JournalOf(root)) && !Komp.Matches(entry, Komp.Bootstrap))
        {
            // A surviving mod does not prove that the loader is still ours.
            var loader = Array.Find(receipt.Files, f => Komp.Matches(f.Path, entry));
            if (loader == null || !Komp.Matches(Komp.TryHash(exe), loader.Sha256)) return null;
        }
        return File.Exists(exe) ? new ProcessStartInfo(exe)
        {
            WorkingDirectory = Path.GetDirectoryName(exe), UseShellExecute = false, CreateNoWindow = true,
            Arguments = string.Join(" ", receipt.Launch?.Arguments ?? new string[0])
        } : null;
    }

    static KompInstalled InstalledJournal(string dir)
    {
        try { return KompPlanner.ReadJournal(dir); }
        catch (Exception ex) when (ex is IOException || ex is UnauthorizedAccessException || ex is InvalidDataException || ex is ArgumentException || ex is InvalidOperationException) { return null; }
    }

    // Журнал раскладки сборки KOMP: пока он есть, сборка стоит (или её удаление не закончено).
    internal static bool HasInstallation(string dir) =>
        File.Exists(JournalOf(dir)) || InstalledJournal(dir) != null;

    public static string JournalOf(string dir) => Path.Combine(dir, ".komp", "installation.json");

    // Игра, в которую распакован лаунчер (или сборка с ним): игра — она, искать дальше не нужно. Для такой папки хватает OblivionRemastered.exe.
    public static string Around(string here)
    {
        var dir = new DirectoryInfo(here);
        for (int i = 0; dir != null && i <= UP_LEVELS; i++, dir = dir.Parent)
            if (IsGame(dir.FullName)) return dir.FullName.TrimEnd('\\');
        return null;
    }

    // Папка, которую игрок выбрал раньше (в списке копий или «Указать папку игры»), — пока в ней игра и пока она не запретная.
    public static string Chosen()
    {
        var d = State.Read(CHOSEN_FILE);
        return !string.IsNullOrEmpty(d) && IsGame(d) && !Never(d) ? d : null;
    }

    // Запретные папки: never.txt в папке состояния лаунчера, одна папка на строку; копия игры в такой папке или под ней не предлагается и не получает
    // сборку. Так держат нетронутой эталонную копию игры (у автора сборки — скачанная чистая версия, KUMM HOUSE_RULES правило 25; судья 2026-11-18,
    // находка 1: обход диска предлагал её, и выбор ставил в неё сборку). Файла нет — запретных папок нет. [NOT-TESTED]
    // Строка — путь в кавычках или без: «Копировать как путь» Проводника даёт «"D:\Instals"», и кавычка роняла Path.GetFullPath — строка молча
    // пропадала, и эталонная копия снова предлагалась (судья 2026-11-18, круг 2, находка 4). Годится только полный путь (X:\… или \\сервер\…):
    // «Instals» или «\Instals» читались бы от рабочей папки лаунчера. Пропущенную строку лаунчер пишет в журнал один раз за запуск. [NOT-TESTED]
    public static bool Never(string dir)
    {
        var text = State.Read(NEVER_FILE);
        if (string.IsNullOrEmpty(text) || dir == null) return false;
        string d = Norm(dir);
        if (d == null) return false;
        foreach (var line in text.Split('\n'))
        {
            string raw = line.Trim().Trim('"').Trim();
            if (raw.Length == 0) continue;
            string n = FullPath(raw) ? Norm(raw) : null;
            if (n == null)
            {
                lock (neverSkipped) if (neverSkipped.Add(raw)) MetalWindow.Log("never.txt: строка пропущена, это не полный путь к папке: " + raw);
                continue;
            }
            if (string.Equals(d, n, StringComparison.OrdinalIgnoreCase) || d.StartsWith(n + "\\", StringComparison.OrdinalIgnoreCase)) return true;
        }
        return false;
    }

    static bool FullPath(string p) =>
        p.Length >= 3 && char.IsLetter(p[0]) && p[1] == ':' && (p[2] == '\\' || p[2] == '/') || p.StartsWith(@"\\", StringComparison.Ordinal);

    static readonly HashSet<string> neverSkipped = new HashSet<string>(StringComparer.Ordinal);
    const string NEVER_FILE = "never.txt";

    public static void Choose(string dir) { State.Write(CHOSEN_FILE, dir); MetalWindow.Log("игра выбрана: " + dir); }

    // Весь поиск — в фоне. Каждая найденная копия — один раз (полный путь без учёта регистра).
    public static List<string> Search(Progress p, Func<bool> cancelled)
    {
        var found = new List<string>();
        var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        Action<string> add = d =>
        {
            d = d == null ? null : Norm(d);
            if (d == null || !seen.Add(d) || !IsGame(d)) return;
            if (Never(d)) { MetalWindow.Log("копия игры в запретной папке (never.txt), не предлагается: " + d); return; }
            found.Add(d);
            MetalWindow.Log("найдена игра: " + d);
        };
        // Число дисков известно до Steam: полоса с первого кадра пишет «0 из N», а не «0 из 0» (кадр реального поиска 2026-11-18 15:56).
        p.DrivesDone = 0;
        var roots = Roots();
        p.DrivesTotal = roots.Count;
        p.Drive = "Steam";
        p.SteamPending = false;
        foreach (var lib in SteamLibraries())
        {
            var apps = Path.Combine(lib, "steamapps");
            if (PendingSteamInstall(apps)) p.SteamPending = true;
            foreach (var d in Children(Path.Combine(apps, "common"))) add(d);
        }
        var clock = Stopwatch.StartNew();
        foreach (var root in roots)
        {
            if (cancelled()) break;
            p.Drive = root.TrimEnd('\\', ':');
            foreach (var d in Children(Path.Combine(root, "Games"))) { add(d); foreach (var dd in Children(d)) add(dd); }
            foreach (var pr in new[] { @"SteamLibrary\steamapps\common", @"Steam\steamapps\common", @"Program Files (x86)\Steam\steamapps\common",
                                       @"Program Files\Steam\steamapps\common", "Program Files (x86)", "Program Files", "Epic Games" })
                foreach (var d in Children(Path.Combine(root, pr))) add(d);
            Walk(root, 0, add, clock, cancelled);
            p.DrivesDone++;
        }
        MetalWindow.Log($"поиск игры: {found.Count} копий за {clock.ElapsedMilliseconds} мс, дисков {roots.Count}");
        return found;
    }

    static readonly HashSet<string> SKIP = new HashSet<string>(StringComparer.OrdinalIgnoreCase)
    { "Windows", "Windows.old", "$Recycle.Bin", "System Volume Information", "Recovery", "PerfLogs", "ProgramData", "WindowsApps", "AppData", ".git", "node_modules", "OblivionRemastered" };

    // Обход диска: не глубже WALK_DEPTH, без системных папок и без точек повторного разбора (петли junction, заглушки OneDrive), в общем бюджете времени;
    // ошибка одной папки — дальше. В найденную игру не спускаемся.
    static void Walk(string dir, int depth, Action<string> add, Stopwatch clock, Func<bool> cancelled)
    {
        if (depth >= WALK_DEPTH || clock.ElapsedMilliseconds > WALK_BUDGET_MS || cancelled()) return;
        foreach (var d in Children(dir))
        {
            if (File.Exists(Path.Combine(d, GAME_EXE))) { add(d); continue; }
            Walk(d, depth + 1, add, clock, cancelled);
        }
    }

    static IEnumerable<string> Children(string dir)
    {
        var list = new List<string>();
        try
        {
            if (!Directory.Exists(dir)) return list;
            foreach (var d in new DirectoryInfo(dir).EnumerateDirectories())
            {
                if (SKIP.Contains(d.Name) || (d.Attributes & FileAttributes.ReparsePoint) != 0 || (d.Attributes & FileAttributes.System) != 0 && d.Parent?.Parent == null) continue;
                list.Add(d.FullName);
            }
        }
        catch (Exception ex) when (ex is IOException || ex is UnauthorizedAccessException || ex is PathTooLongException || ex is System.Security.SecurityException) { }
        return list;
    }

    // Диски компьютера: несъёмные и готовые (DriveType.Fixed); стенд даёт свои папки вместо дисков.
    static List<string> Roots()
    {
        var list = new List<string>();
        var forced = Environment.GetEnvironmentVariable(ROOTS_VARIABLE);
        if (forced != null)
        {
            foreach (var r in forced.Split(new[] { ';' }, StringSplitOptions.RemoveEmptyEntries)) if (Directory.Exists(r)) list.Add(Norm(r) + "\\");
            return list;
        }
        foreach (var d in DriveInfo.GetDrives())
            try { if (d.DriveType == DriveType.Fixed && d.IsReady) list.Add(d.RootDirectory.FullName); }
            catch (IOException) { }
        return list;
    }

    // --- Steam

    static List<string> SteamLibraries()
    {
        var libs = new List<string>();
        var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        foreach (var steam in SteamRoots())
        {
            if (seen.Add(steam)) libs.Add(steam);
            foreach (var vdf in new[] { Path.Combine(steam, "config", "libraryfolders.vdf"), Path.Combine(steam, "steamapps", "libraryfolders.vdf") })
                foreach (var lib in LibraryPaths(vdf))
                {
                    var n = Norm(lib);
                    if (n != null && seen.Add(n)) libs.Add(n);
                }
        }
        return libs;
    }

    static List<string> SteamRoots()
    {
        var roots = new List<string>();
        var forced = Environment.GetEnvironmentVariable(STEAM_VARIABLE);
        if (forced != null)
        {
            if (Directory.Exists(forced)) roots.Add(Norm(forced));
            return roots;
        }
        Action<string> add = p => { var n = p == null ? null : Norm(p.Replace('/', '\\')); if (n != null && Directory.Exists(n) && !roots.Contains(n)) roots.Add(n); };
        try { using (var k = Registry.CurrentUser.OpenSubKey(@"Software\Valve\Steam")) add(k?.GetValue("SteamPath") as string); } catch (Exception) { }
        foreach (var view in new[] { RegistryView.Registry32, RegistryView.Registry64 })
            try
            {
                using (var b = RegistryKey.OpenBaseKey(RegistryHive.LocalMachine, view))
                using (var k = b.OpenSubKey(@"SOFTWARE\Valve\Steam")) add(k?.GetValue("InstallPath") as string);
            }
            catch (Exception) { }
        return roots;
    }

    // libraryfolders.vdf двух видов: новый — «"libraryfolders" { "0" { "path" "…" } }», старый — «"LibraryFolders" { "1" "D:\\SteamLibrary" }».
    static IEnumerable<string> LibraryPaths(string vdf)
    {
        var list = new List<string>();
        var root = Vdf.Read(vdf);
        if (root == null) return list;
        Dictionary<string, object> lf = null;
        foreach (var kv in root) if (string.Equals(kv.Key, "libraryfolders", StringComparison.OrdinalIgnoreCase)) lf = kv.Value as Dictionary<string, object>;
        if (lf == null) return list;
        foreach (var kv in lf)
        {
            if (kv.Value is string s && kv.Key.Length > 0 && char.IsDigit(kv.Key[0])) list.Add(s);
            else if (kv.Value is Dictionary<string, object> d && d.TryGetValue("path", out var p) && p is string ps) list.Add(ps);
        }
        return list;
    }


}

// Текст KeyValues Valve: строки в кавычках или без, { } вложение, «//» комментарии, «\\» и «\"» внутри строк. Ключи без учёта регистра. Сломанный файл —
// null («Steam нет»), не исключение.
static class Vdf
{
    public static Dictionary<string, object> Read(string file)
    {
        try { return File.Exists(file) ? Parse(File.ReadAllText(file, Encoding.UTF8)) : null; }
        catch (Exception ex) when (ex is IOException || ex is UnauthorizedAccessException || ex is FormatException) { MetalWindow.Log("файл Steam не прочитан: " + file + ": " + ex.Message); return null; }
    }

    public static Dictionary<string, object> Parse(string text)
    {
        int i = 0;
        var root = Block(text, ref i, false);
        return root;
    }

    static Dictionary<string, object> Block(string t, ref int i, bool nested)
    {
        var d = new Dictionary<string, object>(StringComparer.OrdinalIgnoreCase);
        while (true)
        {
            string key = Token(t, ref i, out bool brace);
            // Тексты разбора — служебные, для журнала (сломанный файл — «Steam нет»): по-английски, игроку они не показываются.
            if (key == null) { if (nested) throw new FormatException("no closing brace"); return d; }
            if (brace) { if (key == "}") { if (!nested) throw new FormatException("extra closing brace"); return d; } throw new FormatException("a brace instead of a key"); }
            string value = Token(t, ref i, out bool vbrace);
            if (value == null) throw new FormatException("a key without a value: " + key);
            if (vbrace) { if (value != "{") throw new FormatException("a brace instead of a value"); d[key] = Block(t, ref i, true); }
            else d[key] = value;
        }
    }

    static string Token(string t, ref int i, out bool brace)
    {
        brace = false;
        while (i < t.Length)
        {
            char c = t[i];
            if (char.IsWhiteSpace(c)) { i++; continue; }
            if (c == '/' && i + 1 < t.Length && t[i + 1] == '/') { while (i < t.Length && t[i] != '\n') i++; continue; }
            if (c == '{' || c == '}') { brace = true; i++; return c.ToString(); }
            var sb = new StringBuilder();
            if (c == '"')
            {
                i++;
                while (i < t.Length && t[i] != '"')
                {
                    if (t[i] == '\\' && i + 1 < t.Length) { i++; sb.Append(t[i] == 'n' ? '\n' : t[i] == 't' ? '\t' : t[i]); i++; continue; }
                    sb.Append(t[i++]);
                }
                if (i >= t.Length) throw new FormatException("a string without a closing quote");
                i++;
                return sb.ToString();
            }
            while (i < t.Length && !char.IsWhiteSpace(t[i]) && t[i] != '{' && t[i] != '}' && t[i] != '"') sb.Append(t[i++]);
            return sb.ToString();
        }
        return null;
    }
}
