namespace Komp.Launcher;

internal sealed record Stand(string? Catalog, int Port, string?[] Folders, string Output,
    string[] SearchRoots, string? SteamRoot = null, int Width = 1280, int Height = 720,
    bool DpiUnaware = false, string? RuntimeDirectory = null, string? ApplyRoot = null, string? Feed = null);

internal static class Program
{
    [STAThread]
    private static int Main(string[] args)
    {
        try
        {
            Stand? stand = null;
            string? catalogPath = null;
            if (args is ["--stand", var config])
            {
                stand = Planner.Read<Stand>(config);
                if (stand.Folders is null || stand.SearchRoots is null || stand.Port is < 1024 or > 65535 ||
                    string.IsNullOrWhiteSpace(stand.Output) ||
                    (string.IsNullOrWhiteSpace(stand.Catalog) && (stand.Feed is null || stand.ApplyRoot is not null)))
                    throw new InvalidDataException("Проверьте параметры стенда.");
                if (stand.Feed is not null && (!Uri.TryCreate(stand.Feed, UriKind.Absolute, out var feed) ||
                    feed.Scheme != "http" || !feed.IsLoopback || feed.Query.Length != 0))
                    throw new InvalidDataException("Лента стенда должна находиться на локальном HTTP-сервере.");
                var output = Path.GetFullPath(stand.Output);
                if (stand.Folders.OfType<string>().Concat(stand.SearchRoots)
                    .Any(folder => Within(folder, output)))
                    throw new InvalidDataException("Стенд должен хранить отчёт вне папки игры.");
                CheckStandOutput(output);
                catalogPath = stand.Catalog;
                if (stand.ApplyRoot is not null)
                {
                    var applyRoot = Path.GetFullPath(stand.ApplyRoot);
                    var run = Path.GetDirectoryName(Path.GetFullPath(catalogPath!))!;
                    if (!Within(run, applyRoot) || string.Equals(run, applyRoot, StringComparison.OrdinalIgnoreCase) ||
                        Within(applyRoot, output))
                        throw new InvalidDataException("Стенд может изменять только отдельные копии игры рядом с каталогом.");
                    CheckStandOutput(applyRoot);
                    stand = stand with { ApplyRoot = applyRoot };
                }
            }
            else if (args is ["--catalog", var specified])
                catalogPath = specified;
            else if (args.Length != 0)
                throw new InvalidDataException("Проверьте параметры запуска KOMP.");
            else
            {
                var bundled = Path.Combine(AppContext.BaseDirectory, "catalog.json");
                if (File.Exists(bundled)) catalogPath = bundled;
            }

            var planner = new Planner(catalogPath is null ? null : Planner.Read<Catalog>(catalogPath));
            var installer = catalogPath is not null && (stand is null || stand.ApplyRoot is not null)
                ? new InstallTransaction(planner, Path.Combine(Path.GetDirectoryName(Path.GetFullPath(catalogPath))!, "payload"), stand?.ApplyRoot)
                : null;

            Application.SetHighDpiMode(stand?.DpiUnaware == true ? HighDpiMode.DpiUnaware : HighDpiMode.PerMonitorV2);
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            Application.Run(new LauncherWindow(planner, stand, installer));
            return 0;
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or InvalidDataException or System.Text.Json.JsonException)
        {
            if (args is ["--stand", _])
            {
                Console.Error.WriteLine(ex.Message);
                return 1;
            }
            MessageBox.Show(ex.Message, "Проверка установки KOMP", MessageBoxButtons.OK, MessageBoxIcon.Error);
            return 1;
        }
    }

    private static void CheckStandOutput(string output)
    {
        // Steam can discover a copy outside the explicitly configured picker folders.
        for (var directory = new DirectoryInfo(output); directory is not null; directory = directory.Parent)
        {
            if (Planner.IsGameFolder(directory.FullName) ||
                directory.Exists && directory.Attributes.HasFlag(FileAttributes.ReparsePoint))
                throw new InvalidDataException("Отчёт стенда должен лежать в отдельной папке вне установки игры.");
        }
    }

    internal static bool Within(string root, string path)
    {
        var relative = Path.GetRelativePath(Path.GetFullPath(root), path);
        return !Path.IsPathRooted(relative) && relative != ".." &&
            !relative.StartsWith(".." + Path.DirectorySeparatorChar, StringComparison.Ordinal);
    }
}
