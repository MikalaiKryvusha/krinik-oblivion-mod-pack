using System.Security.Cryptography;
using System.Text.Json;

namespace Komp.Launcher;

internal sealed record SourceArchive(string Title, long Size, string Sha256, string Url, bool Bundled = false, string? DownloadUrl = null);
internal sealed record Artifact(string Path, string Source, long Size, string Sha256, string? Original, string? Entry = null);
internal sealed record Profile(string Id, string Language, string[] Artifacts, string[] Plugins, string Voice = "original",
    string? Launch = null, string? Preparation = null);
internal sealed record Catalog(
    string Release, string ExecutableSha256, string GameVersion, string GameBuild,
    string[] StockPlugins, Dictionary<string, Artifact> Artifacts, Profile[] Profiles,
    Dictionary<string, SourceArchive>? Archives = null, string[]? RequiredFiles = null, string? FixedBaseRecipe = null,
    string? PreviousRecipe = null, string[]? PreviousRecipes = null);
internal sealed record InstalledFile(string Path, string Sha256, string? Original, long? Bytes = null, long? WriteTime = null);
internal sealed record LaunchRecord(string Entry, string Fingerprint, long ShippingSize, long ShippingWriteTime);
internal sealed record InstalledPack(string Profile, string Language, string Version, InstalledFile[] Files, LaunchRecord? Launch = null,
    string? RecipeId = null);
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
    internal const string Obse = "OblivionRemastered/Binaries/Win64/obse64_loader.exe";
    internal const string Bootstrap = "OblivionRemastered.exe";
    internal const string Data = "OblivionRemastered/Content/Dev/ObvData/Data";
    internal const string Journal = ".komp/installation.json";
    internal const string Originals = ".komp/originals/";
    internal static readonly JsonSerializerOptions Json = new(JsonSerializerDefaults.Web);
    private readonly Catalog? catalog;

    internal Planner(Catalog? catalog, string? recipeId = null)
    {
        this.catalog = catalog;
        RecipeId = recipeId;
        if (catalog is null) return;
        if (!IsDigest(catalog.ExecutableSha256) || string.IsNullOrWhiteSpace(catalog.Release) ||
            catalog.Profiles is not { Length: > 0 } || catalog.Artifacts is null || catalog.StockPlugins is null)
            throw new InvalidDataException("Проверьте каталог сборки.");

        foreach (var (name, archive) in catalog.Archives ?? [])
        {
            CheckRelative(name);
            if (archive is null || archive.Size <= 0 || !IsDigest(archive.Sha256) ||
                !Uri.TryCreate(archive.Url, UriKind.Absolute, out var address) || address.Scheme != "https" ||
                archive.DownloadUrl is not null && (!Uri.TryCreate(archive.DownloadUrl, UriKind.Absolute, out var direct) ||
                    direct.Scheme != "https" || direct.UserInfo.Length != 0))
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
            if (profile.Preparation is not null &&
                (!RussianPatchPreparation.Supports(profile) ||
                 catalog.Archives?.TryGetValue(RussianPatchPreparation.Tool, out var tool) != true ||
                 !Matches(tool?.Sha256, RussianPatchPreparation.ToolHash) ||
                 RussianPatchPreparation.Inputs(profile).Except(paths, StringComparer.OrdinalIgnoreCase).Any() ||
                 RussianPatchPreparation.Outputs.Intersect(paths, StringComparer.OrdinalIgnoreCase).Any()))
                throw new InvalidDataException("Проверьте состав русского перевода и версию MagicLoader.");
            if (profile.Launch is not (null or "game" or "obse") || profile.Launch == "obse" &&
                !paths.Contains(Obse, StringComparer.OrdinalIgnoreCase))
                throw new InvalidDataException("Для этого способа запуска в каталоге отсутствует загрузчик.");
            if (paths.Distinct(StringComparer.OrdinalIgnoreCase).Count() != paths.Length)
                throw new InvalidDataException("Вариант сборки содержит повторяющиеся пути.");
        }
    }

    internal string? Release => catalog?.Release;
    // TEMP_MIGRATION 2026-12-28 | launcher 0.2.0 | from earlier 0.1.0 recipe digests | recognize an allowed predecessor at the same release number | remove when revision upgrades retire
    internal bool Succeeds(InstalledPack? installed) => installed?.RecipeId is { } id &&
        catalog is not null && catalog.Release == installed.Version &&
        (Matches(id, catalog.PreviousRecipe) || catalog.PreviousRecipes?.Any(previous => Matches(id, previous)) == true);
    internal string? RecipeId { get; }
    internal IEnumerable<(string Source, long Size, string Sha256)> LocalPayload =>
        catalog is null ? [] : catalog.Artifacts.Values.Where(a => a.Entry is null)
            .Select(a => (a.Source, a.Size, a.Sha256))
            .Concat((catalog.Archives ?? []).Where(pair => pair.Value.Bundled)
                .Select(pair => (Source: pair.Key, pair.Value.Size, pair.Value.Sha256)))
            .DistinctBy(a => a.Source, StringComparer.OrdinalIgnoreCase);
    internal static Planner Load(string file)
    {
        var metadata = File.ReadAllBytes(file);
        var catalog = JsonSerializer.Deserialize<Catalog>(metadata, Json) ?? throw new InvalidDataException("Пустой каталог сборки.");
        return new Planner(catalog, Convert.ToHexString(SHA256.HashData(metadata)).ToLowerInvariant());
    }
    internal Profile[] Profiles => catalog?.Profiles ?? [];
    internal bool IsArchiveLink(string url) => catalog?.Archives?.Values.Any(a => a.Url == url) == true;

    internal IEnumerable<Artifact> PreparationInputs(FilePlan plan)
    {
        var profile = catalog!.Profiles.Single(p => p.Id == plan.Target && p.Language == plan.Language);
        var inputs = RussianPatchPreparation.Inputs(profile);
        return profile.Artifacts.Select(id => catalog.Artifacts[id]).Where(item =>
            inputs.Contains(item.Path, StringComparer.OrdinalIgnoreCase));
    }

    internal Operation PreparationOperation(Artifact item) => new("write", item.Path, item.Source, item.Size,
        item.Sha256, Entry: item.Entry, Archive: item.Entry is null ? null : catalog!.Archives![item.Source]);

    internal InstalledPack Installation(FilePlan plan, string root)
    {
        var profile = catalog!.Profiles.Single(p => p.Id == plan.Target && p.Language == plan.Language);
        var files = profile.Artifacts.Select(id => catalog.Artifacts[id])
            .Select(item => new InstalledFile(item.Path, item.Sha256, item.Original)).ToArray();
        var entry = LaunchEntry(profile, files);
        var shipping = new FileInfo(At(root, Shipping));
        return new InstalledPack(plan.Target, plan.Language, plan.Release, files,
            new(entry, catalog.ExecutableSha256, shipping.Length, shipping.LastWriteTimeUtc.Ticks), RecipeId);
    }

    private static string LaunchEntry(Profile profile, InstalledFile[] files) =>
        profile.Launch == "obse" || profile.Launch is null && files.Any(file => Matches(file.Path, Obse)) ? Obse : Bootstrap;

    internal static T Read<T>(string path) where T : class =>
        JsonSerializer.Deserialize<T>(File.ReadAllText(path), Json)
        ?? throw new InvalidDataException("Пустой файл данных.");

    internal Game Inspect(string? root, bool verifyPendingResult = false, bool startup = false)
    {
        if (root is null) return new("unselected");
        root = Path.TrimEndingDirectorySeparator(Path.GetFullPath(root));
        if (!IsGameFolder(root))
            return new("invalid", root);

        var journal = At(root, Journal);
        InstalledPack? saved = null;
        if (startup && File.Exists(journal))
        {
            try { saved = Read<InstalledPack>(journal); }
            catch (Exception ex) when (ex is IOException or InvalidDataException or JsonException) { }
        }
        var shipping = new FileInfo(At(root, Shipping));
        var fast = saved?.Launch is { } route && IsDigest(route.Fingerprint) && route.ShippingSize == shipping.Length &&
            route.ShippingWriteTime == shipping.LastWriteTimeUtc.Ticks && route.Entry is Bootstrap or Obse;
        var fingerprint = fast ? saved!.Launch!.Fingerprint : Hash(shipping.FullName);
        if (catalog is null) return new("catalog-missing", root, Fingerprint: fingerprint);
        if (!Matches(fingerprint, catalog.ExecutableSha256) ||
            catalog.RequiredFiles?.Any(file => !File.Exists(At(root, file))) == true)
            return new("unsupported", root, Fingerprint: fingerprint);

        if (!verifyPendingResult && File.Exists(At(root, InstallTransaction.Pending)))
            return new("interrupted", root, catalog.GameVersion, catalog.GameBuild, fingerprint);

        if (!File.Exists(journal))
            return new("ready", root, catalog.GameVersion, catalog.GameBuild, fingerprint);

        try
        {
            var installed = saved ?? Read<InstalledPack>(journal);
            // Bug 01, part 2 (epic 78): a readable journal of ANOTHER release is an installation to recognise, update or
            // remove, never a dead end. Removal to the clean game needs only the journal (Plan, intent "remove").
            // [NOT-TESTED]
            if (installed.Version != catalog.Release)
                return new("outdated", root, catalog.GameVersion, catalog.GameBuild, fingerprint, installed);
            var profile = catalog.Profiles.SingleOrDefault(p => p.Id == installed.Profile && p.Language == installed.Language);
            // TEMP_MIGRATION 2026-12-28 | launcher 0.2.0 | from digestless or Fixed base receipts | admit those predecessors subject to journal validation | remove when all supported receipts identify the full catalogue
            var knownRecipe = installed.RecipeId is null || Matches(RecipeId, installed.RecipeId) ||
                installed.Profile == "fixed" && Matches(catalog.FixedBaseRecipe, installed.RecipeId);
            if (installed.Version != catalog.Release || !knownRecipe || profile is null ||
                !ValidJournal(root, installed, profile, verifyFiles: !fast) ||
                installed.Launch is { } launch && (!Matches(launch.Entry, LaunchEntry(profile, installed.Files)) ||
                    !File.Exists(At(root, launch.Entry))))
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

    internal FilePlan Plan(Game game, string intent, string target, string language, Planner? previous = null)
    {
        // Bug 01, part 2: an installation of another release is updated from its journal (every installed file with its
        // hash and original), like Conan compares the files on disk with the new manifest; no old catalog is needed.
        if (catalog is null || game.Root is null || game.Status is not ("ready" or "installed" or "outdated"))
            throw new InvalidOperationException("Сначала выберите поддерживаемую копию игры.");
        // Re-read the selected tree before deriving a plan. The user can change it outside the window.
        var current = (previous ?? this).Inspect(game.Root);
        if (current.Status != game.Status || !Matches(current.Fingerprint, game.Fingerprint))
            throw new InvalidOperationException("Состояние игры изменилось. Выберите папку повторно.");
        if (!Matches(catalog.ExecutableSha256, current.Fingerprint) ||
            catalog.RequiredFiles?.Any(file => !File.Exists(At(game.Root, file))) == true)
            throw new InvalidOperationException("Этот выпуск не подходит для выбранной игры.");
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
        var generated = profile?.Preparation is not null ? RussianPatchPreparation.Outputs : [];
        var paths = wanted.Keys.Concat(installed.Keys).Concat(generated).Distinct(StringComparer.OrdinalIgnoreCase)
            .OrderBy(path => path, StringComparer.OrdinalIgnoreCase);
        var work = new List<Operation>();
        foreach (var path in paths)
        {
            CheckArtifactPath(path);
            wanted.TryGetValue(path, out var item);
            installed.TryGetValue(path, out var prior);
            if (generated.Contains(path, StringComparer.OrdinalIgnoreCase))
            {
                var existing = At(game.Root, path);
                if (Directory.Exists(existing) || !Matches(TryHash(existing), prior?.Sha256))
                    work.Add(new("conflict", path, Reason: "Файл перевода уже изменён или принадлежит другой установке."));
                else if (prior is not null && previous is null && current.Installed?.Profile == profile!.Id && current.Installed.Language == profile.Language)
                    work.Add(new("keep", path, Sha256: prior.Sha256));
                else work.Add(new("prepare", path));
            }
            else work.Add(Compare(game.Root, path, item, prior));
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
        if (work.Any(op => op.Kind == "prepare"))
            archives[RussianPatchPreparation.Tool] = catalog.Archives![RussianPatchPreparation.Tool];
        var bytes = work.Where(op => op.Archive is null).Sum(op => op.Bytes) + archives.Values.Sum(archive => archive.Size);
        return new(catalog.Release, catalog.GameBuild, target, target == "clean" ? "original" : language,
            work.All(op => op.Kind != "conflict"), bytes, profile?.Plugins ?? catalog.StockPlugins,
            foreign, work.ToArray(), profile?.Voice ?? "original", archives);
    }

    private bool ValidJournal(string root, InstalledPack installed, Profile profile, bool verifyFiles = true)
    {
        var expected = profile.Artifacts.Select(id => catalog!.Artifacts[id]).ToArray();
        var generated = profile.Preparation is not null ? RussianPatchPreparation.Outputs : [];
        if (installed.Files is null || installed.Files.Length != expected.Length + generated.Length ||
            installed.Files.Any(file => file is null || string.IsNullOrEmpty(file.Path))) return false;
        var byPath = installed.Files.ToDictionary(file => file.Path, StringComparer.OrdinalIgnoreCase);
        if (generated.Any(path => !byPath.TryGetValue(path, out var file) || file.Original is not null ||
            !IsDigest(file.Sha256) || !Intact(file))) return false;
        return expected.All(item =>
            byPath.TryGetValue(item.Path, out var file) && Matches(file.Sha256, item.Sha256) &&
            Matches(file.Original, item.Original) && Intact(file));

        bool Intact(InstalledFile file)
        {
            var info = new FileInfo(At(root, file.Path));
            if (!info.Exists || (file.Bytes is not null && info.Length != file.Bytes)) return false;
            if (!verifyFiles && file.Bytes == info.Length && file.WriteTime == info.LastWriteTimeUtc.Ticks) return true;
            return Matches(Hash(info.FullName), file.Sha256);
        }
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
              path.StartsWith("MagicLoader/", StringComparison.Ordinal) ||
              path.StartsWith("KrinikOblivionModPack/art/", StringComparison.Ordinal)) ||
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
