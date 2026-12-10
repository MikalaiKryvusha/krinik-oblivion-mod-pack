using System.Security.Cryptography;
using System.Text.Json;

namespace Komp.Launcher;

internal sealed record Artifact(string Path, string Source, long Size, string Sha256, string? Original);
internal sealed record Profile(string Id, string Language, string[] Artifacts, string[] Plugins);
internal sealed record Catalog(
    string Release, string ExecutableSha256, string GameVersion, string GameBuild,
    string[] StockPlugins, Dictionary<string, Artifact> Artifacts, Profile[] Profiles);
internal sealed record InstalledFile(string Path, string Sha256, string? Original);
internal sealed record InstalledPack(string Profile, string Language, string Version, InstalledFile[] Files);
internal sealed record Game(string Status, string? Root = null, string? Version = null,
    string? Build = null, string? Fingerprint = null, InstalledPack? Installed = null);
internal sealed record Operation(
    string Kind, string Path, string? Source = null, long Bytes = 0, string? Sha256 = null, string? Reason = null);
internal sealed record FilePlan(
    string Release, string GameBuild, string Target, string Language,
    bool Applicable, long DownloadBytes, string[] Plugins, string[] ForeignPlugins, Operation[] Operations);

// Only inspection and calculation live here. The probe never applies an operation.
internal sealed class Planner(Catalog? catalog)
{
    internal const string Shipping = "OblivionRemastered/Binaries/Win64/OblivionRemastered-Win64-Shipping.exe";
    internal const string Data = "OblivionRemastered/Content/Dev/ObvData/Data";
    internal const string Journal = ".komp/installation.json";
    internal static readonly JsonSerializerOptions Json = new(JsonSerializerDefaults.Web);
    internal string? Release => catalog?.Release;

    internal static T Read<T>(string path) where T : class =>
        JsonSerializer.Deserialize<T>(File.ReadAllText(path), Json)
        ?? throw new InvalidDataException("Пустой файл данных.");

    internal Game Inspect(string? root)
    {
        if (root is null) return new("unselected");
        root = Path.TrimEndingDirectorySeparator(Path.GetFullPath(root));
        if (!IsGameFolder(root))
            return new("invalid", root);

        var fingerprint = Hash(At(root, Shipping));
        if (catalog is null || !Matches(fingerprint, catalog.ExecutableSha256))
            return new("unsupported", root, Fingerprint: fingerprint);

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

        return new(catalog.Release, catalog.GameBuild, target, target == "clean" ? "original" : language,
            work.All(op => op.Kind != "conflict"), work.Sum(op => op.Bytes), profile?.Plugins ?? catalog.StockPlugins,
            foreign, work.ToArray());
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

    private static Operation Compare(string root, string path, Artifact? needed, InstalledFile? prior)
    {
        var target = At(root, path);
        if (Directory.Exists(target)) return new("conflict", path, Reason: "На месте файла находится папка.");
        var current = TryHash(target);
        if (needed is not null && Matches(current, needed.Sha256))
            return new("keep", path, Sha256: needed.Sha256);
        if (needed is not null)
        {
            if (prior is not null && !Matches(current, prior.Sha256))
                return new("conflict", path, Reason: "Установленный файл изменён.");
            if (prior is null && !Matches(current, needed.Original))
                return new("conflict", path, Reason: "Файл принадлежит другой установке или был изменён.");
            return new(current is null ? "write" : "replace", path, needed.Source, needed.Size, needed.Sha256);
        }

        if (!Matches(current, prior!.Sha256))
            return new("conflict", path, Reason: "Установленный файл отсутствует или изменён.");
        if (prior.Original is null) return new("remove", path);
        var backup = ".komp/originals/" + path;
        if (!Matches(TryHash(At(root, backup)), prior.Original))
            return new("conflict", path, Reason: "Исходная копия файла отсутствует или повреждена.");
        return new("restore", path, backup, Sha256: prior.Original);
    }

    internal static string At(string root, string relative)
    {
        if (relative.Split('/', '\\').Any(part => part.Length == 0 || part.EndsWith('.') || part.EndsWith(' ') ||
                part.IndexOfAny(Path.GetInvalidFileNameChars()) >= 0))
            throw new InvalidDataException("Недопустимый путь в каталоге.");

        var current = Path.GetFullPath(root);
        foreach (var part in relative.Split('/', '\\'))
        {
            current = Path.Combine(current, part);
            if (File.Exists(current) || Directory.Exists(current))
            {
                if (File.GetAttributes(current).HasFlag(FileAttributes.ReparsePoint))
                    throw new InvalidDataException("Путь проходит через ссылку Windows.");
            }
        }
        return current;
    }

    private static string? TryHash(string path) => File.Exists(path) ? Hash(path) : null;
    private static string Hash(string path)
    {
        using var stream = File.OpenRead(path);
        return Convert.ToHexString(SHA256.HashData(stream)).ToLowerInvariant();
    }
    private static bool Matches(string? left, string? right) => string.Equals(left, right, StringComparison.OrdinalIgnoreCase);
}
