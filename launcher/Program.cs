namespace Komp.Launcher;

internal sealed record Stand(string Catalog, int Port, string?[] Folders, string Output,
    string[] SearchRoots, string? SteamRoot = null, int Width = 1280, int Height = 720,
    bool DpiUnaware = false, string? RuntimeDirectory = null);

internal static class Program
{
    [STAThread]
    private static int Main(string[] args)
    {
        try
        {
            Stand? stand = null;
            Catalog? catalog = null;
            if (args is ["--stand", var config])
            {
                stand = Planner.Read<Stand>(config);
                if (stand.Folders is null || stand.SearchRoots is null || stand.Port is < 1024 or > 65535 ||
                    string.IsNullOrWhiteSpace(stand.Output) || string.IsNullOrWhiteSpace(stand.Catalog))
                    throw new InvalidDataException("Проверьте параметры стенда.");
                var output = Path.GetFullPath(stand.Output);
                if (stand.Folders.OfType<string>().Concat(stand.SearchRoots)
                    .Any(folder => Within(folder, output)))
                    throw new InvalidDataException("Стенд должен хранить отчёт вне папки игры.");
                CheckStandOutput(output);
                catalog = Planner.Read<Catalog>(stand.Catalog);
            }
            else if (args is ["--catalog", var catalogPath])
                catalog = Planner.Read<Catalog>(catalogPath);

            Application.SetHighDpiMode(stand?.DpiUnaware == true ? HighDpiMode.DpiUnaware : HighDpiMode.PerMonitorV2);
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            Application.Run(new LauncherWindow(new Planner(catalog), stand));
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

    private static bool Within(string root, string path)
    {
        var relative = Path.GetRelativePath(Path.GetFullPath(root), path);
        return !Path.IsPathRooted(relative) && relative != ".." &&
            !relative.StartsWith(".." + Path.DirectorySeparatorChar, StringComparison.Ordinal);
    }
}
