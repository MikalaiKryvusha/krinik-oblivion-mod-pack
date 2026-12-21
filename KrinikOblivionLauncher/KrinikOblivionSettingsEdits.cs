// Plan 150. Declarative, one-time changes in the verified installation manifest.
// Only this known SDK file and supported Boolean keys may be edited. No caller-supplied path.
using System;
using System.IO;
using System.Linq;
using System.Text;
using System.Collections.Generic;
using System.Text.RegularExpressions;

sealed class SettingsEdit
{
    internal const string Target = "OblivionRemastered/Binaries/Win64/MSPR/config/mspr.quickbar.ini";
    internal const string Plugin = "OblivionRemastered/Binaries/Win64/MSPR/mods/MSPRQuickbar.dll";
    internal string Id, Key;
    internal int Value;

    static InvalidDataException Bad() => new InvalidDataException(Ui.T("i.settings.invalid"));
    static bool ValidId(string id) => id != null && Regex.IsMatch(id, @"\A[a-z0-9][a-z0-9.-]{0,95}\z");

    internal static SettingsEdit[] Read(Dictionary<string, object> manifest)
    {
        if (!manifest.TryGetValue("configEdits", out var raw)) return new SettingsEdit[0];
        if (!(raw is object[] entries)) throw Bad();
        var result = new List<SettingsEdit>();
        var ids = new HashSet<string>();
        foreach (var item in entries)
        {
            if (!(item is Dictionary<string, object> d) || d.Count != 6 ||
                KompJson.Str(d, "operation") != "setBooleanOnce" ||
                KompJson.Str(d, "edition") != "full" ||
                KompJson.Str(d, "config") != "mspr.quickbar" ||
                !d.TryGetValue("value", out var v) || !(v is int value) || (value != 0 && value != 1))
                throw Bad();
            var id = KompJson.Str(d, "id");
            var key = KompJson.Str(d, "key");
            if (!ValidId(id) || !ids.Add(id) || (key != "bHideSheathed" && key != "bNumbers")) throw Bad();
            result.Add(new SettingsEdit { Id = id, Key = key, Value = value });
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

    // Retain original byte order mark, whitespace, comments, unknown keys and line endings.
    // Malformed or ambiguous input aborts the transaction instead of rewriting a player's file.
    internal byte[] Apply(byte[] original, bool preserveExisting = false)
    {
        var utf8 = new UTF8Encoding(false, true);
        string text = utf8.GetString(original);
        if (text.IndexOf('\0') >= 0) throw Bad();
        string bom = text.StartsWith("\uFEFF", StringComparison.Ordinal) ? "\uFEFF" : "";
        text = text.Substring(bom.Length);
        string nl = text.Contains("\r\n") || !text.Contains("\n") ? "\r\n" : "\n";
        if (text.Length == 0) text = "[msprsdk]" + nl + "Schema=1" + nl + "[values]" + nl;
        var lines = Regex.Split(text, @"(?<=\n)").ToList();
        bool inside = false, found = false;
        int section = -1;
        var keyLine = new Regex(@"^(\s*" + Regex.Escape(Key) + @"\s*=\s*)([01])(\s*(?:[;#].*)?)$",
                                RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);
        for (int i = 0; i < lines.Count; ++i)
        {
            var trimmed = lines[i].Trim();
            if (trimmed.Length == 0 || trimmed.StartsWith(";") || trimmed.StartsWith("#")) continue;
            if (trimmed.StartsWith("["))
            {
                if (!trimmed.EndsWith("]")) throw Bad();
                inside = trimmed.Equals("[values]", StringComparison.OrdinalIgnoreCase);
                if (inside)
                {
                    if (section >= 0) throw Bad();
                    section = i;
                }
                continue;
            }
            int eq = trimmed.IndexOf('=');
            if (eq < 1) throw Bad();
            if (!inside || !trimmed.Substring(0, eq).Trim().Equals(Key, StringComparison.OrdinalIgnoreCase)) continue;
            var match = keyLine.Match(lines[i]);
            if (found || !match.Success) throw Bad();
            found = true;
            if (preserveExisting) continue;
            var start = match.Groups[2].Index;
            lines[i] = lines[i].Substring(0, start) + Value + lines[i].Substring(start + 1);
        }
        if (!found)
        {
            if (section < 0)
            {
                if (!text.EndsWith("\n")) lines.Add(nl);
                lines.Add("[values]" + nl);
                section = lines.Count - 1;
            }
            if (!lines[section].EndsWith("\n")) lines[section] += nl;
            lines.Insert(section+1, Key + "=" + Value + nl);
        }
        return utf8.GetBytes(bom + string.Concat(lines));
    }
}
