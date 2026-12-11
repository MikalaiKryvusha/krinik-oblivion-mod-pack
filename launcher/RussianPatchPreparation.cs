using System.Diagnostics;
using System.IO.Compression;
using static Komp.Launcher.Planner;

namespace Komp.Launcher;

// Cook from the selected profile's actual language inputs on installation.
internal static class RussianPatchPreparation
{
    internal const string Id = "uorp-ru-1.0.3";
    internal const string FullId = "full-dec10-maps";
    internal const string Tool = "MagicLoader-2.9b.zip";
    internal const string ToolHash = "f4fc3b55c1ed905b962ca22ef1e9a7d3138533ca9788682aa34866e293c4b4e5";
    private const string Paks = "OblivionRemastered/Content/Paks/";
    private static readonly string[] RussianInputs =
    [
        Data + "/Plugins.txt", Data + "/MagicLoader/ru.lang",
        Data + "/MagicLoader/Unofficial Oblivion Remastered Patch - RU.json",
        Paks + "~mods/SFRusTranslation_P.pak"
    ];
    private const string MapInput = Data + "/MagicLoader/AdditionalMapMarkers.json";
    internal static string[] Inputs(Profile profile) => profile.Preparation == FullId
        ? profile.Language == "ru" ? [.. RussianInputs, MapInput] : [Data + "/Plugins.txt", MapInput]
        : RussianInputs;

    internal static bool Supports(Profile profile) =>
        profile.Preparation == Id && profile.Language == "ru" ||
        profile.Preparation == FullId && profile.Id == "full";
    internal static readonly string[] Outputs =
    [
        Paks + "~mods/!!!!_MagicLoader/MagicLoader_P.pak", Paks + "~mods/!!!!_MagicLoader/MagicLoader_P.ucas",
        Paks + "~mods/!!!!_MagicLoader/MagicLoader_P.utoc", Paks + "~mods/ÿÿÿÿ_MagicLoader/ML_LocRes_P.pak"
    ];

    internal static void Cook(string root, string scratch, PackPayload payload, Planner planner, FilePlan plan)
    {
        Directory.CreateDirectory(scratch);
        var tool = plan.Archives[Tool];
        using (var stream = payload.OpenVerified(Tool, tool))
        {
            if (!Matches(tool.Sha256, ToolHash)) throw new InvalidDataException("Версия MagicLoader не совпадает с проверенной.");
            using var zip = new ZipArchive(stream, ZipArchiveMode.Read);
            zip.ExtractToDirectory(scratch);
        }
        File.Copy(At(root, Bootstrap), At(scratch, Bootstrap));
        var stock = Paks + "OblivionRemastered-Windows.pak";
        var source = At(root, stock);
        var destination = At(scratch, stock);
        Directory.CreateDirectory(Path.GetDirectoryName(destination)!);
        File.Copy(source, destination);
        foreach (var item in planner.PreparationInputs(plan))
        {
            destination = At(scratch, item.Path);
            Directory.CreateDirectory(Path.GetDirectoryName(destination)!);
            var existing = At(root, item.Path);
            if (Matches(TryHash(existing), item.Sha256)) File.Copy(existing, destination);
            else payload.Stage(planner.PreparationOperation(item), destination);
        }
        var executable = At(scratch, "MagicLoader/MagicLoader.exe");
        var start = new ProcessStartInfo(executable) {
            WorkingDirectory = Path.GetDirectoryName(executable)!, UseShellExecute = false,
            CreateNoWindow = true, WindowStyle = ProcessWindowStyle.Hidden
        };
        start.ArgumentList.Add("--cook");
        start.ArgumentList.Add("--force");
        using var process = Process.Start(start) ?? throw new IOException("Не удалось запустить подготовку перевода.");
        if (!process.WaitForExit(300000))
        {
            process.Kill(entireProcessTree: true);
            process.WaitForExit();
            throw new InvalidDataException("Подготовка русского перевода не завершилась за пять минут.");
        }
        if (process.ExitCode != 0 || Outputs.Any(path => !File.Exists(At(scratch, path)) ||
            new FileInfo(At(scratch, path)).Length == 0))
            throw new InvalidDataException("Не удалось подготовить русский перевод неофициального патча.");
    }
}
