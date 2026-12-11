using System.Security;
using System.Text;
using Microsoft.Win32;

namespace Komp.Launcher;

internal static class Discovery
{
    private const string SteamApp = "2623190";
    private const int SteamFullyInstalled = 4;

    internal static string[] Find(string[]? searchRoots, string? steamRoot)
    {
        var candidates = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        var incomplete = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        var steamRoots = steamRoot is not null ? [steamRoot] : searchRoots is null ? SteamRoots() : [];
        foreach (var library in SteamLibraries(steamRoots))
        {
            var common = Path.Combine(library, "steamapps", "common");
            var manifest = SteamVdf.Read(Path.Combine(library, "steamapps", $"appmanifest_{SteamApp}.acf"));
            if (manifest is not null && manifest.TryGetValue("AppState", out var value) &&
                value is Dictionary<string, object> app &&
                app.TryGetValue("installdir", out var install) && install is string folder &&
                folder.Length > 0 && folder is not ("." or "..") && folder.IndexOfAny(Path.GetInvalidFileNameChars()) < 0)
            {
                var location = Path.Combine(common, folder);
                var full = app.TryGetValue("StateFlags", out var flags) && flags is string text &&
                    int.TryParse(text, out var bits) && (bits & SteamFullyInstalled) != 0;
                if (full) candidates.Add(location);
                else incomplete.Add(location);
            }
            foreach (var path in Children(common)) candidates.Add(path);
        }

        if (searchRoots is null)
        {
            // Conan tries the launcher's own folder and the folders above it first.
            for (var directory = new DirectoryInfo(Program.PortableDirectory); directory is not null &&
                directory.FullName.Length > 3; directory = directory.Parent)
                candidates.Add(directory.FullName);
            searchRoots = DriveInfo.GetDrives().Where(drive => drive.DriveType == DriveType.Fixed && drive.IsReady)
                .SelectMany(drive => new[] { Path.Combine(drive.RootDirectory.FullName, "Games"),
                    Path.Combine(drive.RootDirectory.FullName, @"SteamLibrary\steamapps\common") }).ToArray();
        }

        foreach (var root in searchRoots)
        {
            candidates.Add(Path.TrimEndingDirectorySeparator(Path.GetFullPath(root)));
            foreach (var child in Children(root))
            {
                candidates.Add(child);
                foreach (var nested in Children(child)) candidates.Add(nested);
            }
        }

        return candidates.Where(path => !incomplete.Contains(path) && Planner.IsGameFolder(path))
            .OrderBy(path => path, StringComparer.OrdinalIgnoreCase).ToArray();
    }

    private static string[] Children(string root)
    {
        var options = new EnumerationOptions
        {
            IgnoreInaccessible = true,
            AttributesToSkip = FileAttributes.ReparsePoint | FileAttributes.Hidden | FileAttributes.System,
        };
        try
        {
            return Directory.Exists(root) ? Directory.EnumerateDirectories(root, "*", options)
                .Where(path => !Path.GetFileName(path).StartsWith('_')).ToArray() : [];
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { return []; }
    }

    // Steam discovery and both libraryfolders formats are ported from the Conan launcher.
    private static string[] SteamRoots()
    {
        var roots = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        void Add(string? path)
        {
            if (path is not null && Directory.Exists(path)) roots.Add(Path.TrimEndingDirectorySeparator(Path.GetFullPath(path)));
        }
        try
        {
            using var key = Registry.CurrentUser.OpenSubKey(@"Software\Valve\Steam");
            Add(key?.GetValue("SteamPath") as string);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or SecurityException) { }
        foreach (var view in new[] { RegistryView.Registry32, RegistryView.Registry64 })
        {
            try
            {
                using var hive = RegistryKey.OpenBaseKey(RegistryHive.LocalMachine, view);
                using var key = hive.OpenSubKey(@"SOFTWARE\Valve\Steam");
                Add(key?.GetValue("InstallPath") as string);
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or SecurityException) { }
        }
        return roots.ToArray();
    }

    private static IEnumerable<string> SteamLibraries(IEnumerable<string> steamRoots)
    {
        var libraries = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        foreach (var root in steamRoots)
        {
            libraries.Add(Path.TrimEndingDirectorySeparator(Path.GetFullPath(root)));
            foreach (var folder in new[] { "config", "steamapps" })
            {
                var file = SteamVdf.Read(Path.Combine(root, folder, "libraryfolders.vdf"));
                if (file is null || !file.TryGetValue("libraryfolders", out var rootValue) ||
                    rootValue is not Dictionary<string, object> library) continue;
                foreach (var (key, value) in library)
                {
                    var path = value switch
                    {
                        string oldPath when key.Length > 0 && char.IsDigit(key[0]) => oldPath,
                        Dictionary<string, object> nested when nested.TryGetValue("path", out var item) => item as string,
                        _ => null,
                    };
                    if (path is not null && Directory.Exists(path))
                        libraries.Add(Path.TrimEndingDirectorySeparator(Path.GetFullPath(path)));
                }
            }
        }
        return libraries;
    }
}

// KeyValues tokenization is from Conan's KrinikConanGames.cs (Vdf).
internal static class SteamVdf
{
    internal static Dictionary<string, object>? Read(string path)
    {
        try
        {
            var file = new FileInfo(path);
            if (!file.Exists || file.Length > 1_048_576) return null;
            var index = 0;
            return Block(File.ReadAllText(path, Encoding.UTF8), ref index, 0);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or FormatException) { return null; }
    }

    private static Dictionary<string, object> Block(string text, ref int index, int depth)
    {
        if (depth > 32) throw new FormatException("Steam file nesting limit");
        var result = new Dictionary<string, object>(StringComparer.OrdinalIgnoreCase);
        while (true)
        {
            var key = Token(text, ref index, out var brace);
            if (key is null && depth == 0) return result;
            if (brace && key == "}" && depth > 0) return result;
            if (key is null || brace) throw new FormatException("Missing Steam key or closing brace");
            var value = Token(text, ref index, out brace);
            if (value is null || brace && value != "{") throw new FormatException("Missing Steam value");
            result[key] = brace ? Block(text, ref index, depth + 1) : value;
        }
    }

    private static string? Token(string text, ref int index, out bool brace)
    {
        brace = false;
        while (index < text.Length)
        {
            var character = text[index];
            if (char.IsWhiteSpace(character)) { index++; continue; }
            if (character == '/' && index + 1 < text.Length && text[index + 1] == '/')
            {
                while (index < text.Length && text[index] != '\n') index++;
                continue;
            }
            if (character is '{' or '}') { brace = true; index++; return character.ToString(); }
            if (character != '"')
            {
                var start = index;
                while (index < text.Length && !char.IsWhiteSpace(text[index]) && text[index] is not ('{' or '}' or '"')) index++;
                return text[start..index];
            }
            index++;
            var builder = new StringBuilder();
            while (index < text.Length && text[index] != '"')
            {
                if (text[index] == '\\' && index + 1 < text.Length)
                {
                    var escaped = text[++index];
                    builder.Append(escaped == 'n' ? '\n' : escaped == 't' ? '\t' : escaped);
                    index++;
                }
                else builder.Append(text[index++]);
            }
            if (index >= text.Length) throw new FormatException("Unclosed Steam string");
            index++;
            return builder.ToString();
        }
        return null;
    }
}
