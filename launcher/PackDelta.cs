using System.Diagnostics;
using System.IO.Compression;
using System.Runtime.InteropServices;
using static Komp.Launcher.Planner;

namespace Komp.Launcher;

// Port of Conan Delta.MakePlan / Assemble. The release format and generator are shared.
// Only verified KOMP payloads provide seeds. Never scan the player's game or saves.
internal sealed partial class PackDownload
{
    private sealed record Unit(string Asset, long Size, string Sha256);
    private sealed record Entry(string Path, long Size, string Sha256, string? Asset, string? Group, Unit[]? Parts);
    private sealed record Manifest(int Format, string Version, string Tag, Entry[] Files, Unit[] Groups);

    // Same NTFS optimization as Conan's LinkOrCopy. Only immutable release-cache
    // files share storage. Portable input files can still be edited by their owner.
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern bool CreateHardLink(string link, string existing, IntPtr security);

    private static async Task Reuse(string source, string target, Entry e, bool link, CancellationToken token)
    {
        var tmp = target + "." + Guid.NewGuid().ToString("N") + ".link";
        if (link && CreateHardLink(tmp, source, IntPtr.Zero))
        {
            try
            {
                if (!Matches(Hash(tmp), e.Sha256)) throw new InvalidDataException("Изменился исходный файл сборки.");
                File.Move(tmp, target, true);
                return;
            }
            finally { File.Delete(tmp); }
        }
        using var input = File.OpenRead(source);
        await StoreVerified(input, target, e.Size, e.Sha256, token);
    }

    private static bool CatalogMatchesManifest(string catalogPath, GameRelease release, Entry[] files)
    {
        var catalog = Read<Catalog>(catalogPath);
        var entries = files.ToDictionary(e => e.Path, StringComparer.OrdinalIgnoreCase);
        return Compatible(catalog, release) && new Planner(catalog).LocalPayload.All(item =>
            entries.TryGetValue("payload/" + item.Source, out var e) && e.Size == item.Size && Matches(e.Sha256, item.Sha256));
    }

    private static Entry[] ReadManifest(string file, GameRelease release)
    {
        var m = Read<Manifest>(file);
        if (m.Format != 1 || m.Version != release.Asset.Version || m.Tag != "v" + m.Version ||
            m.Files is not { Length: > 0 } || m.Groups is null || release.Files is null)
            throw new InvalidDataException("Список файлов не соответствует выпуску.");
        var groups = new HashSet<string>(StringComparer.Ordinal);
        void CheckUnit(Unit unit)
        {
            if (unit is null || unit.Asset is null || !release.Files.TryGetValue(unit.Asset, out var a) ||
                unit.Size != a.Bytes || !Matches(unit.Sha256, a.Sha256))
                throw new InvalidDataException("В выпуске отсутствует файл с указанной контрольной суммой.");
        }
        foreach (var group in m.Groups) { CheckUnit(group); groups.Add(group.Asset); }
        var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        foreach (var e in m.Files)
        {
            if (e is null || string.IsNullOrEmpty(e.Path) || e.Path.Contains('\\') || !seen.Add(e.Path) ||
                !(e.Path is "catalog.json" or "README.md" || e.Path.StartsWith("payload/", StringComparison.Ordinal) ||
                  e.Path.StartsWith("licenses/", StringComparison.Ordinal)) || !IsDigest(e.Sha256) || e.Size < 0 ||
                (e.Asset is null ? 0 : 1) + (e.Group is null ? 0 : 1) + (e.Parts is {Length: > 0} ? 1 : 0) != 1)
                throw new InvalidDataException("Недопустимая запись в списке файлов.");
            At(Path.GetDirectoryName(file)!, e.Path);
            if (e.Asset is not null) CheckUnit(new(e.Asset, e.Size, e.Sha256));
            if (e.Group is not null && !groups.Contains(e.Group)) throw new InvalidDataException("Неизвестный архив файлов.");
            if (e.Parts is {Length: > 0} parts)
            {
                var left = e.Size;
                foreach (var p in parts) { CheckUnit(p); if (p.Size > left) throw new InvalidDataException("Размер частей неверен."); left -= p.Size; }
                if (left != 0) throw new InvalidDataException("Неполный набор частей.");
            }
        }
        if (!seen.Contains("catalog.json")) throw new InvalidDataException("В списке отсутствует каталог.");
        return m.Files;
    }

    // Bug 01 (epic 78): only the manifest and the catalog of an INSTALLED release, so the launcher recognises an
    // installation whose catalog left the cache (a cleared cache, a new Windows profile, a stand install). The catalog
    // travels as its own asset or inside a small-file group; its digest must equal the journal's recipe id. The result
    // is stored where InstalledRecipe looks. Efficient code: one manifest and one small unit per game folder, once.
    // [NOT-TESTED]
    internal async Task<string?> FetchCatalog(GameRelease release, string recipeId, CancellationToken token)
    {
        if (release.Files is null || !IsDigest(recipeId)) return null;
        if (release.Asset.Bytes > 16 * 1024 * 1024) throw new InvalidDataException("Список файлов слишком велик.");
        CheckRoot(root);
        var folder = At(root, release.Asset.Sha256);
        var dl = At(folder, ".dl");
        Directory.CreateDirectory(dl);
        var meter = new TransferMeter(_ => { });
        async Task<string> Download(ReleaseAsset asset, string destination)
        {
            if (Matches(TryHash(destination), asset.Sha256)) return destination;
            var url = new Uri(asset.Url);
            if (standFeed is not null) url = new Uri(standFeed, url.AbsolutePath);
            await TransferFile(url, destination + ".part", asset, meter, token, retryDigest: true);
            File.Move(destination + ".part", destination, true);
            return destination;
        }
        var manifest = await Download(release.Asset, At(folder, "manifest.json"));
        var entry = ReadManifest(manifest, release).Single(e => e.Path == "catalog.json");
        if (!Matches(entry.Sha256, recipeId) || entry.Size is <= 0 or > 16 * 1024 * 1024) return null;
        byte[] bytes;
        if (entry.Group is { } group)
        {
            using var zip = ZipFile.OpenRead(await Download(release.Files[group], At(dl, group)));
            var member = zip.GetEntry(entry.Path) ?? throw new InvalidDataException("В архиве файлов выпуска нет каталога.");
            using var input = member.Open();
            using var buffer = new MemoryStream();
            await input.CopyToAsync(buffer, token);
            bytes = buffer.ToArray();
        }
        else if (entry.Asset is { } name)
            bytes = await File.ReadAllBytesAsync(await Download(release.Files[name], At(dl, name)), token);
        else return null;
        if (!Matches(Convert.ToHexString(System.Security.Cryptography.SHA256.HashData(bytes)), recipeId))
            throw new InvalidDataException("Каталог выпуска повреждён.");
        var target = At(root, "catalogs/" + recipeId + "/catalog.json");
        Directory.CreateDirectory(Path.GetDirectoryName(target)!);
        await AtomicWrite(target, bytes, token);
        return target;
    }

    private async Task FetchByManifest(GameRelease release, string folder, string? currentCatalog,
        IProgress<Transfer> progress, CancellationToken token)
    {
        var dl = At(folder, ".dl");
        Directory.CreateDirectory(dl);
        async Task<string> Download(ReleaseAsset asset, string destination, IProgress<Transfer> meter)
        {
            if (Matches(TryHash(destination), asset.Sha256)) return destination;
            var url = new Uri(asset.Url);
            if (standFeed is not null) url = new Uri(standFeed, url.AbsolutePath);
            await TransferFile(url, destination + ".part", asset, meter, token, retryDigest: true);
            File.Move(destination + ".part", destination, true);
            return destination;
        }
        if (release.Asset.Bytes > 16 * 1024 * 1024) throw new InvalidDataException("Список файлов слишком велик.");
        // The size of the actual download is known only after local inventory.
        var manifest = await Download(release.Asset, At(folder, "manifest.json"), new TransferMeter(_ => { }));
        var files = ReadManifest(manifest, release);
        var seeds = new Dictionary<string, List<string>>(StringComparer.OrdinalIgnoreCase);
        var candidates = new List<string?> { currentCatalog };
        candidates.AddRange(Directory.EnumerateDirectories(root).Where(d => IsDigest(Path.GetFileName(d)) && d != folder)
            .Select(d => At(d, "catalog.json")));
        foreach (var recipe in candidates.OfType<string>().Distinct(StringComparer.OrdinalIgnoreCase))
        {
            if (!File.Exists(recipe)) continue;
            CheckRoot(Path.GetDirectoryName(recipe)!);
            try
            {
                foreach (var item in Planner.Load(recipe).LocalPayload)
                {
                    var src = At(Path.GetDirectoryName(recipe)!, "payload/" + item.Source);
                    if (!File.Exists(src)) continue;
                    if (!seeds.TryGetValue(item.Sha256, out var paths)) seeds[item.Sha256] = paths = [];
                    paths.Add(src);
                }
            }
            catch (Exception ex) when (ex is IOException or InvalidDataException or System.Text.Json.JsonException) { }
        }
        var fetch = new List<Entry>();
        var units = new Dictionary<string, ReleaseAsset>(StringComparer.Ordinal);
        foreach (var e in files)
        {
            token.ThrowIfCancellationRequested();
            var target = At(folder, e.Path);
            if (Matches(TryHash(target), e.Sha256)) continue;
            Directory.CreateDirectory(Path.GetDirectoryName(target)!);
            var reused = false;
            if (seeds.TryGetValue(e.Sha256, out var paths))
            {
                foreach (var src in paths)
                {
                    try
                    {
                        await Reuse(src, target, e, Program.Within(root, src), token);
                        reused = true;
                        break;
                    }
                    catch (Exception ex) when (ex is FileNotFoundException or InvalidDataException) { }
                }
            }
            if (reused) continue;
            fetch.Add(e);
            foreach (var name in e.Parts is {Length: > 0} parts ? parts.Select(p => p.Asset) : [e.Asset ?? e.Group!])
                units[name] = release.Files![name];
        }
        var total = units.Values.Sum(a => a.Bytes);
        var elapsed = Stopwatch.StartNew();
        long offset = 0;
        foreach (var (name, asset) in units)
        {
            var before = offset;
            await Download(asset, At(dl, name), new TransferMeter(t => progress.Report(t with
                { Done = before + t.Done, Total = total, Elapsed = elapsed.Elapsed.TotalSeconds })));
            offset += asset.Bytes;
            progress.Report(new(offset, total, elapsed.Elapsed.TotalSeconds, 0));
        }
        var groups = new Dictionary<string, ZipArchive>();
        try
        {
            foreach (var e in fetch)
            {
                token.ThrowIfCancellationRequested();
                var target = At(folder, e.Path);
                if (e.Group is { } group)
                {
                    if (!groups.TryGetValue(group, out var zip)) groups[group] = zip = ZipFile.OpenRead(At(dl, group));
                    var member = zip.GetEntry(e.Path);
                    if (member?.Length != e.Size) throw new InvalidDataException("В архиве отсутствует " + e.Path);
                    using var input = member.Open();
                    await StoreVerified(input, target, e.Size, e.Sha256, token);
                }
                else if (e.Asset is { } name)
                {
                    await Reuse(At(dl, name), target, e, true, token);
                }
                else
                {
                    var temp = At(dl, e.Sha256 + ".join");
                    try
                    {
                        using (var output = File.Create(temp))
                            foreach (var part in e.Parts!)
                            {
                                using var input = File.OpenRead(At(dl, part.Asset));
                                await input.CopyToAsync(output, token);
                            }
                        if (!Matches(Hash(temp), e.Sha256)) throw new InvalidDataException("Ошибка сверки частей: " + e.Path);
                        File.Move(temp, target, true);
                    }
                    finally { File.Delete(temp); }
                }
            }
        }
        finally { foreach (var zip in groups.Values) zip.Dispose(); }
        var catalog = At(folder, "catalog.json");
        if (!CatalogMatchesManifest(catalog, release, files))
            throw new InvalidDataException("Список файлов не соответствует каталогу игры.");
        // A previous attempt may already have assembled a target, leaving its
        // transfer files outside this attempt's missing-unit list.
        foreach (var name in release.Files!.Keys)
        {
            File.Delete(At(dl, name));
            File.Delete(At(dl, name + ".part"));
        }
        foreach (var e in files.Where(e => e.Parts is {Length: > 0})) File.Delete(At(dl, e.Sha256 + ".join"));
    }

    private sealed class TransferMeter(Action<Transfer> report) : IProgress<Transfer>
    {
        public void Report(Transfer value) => report(value);
    }
}
