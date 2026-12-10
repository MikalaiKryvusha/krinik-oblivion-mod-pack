using System.Security.Cryptography;
using System.Text.Json;

namespace Komp.Launcher;

internal sealed record SourceArchive(string Title, long Size, string Sha256, string Url);
internal sealed record Artifact(string Path, string Source, long Size, string Sha256, string? Original, string? Entry = null);
internal sealed record Profile(string Id, string Language, string[] Artifacts, string[] Plugins, string Voice = "original");
internal sealed record Catalog(
    string Release, string ExecutableSha256, string GameVersion, string GameBuild,
    string[] StockPlugins, Dictionary<string, Artifact> Artifacts, Profile[] Profiles,
    Dictionary<string, SourceArchive>? Archives = null, string[]? RequiredFiles = null);
internal sealed record InstalledFile(string Path, string Sha256, string? Original);
internal sealed record InstalledPack(string Profile, string Language, string Version, InstalledFile[] Files);
internal sealed record Game(string Status, string? Root = null, string? Version = null,
    string? Build = null, string? Fingerprint = null, InstalledPack? Installed = null);
internal sealed record Operation(
    string Kind, string Path, string? Source = null, long Bytes = 0, string? Sha256 = null, string? Reason = null,
    string? Entry = null, SourceArchive? Archive = null);
internal sealed record FilePlan(
    string Release, string GameBuild, string Target, string Language,
    bool Applicable, long DownloadBytes, string[] Plugins, string[] ForeignPlugins, Operation[] Operations,
    string Voice, IReadOnlyDictionary<string, SourceArchive> Archives);

// Inspection and calculation do not write to the game.
internal sealed class Planner
{
    internal const string Shipping = "OblivionRemastered/Binaries/Win64/OblivionRemastered-Win64-Shipping.exe";
    internal const string Data = "OblivionRemastered/Content/Dev/ObvData/Data";
    internal const string Journal = ".komp/installation.json";
    internal const string Originals = ".komp/originals/";
    internal static readonly JsonSerializerOptions Json = new(JsonSerializerDefaults.Web);
    private readonly Catalog? catalog;

    internal Planner(Catalog? catalog)
    {
        this.catalog = catalog;
        if (catalog is null) return;
        if (!IsDigest(catalog.ExecutableSha256) || string.IsNullOrWhiteSpace(catalog.Release) ||
            catalog.Profiles is not { Length: > 0 } || catalog.Artifacts is null || catalog.StockPlugins is null)
            throw new InvalidDataException("Проверьте каталог сборки.");

        foreach (var (name, archive) in catalog.Archives ?? [])
        {
            CheckRelative(name);
            if (archive is null || archive.Size <= 0 || !IsDigest(archive.Sha256) ||
                !Uri.TryCreate(archive.Url, UriKind.Absolute, out var address) || address.Scheme != "https")
                throw new InvalidDataException("Проверьте описание исходного архива: " + name);
        }
        foreach (var item in catalog.Artifacts.Values)
        {
            if (item is null || string.IsNullOrEmpty(item.Source) || item.Size < 0 || !IsDigest(item.Sha256) ||
                item.Original is not null && !IsDigest(item.Original) ||
                item.Entry is not null && catalog.Archives?.ContainsKey(item.Source) != true)
                throw new InvalidDataException("Проверьте описание файла сборки.");
            CheckArtifactPath(item.Path);
            CheckRelative(item.Source);
            if (item.Entry is not null) CheckRelative(item.Entry);
        }
        var choices = new HashSet<(string, string)>();
        foreach (var profile in catalog.Profiles)
        {
            if (profile is null || profile.Id is not ("fixed" or "full") || profile.Language is not ("en" or "ru") ||
                !choices.Add((profile.Id, profile.Language)) || profile.Artifacts is not { Length: > 0 } ||
                profile.Plugins is null || profile.Artifacts.Any(id => id is null || !catalog.Artifacts.ContainsKey(id)))
                throw new InvalidDataException("Проверьте варианты сборки в каталоге.");
            var paths = profile.Artifacts.Select(id => catalog.Artifacts[id].Path).ToArray();
            if (paths.Distinct(StringComparer.OrdinalIgnoreCase).Count() != paths.Length)
                throw new InvalidDataException("Вариант сборки содержит повторяющиеся пути.");
        }
    }

    internal string? Release => catalog?.Release;
    internal Profile[] Profiles => catalog?.Profiles ?? [];
    internal bool IsArchiveLink(string url) => catalog?.Archives?.Values.Any(a => a.Url == url) == true;

    internal InstalledPack Installation(FilePlan plan)
    {
        var profile = catalog!.Profiles.Single(p => p.Id == plan.Target && p.Language == plan.Language);
        var files = profile.Artifacts.Select(id => catalog.Artifacts[id])
            .Select(item => new InstalledFile(item.Path, item.Sha256, item.Original)).ToArray();
        return new InstalledPack(plan.Target, plan.Language, plan.Release, files);
    }

    internal static T Read<T>(string path) where T : class =>
        JsonSerializer.Deserialize<T>(File.ReadAllText(path), Json)
        ?? throw new InvalidDataException("Пустой файл данных.");

    internal Game Inspect(string? root, bool verifyPendingResult = false)
    {
        if (root is null) return new("unselected");
        root = Path.TrimEndingDirectorySeparator(Path.GetFullPath(root));
        if (!IsGameFolder(root))
            return new("invalid", root);

        var fingerprint = Hash(At(root, Shipping));
        if (catalog is null) return new("catalog-missing", root, Fingerprint: fingerprint);
        if (!Matches(fingerprint, catalog.ExecutableSha256) ||
            catalog.RequiredFiles?.Any(file => !File.Exists(At(root, file))) == true)
            return new("unsupported", root, Fingerprint: fingerprint);

        if (!verifyPendingResult && File.Exists(At(root, InstallTransaction.Pending)))
            return new("interrupted", root, catalog.GameVersion, catalog.GameBuild, fingerprint);

        var journal = At(root, Journal);
        if (!File.Exists(journal))
            return new("ready", root, catalog.GameVersion, catalog.GameBuild, fingerprint);

        try
        {
            var installed = Read<InstalledPack>(journal);
            var profile = catalog.Profiles.SingleOrDefault(p => p.Id == installed.Profile && p.Language == installed.Language);
            if (installed.Version != catalog.Release || profile is null ||
                !ValidJournal(root, installed, profile))
                return new("incomplete", root, catalog.GameVersion, catalog.GameBuild, fingerprint);

            return new("installed", root, catalog.GameVersion, catalog.GameBuild, fingerprint, installed);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or InvalidDataException or JsonException or InvalidOperationException or ArgumentException)
        {
            return new("incomplete", root, catalog.GameVersion, catalog.GameBuild, fingerprint);
        }
    }

    internal static bool IsGameFolder(string root)
    {
        try
        {
            return File.Exists(At(root, "OblivionRemastered.exe")) &&
                File.Exists(At(root, Shipping)) && Directory.Exists(At(root, Data));
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or InvalidDataException or ArgumentException) { return false; }
    }

    internal FilePlan Plan(Game game, string intent, string target, string language)
    {
        if (catalog is null || game.Root is null || game.Status is not ("ready" or "installed"))
            throw new InvalidOperationException("Сначала выберите поддерживаемую копию игры.");
        // Re-read the selected tree before deriving a plan. The user can change it outside the window.
        var current = Inspect(game.Root);
        if (current.Status != game.Status || !Matches(current.Fingerprint, game.Fingerprint))
            throw new InvalidOperationException("Состояние игры изменилось. Выберите папку повторно.");
        if (intent == "remove")
        {
            if (current.Installed is null || target != "clean" && !(target == "fixed" && current.Installed.Profile == "full"))
                throw new InvalidOperationException("Для этой установки такой вариант удаления недоступен.");
            language = current.Installed.Language;
        }
        else if (target == "clean")
            throw new InvalidOperationException("Чистая игра доступна в параметрах удаления.");

        var profile = target == "clean" ? null : catalog.Profiles.SingleOrDefault(p => p.Id == target && p.Language == language)
            ?? throw new InvalidOperationException("Такого варианта сборки в каталоге нет.");
        var wanted = (profile?.Artifacts ?? []).Select(id => catalog.Artifacts[id])
            .ToDictionary(item => item.Path, StringComparer.OrdinalIgnoreCase);
        var installed = (current.Installed?.Files ?? []).ToDictionary(item => item.Path, StringComparer.OrdinalIgnoreCase);
        var paths = wanted.Keys.Concat(installed.Keys).Distinct(StringComparer.OrdinalIgnoreCase)
            .OrderBy(path => path, StringComparer.OrdinalIgnoreCase);
        var work = new List<Operation>();
        foreach (var path in paths)
        {
            CheckArtifactPath(path);
            wanted.TryGetValue(path, out var item);
            installed.TryGetValue(path, out var prior);
            work.Add(Compare(game.Root, path, item, prior));
        }

        var shippedPlugins = catalog.Profiles.SelectMany(item => item.Plugins).Concat(catalog.StockPlugins)
            .ToHashSet(StringComparer.OrdinalIgnoreCase);
        var foreign = Directory.EnumerateFiles(At(game.Root, Data))
            .Where(file => Path.GetExtension(file).Equals(".esp", StringComparison.OrdinalIgnoreCase) ||
                           Path.GetExtension(file).Equals(".esm", StringComparison.OrdinalIgnoreCase))
            .Select(Path.GetFileName).OfType<string>().Where(name => !shippedPlugins.Contains(name))
            .OrderBy(name => name, StringComparer.OrdinalIgnoreCase).ToArray();

        var archives = work.Where(op => op.Archive is not null)
            .GroupBy(op => op.Source!, StringComparer.OrdinalIgnoreCase)
            .ToDictionary(group => group.Key, group => group.First().Archive!);
        var bytes = work.Where(op => op.Archive is null).Sum(op => op.Bytes) + archives.Values.Sum(archive => archive.Size);
        return new(catalog.Release, catalog.GameBuild, target, target == "clean" ? "original" : language,
            work.All(op => op.Kind != "conflict"), bytes, profile?.Plugins ?? catalog.StockPlugins,
            foreign, work.ToArray(), profile?.Voice ?? "original", archives);
    }

    private bool ValidJournal(string root, InstalledPack installed, Profile profile)
    {
        var expected = profile.Artifacts.Select(id => catalog!.Artifacts[id]).ToArray();
        if (installed.Files is null || installed.Files.Length != expected.Length ||
            installed.Files.Any(file => file is null || string.IsNullOrEmpty(file.Path))) return false;
        var byPath = installed.Files.ToDictionary(file => file.Path, StringComparer.OrdinalIgnoreCase);
        return expected.All(item =>
            byPath.TryGetValue(item.Path, out var file) && Matches(file.Sha256, item.Sha256) &&
            Matches(file.Original, item.Original) && Matches(TryHash(At(root, file.Path)), file.Sha256));
    }

    private Operation Compare(string root, string path, Artifact? needed, InstalledFile? prior)
    {
        var target = At(root, path);
        if (Directory.Exists(target)) return new("conflict", path, Reason: "На месте файла находится папка.");
        var current = TryHash(target);
        var backup = Originals + path;
        if (prior?.Original is not null && !Matches(TryHash(At(root, backup)), prior.Original))
            return new("conflict", path, Reason: "Исходная копия файла отсутствует или повреждена.");
        if (needed is not null && prior is not null && !Matches(prior.Original, needed.Original))
            return new("conflict", path, Reason: "Варианты сборки требуют разных исходных файлов.");
        if (needed is not null && prior is not null && Matches(current, prior.Sha256) && Matches(current, needed.Sha256))
            return new("keep", path, Sha256: needed.Sha256);
        if (needed is not null)
        {
            if (prior is not null && !Matches(current, prior.Sha256))
                return new("conflict", path, Reason: "Установленный файл изменён.");
            if (prior is null && !Matches(current, needed.Original))
                return new("conflict", path, Reason: "Файл принадлежит другой установке или был изменён.");
            return new(current is null ? "write" : "replace", path, needed.Source, needed.Size, needed.Sha256,
                Entry: needed.Entry, Archive: needed.Entry is null ? null : catalog!.Archives![needed.Source]);
        }

        if (!Matches(current, prior!.Sha256))
            return new("conflict", path, Reason: "Установленный файл отсутствует или изменён.");
        if (prior.Original is null) return new("remove", path);
        return new("restore", path, backup, Sha256: prior.Original);
    }

    internal static string At(string root, string relative)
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

    private static void CheckRelative(string relative)
    {
        if (string.IsNullOrEmpty(relative) || relative.Split('/', '\\').Any(part =>
            part.Length == 0 || part.EndsWith('.') || part.EndsWith(' ') ||
            part.IndexOfAny(Path.GetInvalidFileNameChars()) >= 0 || ReservedName(part)))
            throw new InvalidDataException("Недопустимый путь в каталоге.");
    }

    internal static void CheckRoot(string root)
    {
        for (var directory = new DirectoryInfo(root); directory is not null; directory = directory.Parent)
            CheckPlainPath(directory.FullName);
    }

    private static void CheckPlainPath(string path)
    {
        try
        {
            if (File.GetAttributes(path).HasFlag(FileAttributes.ReparsePoint))
                throw new InvalidDataException("Путь проходит через ссылку Windows.");
        }
        catch (FileNotFoundException) { }
        catch (DirectoryNotFoundException) { }
    }

    private static bool ReservedName(string part)
    {
        var stem = part.Split('.')[0].TrimEnd().ToUpperInvariant();
        return stem is "CON" or "PRN" or "AUX" or "NUL" or "CONIN$" or "CONOUT$" ||
            stem.Length == 4 && (stem.StartsWith("COM") || stem.StartsWith("LPT")) &&
            "123456789¹²³".Contains(stem[3]);
    }

    internal static void CheckArtifactPath(string path)
    {
        CheckRelative(path);
        if (path.Contains('\\') || path.Split('/').Any(part => part.Contains('~') && part != "~mods") ||
            !(path.StartsWith("OblivionRemastered/", StringComparison.Ordinal) ||
              path.StartsWith("MagicLoader/", StringComparison.Ordinal)) ||
            Matches(path, Shipping))
            throw new InvalidDataException("Каталог содержит путь за пределами файлов сборки: " + path);
    }

    internal static bool IsDigest(string? hash) => hash is { Length: 64 } && hash.All(Uri.IsHexDigit);

    internal static string? TryHash(string path) => File.Exists(path) ? Hash(path) : null;
    internal static string Hash(string path)
    {
        using var stream = File.OpenRead(path);
        return Convert.ToHexString(SHA256.HashData(stream)).ToLowerInvariant();
    }
    internal static bool Matches(string? left, string? right) => string.Equals(left, right, StringComparison.OrdinalIgnoreCase);
}
