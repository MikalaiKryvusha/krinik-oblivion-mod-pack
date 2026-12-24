// KrinikOblivionOldPacks: the pack folders a game does not need any more (bug 284). An update leaves the folder of the version before it, a removal
// leaves the last one too, up to 14 GB of setup files. The launcher asks once, with the bytes that really come free, and deletes on a yes only.
//
// A folder is offered when it lies directly in the game folder, bears the name of the release its own catalogue names, is no Windows link, is not
// the folder of the installed pack and not the one the launcher was started from. Everything else, «….previous-<guid>» too, may hold files of the
// player and is never looked at. Of an offered folder go the files its catalogue names and the launcher's own two marks, never a file of others.
//
// Work: one look after a finished update or removal, on a background thread. It reads the catalogues and the names of the files, no contents.
// [TESTED: 2026-12-24 · KUMM komp056_settings.py, F1 to F9, komp056_window.py, N1 and N2]
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;

sealed class OldPacks
{
    const string PATTERN = "Krinik_Oblivion_Mod_Pack_*", CATALOG = "catalog.json";
    const string ASKED = "old_packs.txt";       // in the state folder of the launcher: the folders the player was asked about, one path a line
    static readonly string[] Marks = { "pack/.krinik_unpacked", "pack/.krinik_hashes.tsv" };

    public string[] Folders;
    public long Bytes;                          // what the disk gets back
    public IEnumerable<string> Names => Folders.Select(Path.GetFileName);

    // null: nothing to ask about. here is the folder of the launcher.
    public static OldPacks Find(string game, string here)
    {
        var asked = Asked();
        var packs = Unneeded(game, here).Where(p => !asked.Contains(p.BundleDir)).ToList();
        long bytes = Freed(packs.SelectMany(Files));
        return bytes == 0 ? null : new OldPacks { Folders = packs.Select(p => p.BundleDir).ToArray(), Bytes = bytes };
    }

    static List<KompPlanner> Unneeded(string game, string here)
    {
        var list = new List<KompPlanner>();
        if (File.Exists(Komp.At(game, Komp.Pending))) return list;
        ReleaseNumber installed = null;
        string map = null;
        if (File.Exists(Komp.At(game, Komp.Journal)))
        {
            // Without the folder that belongs to the receipt nobody can say which one the installed pack still needs.
            map = KompPlanner.InstalledMap(game, here);
            if (map == null) return list;
            installed = Feed.ParseVersion(KompPlanner.ReadJournal(game)?.Version);
        }
        foreach (var dir in Directory.GetDirectories(game, PATTERN))
        {
            if ((File.GetAttributes(dir) & FileAttributes.ReparsePoint) != 0 || map != null && Same(dir, map) || Komp.Within(dir, here)) continue;
            try
            {
                if (!File.Exists(Path.Combine(dir, CATALOG))) continue;
                var pack = KompPlanner.Load(dir);
                var number = Feed.ParseVersion(pack.Release);
                if (number == null || !string.Equals(Path.GetFileName(dir), Delta.Stem(number), StringComparison.OrdinalIgnoreCase)) continue;
                // A newer one was fetched and not installed yet. It spares the next attempt the download.
                if (installed != null && number > installed) continue;
                list.Add(pack);
            }
            catch (Exception ex) when (ex is IOException || ex is UnauthorizedAccessException || ex is InvalidDataException ||
                                       ex is ArgumentException || ex is InvalidOperationException)
            { MetalWindow.Log("old pack folder is left alone, " + Path.GetFileName(dir) + ": " + ex.Message); }
        }
        return list;
    }

    // The files of the pack, the catalogue last: as long as it stands, an interrupted deletion can be taken up again.
    static IEnumerable<string> Files(KompPlanner pack) =>
        pack.Sources.Where(s => s.StartsWith("payload/", StringComparison.Ordinal) && Komp.IsDigest(s.Substring("payload/".Length)))
            .Concat(Marks).Concat(new[] { CATALOG }).Select(s => Komp.At(pack.BundleDir, s)).Where(File.Exists);

    // A large file lies on the disk once under several names, in the game and in several pack folders. Its bytes come free with the last name.
    static long Freed(IEnumerable<string> files)
    {
        long sum = 0;
        var met = new Dictionary<(uint, ulong), int>();
        foreach (var file in files)
        {
            if (!Delta.Body(file, out var body, out int names)) continue;
            met.TryGetValue(body, out int seen);
            met[body] = ++seen;
            if (names == 1 || seen == names) sum += new FileInfo(file).Length;
        }
        return sum;
    }

    // Deletes what the player agreed to, under the lock of the downloads. The folders are looked at once more: the game may have changed since the
    // question. Returns the names of the folders that still stand, because of a file of somebody else or a file that is in use.
    public static string[] Delete(string game, string here, ICollection<string> agreed, Action<int, int> progress)
    {
        using (BuildUpdate.LockTransfer(game))
        {
            var packs = Unneeded(game, here).Where(p => agreed.Contains(p.BundleDir)).ToList();
            int done = 0, total = packs.Sum(p => Files(p).Count());
            foreach (var pack in packs)
            {
                bool whole = true;
                foreach (var file in Files(pack).ToList())
                {
                    if (!whole && Path.GetFileName(file) == CATALOG) continue;
                    try { Delta.Erase(file); }
                    catch (Exception ex) when (ex is IOException || ex is UnauthorizedAccessException)
                    { whole = false; MetalWindow.Log("not deleted: " + file + ": " + ex.Message); }
                    progress?.Invoke(++done, total);
                }
                foreach (var dir in new[] { "payload", "pack", null }.Select(d => d == null ? pack.BundleDir : Komp.At(pack.BundleDir, d)))
                    try { if (Directory.Exists(dir) && !Directory.EnumerateFileSystemEntries(dir).Any()) Directory.Delete(dir); }
                    catch (Exception ex) when (ex is IOException || ex is UnauthorizedAccessException) { MetalWindow.Log("not deleted: " + dir + ": " + ex.Message); }
                MetalWindow.Log("old pack folder " + (Directory.Exists(pack.BundleDir) ? "is emptied, other files stay: " : "is deleted: ") + pack.BundleDir);
                Bundle.Forget(pack.BundleDir);
            }
            return agreed.Where(Directory.Exists).Select(Path.GetFileName).ToArray();
        }
    }

    // Asked once: the folders are written down when the question appears, so a closed window counts as a no. A yes takes them off the list again,
    // what an interrupted deletion leaves is offered the next time.
    public void Remember() => WriteAsked(Asked().Union(Folders, StringComparer.OrdinalIgnoreCase));
    public void Forget() => WriteAsked(Asked().Except(Folders, StringComparer.OrdinalIgnoreCase));

    static HashSet<string> Asked() => new HashSet<string>((State.Read(ASKED) ?? "").Split(new[] { '\r', '\n' }, StringSplitOptions.RemoveEmptyEntries),
                                                          StringComparer.OrdinalIgnoreCase);
    static void WriteAsked(IEnumerable<string> folders) => State.Write(ASKED, string.Join("\n", folders.Where(Directory.Exists)));

    static bool Same(string a, string b) =>
        string.Equals(Path.GetFullPath(a).TrimEnd('\\'), Path.GetFullPath(b).TrimEnd('\\'), StringComparison.OrdinalIgnoreCase);
}
