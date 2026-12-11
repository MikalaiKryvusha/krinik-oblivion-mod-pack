namespace Komp.Launcher;

internal sealed record Stand(string? Catalog, int Port, string?[] Folders, string Output,
    string[] SearchRoots, string? SteamRoot = null, int Width = 1280, int Height = 720,
    bool DpiUnaware = false, string? RuntimeDirectory = null, string? ApplyRoot = null, string? Feed = null,
    string[]? ImportFiles = null, string? GameUserDirectory = null, bool InspectPlans = false, bool SystemWindowSize = false);

internal static class Program
{
    internal static string PortableDirectory => Path.GetDirectoryName(Environment.ProcessPath!)!;
    [STAThread]
    private static int Main(string[] args)
    {
        try
        {
            Stand? stand = null;
            string? catalogPath = null;
            var bundled = Path.Combine(Program.PortableDirectory, "catalog.json");
            if (args is ["--stand", var config])
            {
                stand = Planner.Read<Stand>(config);
                if (stand.Folders is null || stand.SearchRoots is null || stand.Port is < 1024 or > 65535 ||
                    string.IsNullOrWhiteSpace(stand.Output) ||
                    (string.IsNullOrWhiteSpace(stand.Catalog) && stand.Feed is null && !File.Exists(bundled)))
                    throw new InvalidDataException("Проверьте параметры стенда.");
                if (stand.Feed is not null && (!Uri.TryCreate(stand.Feed, UriKind.Absolute, out var feed) ||
                    feed.Scheme != "http" || !feed.IsLoopback || feed.Query.Length != 0))
                    throw new InvalidDataException("Лента стенда должна находиться на локальном HTTP-сервере.");
                if (stand.GameUserDirectory is not null && stand.ApplyRoot is null)
                    throw new InvalidDataException("Для запуска на стенде нужна отдельная копия игры.");
                var output = Path.GetFullPath(stand.Output);
                if (stand.Folders.OfType<string>().Concat(stand.SearchRoots)
                    .Any(folder => Within(folder, output)))
                    throw new InvalidDataException("Стенд должен хранить отчёт вне папки игры.");
                CheckStandOutput(output);
                catalogPath = stand.Catalog ?? (File.Exists(bundled) ? bundled : null);
                if (stand.ApplyRoot is not null)
                {
                    var applyRoot = Path.GetFullPath(stand.ApplyRoot);
                    var run = Path.GetDirectoryName(Path.GetFullPath(stand.Catalog ?? stand.Output))!;
                    if (!Within(run, applyRoot) || string.Equals(run, applyRoot, StringComparison.OrdinalIgnoreCase) ||
                        Within(applyRoot, output))
                        throw new InvalidDataException("Стенд может изменять только отдельные копии игры рядом с каталогом.");
                    CheckStandOutput(applyRoot);
                    if (stand.GameUserDirectory is { } user)
                    {
                        user = Path.GetFullPath(user);
                        if (!Within(run, user) || Within(applyRoot, user) || Within(user, applyRoot) ||
                            Within(user, output))
                            throw new InvalidDataException("Настройки и сохранения стенда должны лежать в отдельной папке.");
                        CheckStandOutput(user);
                        stand = stand with { GameUserDirectory = user };
                    }
                    stand = stand with { ApplyRoot = applyRoot };
                }
            }
            else if (args is ["--catalog", var specified])
                catalogPath = specified;
            else if (args.Length != 0)
                throw new InvalidDataException("Проверьте параметры запуска KOMP.");
            else
            {
                if (File.Exists(bundled)) catalogPath = bundled;
            }

            var planner = catalogPath is null ? new Planner(null) : Planner.Load(catalogPath);

            // Паритет с Conan (строка 62): неожиданная ошибка в окне показывает своё сообщение на двух языках,
            // а лаунчер продолжает работу; стандартное окно .NET игрок не видит. [NOT-TESTED]
            Application.SetUnhandledExceptionMode(UnhandledExceptionMode.CatchException);
            Application.ThreadException += (_, e) => ShowUnexpected(e.Exception, args is ["--stand", _]);
            Application.SetHighDpiMode(stand?.DpiUnaware == true ? HighDpiMode.DpiUnaware : HighDpiMode.PerMonitorV2);
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            Application.Run(new LauncherWindow(planner, stand, catalogPath));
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

    private static void ShowUnexpected(Exception error, bool stand)
    {
        if (stand)
        {
            Console.Error.WriteLine("unexpected " + error.GetType().Name + ": " + error.Message);
            return;
        }
        MessageBox.Show(
            "В лаунчере произошла непредвиденная ошибка. Окно продолжит работу; если действие не получилось, повторите его.\n" +
            "The launcher hit an unexpected error. It keeps running; if the action failed, try it again.\n\n" + error.Message,
            "Krinik Oblivion Mod Pack", MessageBoxButtons.OK, MessageBoxIcon.Warning);
    }

    // Разработчику: KOMP_DEV_FEED направляет обычный путь игрока на локальную ленту, чтобы пройти установку
    // в настоящую игру без GitHub. Стендовый режим ставит только в отдельную копию игры (эпик 78, план 80, шаг 1.0).
    // Принимается только http на локальном узле без строки запроса; другой адрес останавливает запуск, а не уводит
    // лаунчер на GitHub молча. Без переменной путь игрока не меняется.
    // [NOT-TESTED]
    internal static Uri? DeveloperFeed()
    {
        var value = Environment.GetEnvironmentVariable("KOMP_DEV_FEED");
        if (string.IsNullOrWhiteSpace(value)) return null;
        if (!Uri.TryCreate(value, UriKind.Absolute, out var feed) || feed.Scheme != "http" || !feed.IsLoopback ||
            feed.Query.Length != 0)
            throw new InvalidDataException("KOMP_DEV_FEED должна указывать на локальный HTTP-сервер.");
        return feed;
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
