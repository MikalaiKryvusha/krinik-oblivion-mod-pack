using System.Net.Http;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace Komp.Launcher;

internal sealed record ReleaseAsset(string Version, string Url, string Sha256, long Bytes);
internal sealed record GameRelease(ReleaseAsset Asset, string GameVersion, string Build, string Fingerprint,
    Dictionary<string, ReleaseAsset>? Files = null, ReleaseAsset? Archive = null);
internal sealed record ReleaseList(List<GameRelease> Packs, ReleaseAsset? Launcher, bool InvalidEntries)
{
    internal GameRelease? ForGame(Game game) => Packs.FirstOrDefault(pack =>
        string.Equals(pack.Fingerprint, game.Fingerprint, StringComparison.OrdinalIgnoreCase));
}

internal static class ReleaseFeed
{
    internal const string Repository = "MikalaiKryvusha/krinik-oblivion-mod-pack";
    internal const string Public = "https://api.github.com/repos/" + Repository + "/releases";
    private static readonly HttpClient Client = new() { MaxResponseContentBufferSize = 8 * 1024 * 1024 };
    private static readonly Regex Compatibility = new(
        @"^KOMP-Game: (?<version>\d+(?:\.\d+){2,3}) (?<build>\d+) (?<hash>[a-fA-F0-9]{64})\r?$",
        RegexOptions.Multiline | RegexOptions.CultureInvariant);
    private static readonly Regex Tag = new(@"^(launcher-)?v(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)$");

    internal static async Task<ReleaseList> Read(Uri endpoint, CancellationToken token)
    {
        var packs = new List<GameRelease>();
        ReleaseAsset? launcher = null;
        var invalidEntries = false;
        for (var page = 1; ; page++)
        {
            using var request = new HttpRequestMessage(HttpMethod.Get, new UriBuilder(endpoint)
                { Query = $"per_page=100&page={page}" }.Uri);
            request.Headers.UserAgent.ParseAdd("KOMP-Launcher/0.1");
            using var response = await Client.SendAsync(request, token);
            response.EnsureSuccessStatusCode();
            using var doc = JsonDocument.Parse(await response.Content.ReadAsByteArrayAsync(token));
            foreach (var release in doc.RootElement.EnumerateArray())
            {
                try { AddRelease(release, packs, ref launcher); }
                catch (Exception ex) when (ex is KeyNotFoundException or InvalidOperationException or
                    InvalidDataException or FormatException or OverflowException)
                {
                    invalidEntries = true;
                }
            }
            if (!response.Headers.TryGetValues("Link", out var links) ||
                !links.Any(link => link.Contains("rel=\"next\"", StringComparison.OrdinalIgnoreCase))) break;
        }
        return new(packs.OrderByDescending(p => Version.Parse(p.Asset.Version)).ToList(), launcher, invalidEntries);
    }
    private static void AddRelease(JsonElement release, List<GameRelease> packs, ref ReleaseAsset? launcher)
    {
        if (release.GetProperty("draft").GetBoolean() || release.GetProperty("prerelease").GetBoolean()) return;
        var tag = release.GetProperty("tag_name").GetString() ?? "";
        if (!Tag.IsMatch(tag)) return;
        var isLauncher = tag.StartsWith("launcher-", StringComparison.Ordinal);
        var version = tag[(isLauncher ? "launcher-v".Length : 1)..];
        if (!Version.TryParse(version, out var number)) throw new InvalidDataException("Invalid release version");
        var file = isLauncher ? $"KOMP-Launcher-{version}-win-x64.zip" : $"KOMP-Pack-{version}.zip";
        var all = release.GetProperty("assets").EnumerateArray().ToArray();
        var byManifest = !isLauncher && all.Any(a => a.GetProperty("name").GetString() == "manifest.json");
        if (byManifest) file = "manifest.json";
        var assets = all.Where(a => a.GetProperty("name").GetString() == file).ToArray();
        if (assets.Length != 1) throw new InvalidDataException("Missing release asset");
        var asset = assets[0];
        var digest = asset.GetProperty("digest").GetString() ?? "";
        var url = asset.GetProperty("browser_download_url").GetString();
        var size = asset.GetProperty("size").GetInt64();
        if (url != $"https://github.com/{Repository}/releases/download/{tag}/{file}" || size <= 0 ||
            !digest.StartsWith("sha256:", StringComparison.Ordinal) || !Planner.IsDigest(digest[7..]))
            throw new InvalidDataException("Invalid release asset");
        var selected = new ReleaseAsset(version, url, digest[7..], size);
        if (isLauncher)
        {
            if (launcher is null || number > Version.Parse(launcher.Version)) launcher = selected;
            return;
        }
        var markers = Compatibility.Matches(release.GetProperty("body").GetString() ?? "");
        if (markers.Count != 1) throw new InvalidDataException("Invalid game compatibility metadata");
        var data = markers[0].Groups;
        Dictionary<string, ReleaseAsset>? files = null;
        ReleaseAsset? archive = null;
        if (byManifest)
        {
            files = new(StringComparer.Ordinal);
            foreach (var item in all)
            {
                var name = item.GetProperty("name").GetString() ?? "";
                var legacyZip = name == $"KOMP-Pack-{version}.zip";
                if (!legacyZip && !Regex.IsMatch(name, @"\A(?:small-)?[0-9a-f]{16}[-.][A-Za-z0-9._-]+\z")) continue;
                var hash = item.GetProperty("digest").GetString() ?? "";
                var bytes = item.GetProperty("size").GetInt64();
                var address = $"https://github.com/{Repository}/releases/download/{tag}/{name}";
                if (item.GetProperty("browser_download_url").GetString() != address || bytes <= 0 ||
                    !hash.StartsWith("sha256:") || !Planner.IsDigest(hash[7..]))
                    throw new InvalidDataException("Invalid file asset");
                var unit = new ReleaseAsset(version, address, hash[7..], bytes);
                if (legacyZip && archive is null) archive = unit;
                else if (legacyZip || !files.TryAdd(name, unit)) throw new InvalidDataException("Duplicate file asset");
            }
        }
        packs.Add(new(selected, data["version"].Value, data["build"].Value, data["hash"].Value, files, archive));
    }
}
