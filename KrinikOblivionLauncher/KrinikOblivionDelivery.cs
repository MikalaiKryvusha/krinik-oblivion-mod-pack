// Pure update priority and transport resolution. No game files or network calls.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;

static class Delivery
{
    internal enum Action { None, Launcher, Pack, Unavailable }
    internal static Action Decide(Feed.Answer feed, string current, Feed.Release target, string installed)
    {
        if (feed == null || Feed.ParseVersion(current) == null) return Action.Unavailable;
        if (feed.Launcher == null) return Action.Unavailable;
        if (Feed.Newer(feed.Launcher.Number, current))
        {
            // A newer tag without a usable executable cannot unlock a pack upgrade.
            var file = SelfUpdate.LauncherAsset(feed.Launcher);
            return file != null && Valid(file) && LauncherUrl(feed.Launcher, file) &&
                feed.Launcher.Assets.Count(a => string.Equals(a.Name, file.Name, StringComparison.OrdinalIgnoreCase)) == 1
                ? Action.Launcher : Action.Unavailable;
        }
        if (target == null || !Feed.Newer(target.Number, installed)) return Action.None;
        if (!Available(target) || target.RejectedInventory) return Action.Unavailable;
        return target.HasInventory && target.CheckedInventory == null ? Action.Unavailable : Action.Pack;
    }

    static bool LauncherUrl(Feed.Release release, Feed.Asset file)
    {
        var url = new Uri(file.Url);
        if (url.IsLoopback && KrinikOblivionLauncher.Dry) return true;
        return url.Host == "github.com" && url.IsDefaultPort &&
            url.AbsolutePath == "/" + BuildInfo.FeedRepo + "/releases/download/" + release.Tag + "/" + file.Name;
    }

    static bool Valid(Feed.Asset file) => file.Size > 0 && Komp.IsDigest(file.Sha256) &&
        Uri.TryCreate(file.Url, UriKind.Absolute, out var u) &&
        (u.Scheme == "https" || (u.Scheme == "http" && u.IsLoopback));

    public static bool Available(Feed.Release target)
    {
        var files = target.Assets.Where(a => a.Name == target.Inventory).ToArray();
        if (!target.Cumulative && !target.VoiceChoices && files.Length == 0)
            return target.Assets.Any(a => a.Name == Delta.Stem(target.Number) + ".zip.001" && Valid(a));
        if (files.Length != 1 || !Valid(files[0])) return false;
        if (!target.Cumulative) return true;
        return target.Basis != null && target.Basis.Assets.Any(a => a.Name == Delta.MANIFEST &&
            a.Sha256 == target.BaseDigest && Valid(a)) && !target.Assets.Any(a => a.Name == Delta.MANIFEST);
    }

    // Create a private, validated asset view. Never merge mutable feed objects or infer
    // a source by falling through to an arbitrary older release with a similar name.
    public static Feed.Release Resolve(Feed.Release target, Delta.Manifest m)
    {
        if (!target.VoiceChoices && m.Required != null) throw new Delta.UnsupportedOperations();
        if (!target.VoiceChoices && !target.Cumulative && m.Inherited == null) return target;
        if (target.Cumulative != (m.Inherited != null) || target.Tag != m.Tag ||
            !m.Files.Any(f => f.Path == "catalog.json")) throw new InvalidDataException(Ui.T("u.base.invalid"));
        var patch = Index(target);
        Dictionary<string,Feed.Asset> old = null;
        if (target.Cumulative)
        {
            var basis = target.Basis;
            if (basis == null || basis.Cumulative || basis.Tag != m.BaseTag || target.BaseDigest != m.BaseDigest ||
                basis.GameFingerprint != target.GameFingerprint || !patch.ContainsKey(Delta.PATCH) || patch.ContainsKey(Delta.MANIFEST))
                throw new InvalidDataException(Ui.T("u.base.invalid"));
            old = Index(basis);
            if (!old.TryGetValue(Delta.MANIFEST, out var pin) || pin.Sha256 != m.BaseDigest)
                throw new InvalidDataException(Ui.T("u.base.invalid"));
        }
        var combined = new Feed.Release { Tag = target.Tag, Number = target.Number, VoiceChoices = true };
        var used = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        int inherited = 0;
        void Require(string name, string hash, long size, bool catalog)
        {
            bool reuse = m.Inherited?.Contains(name) == true;
            if (!Delta.SafeUnitName(name) || name == Delta.MANIFEST || name == Delta.PATCH ||
                (reuse && (catalog || patch.ContainsKey(name))) ||
                !(reuse ? old : patch).TryGetValue(name, out var asset) || asset.Size != size ||
                asset.Sha256 != hash || !Uri.TryCreate(asset.Url, UriKind.Absolute, out var uri) ||
                !(uri.Scheme == "https" || (uri.Scheme == "http" && uri.IsLoopback)))
                throw new InvalidDataException(Ui.F("u.delta.missing", m.Version, name));
            if (used.Add(name))
            {
                if (reuse) inherited++;
                combined.Assets.Add(asset);
            }
        }
        foreach (var entry in m.Files)
        {
            bool catalog = entry.Path == "catalog.json";
            if (entry.Asset != null) Require(entry.Asset, entry.Sha256, entry.Size, catalog);
            else if (entry.Group != null)
            {
                var group = m.Groups[entry.Group];
                Require(group.Asset, group.Sha256, group.Size, catalog);
            }
            else
            {
                long sum = 0;
                foreach (var part in entry.Parts)
                {
                    Require(part.Asset, part.Sha256, part.Size, catalog);
                    sum = checked(sum + part.Size);
                }
                if (sum != entry.Size) throw new InvalidDataException(Ui.T("u.base.invalid"));
            }
        }
        if (inherited != (m.Inherited?.Count ?? 0)) throw new InvalidDataException(Ui.T("u.base.invalid"));
        return combined;
    }

    static Dictionary<string,Feed.Asset> Index(Feed.Release release)
    {
        var map = new Dictionary<string,Feed.Asset>(StringComparer.Ordinal);
        var names = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        foreach (var a in release.Assets)
        {
            if (!names.Add(a.Name)) throw new InvalidDataException(Ui.T("u.base.invalid"));
            map.Add(a.Name, a);
        }
        return map;
    }
}
