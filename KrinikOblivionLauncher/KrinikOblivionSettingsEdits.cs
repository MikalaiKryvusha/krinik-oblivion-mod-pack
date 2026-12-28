// Plan 150. Declarative, one-time changes in the verified installation manifest.
// Keep the legacy Quickbar policy separate from the pack-defined INI contract.
using System;
using System.IO;
using System.Linq;
using System.Text;
using System.Collections.Generic;
using System.Text.RegularExpressions;

sealed class SettingsEdit
{
    internal const string LegacyVisible = "quickbar.keep-visible.1";
    internal const string Target = "OblivionRemastered/Binaries/Win64/MSPR/config/mspr.quickbar.ini";
    internal const string Plugin = "OblivionRemastered/Binaries/Win64/MSPR/mods/MSPRQuickbar.dll";
    internal string Id, Key;
    internal string Value, FileName = Target, Section = "values", Edition = "full";
    internal bool DefaultOnly;
    internal bool Legacy => FileName == Target;
    // The launcher can change scalar settings under mod directories only.
    static bool Name(string s) => s != null && Regex.IsMatch(s, @"\A[A-Za-z0-9_][A-Za-z0-9_ .:-]{0,95}\z") && !s.EndsWith(" ");
    static bool Scalar(string s) => s != null && Regex.IsMatch(s, @"\A[A-Za-z0-9_+.,-]{1,128}\z");
    static bool Allowed(string path) => path != null && !Komp.Matches(path, Target) &&
        Regex.IsMatch(path, @"\AOblivionRemastered/Binaries/Win64/(?:MSPR/config/|OBSE/Plugins/|ue4ss/Mods/[A-Za-z0-9_-]+/)[A-Za-z0-9_][A-Za-z0-9_.-]{0,95}\.ini\z");

    static InvalidDataException Bad() => new InvalidDataException(Ui.T("i.settings.invalid"));
    static bool ValidId(string id) => id != null && Regex.IsMatch(id, @"\A[a-z0-9][a-z0-9.-]{0,95}\z");

    internal static SettingsEdit[] Read(Dictionary<string, object> manifest)
    {
        if (!manifest.TryGetValue("configEdits", out var raw)) return new SettingsEdit[0];
        if (!(raw is object[] entries)) throw Bad();
        var result = new List<SettingsEdit>();
        var ids = new HashSet<string>();
        var targets = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        if (entries.Length > 256) throw Bad();
        foreach (var item in entries)
        {
            if (!(item is Dictionary<string, object> d)) throw Bad();
            var edit = new SettingsEdit { Id = KompJson.Str(d, "id"), Key = KompJson.Str(d, "key"), Edition = KompJson.Str(d, "edition") };
            string action = KompJson.Str(d, "operation");
            if (!ValidId(edit.Id) || !ids.Add(edit.Id)) throw Bad();
            if (action == "setBooleanOnce")
            {
                if (d.Count != 6 || edit.Edition != "full" || KompJson.Str(d, "config") != "mspr.quickbar" ||
                    !d.TryGetValue("value", out var v) || !(v is int value) || (value != 0 && value != 1) ||
                    (edit.Key != "bHideSheathed" && edit.Key != "bNumbers")) throw Bad();
                edit.Value = value == 1 ? "1" : "0";
            }
            else
            {
                edit.FileName = KompJson.Str(d, "config");
                edit.Section = KompJson.Str(d, "section");
                edit.Value = KompJson.Str(d, "value");
                edit.DefaultOnly = action == "defaultIni";
                if (d.Count != 7 || (!edit.DefaultOnly && action != "setIniOnce") ||
                    (edit.Edition != "full" && edit.Edition != "fixed") || !Allowed(edit.FileName) ||
                    !Name(edit.Section) || !Name(edit.Key) || !Scalar(edit.Value)) throw Bad();
                Komp.CheckArtifactPath(edit.FileName);
            }
            if (!targets.Add(string.Join("/", edit.Edition, edit.FileName, edit.Section, edit.Key))) throw Bad();
            result.Add(edit);
        }
        return result.ToArray();
    }

    internal static string[] History(Dictionary<string, object> receipt)
    {
        if (!receipt.TryGetValue("appliedConfigEdits", out var raw)) return new string[0];
        if (!(raw is object[] rows)) throw Bad();
        var ids = rows.OfType<string>().ToArray();
        if (ids.Distinct().Count() != rows.Length || !ids.All(ValidId)) throw Bad();
        return ids;
    }

    // Retain original byte order mark, whitespace, comments, unknown keys, line endings and the bytes of any code page.
    // Only what an edit touches has to be clear. A section or a key that stands twice, or a present value that is no plain word or number, aborts the
    // transaction instead of rewriting a player's file.
    internal byte[] Apply(byte[] original, bool preserveExisting = false) =>
        ApplyGroup(original, new[] { this }, preserveExisting);

    // One scan per file, including the 256-edit boundary. Keep line endings, spacing and inline comments.
    internal static byte[] ApplyGroup(byte[] original, IEnumerable<SettingsEdit> group, bool preserveQuickbar)
    {
        // One byte is one character: the names and values of an edit are ASCII, everything else goes back as it came.
        var bytes = Encoding.GetEncoding(28591);
        string text = bytes.GetString(original);
        if (text.IndexOf('\0') >= 0) throw Bad();
        string bom = text.StartsWith("\u00EF\u00BB\u00BF", StringComparison.Ordinal) ? "\u00EF\u00BB\u00BF" : "";
        text = text.Substring(bom.Length);
        string nl = text.Contains("\r\n") || !text.Contains("\n") ? "\r\n" : "\n";
        if (group.First().Legacy && text.Length == 0) text = "[msprsdk]" + nl + "Schema=1" + nl + "[values]" + nl;
        var comparer = StringComparer.OrdinalIgnoreCase;
        var sections = group.GroupBy(e => e.Section, comparer).ToDictionary(g => g.Key, g => g.ToDictionary(e => e.Key, comparer), comparer);
        var headers = new Dictionary<string, int>(comparer);
        var found = new HashSet<SettingsEdit>();
        Dictionary<string, SettingsEdit> active = null;
        var lines = text.Split('\n');
        for (int i = 0; i < lines.Length; i++)
        {
            string line = lines[i], trimmed = line.Trim();
            if (trimmed.Length == 0 || trimmed.StartsWith(";") || trimmed.StartsWith("#")) continue;
            if (trimmed.StartsWith("["))
            {
                active = null;
                int close = trimmed.IndexOf(']');
                if (close < 0) continue;
                var section = trimmed.Substring(1, close - 1).Trim();
                if (sections.TryGetValue(section, out active))
                {
                    if (headers.ContainsKey(section)) throw Bad();
                    headers.Add(section, i);
                }
                continue;
            }
            int eq = line.IndexOf('=');
            if (eq < 1 || active == null || !active.TryGetValue(line.Substring(0, eq).Trim(), out var edit)) continue;
            if (!found.Add(edit)) throw Bad();
            // The key is there, more is not asked for.
            // TEMP_MIGRATION 2026-12-28 | launcher 0.6.0 | from Full Quickbar history missing the first edit | preserve an existing key on the deferred pass | remove when preserveQuickbar retires and DefaultOnly still protects user settings
            if (edit.DefaultOnly || preserveQuickbar && edit.Id == LegacyVisible) continue;
            int start = eq + 1;
            while (start < line.Length && (line[start] == ' ' || line[start] == '\t')) start++;
            int end = line.IndexOfAny(new[] { ';', '#' }, start);
            if (end < 0) end = line.Length;
            while (end > start && char.IsWhiteSpace(line[end - 1])) end--;
            var previous = line.Substring(start, end - start);
            if (previous.Length > 0 && !Scalar(previous)) throw Bad();
            lines[i] = line.Substring(0, start) + edit.Value + line.Substring(end);
        }
        var extra = new StringBuilder();
        foreach (var section in sections)
        {
            var missing = section.Value.Values.Where(e => !found.Contains(e)).Select(e => e.Key + "=" + e.Value).ToArray();
            if (missing.Length == 0) continue;
            string body = string.Join(nl, missing);
            if (headers.TryGetValue(section.Key, out int index))
            {
                if (index == lines.Length - 1) lines[index] += nl + body + nl;
                else
                {
                    string ending = lines[index].EndsWith("\r", StringComparison.Ordinal) ? "\r" : "";
                    lines[index] += "\n" + body + ending;
                }
            }
            else extra.Append("[" + section.Key + "]" + nl + body + nl);
        }
        var result = string.Join("\n", lines);
        if (extra.Length > 0 && result.Length > 0 && !result.EndsWith("\n", StringComparison.Ordinal)) result += nl;
        return bytes.GetBytes(bom + result + extra);
    }
}
