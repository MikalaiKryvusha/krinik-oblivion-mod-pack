// KOMP installs a catalogue profile through a journalled transaction (plan 84).
// Older catalogues provide four paired profiles. The optional voiceVariants array adds
// four more combinations. The profile selects the sources, including localized files.
// Based on KOMP 0.2.0 Planning.cs and InstallTransaction.cs, adapted to .NET Framework 4.x.
// 2026-12-11 19:51 «не архивы на гигабайты»: каждый файл варианта лежит в папке сборки сам (payload/<sha256>), распаковки архивов авторов и подготовки
// перевода у игрока нет.
//
// Каталог (catalog.json в корне папки сборки): release, executableSha256, gameVersion, gameBuild, stockPlugins[], requiredFiles[],
// artifacts{id: {path, source, size, sha256, original}}, profiles[{id, language, artifacts[], plugins[], voice, launch, launchArguments}].
// path — путь в игре через «/»; source — путь в папке сборки; original — SHA-256 файла чистой игры на этом месте (null — файла в чистой игре нет);
// launch — путь в игре к программе запуска варианта (null — OblivionRemastered.exe). Каталог — КАРТА РАСКЛАДКИ (Николай 2026-12-11 19:56): она едет с
// каждой сборкой и каждым обновлением, лаунчер её только исполняет и о модах ничего не знает.
// Журнал установки — <игра>/.komp/installation.json; заменённые файлы чистой игры — <игра>/.komp/originals/<path>; незавершённая раскладка —
// <игра>/.komp/transaction/undo.json (по нему лаунчер откатывает прерванное).
//
// Startup can reuse receipt metadata. Installation inspects the game again and stages
// verified copies before committing the journal. Tests cover rollback and removal.
// [TESTED: 2026-12-20 · komp110_settings.py and komp110_extension.py]
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Text;
using System.Web.Script.Serialization;

sealed class KompArtifact
{
    public string Path, Source, Sha256, Original;
    public long Size;
    // Large files of the pack lie on the disk once: the installed name is a hard link to the file in the pack folder.
    // Files that others rewrite in place stay copies, their change would reach the pack folder: one that replaces a file of the
    // game belongs to Steam too, and MagicLoader, a tool inside the pack, writes its own containers anew.
    const long LARGE = 64L << 20;
    public static bool MayShare(string path, string original, long size) =>
        original == null && size >= LARGE && path.IndexOf("_MagicLoader/", StringComparison.Ordinal) < 0;
    public bool Shared => MayShare(Path, Original, Size);
    // A settings file of a mod belongs to the player as soon as it is installed, some of them invite him to change them. A file that stands in the
    // place of a file of the game is never one. Everything else that differs from the pack is damage and is refused.
    // [TESTED: 2026-12-24 · KUMM komp056_settings.py, S1 to S13]
    public static bool IsSettings(string path, string original) => original == null &&
        (path.EndsWith(".ini", StringComparison.OrdinalIgnoreCase) || path.EndsWith(".toml", StringComparison.OrdinalIgnoreCase));
}
sealed class KompProfile { public string Id, Language, Voice = "original", Launch; public string[] Arguments = new string[0], Artifacts = new string[0], Plugins = new string[0]; }
sealed class KompCatalog
{
    public Dictionary<string, string> VoiceAuthors;
    public string Release, ExecutableSha256, GameVersion, GameBuild;
    public string[] StockPlugins = new string[0], RequiredFiles = new string[0];
    public readonly Dictionary<string, KompArtifact> Artifacts = new Dictionary<string, KompArtifact>(StringComparer.Ordinal);
    public KompProfile[] Profiles = new KompProfile[0];
    public SettingsEdit[] Edits = new SettingsEdit[0];
}
sealed class KompInstalledFile
{
    public string Path, Sha256, Original; public long? Bytes, WriteTime;
    // The recipe describes stock bytes. The actual file before first install may be a different mod.
    public string Preinstalled;
    public string RestoreHash => Preinstalled ?? Original;
    public KompInstalledFile Copy() => (KompInstalledFile)MemberwiseClone();
}
sealed class KompLaunch
{
    public string Entry, Fingerprint;
    public long ShippingSize, ShippingWriteTime;
    public string[] Arguments = new string[0];

    // Catalogue and receipt cross separate trust boundaries. Only simple switches,
    // never a shell command or a second executable. Missing means legacy.
    public static string[] Switches(Dictionary<string, object> row)
    {
        if (!row.TryGetValue("launchArguments", out var raw)) return new string[0];
        if (!(raw is object[] words) || words.Length > 8 || words.Any(w => !(w is string s) ||
            !System.Text.RegularExpressions.Regex.IsMatch(s, @"\A-[a-zA-Z][a-zA-Z0-9_-]{0,62}\z")) ||
            words.Cast<string>().Distinct(StringComparer.OrdinalIgnoreCase).Count() != words.Length)
            throw new InvalidDataException(Ui.T("i.switches.invalid"));
        return words.Cast<string>().ToArray();
    }
}
sealed class KompInstalled
{
    public string[] AppliedEdits = new string[0];
    public string Profile, Language, Voice, Version, RecipeId, TargetGame;
    public KompInstalledFile[] Files = new KompInstalledFile[0];
    public KompLaunch Launch;
    public bool PreserveQuickbar;
}
// Состояние копии игры: unselected · invalid · unsupported · catalog-missing · interrupted · ready · outdated · incomplete · installed.
// An explicit verification is bound to the exact installed recipe and observed bytes.
// Only paths in this result can be replaced after the player's confirmation.
sealed class RepairAudit
{
    internal readonly Dictionary<string,string> Files = new Dictionary<string,string>(StringComparer.OrdinalIgnoreCase);
    internal int Edits;
    internal long StageBytes, BackupBytes;
    internal int Changed => Files.Values.Count(hash => hash != null);
    internal bool Clean => Files.Count == 0 && Edits == 0;
    internal const string BackupDir = ".komp/repair-backups";

    // Keep the historical 32-character directory width. The directory is a lookup hint.
    // Always check the full digest under the writer lock before reusing a previous copy.
    internal static string BackupPath(string root, string path, string hash) =>
        Komp.At(root, BackupDir + "/" + hash.Substring(0, 32) + "/" + path);
    internal string BackupPath(string root, string path) => BackupPath(root, path, Files[path]);
}

sealed class KompGame { public string Status, Root, Version, Build, Fingerprint; public KompInstalled Installed; }
// Seen: the digest of a file that is neither the installed one nor the new one. «own» leaves it where it is, every other operation puts a copy
// into repair-backups before the file goes.
sealed class KompOperation { public string Kind, Path, Source, Sha256, Reason, Preinstalled, Seen; public long Bytes; public bool Shared; }
sealed class KompPlan
{
    public string Release, Target, Language, Voice;
    public bool Applicable;
    public long Bytes;
    public string[] Plugins = new string[0], ForeignPlugins = new string[0];
    public KompOperation[] Operations = new KompOperation[0];
    // Отпечаток плана: тот же план, пересчитанный перед раскладкой, обязан дать ту же строку (файлы не изменились между расчётом и записью).
    public string Key() => string.Join("\n", new[] { Release, Target, Language, Voice, Applicable.ToString() }
        .Concat(Operations.Select(o => o.Kind + "|" + o.Path + "|" + o.Sha256 + "|" + o.Bytes + "|" + o.Preinstalled + "|" + o.Seen)));
}

// JSON на .NET Framework: JavaScriptSerializer даёт словари и массивы, поля читаются по именам без учёта регистра первой буквы (camelCase каталога).
static class KompJson
{
    static readonly JavaScriptSerializer Js = new JavaScriptSerializer { MaxJsonLength = int.MaxValue, RecursionLimit = 64 };

    public static Dictionary<string, object> Object(string text) =>
        Js.DeserializeObject(text) as Dictionary<string, object> ?? throw new InvalidDataException("JSON: an object is expected");
    public static object Any(string text) => Js.DeserializeObject(text);
    public static string Write(object value) => Js.Serialize(value);

    public static string Str(Dictionary<string, object> d, string key) => d != null && d.TryGetValue(key, out var v) && v is string s ? s : null;
    public static long Long(Dictionary<string, object> d, string key) => LongOrNull(d, key) ?? 0;
    public static long? LongOrNull(Dictionary<string, object> d, string key)
    {
        if (d == null || !d.TryGetValue(key, out var value) || value == null) return null;
        if (value is int small && small >= 0) return small;
        if (value is long large && large >= 0) return large;
        throw new InvalidDataException("Invalid count: " + key);
    }
    public static Dictionary<string, object> Obj(Dictionary<string, object> d, string key) => d != null && d.TryGetValue(key, out var v) ? v as Dictionary<string, object> : null;
    public static object[] Arr(Dictionary<string, object> d, string key) => d != null && d.TryGetValue(key, out var v) && v is object[] a ? a : new object[0];
    public static string[] Strings(Dictionary<string, object> d, string key) => Arr(d, key).OfType<string>().ToArray();
}

static class Komp
{
    public const string Shipping = "OblivionRemastered/Binaries/Win64/OblivionRemastered-Win64-Shipping.exe";
    public const string Bootstrap = "OblivionRemastered.exe";
    public const string Data = "OblivionRemastered/Content/Dev/ObvData/Data";
    public const string Journal = ".komp/installation.json";
    public const string JournalCopy = ".komp/installation.copy.json";
    public const string Originals = ".komp/originals/";
    public const string Work = ".komp/transaction";
    public const string Pending = Work + "/undo.json";
    const string Loader = "obse64_loader";
    public static readonly string[] GameProcesses = { "OblivionRemastered", "OblivionRemastered-Win64-Shipping", Loader };

    // --- хеши и пути

    public static bool IsDigest(string h) => h != null && h.Length == 64 && h.All(Uri.IsHexDigit);
    public static bool Matches(string a, string b) => string.Equals(a, b, StringComparison.OrdinalIgnoreCase);
    public static string Hex(byte[] bytes) { var s = new StringBuilder(bytes.Length * 2); foreach (var b in bytes) s.Append(b.ToString("x2")); return s.ToString(); }
    public static string Hash(string path) => Digests.Of(path) ?? Feed.Sha256(path, null, () => false);
    public static string TryHash(string path) => File.Exists(path) ? Hash(path) : null;
    public static string HashBytes(byte[] bytes) { using (var sha = new SHA256Cng()) return Hex(sha.ComputeHash(bytes)); }

    // Путь в игре или в папке сборки: относительный, через «/» или «\», без «..», без зарезервированных имён Windows и без прохода через ссылку Windows.
    public static string At(string root, string relative)
    {
        CheckRelative(relative);
        var current = Path.GetFullPath(root);
        foreach (var part in relative.Split('/', '\\'))
        {
            current = Path.Combine(current, part);
            CheckPlainPath(current);
        }
        return current;
    }

    static readonly char[] BadName = Path.GetInvalidFileNameChars();
    static void CheckRelative(string relative)
    {
        if (string.IsNullOrEmpty(relative) || relative.Split('/', '\\').Any(part =>
            part.Length == 0 || part.EndsWith(".") || part.EndsWith(" ") || part.IndexOfAny(BadName) >= 0 || ReservedName(part)))
            throw new InvalidDataException("Недопустимый путь в каталоге: " + relative);
    }

    public static void CheckRoot(string root)
    {
        for (var directory = new DirectoryInfo(root); directory != null; directory = directory.Parent) CheckPlainPath(directory.FullName);
    }

    static void CheckPlainPath(string path)
    {
        try { if ((File.GetAttributes(path) & FileAttributes.ReparsePoint) != 0) throw new InvalidDataException(Ui.F("i.link", path)); }
        catch (FileNotFoundException) { }
        catch (DirectoryNotFoundException) { }
    }

    static bool ReservedName(string part)
    {
        var stem = part.Split('.')[0].TrimEnd().ToUpperInvariant();
        return stem == "CON" || stem == "PRN" || stem == "AUX" || stem == "NUL" || stem == "CONIN$" || stem == "CONOUT$" ||
               stem.Length == 4 && (stem.StartsWith("COM") || stem.StartsWith("LPT")) && "123456789¹²³".IndexOf(stem[3]) >= 0;
    }

    // Пути, которые сборка вправе менять: файлы игры под OblivionRemastered/, арты сборки, но не сам исполняемый файл игры (по нему узнаётся версия).
    public static void CheckArtifactPath(string path)
    {
        CheckRelative(path);
        if (path.Contains('\\') || path.Split('/').Any(p => p.Contains('~') && p != "~mods") ||
            // MagicLoader/ — в корне игры, как в лаунчере 0.2.0 (Planning.cs:373): при переносе на .NET Framework папка выпала, и обновление до 0.3.0
            // (199 файлов MagicLoader в карте) кончалось отказом «путь за пределами файлов сборки» (2026-12-11 23:26). [NOT-TESTED]
            !(path.StartsWith("OblivionRemastered/", StringComparison.Ordinal) || path.StartsWith("MagicLoader/", StringComparison.Ordinal) ||
              path.StartsWith("KrinikOblivionModPack/", StringComparison.Ordinal)) ||
            Matches(path, Shipping))
            throw new InvalidDataException("Каталог содержит путь за пределами файлов сборки: " + path);
    }

    public static bool IsGameFolder(string root)
    {
        try { return File.Exists(At(root, Bootstrap)) && File.Exists(At(root, Shipping)) &&
                     Directory.Exists(At(root, Data)) && Games.SteamReady(root); }
        catch (Exception ex) when (ex is IOException || ex is UnauthorizedAccessException || ex is InvalidDataException || ex is ArgumentException || ex is NotSupportedException) { return false; }
    }

    public static bool Within(string root, string path)
    {
        string r = Path.GetFullPath(root).TrimEnd('\\') + "\\", p = Path.GetFullPath(path).TrimEnd('\\') + "\\";
        return p.StartsWith(r, StringComparison.OrdinalIgnoreCase);
    }

    // Перенос с заменой: File.Move .NET Framework не заменяет существующий файл.
    public static void MoveOver(string from, string to)
    {
        if (File.Exists(to)) File.Delete(to);
        File.Move(from, to);
    }

    // The loader of OBSE64 0.2.2 shows a box only when a start has failed, and waits for the answer (LoaderError.cpp). Answered, it ends the game it
    // could not start and then itself (main.cpp, lines 349 to 357). Until then it counts as a running game and locks the next start, the update and
    // the removal: KUMM bug 304, a player had to find the process himself. So a new wish of the player answers that box, the loader does the rest.
    // Only a loader out of this game folder, only a box of that title. What does not go in time still counts as a running game.
    // Event: a press of the player. N: the windows of one process. Cost: a few milliseconds without such a loader.
    // [TESTED: 2026-12-26 · KUMM komp060_failed_start.py]
    // Returns what the box said, null without a box.
    public static string CloseFailedStart(string root)
    {
        string words = null;
        Loaders(root, loader =>
        {
            var box = FailedStart.Box(loader.Id);
            if (box == IntPtr.Zero) return;
            words = FailedStart.Words(box);
            FailedStart.Answer(box);
            MetalWindow.Log("запуск не удался, окно загрузчика OBSE закрыто: " + loader.WaitForExit(FailedStart.Patience) + ", в нём было: " + words);
        });
        return words;
    }

    // With -notimeout the loader waits for the modules without an end and shows no box. A module that never comes back leaves two processes without a
    // window, and only the player can tell a hang from a slow start. True: a loader of this folder still holds its game, so the player may be asked.
    // With -waitforclose the loader outlives the start, its game runs then and is not held.
    // [TESTED: 2026-12-26 · KUMM komp060_failed_start.py, and
    // the real loader that held the real game for 76 s, testcases/reports/2026-12-26_launcher060_repairs.md]
    public static bool StartHeld(string root)
    {
        bool held = false;
        Loaders(root, loader => Behind(loader, games => held |= Array.TrueForAll(games, FailedStart.Held)));
        return held;
    }

    // The player has said yes. The loader goes first: without it nobody lets the game go any more. A game that has come through meanwhile is left alone.
    // [TESTED: 2026-12-26 · KUMM komp060_failed_start.py]
    public static void EndHeldStart(string root) => Loaders(root, loader => Behind(loader, games =>
    {
        if (!Array.TrueForAll(games, FailedStart.Held)) return;
        loader.Kill();
        loader.WaitForExit(FailedStart.Patience);
        foreach (var game in games)
        {
            if (!FailedStart.Held(game)) continue;
            game.Kill();
            game.WaitForExit(FailedStart.Patience);
        }
        MetalWindow.Log("запуск не закончился, загрузчик OBSE завершён по слову игрока, игр за ним: " + games.Length);
    }));

    // Every loader out of this game folder. One of another user or one that ends right now is passed over, the check for a running game follows anyway.
    static void Loaders(string root, Action<Process> act)
    {
        string real = Real(root);
        foreach (var loader in Process.GetProcessesByName(Loader))
            using (loader)
                try
                {
                    var exe = ProgramOf(loader);
                    if (exe != null && Within(real, exe)) act(loader);
                }
                catch (Exception ex) when (ex is System.ComponentModel.Win32Exception || ex is InvalidOperationException) { }
    }

    // The games this loader has made.
    static void Behind(Process loader, Action<Process[]> act)
    {
        var all = GameProcesses.Where(name => name != Loader).SelectMany(Process.GetProcessesByName).ToArray();
        try { act(Array.FindAll(all, game => FailedStart.Parent(game) == loader.Id)); }
        finally { foreach (var game in all) game.Dispose(); }
    }

    // The program of a process, asked with the one right Windows grants for a game run as administrator too, and known from the first moment of a process.
    // It is the path of the file itself, behind a junction or a letter of subst, so a folder is compared by Real. Null: Windows does not tell.
    static string ProgramOf(Process process)
    {
        var handle = OpenProcess(LookOnly, false, process.Id);
        if (handle == IntPtr.Zero) return null;
        try
        {
            var name = new StringBuilder(32768);
            int size = name.Capacity;
            return QueryFullProcessImageNameW(handle, 0, name, ref size) ? name.ToString() : null;
        }
        finally { CloseHandle(handle); }
    }

    // The folder by the name its files have in ProgramOf.
    static string Real(string root)
    {
        using (var open = CreateFileW(root, 0, 7, IntPtr.Zero, 3, 0x02000000, IntPtr.Zero))
        {
            if (open.IsInvalid) return root;
            var name = new StringBuilder(32768);
            int size = GetFinalPathNameByHandleW(open, name, name.Capacity, 0);
            if (size <= 0 || size >= name.Capacity) return root;
            string path = name.ToString();
            return path.StartsWith(@"\\?\UNC\") ? @"\\" + path.Substring(8) : path.StartsWith(@"\\?\") ? path.Substring(4) : path;
        }
    }

    internal const uint LookOnly = 0x1000;   // PROCESS_QUERY_LIMITED_INFORMATION
    [System.Runtime.InteropServices.DllImport("kernel32.dll")] internal static extern IntPtr OpenProcess(uint access, bool inherit, int id);
    [System.Runtime.InteropServices.DllImport("kernel32.dll")] internal static extern bool CloseHandle(IntPtr handle);
    [System.Runtime.InteropServices.DllImport("kernel32.dll", CharSet = System.Runtime.InteropServices.CharSet.Unicode)]
    static extern bool QueryFullProcessImageNameW(IntPtr process, uint flags, StringBuilder name, ref int size);
    [System.Runtime.InteropServices.DllImport("kernel32.dll", CharSet = System.Runtime.InteropServices.CharSet.Unicode)]
    static extern Microsoft.Win32.SafeHandles.SafeFileHandle CreateFileW(string file, uint access, uint share, IntPtr rights, uint how, uint flags, IntPtr like);
    [System.Runtime.InteropServices.DllImport("kernel32.dll", CharSet = System.Runtime.InteropServices.CharSet.Unicode)]
    static extern int GetFinalPathNameByHandleW(Microsoft.Win32.SafeHandles.SafeFileHandle file, StringBuilder name, int size, uint flags);

    // A process somebody still holds open stays in the list after its end. Windows refuses the answer only for one above our rights, and that one lives.
    static bool Ended(Process process)
    {
        try { return process.HasExited; }
        catch (System.ComponentModel.Win32Exception) { return false; }
        catch (InvalidOperationException) { return true; }
    }

    // Every living process of this game folder, act(process, is it the loader), by one look at the list of Windows. One whose folder Windows does not
    // tell counts as one of ours: better a refusal too many than an update under a running game. [TESTED: 2026-12-26 · KUMM komp060_start.py]
    internal static void Running(string root, Action<Process, bool> act)
    {
        string real = null;
        foreach (var process in Process.GetProcesses())
            using (process)
            {
                if (!GameProcesses.Contains(process.ProcessName, StringComparer.OrdinalIgnoreCase)) continue;
                var exe = ProgramOf(process);
                if ((exe == null || Within(real ?? (real = Real(root)), exe)) && !Ended(process)) act(process, Matches(process.ProcessName, Loader));
            }
    }

    public static bool GameRunningFrom(string root)
    {
        bool any = false;
        Running(root, (process, loader) => any = true);
        return any;
    }

#if DEBUG
    // Two logic stands share an installation. Only B may start next to A.
    // The operation lock serializes admission. A loader or an unknown image
    // could be an incomplete launch, so neither counts as an existing stand.
    internal static readonly bool SecondStand = Environment.GetEnvironmentVariable("KOMP_STAND_ID") == "B";
    static int priorGame;

    internal static void BindFirstStand(string root)
    {
        int first = 0;
        string expected = At(Real(root), Shipping);
        Running(root, (p, loader) =>
        {
            if (first != 0 || loader || !Matches(ProgramOf(p), expected))
                throw new InvalidOperationException(Ui.T("box.play.running"));
            first = p.Id;
        });
        if (first == 0) throw new InvalidOperationException("Stand A is not running.");
        priorGame = first;
    }
#else
    internal static bool SecondStand => false;
#endif

    // Only the start observer and cancellation use this view. Updates and
    // installation checks must always see every process in the directory.
    internal static void Starting(string root, Action<Process, bool> act)
    {
#if DEBUG
        if (SecondStand)
        {
            Running(root, (process, loader) =>
            {
                if (process.Id != priorGame) act(process, loader);
            });
            return;
        }
#endif
        Running(root, act);
    }

    // «Отмена» of a start that has no window yet. The loader goes first, without it nobody makes or lets go a game any more. Behind a window of the
    // game a save may be open, then nothing is ended. True: nothing of this folder runs any more. [TESTED: 2026-12-26 · KUMM komp060_start.py, S2 and S8]
    public static bool CancelStart(string root)
    {
        foreach (bool loaders in new[] { true, false })
        {
            if (GameStart.Look(root, out _) == GameStart.Seen.Shown) return false;
            Starting(root, (process, loader) =>
            {
                if (loader != loaders || ProgramOf(process) == null) return;
                try { process.Kill(); process.WaitForExit(FailedStart.Patience); }
                catch (Exception ex) when (ex is System.ComponentModel.Win32Exception || ex is InvalidOperationException) { MetalWindow.Log("запуск не отменён: " + ex.Message); }
            });
        }
        bool remaining = false;
        Starting(root, (process, loader) => remaining = true);
        return !remaining;
    }

    // --- JSON моделей

    // Whose Russian voices an edition holds, {"fixed": name, "full": name}. The pack says it in its catalogue and in the list of its release,
    // so new voices need no new launcher. Packs before 0.4.3 say nothing, they all hold SynthVoiceRu. [TESTED: 2026-12-23 · KUMM komp052_voice_name.py]
    public const string FirstVoices = "SynthVoiceRu";
    public static Dictionary<string, string> VoiceAuthors(Dictionary<string, object> pack)
    {
        var names = new Dictionary<string, string>(StringComparer.Ordinal);
        foreach (var pair in KompJson.Obj(pack, "voiceAuthors") ?? new Dictionary<string, object>())
            if (pair.Value is string name && name.Length > 0 && name.Length <= 40 && !name.Any(char.IsControl)) names[pair.Key] = name;
        return names;
    }

    public static KompCatalog ReadCatalog(string text)
    {
        var d = KompJson.Object(text);
        var c = new KompCatalog
        {
            Edits = SettingsEdit.Read(d), VoiceAuthors = VoiceAuthors(d),
            Release = KompJson.Str(d, "release"), ExecutableSha256 = KompJson.Str(d, "executableSha256"),
            GameVersion = KompJson.Str(d, "gameVersion"), GameBuild = KompJson.Str(d, "gameBuild"),
            StockPlugins = KompJson.Strings(d, "stockPlugins"), RequiredFiles = KompJson.Strings(d, "requiredFiles")
        };
        var arts = KompJson.Obj(d, "artifacts") ?? throw new InvalidDataException("Проверьте каталог сборки: нет artifacts.");
        foreach (var pair in arts)
        {
            var a = pair.Value as Dictionary<string, object> ?? throw new InvalidDataException("Проверьте описание файла сборки: " + pair.Key);
            c.Artifacts[pair.Key] = new KompArtifact
            {
                Path = KompJson.Str(a, "path"), Source = KompJson.Str(a, "source"), Size = KompJson.Long(a, "size"),
                Sha256 = KompJson.Str(a, "sha256"), Original = KompJson.Str(a, "original")
            };
        }
        var primary = KompJson.Arr(d, "profiles");
        var extra = KompJson.Arr(d, "voiceVariants");
        if (primary.Concat(extra).Any(item => !(item is Dictionary<string, object>)) ||
            d.ContainsKey("voiceVariants") && (primary.Length != 4 || extra.Length != 4))
            throw new InvalidDataException(Ui.T("i.no.profile"));
        c.Profiles = primary.Concat(extra).Cast<Dictionary<string, object>>().Select(p => new KompProfile
        {
            Id = KompJson.Str(p, "id"), Language = KompJson.Str(p, "language"), Voice = KompJson.Str(p, "voice") ?? "original",
            Launch = KompJson.Str(p, "launch"), Arguments = KompLaunch.Switches(p), Artifacts = KompJson.Strings(p, "artifacts"), Plugins = KompJson.Strings(p, "plugins")
        }).ToArray();
        if (extra.Length > 0)
        {
            for (int i = 0; i < c.Profiles.Length; ++i)
            {
                var row = c.Profiles[i];
                var paired = row.Language == "ru" ? "SynthVoiceRu" : "original";
                if (row.Voice != "original" && row.Voice != "SynthVoiceRu" ||
                    (row.Voice == paired) != (i < primary.Length))
                    throw new InvalidDataException(Ui.T("i.no.profile"));
            }
        }
        else if (c.Profiles.GroupBy(p => (p.Id,p.Language)).Any(g => g.Count() > 1))
            throw new InvalidDataException(Ui.T("i.no.profile"));
        return c;
    }

    public static KompInstalled ReadInstalled(string text)
    {
        var d = KompJson.Object(text);
        var launch = KompJson.Obj(d, "launch");
        return new KompInstalled
        {
            Profile = KompJson.Str(d, "profile"), Language = KompJson.Str(d, "language"), Version = KompJson.Str(d, "version"),
            Voice = KompJson.Str(d, "voice"), AppliedEdits = SettingsEdit.History(d),
            PreserveQuickbar = d.TryGetValue("preserveQuickbar", out var keep) && keep is bool flag && flag,
            RecipeId = KompJson.Str(d, "recipeId"), TargetGame = KompJson.Str(d, "targetGame"),
            Files = KompJson.Arr(d, "files").Select(f => f as Dictionary<string, object> ?? throw new InvalidDataException("Запись об установке повреждена."))
                .Select(f => new KompInstalledFile
                {
                    Path = KompJson.Str(f, "path"), Sha256 = KompJson.Str(f, "sha256"), Original = KompJson.Str(f, "original"),
                    Preinstalled = KompJson.Str(f, "preinstalled"),
                    Bytes = KompJson.LongOrNull(f, "bytes"), WriteTime = KompJson.LongOrNull(f, "writeTime")
                }).ToArray(),
            Launch = launch == null ? null : new KompLaunch
            {
                Entry = KompJson.Str(launch, "entry"), Arguments = KompLaunch.Switches(launch), Fingerprint = KompJson.Str(launch, "fingerprint"),
                ShippingSize = KompJson.Long(launch, "shippingSize"), ShippingWriteTime = KompJson.Long(launch, "shippingWriteTime")
            }
        };
    }

    // Порядок ключей постоянный: два одинаковых журнала дают одну строку (сверка журнала перед раскладкой сравнивает строки).
    public static string WriteInstalled(KompInstalled i)
    {
        var files = i.Files.Select(f =>
        {
            var o = new Dictionary<string, object> { ["path"] = f.Path, ["sha256"] = f.Sha256, ["original"] = f.Original };
            if (f.Bytes.HasValue) o["bytes"] = f.Bytes.Value;
            if (f.WriteTime.HasValue) o["writeTime"] = f.WriteTime.Value;
            if (f.Preinstalled != null) o["preinstalled"] = f.Preinstalled;
            return (object)o;
        }).ToArray();
        var d = new Dictionary<string, object> { ["profile"] = i.Profile, ["language"] = i.Language, ["version"] = i.Version, ["files"] = files };
        if (i.Voice != null) d["voice"] = i.Voice;
        if (i.AppliedEdits.Length > 0) d["appliedConfigEdits"] = i.AppliedEdits;
        if (i.PreserveQuickbar) d["preserveQuickbar"] = true;
        if (i.Launch != null)
            d["launch"] = new Dictionary<string, object>
            {
                ["entry"] = i.Launch.Entry, ["launchArguments"] = i.Launch.Arguments, ["fingerprint"] = i.Launch.Fingerprint,
                ["shippingSize"] = i.Launch.ShippingSize, ["shippingWriteTime"] = i.Launch.ShippingWriteTime
            };
        if (i.TargetGame != null) d["targetGame"] = i.TargetGame;
        if (i.RecipeId != null) d["recipeId"] = i.RecipeId;
        return KompJson.Write(d);
    }
}

// Reading and planning change no file of the game or of the pack. The only thing written from here is the copy of the receipt, CopyJournal.
sealed class KompPlanner
{
    readonly KompCatalog catalog;
    public readonly string BundleDir;   // папка сборки: catalog.json и файлы payload/
    public string RecipeId { get; }
    // The publisher's feed and catalog still have to describe the same target.
    internal bool MatchesRelease(Feed.Release release) =>
        Komp.Matches(catalog.ExecutableSha256, release.GameFingerprint) && catalog.GameVersion == release.GameVersion;
    public IEnumerable<SettingsEdit> SettingsChanges => catalog.Edits;

    KompPlanner(KompCatalog c, string bundleDir, string recipeId)
    {
        catalog = c; BundleDir = bundleDir; RecipeId = recipeId;
        if (c == null) return;
        if (!Komp.IsDigest(c.ExecutableSha256) || string.IsNullOrWhiteSpace(c.Release) || c.Profiles.Length == 0 || c.Artifacts.Count == 0)
            throw new InvalidDataException("Проверьте каталог сборки.");
        var editable = new HashSet<string>(c.Edits.Select(e => e.FileName), StringComparer.OrdinalIgnoreCase) { SettingsEdit.Target };
        foreach (var a in c.Artifacts.Values)
        {
            if (a == null || string.IsNullOrEmpty(a.Source) || a.Size < 0 || !Komp.IsDigest(a.Sha256) || a.Original != null && !Komp.IsDigest(a.Original))
                throw new InvalidDataException("Проверьте описание файла сборки.");
            Komp.CheckArtifactPath(a.Path);
            if (editable.Contains(a.Path))
                throw new InvalidDataException(Ui.T("i.settings.invalid"));
            Komp.At(bundleDir ?? "C:\\", a.Source);
        }
        var choices = new HashSet<string>(StringComparer.Ordinal);
        foreach (var p in c.Profiles)
        {
            if (p == null || !(p.Id == "fixed" || p.Id == "full") || !(p.Language == "en" || p.Language == "ru") || !choices.Add(p.Id + "|" + p.Language + "|" + p.Voice) ||
                p.Artifacts.Length == 0 || p.Artifacts.Any(id => id == null || !c.Artifacts.ContainsKey(id)))
                throw new InvalidDataException("Проверьте варианты сборки в каталоге.");
            var paths = p.Artifacts.Select(id => c.Artifacts[id].Path).ToArray();
            if (p.Id == "full" && c.Edits.Any(e => e.Legacy) && !paths.Contains(SettingsEdit.Plugin, StringComparer.OrdinalIgnoreCase))
                throw new InvalidDataException(Ui.T("i.settings.invalid"));
            // Чем запускать игру, говорит карта (Николай 19:56): путь в игре — исполняемый файл игры или файл этого же варианта (загрузчик OBSE).
            if (p.Launch != null && !Komp.Matches(p.Launch, Komp.Bootstrap) &&
                !(paths.Contains(p.Launch, StringComparer.OrdinalIgnoreCase) && p.Launch.EndsWith(".exe", StringComparison.OrdinalIgnoreCase)))
                throw new InvalidDataException("Программа запуска варианта отсутствует в его файлах: " + p.Launch);
            if (paths.Distinct(StringComparer.OrdinalIgnoreCase).Count() != paths.Length)
                throw new InvalidDataException("Вариант сборки содержит повторяющиеся пути.");
        }
    }

    // Каталог папки сборки; без папки (сборка ещё не скачана) — планировщик без каталога: Inspect узнаёт игру и журнал, Plan недоступен.
    public static KompPlanner Load(string bundleDir)
    {
        if (bundleDir == null) return new KompPlanner(null, null, null);
        var file = Path.Combine(bundleDir, "catalog.json");
        var bytes = File.ReadAllBytes(file);
        return new KompPlanner(Komp.ReadCatalog(Encoding.UTF8.GetString(bytes).TrimStart('\uFEFF')), Path.GetFullPath(bundleDir).TrimEnd('\\'), Komp.HashBytes(bytes));
    }

    public static KompPlanner Empty => new KompPlanner(null, null, null);
    public bool HasCatalog => catalog != null;
    public string Release => catalog?.Release;
    public string GameVersion => catalog?.GameVersion;
    public KompProfile[] Profiles => catalog?.Profiles ?? new KompProfile[0];
    public Dictionary<string, string> VoiceAuthors => catalog?.VoiceAuthors;
    // Legacy receipts have no voice. The first matching primary profile is the
    // historical pair. A requested voice must never silently fall back.
    public KompProfile Profile(string id, string language, string voice = null) =>
        Profiles.FirstOrDefault(p => p.Id == id && p.Language == language && (voice == null || p.Voice == voice));
    public IEnumerable<KompArtifact> Payload(string id, string language, string voice)
    {
        var profile = Profile(id, language, voice) ?? throw new InvalidDataException(Ui.T("i.no.profile"));
        return profile.Artifacts.Select(key => catalog.Artifacts[key]);
    }
    public long ProfileBytes(string id, string language, string voice = null) =>
        Payload(id, language, voice).Sum(a => a.Size);
    // Room for the files an installation writes. Shared files need none when the pack folder can link into the game.
    // Switching speech requires room for original BSA backups in addition to the selected files.
    // [TESTED: 2026-12-20 · komp040_transfer.py --cycle, voice change and restore]
    public static long StagingBytes(string root, string bundle, IEnumerable<KompArtifact> payload, KompInstalled saved, HashSet<string> verify)
    {
        bool? links = null;
        var prior = (saved?.Files ?? Array.Empty<KompInstalledFile>()).ToDictionary(f => f.Path, StringComparer.OrdinalIgnoreCase);
        long bytes = 0;
        long Existing(string path)
        {
            var f = new FileInfo(Komp.At(root, path));
            return f.Exists ? f.Length : 0;
        }
        foreach (var a in payload)
        {
            if (prior.TryGetValue(a.Path, out var item))
            {
                prior.Remove(a.Path);
                if (Komp.Matches(item.Sha256, a.Sha256) && File.Exists(Komp.At(root,a.Path))) continue;
            }
            else bytes += Existing(a.Path); // Every pre-existing destination needs a backup.
            verify.Add(a.Sha256);
            if (a.Shared && (links ?? (links = Delta.CanShare(bundle, root))).Value) continue;
            bytes += a.Size;
        }
        foreach (var item in prior.Values)
            if (item.RestoreHash != null) bytes += Existing(Komp.Originals + item.Path);
        return bytes;
    }

    public string SourceOf(KompOperation op) => Komp.At(BundleDir, op.Source);
    // Every file the pack folder holds by its catalogue, for all variants.
    internal IEnumerable<string> Sources => catalog.Artifacts.Values.Select(a => a.Source).Distinct(StringComparer.OrdinalIgnoreCase);

    public KompInstalled Installation(KompPlan plan, string root, string fingerprint)
    {
        var profile = Profile(plan.Target, plan.Language, plan.Voice) ?? throw new InvalidDataException(Ui.T("i.no.profile"));
        var files = profile.Artifacts.Select(id => catalog.Artifacts[id]).Select(a => new KompInstalledFile { Path = a.Path, Sha256 = a.Sha256, Original = a.Original }).ToArray();
        var shipping = new FileInfo(Komp.At(root, Komp.Shipping));
        return new KompInstalled
        {
            Profile = plan.Target, Language = plan.Language, Voice = profile.Voice, Version = plan.Release, Files = files, RecipeId = RecipeId, TargetGame = catalog.GameVersion,
            Launch = new KompLaunch { Entry = LaunchEntry(profile, files), Arguments = profile.Arguments, Fingerprint = fingerprint, ShippingSize = shipping.Length, ShippingWriteTime = shipping.LastWriteTimeUtc.Ticks }
        };
    }

    // Программа запуска — из карты; карта её не называет — исполняемый файл игры.
    static string LaunchEntry(KompProfile profile, KompInstalledFile[] files) => profile.Launch ?? Komp.Bootstrap;

    // Multiple releases can be cached. Match the journal before offering to change the installed edition.
    internal static string InstalledMap(string root, string local)
    {
        KompInstalled journal;
        try { journal = KompPlanner.ReadJournal(root); }
        catch (Exception ex) when (ex is IOException || ex is UnauthorizedAccessException || ex is InvalidDataException ||
                                    ex is ArgumentException || ex is InvalidOperationException)
        { MetalWindow.Log("Ошибка чтения журнала: " + ex.Message); return null; }
        if (journal == null) return null;
        var dirs = new List<string>();
        try { dirs.AddRange(Directory.GetDirectories(root, "Krinik_*")); }
        catch (Exception ex) when (ex is IOException || ex is UnauthorizedAccessException)
        { MetalWindow.Log("Ошибка чтения папок сборки: " + ex.Message); }
        if (BuildUpdate.LocalBundle(local) != null) dirs.Add(local);
        // A hand-unpacked copy can lack the downloader marker. Accept the canonical
        // directory only when its catalogue matches the digest in the installed receipt.
        // [TESTED: 2026-12-20 · komp110_extension.py, InstalledMap without a marker]
        var number = Feed.ParseVersion(journal.Version);
        string canonical = number != null && Komp.IsDigest(journal.RecipeId) ? Delta.Stem(number) : null;
        foreach (var dir in dirs)
        {
            if (dir != local && !string.Equals(Path.GetFileName(dir), canonical, StringComparison.OrdinalIgnoreCase) &&
                !File.Exists(Path.Combine(dir, "pack", ".krinik_unpacked"))) continue;
            try
            {
                var file = Path.Combine(dir, "catalog.json");
                if (!File.Exists(file)) continue;
                if (Komp.IsDigest(journal.RecipeId))
                {
                    if (Komp.Matches(Komp.Hash(file), journal.RecipeId)) return dir;
                }
                else if (KompPlanner.Load(dir).Release == journal.Version) return dir;
            }
            catch (Exception ex) when (ex is IOException || ex is UnauthorizedAccessException || ex is InvalidDataException ||
                                        ex is ArgumentException || ex is InvalidOperationException)
            { MetalWindow.Log("Ошибка чтения карты: " + ex.Message); }
        }
        return null;
    }

    // A pre-0.6.0 uninstall leaves the backup receipt behind. Only recover a missing
    // primary if the installation left evidence beyond the receipt itself. Stock
    // destinations survive removal, so check their saved originals instead.
    public static KompInstalled ReadJournal(string root)
    {
        string journal = Komp.At(root, Komp.Journal), copy = Komp.At(root, Komp.JournalCopy);
        bool hasPrimary = File.Exists(journal);
        try { if (hasPrimary) return Komp.ReadInstalled(File.ReadAllText(journal, Encoding.UTF8)); }
        catch (Exception ex) when (File.Exists(copy) && (ex is InvalidDataException || ex is ArgumentException || ex is InvalidOperationException))
        { MetalWindow.Log("The receipt of the installation is damaged, its copy is read: " + ex.Message); }
        if (!File.Exists(copy)) return null;
        var saved = Komp.ReadInstalled(File.ReadAllText(copy, Encoding.UTF8));
        if (hasPrimary) return saved;
        // A path alone can belong to another mod after a legacy removal, and a file with the same bytes to another copy of the same mod, OBSE64 for
        // instance. So half of the files have to stand, by name and size, and then one digest has to agree. The small files are tried first.
        string Marker(KompInstalledFile file) => file.RestoreHash == null ? file.Path : Komp.Originals + file.Path;
        var standing = saved.Files.Where(file =>
        {
            Komp.CheckArtifactPath(file.Path);
            var info = new FileInfo(Komp.At(root, Marker(file)));
            return info.Exists && (file.RestoreHash != null || !file.Bytes.HasValue || info.Length == file.Bytes.Value);
        }).ToArray();
        if (standing.Length * 2 < saved.Files.Length) return null;
        return standing.OrderBy(f => f.Bytes ?? long.MaxValue)
            .Any(f => Komp.Matches(Komp.Hash(Komp.At(root, Marker(f))), f.RestoreHash ?? f.Sha256)) ? saved : null;
    }

    // Written through to the disk like the receipt itself, a power cut is what the copy is for.
    internal static void CopyJournal(string root, string text)
    {
        var copy = Komp.At(root, Komp.JournalCopy);
        try
        {
            var temporary = copy + ".new";
            File.Delete(temporary);
            KompInstall.Save(temporary, text);
            Komp.MoveOver(temporary, copy);
        }
        catch (Exception ex) when (ex is IOException || ex is UnauthorizedAccessException)
        { MetalWindow.Log("The copy of the receipt was not written: " + ex.Message); }   // the installation itself is whole
    }

    // startup — при показе окна: хеш исполняемого файла игры и файлов журнала не читается, если размер и время записи совпадают с записанными.
    public KompGame Inspect(string root, bool verifyPendingResult = false, bool startup = false) => Examine(root, verifyPendingResult, startup, null);

    // kept: settings files of the player that stay in the game, with the digest the plan has seen. They are compared with it and not passed over.
    internal KompGame Examine(string root, bool verifyPendingResult, bool startup, IDictionary<string, string> kept)
    {
        if (root == null) return new KompGame { Status = "unselected" };
        root = Path.GetFullPath(root).TrimEnd('\\');
        if (!Komp.IsGameFolder(root)) return new KompGame { Status = "invalid", Root = root };
        KompInstalled saved = null;
        try { saved = ReadJournal(root); }
        catch (Exception ex) when (ex is IOException || ex is InvalidDataException || ex is ArgumentException || ex is InvalidOperationException || ex is UnauthorizedAccessException) { }
        var shipping = new FileInfo(Komp.At(root, Komp.Shipping));
        bool fast = startup && saved?.Launch != null && Komp.IsDigest(saved.Launch.Fingerprint) && saved.Launch.ShippingSize == shipping.Length &&
                    saved.Launch.ShippingWriteTime == shipping.LastWriteTimeUtc.Ticks;
        string fingerprint = fast ? saved.Launch.Fingerprint : Komp.Hash(shipping.FullName);
        var game = new KompGame { Root = root, Fingerprint = fingerprint, Version = catalog?.GameVersion, Build = catalog?.GameBuild };
        if (!verifyPendingResult && File.Exists(Komp.At(root, Komp.Pending))) { game.Status = "interrupted"; return game; }
        if (catalog == null)
        {
            // Без папки сборки: журнал есть — сборка стоит (её версию называет журнал); нет — чистая игра.
            game.Status = saved != null ? "installed-unknown" : "catalog-missing";
            game.Installed = saved;
            return game;
        }
        if (!CompatibleGame(root, fingerprint))
        { game.Status = "unsupported"; game.Installed = saved; return game; }
        if (saved == null)
        {
            game.Status = File.Exists(Komp.At(root, Komp.Journal)) ? "incomplete" : "ready";
            return game;
        }
        game.Installed = saved;
        // Журнал другого выпуска — установка, которую можно обновить или удалить по журналу, а не тупик (баг 01 эпика 78).
        // A refresh under the same release number can replace the catalog. Compare against
        // the installed journal first, then let Plan check each existing file before migration.
        if (saved.Version != catalog.Release || (Komp.IsDigest(saved.RecipeId) && !Komp.Matches(saved.RecipeId, RecipeId)))
        { game.Status = "outdated"; return game; }
        var profile = Profile(saved.Profile, saved.Language, saved.Voice);
        try
        {
            if (profile == null || !profile.Arguments.SequenceEqual(saved.Launch?.Arguments ?? new string[0]) ||
                !ValidJournal(root, saved, profile, verifyFiles: !fast, kept: kept) ||
                saved.Launch != null && (!Komp.Matches(saved.Launch.Entry, LaunchEntry(profile, saved.Files)) || !File.Exists(Komp.At(root, saved.Launch.Entry))))
            { game.Status = "incomplete"; return game; }
        }
        catch (Exception ex) when (ex is IOException || ex is UnauthorizedAccessException || ex is InvalidDataException || ex is ArgumentException)
        { game.Status = "incomplete"; return game; }
        game.Status = PendingEdits(saved) == 0 ? "installed" : "incomplete";
        return game;
    }

    bool CompatibleGame(string root, string fingerprint) =>
        (Komp.Matches(fingerprint, catalog.ExecutableSha256) || Games.GameImage(root, fingerprint)) &&
        catalog.RequiredFiles.All(f => File.Exists(Komp.At(root, f)));

    internal int PendingEdits(KompInstalled saved) =>
        SettingsChanges.Count(edit => edit.Edition == saved.Profile && !saved.AppliedEdits.Contains(edit.Id));

    internal RepairAudit Verify(string root, KompInstalled saved, Job job, Func<bool> cancelled)
    {
        if (saved == null || saved.Version != Release || !Komp.Matches(saved.RecipeId, RecipeId))
            throw new InvalidDataException(Ui.T("setup.no.map"));
        var profile = Profile(saved.Profile, saved.Language, saved.Voice);
        if (!Komp.IsGameFolder(root)) throw new InvalidDataException(Ui.T("u.unsupported"));
        if (profile == null) throw new InvalidDataException(Ui.T("i.bad.receipt"));
        string shipping = Komp.At(root, Komp.Shipping);
        long shippingBytes = new FileInfo(shipping).Length;
        long done = 0, total = checked(shippingBytes + ProfileBytes(saved.Profile, saved.Language, saved.Voice));
        job.Enter(Job.Stage.Verify, 0, total);
        void Progress(long bytes) => job.Set(Math.Min(total, done + bytes), total);
        if (!CompatibleGame(root, Feed.Sha256(shipping, Progress, cancelled)))
            throw new InvalidDataException(Ui.T("u.unsupported"));
        done = shippingBytes;
        if (!ValidJournal(root, saved, profile, true, metadataOnly:true) ||
            saved.Launch != null && !Komp.Matches(saved.Launch.Entry, LaunchEntry(profile, saved.Files)))
            throw new InvalidDataException(Ui.T("i.bad.receipt"));
        // An older reader installed the same recipe without retaining the switches.
        // Repair can rebuild this part of the receipt after validating ownership.
        bool sameFlags = profile.Arguments.SequenceEqual(saved.Launch?.Arguments ?? new string[0]);
        var result = new RepairAudit { Edits = PendingEdits(saved) + (sameFlags ? 0 : 1) };
        bool? links = null;
        var byPath = saved.Files.ToDictionary(f => f.Path, StringComparer.OrdinalIgnoreCase);
        foreach (var item in Payload(saved.Profile, saved.Language, saved.Voice))
        {
            if (cancelled()) throw new OperationCanceledException();
            var path = Komp.At(root, item.Path);
            if (Directory.Exists(path)) throw new InvalidDataException(Ui.F("u.conflict", item.Path, Ui.T("i.c.folder")));
            var receipt = byPath[item.Path];
            if (receipt.RestoreHash != null)
            {
                var backup = Komp.At(root, Komp.Originals + item.Path);
                if (!File.Exists(backup) || !Komp.Matches(receipt.RestoreHash, Feed.Sha256(backup, null, cancelled)))
                    throw new InvalidDataException(Ui.F("u.conflict", item.Path, Ui.T("i.c.backup")));
            }
            string actual = File.Exists(path) ? Feed.Sha256(path, Progress, cancelled) : null;
            done += item.Size;
            job.Set(done, total);
            if (receipt.Bytes.HasValue && receipt.Bytes.Value != item.Size)
                throw new InvalidDataException(Ui.T("i.bad.receipt"));
            if (Komp.Matches(actual, item.Sha256)) continue;
            result.Files.Add(item.Path, actual);
            if (!item.Shared || !(links ?? (links = Delta.CanShare(BundleDir, root))).Value)
                result.StageBytes = checked(result.StageBytes + item.Size);
            if (actual == null) continue;
            if (!File.Exists(result.BackupPath(root, item.Path)))
                result.BackupBytes = checked(result.BackupBytes + new FileInfo(path).Length);
        }
        return result;
    }

    bool ValidJournal(string root, KompInstalled installed, KompProfile profile, bool verifyFiles, bool metadataOnly = false,
                      IDictionary<string, string> kept = null)
    {
        var expected = profile.Artifacts.Select(id => catalog.Artifacts[id]).ToArray();
        if (installed.Files == null || installed.Files.Length != expected.Length || installed.Files.Any(f => f == null || string.IsNullOrEmpty(f.Path))) return false;
        var byPath = installed.Files.ToDictionary(f => f.Path, StringComparer.OrdinalIgnoreCase);
        return expected.All(a => byPath.TryGetValue(a.Path, out var f) && Komp.Matches(f.Sha256, a.Sha256) &&
            Komp.Matches(f.Original, a.Original) && (f.Preinstalled == null || Komp.IsDigest(f.Preinstalled)) && (metadataOnly || Intact(f)));

        bool Intact(KompInstalledFile f)
        {
            var info = new FileInfo(Komp.At(root, f.Path));
            if (kept != null && kept.TryGetValue(f.Path, out var seen)) return Komp.Matches(Komp.TryHash(info.FullName), seen);
            if (!info.Exists || f.Bytes.HasValue && info.Length != f.Bytes.Value) return false;
            if (!verifyFiles && f.Bytes == info.Length && f.WriteTime == info.LastWriteTimeUtc.Ticks) return true;
            return Komp.Matches(Komp.Hash(info.FullName), f.Sha256);
        }
    }

    // intent: install (вариант target на языке language) · remove (target clean — чистая игра; fixed — с полной на исправленную ваниль).
    public KompPlan Plan(KompGame game, string intent, string target, string language) =>
        PlanVoice(game, intent, target, language, null);

    public KompPlan PlanVoice(KompGame game, string intent, string target, string language, string voice) =>
        PlanSnapshot(game, intent, target, language, voice, out _);

    internal KompPlan PlanSnapshot(KompGame game, string intent, string target, string language, string voice, out KompInstalled receipt, RepairAudit audit = null)
    {
        bool validateReceipt = game.Status == "incomplete" &&
            ((intent == "remove" && target == "clean") || (intent == "install" && game.Installed != null));
        if (catalog == null || game.Root == null || !(game.Status == "ready" || game.Status == "installed" || game.Status == "outdated" || validateReceipt))
            throw new InvalidOperationException(Ui.T("i.pick.supported"));
        var current = Inspect(game.Root);
        receipt = current.Installed;
        if ((receipt == null) != (game.Installed == null) ||
            receipt != null && Komp.WriteInstalled(receipt) != Komp.WriteInstalled(game.Installed))
            throw new InvalidOperationException(Ui.T("i.changed"));
        if (intent == "install" && current.Status == "outdated" && Komp.IsDigest(receipt?.RecipeId))
        {
            // Validate ownership against the original recipe when it is still in the local cache.
            var map = InstalledMap(game.Root, BundleDir);
            if (map != null)
            {
                var old = Load(map);
                var original = old.Profile(receipt.Profile, receipt.Language, receipt.Voice);
                if (old.RecipeId != receipt.RecipeId || original == null ||
                    !old.ValidJournal(game.Root, receipt, original, true, metadataOnly: true))
                    throw new InvalidDataException(Ui.T("i.bad.receipt"));
            }
        }
        if (current.Status != game.Status || !Komp.Matches(current.Fingerprint, game.Fingerprint)) throw new InvalidOperationException(Ui.T("i.changed"));
        if (intent == "install" && current.Installed != null &&
            ReleaseNumber.Parse(current.Installed.Version) > ReleaseNumber.Parse(catalog.Release))
            throw new InvalidOperationException(Ui.T("i.changed"));
        if (validateReceipt)
        {
            // Validate every journal claim against this exact recipe before accepting absent pack-only files.
            var installedProfile = Profile(current.Installed?.Profile, current.Installed?.Language, current.Installed?.Voice);
            if (installedProfile == null || !ValidJournal(game.Root, current.Installed, installedProfile, true, metadataOnly: true))
                throw new InvalidDataException(Ui.T("i.bad.receipt"));
        }
        if (intent == "remove")
        {
            if (current.Installed == null || target != "clean" && !(target == "fixed" && current.Installed.Profile == "full")) throw new InvalidOperationException(Ui.T("i.no.remove"));
            language = current.Installed.Language;
            voice = current.Installed.Voice;
        }
        else if (target == "clean") throw new InvalidOperationException(Ui.T("i.no.remove"));

        var profile = target == "clean" ? null : Profile(target, language, voice) ?? throw new InvalidOperationException(Ui.T("i.no.profile"));
        // A full Inspect just verified every installed entry. Never use a startup-only result here.
        bool inspected = current.Status == "installed";
        var work = Operations(game.Root, profile, current.Installed, audit,
            (file, item, prior) => inspected && prior != null ? prior.Sha256 : Komp.TryHash(file),
            (file, prior) => Komp.Matches(Komp.TryHash(file), prior.RestoreHash));
        var shipped = new HashSet<string>(catalog.Profiles.SelectMany(p => p.Plugins).Concat(catalog.StockPlugins), StringComparer.OrdinalIgnoreCase);
        var foreign = Directory.EnumerateFiles(Komp.At(game.Root, Komp.Data))
            .Where(f => f.EndsWith(".esp", StringComparison.OrdinalIgnoreCase) || f.EndsWith(".esm", StringComparison.OrdinalIgnoreCase))
            .Select(Path.GetFileName).Where(n => !shipped.Contains(n)).OrderBy(n => n, StringComparer.OrdinalIgnoreCase).ToArray();
        return new KompPlan
        {
            Release = catalog.Release, Target = target, Language = target == "clean" ? "original" : language, Voice = profile?.Voice ?? "original",
            Applicable = work.All(o => o.Kind != "conflict"), Bytes = work.Sum(o => o.Bytes),
            Plugins = profile?.Plugins ?? catalog.StockPlugins, ForeignPlugins = foreign, Operations = work
        };
    }

    // The look before a download: what would the installer refuse, and which settings of the player would it put aside. A full pack holds 14 GB, so a
    // file with the size and time of the receipt counts as unchanged and only the others are read, by `read`. A receipt without sizes tells nothing,
    // then the settings alone are read. The installer reads every byte again under its lock and has the last word.
    // [TESTED: 2026-12-24 · KUMM komp056_settings.py S10 and S11, komp_updates_install.py U20 to U24]
    internal KompOperation[] Foresee(string root, KompInstalled receipt, string target, string language, string voice, Func<string, string> read)
    {
        var profile = Profile(target, language, voice) ?? throw new InvalidOperationException(Ui.T("i.no.profile"));
        return Operations(root, profile, receipt, null, (path, item, prior) =>
        {
            var file = new FileInfo(path);
            if (!file.Exists) return null;
            if (prior == null) return item.Original ?? item.Sha256;   // Whatever it holds is backed up. Being there is enough.
            bool same = prior.Bytes.HasValue ? file.Length == prior.Bytes && file.LastWriteTimeUtc.Ticks == prior.WriteTime
                                             : !KompArtifact.IsSettings(prior.Path, prior.Original);
            return same ? prior.Sha256 : read(path);
        }, (backup, prior) => File.Exists(backup));
    }

    // current: the digest of the file in the game, null when there is none. saved: is the original behind it still whole.
    KompOperation[] Operations(string root, KompProfile profile, KompInstalled receipt, RepairAudit audit,
                               Func<string, KompArtifact, KompInstalledFile, string> current, Func<string, KompInstalledFile, bool> saved)
    {
        var wanted = (profile?.Artifacts ?? new string[0]).Select(id => catalog.Artifacts[id]).ToDictionary(a => a.Path, StringComparer.OrdinalIgnoreCase);
        var installed = (receipt?.Files ?? new KompInstalledFile[0]).ToDictionary(f => f.Path, StringComparer.OrdinalIgnoreCase);
        var work = new List<KompOperation>();
        foreach (var path in wanted.Keys.Concat(installed.Keys).Distinct(StringComparer.OrdinalIgnoreCase).OrderBy(p => p, StringComparer.OrdinalIgnoreCase))
        {
            Komp.CheckArtifactPath(path);
            wanted.TryGetValue(path, out var item);
            installed.TryGetValue(path, out var prior);
            var target = Komp.At(root, path);
            work.Add(Directory.Exists(target) ? new KompOperation { Kind = "conflict", Path = path, Reason = Ui.T("i.c.folder") }
                : Compare(path, item, prior, current(target, item, prior),
                          prior?.RestoreHash == null || saved(Komp.At(root, Komp.Originals + path), prior), audit));
        }
        return work.ToArray();
    }

    static KompOperation Compare(string path, KompArtifact needed, KompInstalledFile prior, string current, bool saved, RepairAudit audit)
    {
        var backup = Komp.Originals + path;
        if (!saved) return new KompOperation { Kind = "conflict", Path = path, Reason = Ui.T("i.c.backup") };
        if (needed != null && prior != null && !Komp.Matches(prior.Original, needed.Original))
            return new KompOperation { Kind = "conflict", Path = path, Reason = Ui.T("i.c.originals") };
        if (audit != null && prior != null && needed != null)
        {
            if (audit.Files.TryGetValue(path, out var observed))
            {
                if (!Komp.Matches(current, observed)) throw new InvalidOperationException(Ui.T("i.changed"));
                return new KompOperation { Kind = current == null ? "write" : "repair", Path = path, Seen = current,
                    Source = needed.Source, Bytes = needed.Size, Sha256 = needed.Sha256, Shared = needed.Shared };
            }
            if (!Komp.Matches(current, prior.Sha256)) throw new InvalidOperationException(Ui.T("i.changed"));
        }
        if (needed != null && prior != null && Komp.Matches(current, prior.Sha256) && Komp.Matches(current, needed.Sha256))
            return new KompOperation { Kind = "keep", Path = path, Sha256 = needed.Sha256 };
        // The settings of the player. They stay when the pack has nothing new for them. Otherwise a copy is kept and the file of the pack is placed.
        string own = prior != null && current != null && !Komp.Matches(current, prior.Sha256) && KompArtifact.IsSettings(path, prior.Original) ? current : null;
        if (own != null && needed != null)
            return Komp.Matches(own, needed.Sha256) ? new KompOperation { Kind = "keep", Path = path, Sha256 = needed.Sha256 }
                : Komp.Matches(prior.Sha256, needed.Sha256) ? new KompOperation { Kind = "own", Path = path, Sha256 = needed.Sha256, Seen = own }
                : new KompOperation { Kind = "repair", Path = path, Source = needed.Source, Bytes = needed.Size, Sha256 = needed.Sha256, Shared = needed.Shared, Seen = own };
        if (needed != null)
        {
            // Restore only absent pack-owned files. An edited file or missing stock replacement stays a conflict.
            if (prior != null && current == null && prior.Original == null)
                return new KompOperation { Kind = "write", Path = path, Source = needed.Source, Bytes = needed.Size, Sha256 = needed.Sha256, Shared = needed.Shared };
            if (prior != null && !Komp.Matches(current, prior.Sha256))
                return new KompOperation { Kind = "conflict", Path = path, Reason = Ui.T(current == null ? "i.c.missing" : "i.c.changed") };
            // Bind the plan to the exact bytes we will back up, including an identical unmanaged copy.
            if (prior == null && !Komp.Matches(current, needed.Original))
            {
                if (current == null)
                    return new KompOperation { Kind = "conflict", Path = path, Reason = Ui.T("i.c.foreign") };
                return new KompOperation { Kind = "replace", Path = path, Source = needed.Source,
                    Bytes = needed.Size, Sha256 = needed.Sha256, Preinstalled = current, Shared = needed.Shared };
            }
            return new KompOperation { Kind = current == null ? "write" : "replace", Path = path, Source = needed.Source, Bytes = needed.Size, Sha256 = needed.Sha256, Shared = needed.Shared };
        }
        if (current == null && prior.RestoreHash == null) return new KompOperation { Kind = "absent", Path = path };
        if (own == null && !Komp.Matches(current, prior.Sha256)) return new KompOperation { Kind = "conflict", Path = path, Reason = Ui.T("i.c.missing") };
        if (prior.RestoreHash == null) return new KompOperation { Kind = "remove", Path = path, Seen = own };
        return new KompOperation { Kind = "restore", Path = path, Source = backup, Sha256 = prior.RestoreHash, Seen = own };
    }
}

// Раскладка плана в игру одной транзакцией: всё готовится во временной папке .komp/transaction, затем файлы встают на места по одному, а запись undo.json
// позволяет откатить прерванное (выключили компьютер посреди записи). Перенесено из KOMP `InstallTransaction.cs`. [NOT-TESTED]
sealed class KompInstall
{
    sealed class Change { public string Path, Before, After; }
    readonly KompPlanner planner;

    public KompInstall(KompPlanner planner) { this.planner = planner; }

    // progress(сделано, всего) — для полосы «Устанавливаем сборку»: операции плана, затем записи файлов.
    public KompGame Apply(KompGame game, string intent, KompPlan confirmed, Action<int, int> progress = null) =>
        ApplyCore(game, intent, confirmed.Target, confirmed.Target == "clean" ? game.Installed.Language : confirmed.Language,
                  confirmed.Voice, confirmed, progress, out _);

    // Network installation confirms the transfer separately. Build the actual operations
    // once, under the writer lock. Callers with an explicit plan still compare its key.
    internal KompPlan InstallChoice(KompGame game, string target, string language, string voice, Action<int,int> progress, RepairAudit audit = null)
    {
        ApplyCore(game, "install", target, language, voice, null, progress, out var plan, audit);
        return plan;
    }

    KompGame ApplyCore(KompGame game, string intent, string edition, string language, string voice, KompPlan confirmed,
                       Action<int,int> progress, out KompPlan applied, RepairAudit audit = null)
    {
        var root = game.Root ?? throw new InvalidOperationException(Ui.T("i.pick.supported"));
        using (Lock(root))
        {
            if (Komp.GameRunningFrom(root)) throw new InvalidOperationException(Ui.T("i.close.game"));
            if (File.Exists(Komp.At(root, Komp.Pending))) throw new InvalidOperationException(Ui.T("i.recover.first"));
            var plan = applied = planner.PlanSnapshot(game, intent, edition, language, voice, out var prior, audit);
            if (confirmed != null && (!plan.Applicable || plan.Key() != confirmed.Key()))
                throw new InvalidOperationException(Ui.T("i.changed"));
            if (!plan.Applicable) return game;

            var next = plan.Target == "clean" ? null : planner.Installation(plan, root, game.Fingerprint);
            var oldFiles = (prior?.Files ?? new KompInstalledFile[0]).ToDictionary(f => f.Path, StringComparer.OrdinalIgnoreCase);
            var newFiles = (next?.Files ?? new KompInstalledFile[0]).ToDictionary(f => f.Path, StringComparer.OrdinalIgnoreCase);
            var kept = plan.Operations.Where(o => o.Kind == "own").ToDictionary(o => o.Path, o => o.Seen, StringComparer.OrdinalIgnoreCase);
            var changes = new List<Change>();
            var work = Komp.At(root, Komp.Work);
            RemoveWork(work);
            Directory.CreateDirectory(work);
            int total = plan.Operations.Length * 2 + 1, done = 0;
            try
            {
                foreach (var op in plan.Operations)
                {
                    oldFiles.TryGetValue(op.Path, out var oldFile);
                    newFiles.TryGetValue(op.Path, out var newFile);
                    var target = Komp.At(root, op.Path);
                    if (newFile != null) newFile.Preinstalled = oldFile?.Preinstalled ?? op.Preinstalled;
                    var original = newFile?.RestoreHash ?? oldFile?.RestoreHash;
                    var backupPath = Komp.Originals + op.Path;
                    var backup = Komp.At(root, backupPath);
                    if (oldFile != null) RequireHash(backup, original);
                    // Back up the player's original before the first replacement, including a prior translation.
                    if (newFile != null && oldFile == null && original != null) Stage(changes, work, root, backupPath, null, target, original);
                    switch (op.Kind)
                    {
                        case "absent": RequireHash(target, null); break;
                        case "keep":
                        case "own": break; // Verified by the locked plan and checked again before commit.
                        case "repair":
                            KeepCopy(root, work, op);
                            Stage(changes, work, root, op.Path, op.Seen, planner.SourceOf(op), op.Sha256, op.Shared);
                            break;
                        case "write":
                        case "replace": Stage(changes, work, root, op.Path, op.Kind == "write" ? null : oldFile?.Sha256 ?? original, planner.SourceOf(op), op.Sha256, op.Shared); break;
                        case "remove":
                        case "restore":
                            if (op.Seen != null) KeepCopy(root, work, op);
                            Stage(changes, work, root, op.Path, op.Seen ?? oldFile.Sha256, op.Kind == "restore" ? backup : null, op.Sha256);
                            if (original != null) Stage(changes, work, root, backupPath, original, null, null);
                            break;
                    }
                    progress?.Invoke(++done, total);
                }
                if (next != null)
                {
                    var staged = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
                    for (int i = 0; i < changes.Count; i++) if (changes[i].After != null) staged[changes[i].Path] = Path.Combine(work, i + ".new");
                    next.Files = next.Files.Select(f =>
                    {
                        // The receipt names the file of the pack. With the size of the player's own file it would contradict the catalogue, so size and
                        // time are left out.
                        if (kept.ContainsKey(f.Path)) return f;
                        var info = new FileInfo(staged.TryGetValue(f.Path, out var tmp) ? tmp : Komp.At(root, f.Path));
                        var c = f.Copy(); c.Bytes = info.Length; c.WriteTime = info.LastWriteTimeUtc.Ticks; return c;
                    }).ToArray();
                }
                if (next != null) StageSettings(changes, root, work, prior, next);
                var journal = Komp.At(root, Komp.Journal);
                if (prior == null) RequireHash(journal, null);
                else if (Komp.WriteInstalled(KompPlanner.ReadJournal(root)) != Komp.WriteInstalled(prior)) throw new InvalidOperationException(Ui.T("i.changed"));
                var nextJournal = Path.Combine(work, "next.json");
                if (next != null) Save(nextJournal, Komp.WriteInstalled(next));
                // A missing primary is not a deletion. When only the copy survives it
                // must still be restored by Undo, even at the last progress callback.
                var journalHash = Komp.TryHash(journal);
                if (journalHash != null || next != null)
                    Stage(changes, work, root, Komp.Journal, journalHash, next == null ? null : nextJournal, Komp.TryHash(nextJournal));
                if (next == null)
                {
                    var copyHash = Komp.TryHash(Komp.At(root, Komp.JournalCopy));
                    if (copyHash != null) Stage(changes, work, root, Komp.JournalCopy, copyHash, null, null);
                }
                if (Komp.GameRunningFrom(root)) throw new InvalidOperationException(Ui.T("i.close.game"));
                var beforeCommit = planner.Inspect(root);
                if (beforeCommit.Status != game.Status || !Komp.Matches(beforeCommit.Fingerprint, game.Fingerprint)) throw new InvalidOperationException(Ui.T("i.changed"));

                Save(Path.Combine(work, "prepare.json"), WriteChanges(changes));
                File.Move(Path.Combine(work, "prepare.json"), Komp.At(root, Komp.Pending));
                for (int index = 0; index < changes.Count; index++)
                {
                    var change = changes[index];
                    var destination = Komp.At(root, change.Path);
                    RequireHash(destination, change.Before);
                    var staged = Path.Combine(work, index + ".new");
                    var displaced = Path.Combine(work, index + ".previous");
                    if (change.After != null) RequireHash(staged, change.After);
                    if (change.Before == null && change.After != null)
                    {
                        Directory.CreateDirectory(Path.GetDirectoryName(destination));
                        File.Move(staged, destination);
                    }
                    else if (change.Before != null)
                    {
                        // Two renames, never File.Replace: that one opens the new file, and a linked file may be open elsewhere,
                        // belong to somebody else or be the very file it replaces. Undo knows the moment between the two.
                        Delta.MoveFile(destination, displaced);
                        if (change.After != null) Delta.MoveFile(staged, destination);
                        if (!Komp.Matches(Komp.Hash(displaced), change.Before))
                        {
                            // Файл изменила другая программа между проверкой и переносом: её байты возвращаются на место.
                            RequireHash(destination, change.After);
                            if (change.After != null) Delta.MoveFile(destination, staged);
                            Delta.MoveFile(displaced, destination);
                            throw new InvalidDataException(Ui.F("i.moved.under", change.Path));
                        }
                    }
                    RequireHash(destination, change.After);
                    progress?.Invoke(Math.Min(total, plan.Operations.Length + (index + 1) * plan.Operations.Length / Math.Max(1, changes.Count)), total);
                }
                var verified = planner.Examine(root, true, false, kept);
                if (verified.Status != (next == null ? "ready" : "installed") || !Komp.Matches(verified.Fingerprint, game.Fingerprint))
                    throw new InvalidDataException(Ui.T("i.verify.failed"));
                File.Move(Komp.At(root, Komp.Pending), Path.Combine(work, "done.json"));
                if (next != null) KompPlanner.CopyJournal(root, Komp.WriteInstalled(next));
                RemoveEmptyFolders(root, changes);
                progress?.Invoke(total, total);
                return verified;
            }
            catch
            {
                Undo(root, work);
                throw;
            }
            finally
            {
                if (!File.Exists(Komp.At(root, Komp.Pending))) TryRemoveWork(work);
            }
        }
    }

    // The player's version of a file, once by its digest. A retry finds the copy of the first attempt. A copy the player has changed since is his: never
    // overwrite it, the next one stands beside it with a number.
    static void KeepCopy(string root, string work, KompOperation op, string source = null)
    {
        string first = RepairAudit.BackupPath(root, op.Path, op.Seen), copy = first;
        for (int number = 2; File.Exists(copy); number++)
        {
            if (Komp.Matches(Komp.TryHash(copy), op.Seen)) return;
            copy = first + "." + number;
        }
        // A failed copy stays in the transaction workspace, the next attempt writes it anew.
        var temporary = Path.Combine(work, "repair.tmp");
        File.Delete(temporary);
        CopyVerified(source ?? Komp.At(root, op.Path), temporary, op.Seen);
        Directory.CreateDirectory(Path.GetDirectoryName(copy));
        File.Move(temporary, copy);
    }

    // The edit and the updated receipt are part of the same undo record. A user's
    // mutable settings are never tracked as immutable mod files. Keep history across edition switches.
    void StageSettings(List<Change> changes, string root, string work, KompInstalled prior, KompInstalled next)
    {
        next.AppliedEdits = prior?.AppliedEdits ?? new string[0];
        // Full 0.4.1 was the first catalog with this rule. A legacy installer
        // could omit its receipt. Carry uncertainty across a switch to Fixed.
        const string visible = SettingsEdit.LegacyVisible;
        next.PreserveQuickbar = prior != null && !next.AppliedEdits.Contains(visible) &&
            (prior.PreserveQuickbar || (prior.Profile == "full" &&
             ReleaseNumber.Parse(prior.Version) >= ReleaseNumber.Parse("0.4.1")));
        var pending = planner.SettingsChanges.Where(edit => edit.Edition == next.Profile && !next.AppliedEdits.Contains(edit.Id)).ToArray();
        foreach (var group in pending.GroupBy(e => e.FileName, StringComparer.OrdinalIgnoreCase))
        {
            // Do not turn a managed artifact into a second destination in this transaction.
            if (prior != null && prior.Files.Any(f => Komp.Matches(f.Path, group.Key)))
                throw new InvalidDataException(Ui.T("i.settings.invalid"));
            string path = Komp.At(root, group.Key);
            if (Directory.Exists(path) || (File.Exists(path) && new FileInfo(path).Length > 1024 * 1024))
                throw new InvalidDataException(Ui.F("i.settings.file", path));
            byte[] raw = File.Exists(path) ? File.ReadAllBytes(path) : null;
            bool preserve = next.PreserveQuickbar && group.Any(e => e.Legacy && e.Id == visible);
            byte[] updated;
            try { updated = SettingsEdit.ApplyGroup(raw ?? new byte[0], group, preserve); }
            catch (InvalidDataException ex) { throw new InvalidDataException(Ui.F("i.settings.file", path), ex); }
            if (updated.Length > 1024 * 1024) throw new InvalidDataException(Ui.F("i.settings.file", path));
            if (preserve) next.PreserveQuickbar = false;
            if (raw != null && raw.SequenceEqual(updated)) continue;
            string prepared = Path.Combine(work, "settings.bin");
            File.WriteAllBytes(prepared, updated);
            Stage(changes, work, root, group.Key, raw == null ? null : Komp.HashBytes(raw), prepared, Komp.HashBytes(updated));
        }
        next.AppliedEdits = next.AppliedEdits.Concat(pending.Select(e => e.Id)).ToArray();
    }

    // shared — the source is a large file of the pack folder. Where the drive gives no link it is copied like the others.
    void Stage(List<Change> changes, string work, string root, string relative, string before, string source, string after, bool shared = false)
    {
        var destination = Komp.At(root, relative);
        RequireHash(destination, before);
        var staged = Path.Combine(work, changes.Count + ".new");
        // A linked file is not read here. Its digest is asked right before it takes its place, KrinikOblivionDigests.cs answers from memory for a body
        // whose size and time have not changed since it was read.
        if (after != null && !(shared && Delta.Share(source, staged))) CopyVerified(source, staged, after);
        changes.Add(new Change { Path = relative, Before = before, After = after });
    }

    // Прерванная раскладка (undo.json есть): всё, что успело встать, возвращается как было.
    public KompGame Recover(KompGame game)
    {
        var root = game.Root ?? throw new InvalidOperationException(Ui.T("i.pick.supported"));
        using (Lock(root))
        {
            if (Komp.GameRunningFrom(root)) throw new InvalidOperationException(Ui.T("i.close.game"));
            var work = Komp.At(root, Komp.Work);
            Undo(root, work);
            TryRemoveWork(work);
        }
        return planner.Inspect(root);
    }

    internal static bool Launch(string root, Func<ProcessStartInfo, bool> start)
    {
        using (Lock(root))
        {
            var exe = Games.PlayStart(root);
            if (exe == null) return false;
#if DEBUG
            if (Komp.SecondStand)
            {
                Komp.BindFirstStand(root);
                // Never repair or copy the shared installation receipt while A runs.
                return start(exe);
            }
#endif
            if (Komp.GameRunningFrom(root)) throw new InvalidOperationException(Ui.T("box.play.running"));
            // An installation by 0.5.6 or older has no copy of its receipt, an update by it leaves the copy of the version before. A damaged receipt is no
            // reason to touch the copy: the game starts by that copy then, it is the last whole one.
            string journal = Komp.At(root, Komp.Journal), copy = Komp.At(root, Komp.JournalCopy);
            if (File.Exists(journal) && !Komp.Matches(Komp.TryHash(copy), Komp.Hash(journal)))
            {
                string text = File.ReadAllText(journal, Encoding.UTF8);
                if (Sound(text)) KompPlanner.CopyJournal(root, text);
            }
            return start(exe);
        }
    }

    static bool Sound(string journal)
    {
        try { return Komp.ReadInstalled(journal).Launch != null; }
        catch (Exception ex) when (ex is InvalidDataException || ex is ArgumentException || ex is InvalidOperationException) { return false; }
    }

    static FileStream Lock(string root)
    {
        Komp.CheckRoot(root);
        if (!Komp.IsGameFolder(root)) throw new InvalidOperationException(Ui.T("i.changed"));
        var lockFile = Komp.At(root, ".komp/operation.lock");
        Directory.CreateDirectory(Path.GetDirectoryName(lockFile));
        return new FileStream(lockFile, FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None, 1, FileOptions.DeleteOnClose);
    }

    static string WriteChanges(List<Change> changes) =>
        KompJson.Write(changes.Select(c => (object)new Dictionary<string, object> { ["path"] = c.Path, ["before"] = c.Before, ["after"] = c.After }).ToArray());

    static void Undo(string root, string work)
    {
        var pending = Komp.At(root, Komp.Pending);
        if (!File.Exists(pending)) return;
        Change[] changes;
        try
        {
            changes = (KompJson.Any(File.ReadAllText(pending, Encoding.UTF8)) as object[] ?? new object[0]).Select(o => o as Dictionary<string, object>)
                .Select(d => d == null ? null : new Change { Path = KompJson.Str(d, "path"), Before = KompJson.Str(d, "before"), After = KompJson.Str(d, "after") }).ToArray();
        }
        catch (Exception ex) when (ex is ArgumentException || ex is InvalidOperationException) { throw new InvalidDataException(Ui.T("i.undo.bad"), ex); }
        if (changes.Length == 0 || changes.Any(c => c == null || string.IsNullOrEmpty(c.Path) || c.Before == null && c.After == null ||
            c.Before != null && !Komp.IsDigest(c.Before) || c.After != null && !Komp.IsDigest(c.After)))
            throw new InvalidDataException(Ui.T("i.undo.bad"));
        var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        // The other half of a file that was passed over, its saved original or the file in its place: it is the last copy of a file of the game or the player.
        var alone = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        var restore = new List<(string Path, string Destination, string Previous, string Before, string After, string Placed)>();
        for (int index = 0; index < changes.Length; index++)
        {
            var change = changes[index];
            if (change.Path != Komp.Journal && change.Path != Komp.JournalCopy)
                Komp.CheckArtifactPath(change.Path.StartsWith(Komp.Originals, StringComparison.Ordinal) ? change.Path.Substring(Komp.Originals.Length) : change.Path);
            var destination = Komp.At(root, change.Path);
            if (!seen.Add(change.Path)) throw new InvalidDataException(Ui.T("i.undo.bad"));
            var previous = Path.Combine(work, index + ".previous");
            var staged = Path.Combine(work, index + ".new");
            if (change.Before == null && (change.After == null || File.Exists(staged))) continue;
            if (change.Before != null && !File.Exists(previous)) TakeSavedOriginal(root, work, changes, change, destination, staged, previous);
            if (change.Before != null && !File.Exists(previous))
            {
                // Not moved yet or already back. Whatever has happened to the file since, nothing of it lies here, and it must not close the way back for
                // the others. With the old receipt in its place «Проверить» finds the file and brings it from the pack.
                string now = Directory.Exists(destination) ? null : Komp.TryHash(destination);
                if (Komp.Matches(now, change.Before)) continue;
                // The new file stands and the old one is gone from the workspace. Going on could delete the last trace of an original of the game.
                if (change.After != null && Komp.Matches(now, change.After) && !File.Exists(staged)) RequireHash(destination, change.Before);
                MetalWindow.Log("The way back: " + change.Path + " is gone or changed and its old version does not lie here, it is left as it is");
                alone.Add(change.Path.StartsWith(Komp.Originals, StringComparison.Ordinal) ? change.Path.Substring(Komp.Originals.Length) : Komp.Originals + change.Path);
                continue;
            }
            if (!Directory.Exists(destination) && Komp.Matches(Komp.TryHash(destination), change.Before)) continue;
            if (change.Before != null) RequireHash(previous, change.Before);
            // Stopped between the two renames: the old file waits under its number and the place is empty.
            string placed = Komp.TryHash(destination);
            // Somebody else has changed a file after it was placed. One file must not close the way back for all: it goes into repair-backups.
            if (Directory.Exists(destination)) RequireHash(destination, change.After);
            restore.Add((change.Path, destination, change.Before == null ? null : previous, change.Before, change.After, placed));
        }
        for (int index = restore.Count - 1; index >= 0; index--)
        {
            var change = restore[index];
            // The previous file is already on this volume. A retry recognises restored
            // destinations by their before hash, even if the backup was consumed.
            if (change.Before != null) RequireHash(change.Previous, change.Before);
            RequireHash(change.Destination, change.Placed);
            if (change.Placed != null)
            {
                if (!Komp.Matches(change.Placed, change.After) || alone.Contains(change.Path))
                {
                    MetalWindow.Log("The way back: " + change.Path + " was changed after it was placed or is the last copy, it goes into " + RepairAudit.BackupDir);
                    KeepCopy(root, work, new KompOperation { Path = change.Path, Seen = change.Placed });
                }
                Delta.Erase(change.Destination);
            }
            if (change.Before != null) Delta.MoveFile(change.Previous, change.Destination);
            RequireHash(change.Destination, change.Before);
        }
        File.Move(pending, Path.Combine(work, "done.json"));
    }

    // An installation saves the original of a file before it takes its place. When the workspace has lost the old file, that second copy brings it back.
    // Cut off early, the second copy itself still waits in the workspace under its own number. A file that is only waiting for its turn and has got
    // another body since, by Steam or by the player, stays as it is, and the copy goes into repair-backups before the workspace is deleted.
    // The other way round in a removal: the saved original is lost, and the file that waits to go back into the game is its last copy.
    static void TakeSavedOriginal(string root, string work, Change[] changes, Change change, string destination, string staged, string previous)
    {
        if (Directory.Exists(destination)) return;
        bool isCopy = change.Path.StartsWith(Komp.Originals, StringComparison.Ordinal);
        string now = Komp.TryHash(destination), half = isCopy ? change.Path.Substring(Komp.Originals.Length) : Komp.Originals + change.Path;
        string saved = isCopy ? null : Komp.At(root, half);
        if (Komp.Matches(now, change.Before)) return;
        if (saved == null || !Komp.Matches(Komp.TryHash(saved), change.Before))
        {
            int twin = Array.FindIndex(changes, other => Komp.Matches(other.Path, half));
            saved = twin < 0 ? null : Path.Combine(work, twin + ".new");
            if (saved == null || !Komp.Matches(Komp.TryHash(saved), change.Before)) return;
            if (now != null && File.Exists(staged)) KeepCopy(root, work, new KompOperation { Path = change.Path, Seen = change.Before }, saved);
        }
        if (now != null && File.Exists(staged)) return;
        string temporary = previous + ".tmp";
        File.Delete(temporary);
        CopyVerified(saved, temporary, change.Before);
        File.Move(temporary, previous);
        MetalWindow.Log("The way back: " + change.Path + " comes from its saved original");
    }

    static void CopyVerified(string source, string destination, string digest)
    {
        using (var input = new FileStream(source, FileMode.Open, FileAccess.Read, FileShare.Read, 1 << 20))
        using (var output = new FileStream(destination, FileMode.CreateNew, FileAccess.Write, FileShare.None, 1 << 20))
        {
            input.CopyTo(output, 1 << 20);
            output.Flush(true);
        }
        RequireHash(destination, digest);
    }

    // Папки чистой игры, которые остаются всегда: их не убирает ни удаление, ни смена варианта.
    static readonly HashSet<string> KeepFolders = new HashSet<string>(StringComparer.OrdinalIgnoreCase)
    {
        "OblivionRemastered", "OblivionRemastered/Binaries", "OblivionRemastered/Binaries/Win64", "OblivionRemastered/Content",
        "OblivionRemastered/Content/Paks", "OblivionRemastered/Content/Dev", "OblivionRemastered/Content/Dev/ObvData",
        "OblivionRemastered/Content/Dev/ObvData/Data", Komp.Journal.Contains("/") ? Komp.Journal.Substring(0, Komp.Journal.IndexOf('/')) : ".komp",
    };

    // Папки, опустевшие после переноса: у каждого убранного файла — его папка и родительские вверх, пока папка пуста и не из списка чистой игры.
    // Удаление и смена варианта оставляли пустые папки сборки (14 папок модов UE4SS после перехода на исправленную ваниль, стенд 2026-12-12 01:48;
    // Николай 02:23: «убрать пустые папки, которые остаются после удаления сборки»). Работа — по убранным файлам, не обход папки игры. [NOT-TESTED]
    static void RemoveEmptyFolders(string root, List<Change> changes)
    {
        string top = Path.GetFullPath(root).TrimEnd('\\');
        var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        int removedFiles = 0, removedFolders = 0;
        try { RemoveEmpty(); }
        finally { MetalWindow.Log("уборка папок: убранных файлов " + removedFiles + ", пустых папок убрано " + removedFolders); }
        // Сначала все папки-кандидаты (папки убранных файлов и их родители до папок чистой игры), потом — от самых глубоких к верхним: папка мода
        // с файлом и подпапкой пустеет только после подпапки (стенд 2026-12-12 02:29: при обходе по файлам папки модов UE4SS оставались).
        void RemoveEmpty()
        {
            foreach (var change in changes)
            {
                if (change.After != null) continue;
                removedFiles++;
                string dir = Path.GetDirectoryName(Komp.At(root, change.Path).Replace('/', '\\'));
                while (dir != null && dir.Length > top.Length && dir.StartsWith(top + "\\", StringComparison.OrdinalIgnoreCase)
                       && !KeepFolders.Contains(dir.Substring(top.Length + 1).Replace('\\', '/')) && seen.Add(dir))
                    dir = Path.GetDirectoryName(dir);
            }
            foreach (var dir in seen.OrderByDescending(d => d.Length))
                try
                {
                    if (Directory.Exists(dir) && !Directory.EnumerateFileSystemEntries(dir).Any()) { Directory.Delete(dir); removedFolders++; }
                }
                catch (Exception ex) when (ex is IOException || ex is UnauthorizedAccessException) { }
        }
    }

    static void RequireHash(string path, string expected)
    {
        if (Directory.Exists(path) || !Komp.Matches(Komp.TryHash(path), expected))
            throw new InvalidDataException(Ui.F("i.bad.hash", Path.GetFileName(path)));
    }

    internal static void Save(string path, string json)
    {
        using (var stream = new FileStream(path, FileMode.CreateNew, FileAccess.Write, FileShare.None))
        {
            var bytes = new UTF8Encoding(false).GetBytes(json);
            stream.Write(bytes, 0, bytes.Length);
            stream.Flush(true);
        }
    }

    // A pack file marked read-only after its installation leaves a read-only link here.
    static void RemoveWork(string work) => Delta.DeleteDir(work);

    static void TryRemoveWork(string work)
    {
        try { RemoveWork(work); }
        catch (IOException) { }
        catch (UnauthorizedAccessException) { }
    }
}
