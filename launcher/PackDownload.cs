using System.Diagnostics;
using System.IO.Compression;
using System.Net;
using System.Net.Http;
using System.Net.Http.Headers;
using System.Security.Cryptography;
using System.Text.Json;
using static Komp.Launcher.Planner;

namespace Komp.Launcher;

internal sealed record Transfer(long Done, long Total, double Elapsed, double BytesPerSecond);

internal sealed partial class PackDownload(string root, Uri? standFeed)
{
    private static readonly HttpClient Client = new();
    private const int Chunk = 128 * 1024;
    internal string ArchiveCache => At(root, "author-archives");

    internal async Task Acquire(FilePlan plan, string catalogFile, IProgress<Transfer> progress, CancellationToken token)
    {
        var local = Path.Combine(Path.GetDirectoryName(Path.GetFullPath(catalogFile))!, "payload");
        var portable = Path.Combine(Program.PortableDirectory, "payload");
        CheckRoot(local);
        CheckRoot(portable);
        CheckRoot(ArchiveCache);
        Directory.CreateDirectory(ArchiveCache);
        foreach (var (name, archive) in plan.Archives)
        {
            token.ThrowIfCancellationRequested();
            var stored = At(ArchiveCache, archive.Sha256.ToLowerInvariant());
            using var guard = new FileStream(stored + ".lock", FileMode.OpenOrCreate, FileAccess.Write, FileShare.None);
            if (Matches(TryHash(stored), archive.Sha256)) continue;
            if (File.Exists(stored)) File.Delete(stored);
            var localHash = TryHash(At(local, name));
            if (Matches(localHash, archive.Sha256)) continue;
            var adjacent = At(portable, name);
            if (!string.Equals(portable, local, StringComparison.OrdinalIgnoreCase) && File.Exists(adjacent))
            {
                using var input = File.OpenRead(adjacent);
                await StoreVerified(input, stored, archive.Size, archive.Sha256, token);
                continue;
            }
            if (archive.DownloadUrl is null && localHash is not null)
                throw new InvalidDataException("Неверная контрольная сумма архива: " + archive.Title);
            if (archive.DownloadUrl is not { } address)
                throw new InvalidDataException("В комплекте установки отсутствует «" + archive.Title +
                    "». Проверьте, что у вас полный выпуск KOMP.");
            var url = new Uri(address);
            if (standFeed is not null) url = new Uri(standFeed, url.AbsolutePath);
            var part = stored + ".part";
            await TransferFile(url, part, new(plan.Release, address, archive.Sha256, archive.Size), progress, token);
            File.Move(part, stored, true);
        }
    }

    internal string? InstalledRecipe(string? id)
    {
        if (!IsDigest(id)) return null;
        CheckRoot(root);
        var recipe = At(root, "catalogs/" + id + "/catalog.json");
        return Matches(TryHash(recipe), id) ? recipe : null;
    }

    internal static bool HasPayload(string catalog, Planner planner)
    {
        var payload = Path.Combine(Path.GetDirectoryName(Path.GetFullPath(catalog))!, "payload");
        CheckRoot(payload);
        return planner.LocalPayload.All(item => Matches(TryHash(At(payload, item.Source)), item.Sha256));
    }

    internal string RecipePath(GameRelease release) => At(root, release.Asset.Sha256 + "/catalog.json");

    private FileStream? OpenVerifiedZip(ReleaseAsset asset)
    {
        var local = At(Program.PortableDirectory, $"KOMP-Pack-{asset.Version}.zip");
        var cache = At(root, asset.Sha256 + "/pack.zip");
        foreach (var path in new[] { local, cache })
        {
            if (!File.Exists(path) || new FileInfo(path).Length != asset.Bytes) continue;
            var input = File.OpenRead(path);
            try
            {
                if (Matches(Convert.ToHexString(SHA256.HashData(input)), asset.Sha256))
                {
                    input.Position = 0;
                    return input;
                }
            }
            catch { input.Dispose(); throw; }
            input.Dispose();
        }
        return null;
    }

    internal bool Received(GameRelease release)
    {
        CheckRoot(root);
        var file = RecipePath(release);
        if (!File.Exists(file)) return false;
        var manifest = At(root, release.Asset.Sha256 + "/manifest.json");
        if (release.Files is not null && File.Exists(manifest))
        {
            if (!Matches(TryHash(manifest), release.Asset.Sha256)) return false;
            var entries = ReadManifest(manifest, release);
            return entries.All(e => Matches(TryHash(At(Path.GetDirectoryName(file)!, e.Path)), e.Sha256))
                && CatalogMatchesManifest(file, release, entries);
        }
        var asset = release.Files is null ? release.Asset : release.Archive;
        using var input = asset is null ? null : OpenVerifiedZip(asset);
        if (input is null) return false;
        using var zip = new ZipArchive(input, ZipArchiveMode.Read);
        var entry = zip.GetEntry("catalog.json");
        if (entry is null || entry.Length is <= 0 or > 16 * 1024 * 1024) return false;
        using var json = entry.Open();
        if (!Matches(Convert.ToHexString(SHA256.HashData(json)), Hash(file))) return false;
        var metadata = Planner.Read<Catalog>(file);
        return metadata.Release == release.Asset.Version && Matches(metadata.ExecutableSha256, release.Fingerprint)
            && HasPayload(file, new Planner(metadata));
    }

    internal GameRelease? SavedOffer(string fingerprint)
    {
        var pointer = At(root, fingerprint + ".txt");
        if (!File.Exists(pointer)) return null;
        var sha = File.ReadAllText(pointer);
        if (!IsDigest(sha)) return null;
        var metadata = At(root, sha + "/release.json");
        if (!File.Exists(metadata)) return null;
        var release = Planner.Read<GameRelease>(metadata);
        return release.Asset is not null && Version.TryParse(release.Asset.Version, out _) &&
            Matches(release.Asset.Sha256, sha) && Matches(release.Fingerprint, fingerprint) && Received(release) ? release : null;
    }

    internal async Task Remember(string source, Planner planner, CancellationToken token)
    {
        CheckRoot(root);
        var dir = At(root, "catalogs/" + planner.RecipeId);
        var target = Path.Combine(dir, "catalog.json");
        if (string.Equals(source, target, StringComparison.OrdinalIgnoreCase)) return;
        var bytes = await File.ReadAllBytesAsync(source, token);
        if (!Matches(Convert.ToHexString(SHA256.HashData(bytes)), planner.RecipeId))
            throw new InvalidDataException("Каталог изменился. Откройте лаунчер заново.");
        var from = Path.Combine(Path.GetDirectoryName(Path.GetFullPath(source))!, "payload");
        var to = At(dir, "payload");
        Directory.CreateDirectory(to);
        CheckRoot(from);
        foreach (var item in planner.LocalPayload)
        {
            var input = At(from, item.Source);
            var output = At(to, item.Source);
            if (!File.Exists(input) || Matches(TryHash(output), item.Sha256)) continue;
            Directory.CreateDirectory(Path.GetDirectoryName(output)!);
            using var stream = File.OpenRead(input);
            await StoreVerified(stream, output, item.Size, item.Sha256, token);
        }
        await AtomicWrite(At(dir, "catalog.json"), bytes, token);
    }

    internal string? Cached(string fingerprint, string? installedVersion)
    {
        CheckRoot(root);
        if (installedVersion is not null && !Version.TryParse(installedVersion, out _)) return null;
        var index = At(root, fingerprint + (installedVersion is null ? "" : "-" + installedVersion) + ".txt");
        if (!File.Exists(index)) return null;
        var digest = File.ReadAllText(index);
        if (!IsDigest(digest)) return null;
        var recipe = At(root, digest + "/catalog.json");
        return File.Exists(recipe) ? recipe : null;
    }

    internal async Task<string> Fetch(GameRelease release, string? currentCatalog, IProgress<Transfer> progress, CancellationToken token)
    {
        var asset = release.Asset;
        CheckRoot(root);
        var folder = At(root, asset.Sha256);
        Directory.CreateDirectory(folder);
        using var guard = new FileStream(At(folder, "download.lock"), FileMode.OpenOrCreate, FileAccess.Write, FileShare.None);
        var zipAsset = release.Files is null ? asset : release.Archive;
        using var verifiedZip = zipAsset is null ? null : OpenVerifiedZip(zipAsset);
        if (release.Files is not null && verifiedZip is null)
        {
            await FetchByManifest(release, folder, currentCatalog, progress, token);
            return await SaveOffer(release, folder, token);
        }
        var zip = At(folder, "pack.zip");
        if (verifiedZip is null)
        {
            var part = At(folder, "pack.part");
            var uri = standFeed is null ? new Uri(asset.Url) : new Uri(standFeed, new Uri(asset.Url).AbsolutePath);
            await TransferFile(uri, part, asset, progress, token);
            File.Move(part, zip, true);
        }
        using var archive = verifiedZip is null ? ZipFile.OpenRead(zip) : new ZipArchive(verifiedZip, ZipArchiveMode.Read);
        var cat = archive.GetEntry("catalog.json");
        if (cat is null || cat.Length is <= 0 or > 16 * 1024 * 1024)
            throw new InvalidDataException("В архиве отсутствует корректный каталог сборки.");
        using var metadata = cat.Open();
        using var buffer = new MemoryStream();
        await metadata.CopyToAsync(buffer, token);
        var json = buffer.ToArray();
        var catalog = JsonSerializer.Deserialize<Catalog>(json, Json) ?? throw new InvalidDataException("Каталог пуст.");
        var verified = new Planner(catalog);
        if (!Compatible(catalog, release))
            throw new InvalidDataException("Каталог предназначен для другого выпуска или версии игры.");
        var payloadRoot = At(folder, "payload");
        Directory.CreateDirectory(payloadRoot);
        foreach (var item in verified.LocalPayload)
        {
            var entry = archive.GetEntry("payload/" + item.Source);
            if (entry is null || entry.Length != item.Size)
                throw new InvalidDataException("В архиве отсутствует файл сборки: " + item.Source);
            var file = At(payloadRoot, item.Source);
            Directory.CreateDirectory(Path.GetDirectoryName(file)!);
            using var input = entry.Open();
            await StoreVerified(input, file, item.Size, item.Sha256, token);
        }
        var recipe = At(folder, "catalog.json");
        await AtomicWrite(recipe, json, token);
        if (release.Files is not null) File.Delete(At(folder, "manifest.json"));
        return await SaveOffer(release, folder, token);
    }

    private static bool Compatible(Catalog catalog, GameRelease release) =>
        catalog.Release == release.Asset.Version && Matches(catalog.ExecutableSha256, release.Fingerprint) &&
        catalog.GameBuild == release.Build && catalog.GameVersion == release.GameVersion;

    private async Task<string> SaveOffer(GameRelease release, string folder, CancellationToken token)
    {
        var asset = release.Asset;
        await AtomicWrite(At(folder, "release.json"), JsonSerializer.SerializeToUtf8Bytes(release, Json), token);
        await AtomicWrite(At(root, release.Fingerprint + "-" + asset.Version + ".txt"), System.Text.Encoding.ASCII.GetBytes(asset.Sha256), token);
        await AtomicWrite(At(root, release.Fingerprint + ".txt"), System.Text.Encoding.ASCII.GetBytes(asset.Sha256), token);
        return At(folder, "catalog.json");
    }

    internal static async Task StoreVerified(Stream input, string file, long size, string digest, CancellationToken token)
    {
        var temporary = file + "." + Guid.NewGuid().ToString("N") + ".tmp";
        try
        {
            using var hash = IncrementalHash.CreateHash(HashAlgorithmName.SHA256);
            using (var output = new FileStream(temporary, FileMode.CreateNew, FileAccess.Write, FileShare.None))
            {
                var block = new byte[Chunk];
                int n;
                while ((n = await input.ReadAsync(block, token)) != 0)
                {
                    if (output.Length > size - n) throw new InvalidDataException("Файл больше ожидаемого.");
                    hash.AppendData(block, 0, n);
                    await output.WriteAsync(block.AsMemory(0, n), token);
                }
                if (output.Length != size || !Matches(Convert.ToHexString(hash.GetHashAndReset()), digest))
                    throw new InvalidDataException("Файл не совпадает с версией из каталога сборки.");
            }
            File.Move(temporary, file, true);
        }
        finally { File.Delete(temporary); }
    }

    private static async Task AtomicWrite(string file, byte[] bytes, CancellationToken token)
    {
        var tmp = file + "." + Guid.NewGuid().ToString("N") + ".tmp";
        try { await File.WriteAllBytesAsync(tmp, bytes, token); File.Move(tmp, file, true); }
        finally { File.Delete(tmp); }
    }

    internal static async Task TransferFile(Uri url, string part, ReleaseAsset asset, IProgress<Transfer> progress, CancellationToken token, bool retryDigest = false)
    {
        var timer = Stopwatch.StartNew();
        var retriedRange = false;
        var retriedDigest = false;
        while (true)
        {
            var start = File.Exists(part) ? new FileInfo(part).Length : 0L;
            if (start >= asset.Bytes)
            {
                if (start == asset.Bytes && Matches(Hash(part), asset.Sha256)) return;
                File.Delete(part);
                start = 0;
            }
            using var request = new HttpRequestMessage(HttpMethod.Get, url);
            request.Headers.UserAgent.ParseAdd("KOMP-Launcher/0.1");
            if (start > 0) request.Headers.Range = new RangeHeaderValue(start, null);
            using var response = await Client.SendAsync(request, HttpCompletionOption.ResponseHeadersRead, token);
            if (start > 0 && response.StatusCode == HttpStatusCode.RequestedRangeNotSatisfiable)
            {
                File.Delete(part);
                if (retriedRange) throw new InvalidDataException("Сервер отклонил диапазон повторно.");
                retriedRange = true;
                continue;
            }
            response.EnsureSuccessStatusCode();
            if (response.StatusCode == HttpStatusCode.OK) start = 0;
            else if (response.StatusCode != HttpStatusCode.PartialContent || response.Content.Headers.ContentRange is not
                { Unit: "bytes", From: { } from, To: { } to, Length: { } total } ||
                from != start || to != asset.Bytes - 1 || total != asset.Bytes)
                throw new InvalidDataException("Сервер вернул неверную часть файла.");
            var previous = File.Exists(part) ? new FileInfo(part).Length : 0L;
            if (new DriveInfo(Path.GetPathRoot(part)!).AvailableFreeSpace < asset.Bytes - previous)
                throw new IOException("Недостаточно места для скачивания сборки.");
            using var input = await response.Content.ReadAsStreamAsync(token);
            using (var output = new FileStream(part, start == 0 ? FileMode.Create : FileMode.Append, FileAccess.Write, FileShare.Read))
            {
                var block = new byte[Chunk];
                long done = start;
                long last = -300;
                progress.Report(new(done, asset.Bytes, timer.Elapsed.TotalSeconds, 0));
                int n;
                using var readTimeout = CancellationTokenSource.CreateLinkedTokenSource(token);
                while (true)
                {
                    readTimeout.CancelAfter(TimeSpan.FromSeconds(45));
                    try { n = await input.ReadAsync(block, readTimeout.Token); }
                    catch (OperationCanceledException) when (!token.IsCancellationRequested)
                    { throw new IOException("Сервер перестал передавать данные. Продолжите загрузку."); }
                    if (n == 0) break;
                    if (done > asset.Bytes - n) throw new InvalidDataException("Получено больше данных, чем указано в выпуске.");
                    await output.WriteAsync(block.AsMemory(0, n), token);
                    done += n;
                    if (timer.ElapsedMilliseconds - last >= 200 || done == asset.Bytes)
                    {
                        last = timer.ElapsedMilliseconds;
                        progress.Report(new(done, asset.Bytes, timer.Elapsed.TotalSeconds, (done-start)/Math.Max(.001,timer.Elapsed.TotalSeconds)));
                    }
                }
                if (done != asset.Bytes) throw new EndOfStreamException("Загрузка прервалась. Можно продолжить с сохранённого места.");
            }
            if (Matches(Hash(part), asset.Sha256)) return;
            File.Delete(part);
            if (retriedDigest || (start == 0 && !retryDigest))
                throw new InvalidDataException("Скачанный файл повреждён. Повторите загрузку.");
            retriedDigest = true;
        }
    }
}
