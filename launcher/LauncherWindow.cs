using System.Diagnostics;
using System.Text.Json;
using Microsoft.Web.WebView2.Core;
using Microsoft.Web.WebView2.WinForms;

namespace Komp.Launcher;

internal sealed class LauncherWindow : Form
{
    private const double WindowScale = 0.55;
    private const double ContentScale = 0.65;
    private const string UiAddress = "https://komp.test/round-two.html?screen=stronghold";
    private Planner planner;
    private readonly Planner initialPlanner;
    private readonly string? initialCatalog;
    private string? catalogFile;
    private readonly PackDownload downloads;
    private CancellationTokenSource? activeDownload;
    private readonly Stand? stand;
    private readonly string diagnosticFile;
    private InstallTransaction? installer;
    private readonly Queue<string> imports;
    private readonly Queue<string?> picks;
    private readonly Stopwatch startup = Stopwatch.StartNew();
    private readonly PictureBox splash = new() { Dock = DockStyle.Fill, SizeMode = PictureBoxSizeMode.Zoom };
    private readonly WebView2 web = new() { Dock = DockStyle.Fill };
    private Game game = new("unselected");
    private string[] copies = [];
    private bool busy;
    private bool searching;
    private bool searched;
    private readonly CancellationTokenSource lifetime = new();
    private ReleaseList? releases;
    private GameRelease? offer;
    private string? feedStatus;
    private readonly Uri? feed;
    private int feedView;
    private sealed record Choice(string Intent, FilePlan Plan, Planner Planner, string Catalog, InstallTransaction Installer,
        Planner? Previous = null);
    private Choice? confirmed;

    internal LauncherWindow(Planner planner, Stand? stand, string? catalogFile)
    {
        this.planner = planner;
        initialPlanner = planner;
        this.catalogFile = initialCatalog = catalogFile;
        imports = new Queue<string>(stand?.ImportFiles ?? []);
        var storage = Path.Combine(stand?.Output ?? Path.Combine(
            Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "KOMP"), "Releases");
        // Одна лента на всё окно: стендовая, локальная лента разработчика или публичный GitHub (null).
        feed = stand?.Feed is { } url ? new Uri(url) : Program.DeveloperFeed();
        downloads = new PackDownload(storage, feed);
        this.stand = stand;
        diagnosticFile = Path.Combine(stand?.Output ?? Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "KOMP"), "KOMP-logs", "launcher.log");
        TraceOperation("start");
        if (stand is null && feed is not null) TraceOperation("developer-feed " + feed);
        installer = InstallerFor(planner, catalogFile);
        picks = new Queue<string?>(stand?.Folders ?? []);
        Text = "Krinik Oblivion Mod Pack";
        Icon = System.Drawing.Icon.ExtractAssociatedIcon(Environment.ProcessPath!);
        FormBorderStyle = FormBorderStyle.None;
        // Окно фиксированного размера: двойной щелчок по области перетаскивания не разворачивает его. [NOT-TESTED]
        MaximizeBox = false;
        AutoScaleMode = AutoScaleMode.None;
        BackColor = Color.FromArgb(21, 17, 15);
        AutoScaleMode = AutoScaleMode.None;
        StartPosition = FormStartPosition.Manual;
        if (stand is { SystemWindowSize: false })
        {
            ClientSize = new Size(stand.Width, stand.Height);
            Location = new Point(SystemInformation.VirtualScreen.Right + 32, Screen.PrimaryScreen!.WorkingArea.Top);
            ShowInTaskbar = false;
        }
        else
        {
            var monitor = Screen.FromPoint(Cursor.Position);
            Location = monitor.WorkingArea.Location;
            ShowInTaskbar = stand is null;
            Load += (_, _) =>
            {
                SizeForMonitor(monitor.WorkingArea, DeviceDpi, true);
                if (stand is not null) Location = new Point(SystemInformation.VirtualScreen.Right + 32, monitor.WorkingArea.Top);
            };
            DpiChanged += (_, e) => BeginInvoke(() =>
                SizeForMonitor(Screen.FromRectangle(e.SuggestedRectangle).WorkingArea, DeviceDpi, false));
        }
        if (stand is null || stand.Feed is not null) feedStatus = "checking";
        using (var logo = typeof(LauncherWindow).Assembly.GetManifestResourceStream("KOMP.StartupLogo")!)
        using (var image = Image.FromStream(logo))
            splash.Image = new Bitmap(image);
        splash.BackColor = BackColor;
        splash.Resize += (_, _) =>
        {
            var margin = (int)Math.Round(splash.Width * (1 - 0.5 * ContentScale / WindowScale) / 2);
            splash.Padding = new Padding(margin, 0, margin, 0);
        };
        splash.Disposed += (_, _) => splash.Image?.Dispose();
        Controls.Add(web);
        Controls.Add(splash);
        splash.BringToFront();
        SizeChanged += (_, _) => FitArt();
        FormClosing += (_, e) => { if (busy && !searching) e.Cancel = true; };
        FormClosed += (_, _) => lifetime.Cancel();
        Shown += async (_, _) => await LoadUi();
    }

    protected override bool ShowWithoutActivation => stand is not null;

    // Окно фиксированного размера: двойной щелчок по области перетаскивания (WebView2 app-region) и системная команда
    // «Развернуть» его не разворачивают. MaximizeBox = false этого не держит: проверка 11.12 19:28 развернула окно на
    // 3840×2160 двойным щелчком по фону. [NOT-TESTED]
    protected override void WndProc(ref Message m)
    {
        const int WM_SYSCOMMAND = 0x0112, SC_MAXIMIZE = 0xF030, WM_NCLBUTTONDBLCLK = 0x00A3;
        if (m.Msg == WM_NCLBUTTONDBLCLK) return;
        if (m.Msg == WM_SYSCOMMAND && ((int)m.WParam & 0xFFF0) == SC_MAXIMIZE) return;
        base.WndProc(ref m);
    }

    // Паритет с Conan (строка 7, L:1986-1995): окно без рамки получает WS_MINIMIZEBOX и WS_SYSMENU, чтобы
    // щелчок по значку на панели задач сворачивал и разворачивал его. [NOT-TESTED]
    protected override CreateParams CreateParams
    {
        get
        {
            const int WS_MINIMIZEBOX = 0x00020000, WS_SYSMENU = 0x00080000;
            var parameters = base.CreateParams;
            parameters.Style |= WS_MINIMIZEBOX | WS_SYSMENU;
            return parameters;
        }
    }

    private async Task LoadUi()
    {
        try
        {
            var data = stand is null
                ? Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "KOMP", "WebView")
                : Path.Combine(stand.Output, "webview");
            var options = new CoreWebView2EnvironmentOptions { Language = System.Globalization.CultureInfo.CurrentUICulture.Name };
            if (stand is not null)
                options.AdditionalBrowserArguments = $"--remote-debugging-port={stand.Port} --disable-backgrounding-occluded-windows";
            var runtime = await CoreWebView2Environment.CreateAsync(
                browserExecutableFolder: stand?.RuntimeDirectory, userDataFolder: data, options: options);
            await web.EnsureCoreWebView2Async(runtime);
            var core = web.CoreWebView2;
            core.Settings.AreDevToolsEnabled = stand is not null;
            core.Settings.AreDefaultContextMenusEnabled = false;
            core.Settings.AreBrowserAcceleratorKeysEnabled = false;
            // Перетаскивание окна за фон (паритет, строка 5): области CSS `app-region: drag` WebView2 считает
            // заголовком окна; кнопки и поля помечены `no-drag` в round-two.css. [NOT-TESTED]
            core.Settings.IsNonClientRegionSupportEnabled = true;
            core.SetVirtualHostNameToFolderMapping("komp.test", Path.Combine(AppContext.BaseDirectory, "ui"),
                CoreWebView2HostResourceAccessKind.DenyCors);
            core.NavigationStarting += (_, eventArgs) =>
            {
                if (!IsUi(eventArgs.Uri)) eventArgs.Cancel = true;
            };
            core.NewWindowRequested += (_, eventArgs) =>
            {
                eventArgs.Handled = true;
                if (stand is null && (AllowedLink(eventArgs.Uri) || planner.IsArchiveLink(eventArgs.Uri)))
                    Process.Start(new ProcessStartInfo(eventArgs.Uri) { UseShellExecute = true });
            };
            core.WebMessageReceived += async (_, eventArgs) => await Receive(eventArgs);
            FitArt();
            core.Navigate(UiAddress);
        }
        catch (Exception ex)
        {
            if (stand is not null)
            {
                Directory.CreateDirectory(stand.Output);
                File.WriteAllText(Path.Combine(stand.Output, "startup-error.txt"), ex.ToString());
                Close();
                return;
            }
            MessageBox.Show(this, "Не удалось открыть интерфейс KOMP. Проверьте установку Microsoft Edge WebView2.",
                Text, MessageBoxButtons.OK, MessageBoxIcon.Error);
            Close();
        }
    }

    private void SizeForMonitor(Rectangle area, int dpi, bool center)
    {
        var scale = WindowScale * Math.Min(dpi / 96d, Math.Min(area.Width / 1280d, area.Height / 720d));
        ClientSize = new Size((int)Math.Round(1280 * scale), (int)Math.Round(720 * scale));
        Location = center
            ? new Point(area.Left + (area.Width - Width) / 2, area.Top + (area.Height - Height) / 2)
            : new Point(Math.Clamp(Left, area.Left, area.Right - Width), Math.Clamp(Top, area.Top, area.Bottom - Height));
        FitArt();
    }

    private void FitArt()
    {
        if (web.CoreWebView2 is null || ClientSize.Width == 0 || ClientSize.Height == 0) return;
        var scale = DeviceDpi / 96d;
        web.ZoomFactor = ContentScale / WindowScale * Math.Min(ClientSize.Width / (1280 * scale), ClientSize.Height / (720 * scale));
    }

    // The local page sends actions. It cannot provide a filesystem path or edit a calculated plan.
    private async Task Receive(CoreWebView2WebMessageReceivedEventArgs source)
    {
        if (!IsUi(source.Source) || source.WebMessageAsJson.Length > 1024) return;
        JsonDocument request;
        try { request = JsonDocument.Parse(source.WebMessageAsJson); }
        catch (JsonException) { return; }
        using var lifetimeOfRequest = request;
        var payload = request.RootElement;
        if (payload.ValueKind != JsonValueKind.Object || !payload.TryGetProperty("action", out var action) ||
            action.ValueKind != JsonValueKind.String) return;
        var command = action.GetString();
        if (command == "ui-painted")
        {
            if (!splash.IsDisposed) { splash.Dispose(); TraceOperation("home-visible"); }
            return;
        }
        if (command == "stand-capture" && stand is not null)
        {
            if (!payload.TryGetProperty("frame", out var name) || name.ValueKind != JsonValueKind.String) return;
            var frame = name.GetString();
            if (frame is not ("native-home" or "native-install-dialog" or "first-launch" or "native-progress")) return;
            using var stream = new MemoryStream();
            await web.CoreWebView2.CapturePreviewAsync(CoreWebView2CapturePreviewImageFormat.Jpeg, stream);
            Post(new { kind = "captured", frame, jpeg = Convert.ToBase64String(stream.ToArray()) });
            return;
        }
        if (command == "trace")
        {
            if (payload.TryGetProperty("message", out var note) && note.ValueKind == JsonValueKind.String)
                TraceOperation(note.GetString()!);
            return;
        }
        // One log line per player action (epic 78): a report shows what the player pressed and whether the window was busy.
        if (command is not ("feedback" or "ready")) TraceOperation("action " + command + (busy ? " (busy)" : ""));
        if (busy)
        {
            // Паритет с Conan (таблица паритета, строки 6 и 10): свернуть окно можно всегда, закрыть — пока идёт
            // только поиск игры; установку и загрузку закрытие не прерывает. [NOT-TESTED]
            if (command == "cancel-download") activeDownload?.Cancel();
            else if (command == "minimize") WindowState = FormWindowState.Minimized;
            else if (command == "close" && searching) Close();
            return;
        }
        try
        {
            switch (command)
            {
                case "feedback":
                    var saved = stand?.GameUserDirectory is { } testUser ? Path.Combine(testUser,"Saved") :
                        Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments), @"My Games\Oblivion Remastered\Saved");
                    using (var form = new Krinik.Feedback.FeedbackWindow(game.Root ?? "", saved, diagnosticFile,
                        SelfUpdate.Version, payload.TryGetProperty("uiLanguage", out var uiLanguage) && uiLanguage.GetString() == "en", 1.30f)) form.ShowDialog(this);
                    break;
                case "ready":
                    Post(new { kind = "ready", game, dpi = DeviceDpi, runtime = web.CoreWebView2.Environment.BrowserVersionString,
                        elapsedMs = startup.ElapsedMilliseconds, clientWidth = ClientSize.Width,
                        clientHeight = ClientSize.Height, zoom = web.ZoomFactor,
                        launcherVersion = SelfUpdate.Version, release = planner.Release,
                        canApply = installer is not null, canAcquire = stand is null || stand.ApplyRoot is not null,
                        inspectPlans = stand?.InspectPlans == true, canPlay = stand is null || stand.GameUserDirectory is not null,
                        profiles = planner.Profiles.Select(p => new { p.Id, p.Language }) });
                    SelfUpdate.ConfirmWindow();
                    if (!searched)
                    {
                        searched = true;
                        if (feedStatus is not null) _ = RefreshFeed();
                        busy = true;
                        searching = true;
                        Post(new { kind = "game", game = new Game("searching") });
                        copies = await Task.Run(() => Discovery.Find(stand?.SearchRoots, stand?.SteamRoot));
                        searching = false;
                        if (copies.Length == 1) await InspectFolder(copies[0]);
                        Post(new { kind = "game", game });
                        PostFeed();
                        await RecogniseFromFeed();
                        if (copies.Length > 1) Post(new { kind = "copies", copies });
                    }
                    break;
                case "choose-folder":
                    confirmed = null;
                    var folder = ChooseFolder();
                    if (folder is null) { Post(new { kind = "cancelled", game }); PostFeed(); break; }
                    busy = true;
                    await InspectFolder(folder);
                    Post(new { kind = "game", game });
                    PostFeed();
                    break;
                case "choose-copy":
                    confirmed = null;
                    var index = payload.GetProperty("index").GetInt32();
                    if (index < 0 || index >= copies.Length) return;
                    busy = true;
                    await InspectFolder(copies[index]);
                    Post(new { kind = "game", game });
                    PostFeed();
                    break;
                case "retry-feed" when feedStatus is "offline" or "invalid" ||
                    (feedStatus == "loaded" && releases?.InvalidEntries == true):
                    _ = RefreshFeed();
                    break;
                case "update-launcher" when releases?.Launcher is { } launcher:
                    busy = true;
                    var updateMeter = new Progress<Transfer>(value => Post(new { kind = "launcher-transfer", value }));
                    using (var stop = CancellationTokenSource.CreateLinkedTokenSource(lifetime.Token))
                    {
                        activeDownload = stop;
                        try { await Task.Run(() => SelfUpdate.Apply(launcher, feed, updateMeter, stop.Token)); }
                        finally { activeDownload = null; }
                    }
                    busy = false;
                    Close();
                    break;
                case "get-pack":
                    if (releases?.ForGame(game) is not { } release || game.Root is null ||
                        !File.Exists(Planner.At(game.Root, Planner.Data + "/AltarDeluxe.esp"))) return;
                    busy = true;
                    confirmed = null;
                    var openInstallAfterDownload = payload.TryGetProperty("setup", out var setup) && setup.ValueKind == JsonValueKind.True;
                    Post(new { kind = "working", pausable = true, message = "Готовим файлы сборки…" });
                    using (var transfer = CancellationTokenSource.CreateLinkedTokenSource(lifetime.Token))
                    {
                        activeDownload = transfer;
                        var meter = new Progress<Transfer>(value => Post(new { kind = "transfer", value }));
                        try
                        {
                            var recipe = await Task.Run(() => downloads.Fetch(release, catalogFile, meter, transfer.Token));
                            if (game.Installed is null)
                            {
                                ActivateCatalog(recipe);
                                game = await Task.Run(() => planner.Inspect(game.Root));
                            }
                            Post(new { kind = "game", game });
                            PostFeed();
                            if (game.Installed is not null) await UpdatePlan(recipe);
                            else Post(new { kind = "pack-received", version = release.Asset.Version, setup = openInstallAfterDownload });
                        }
                        catch (OperationCanceledException) { Post(new { kind = "transfer-stopped", setup = openInstallAfterDownload }); }
                        catch (Exception ex) when (ex is HttpRequestException or IOException or InvalidDataException)
                        {
                            Post(new { kind = "transfer-error", setup = openInstallAfterDownload, message = ex is HttpRequestException ?
                                "Соединение прервалось. Проверьте сеть и продолжите загрузку." : ex.Message });
                        }
                        finally { activeDownload = null; }
                    }
                    break;
                // TEMP_MIGRATION 2026-12-28 | launcher 0.2.0 | from recognized same-version recipes | plan a local revision upgrade before the normal version gate | remove when no predecessor revisions remain supported
                case "update-pack" when initialCatalog is not null && initialPlanner.Succeeds(game.Installed):
                    busy = true;
                    confirmed = null;
                    await UpdatePlan(initialCatalog);
                    break;
                case "update-pack" when game.Installed is not null && offer is { } update &&
                    Planner.Matches(update.Fingerprint, game.Fingerprint):
                    busy = true;
                    confirmed = null;
                    if (!Version.TryParse(game.Installed.Version, out var from) || Version.Parse(update.Asset.Version) <= from)
                        throw new InvalidOperationException("Сборка уже обновлена.");
                    if (!await Task.Run(() => downloads.Received(update)))
                        throw new InvalidOperationException("Сначала скачайте выпуск сборки.");
                    await UpdatePlan(downloads.RecipePath(update));
                    break;
                case "import-archive" when confirmed is { } active && catalogFile is not null:
                    var name = payload.GetProperty("name").GetString();
                    if (name is null || !active.Plan.Archives.TryGetValue(name, out var archive)) return;
                    var inputFile = PickArchive();
                    if (inputFile is null) break;
                    busy = true;
                    var archiveRoot = downloads.ArchiveCache;
                    Planner.CheckRoot(archiveRoot);
                    Directory.CreateDirectory(archiveRoot);
                    var destination = Planner.At(archiveRoot, archive.Sha256.ToLowerInvariant());
                    await Task.Run(async () => {
                        using var input = File.OpenRead(inputFile);
                        if (input.Length != archive.Size) throw new InvalidDataException("Выберите архив указанной версии.");
                        if (!Path.GetFullPath(inputFile).Equals(destination, StringComparison.OrdinalIgnoreCase))
                            await PackDownload.StoreVerified(input, destination, archive.Size, archive.Sha256, lifetime.Token);
                        else if (!Planner.Matches(Planner.Hash(inputFile), archive.Sha256))
                            throw new InvalidDataException("Выбранный архив повреждён.");
                    });
                    Post(new { kind = "archive-imported", name });
                    break;
                case "plan":
                    confirmed = null;
                    var intent = payload.GetProperty("intent").GetString();
                    var target = payload.GetProperty("target").GetString();
                    var language = payload.GetProperty("language").GetString();
                    if (intent is not ("install" or "remove") || target is not ("fixed" or "full" or "clean")
                        || language is not ("ru" or "en")) return;
                    busy = true;
                    // TEMP_MIGRATION 2026-12-28 | launcher 0.2.0 | from recognized same-version recipes | pair the bundled target with the predecessor planner | remove when local revision upgrades retire
                    var migrate = initialCatalog is not null && initialPlanner.Succeeds(game.Installed);
                    var sourcePlanner = migrate ? initialPlanner : planner;
                    var sourceRecipe = migrate ? initialCatalog : catalogFile;
                    var previousPlanner = migrate ? planner : null;
                    var sourceInstaller = migrate ? InstallerFor(sourcePlanner, sourceRecipe) : installer;
                    var automatic = intent == "install" && sourceInstaller is not null && stand?.InspectPlans != true;
                    // A plan hashes every installed file (gigabytes for Full): the player sees the check for any intent,
                    // not only for installation (epic 78, bug 01 part 2 run; parity row 50). [NOT-TESTED]
                    Post(new { kind = "working", message = "Проверяем файлы установки…" });
                    var plan = await Task.Run(() => sourcePlanner.Plan(game, intent, target, language, previousPlanner));
                    if (stand is not null)
                        File.WriteAllText(Path.Combine(stand.Output, "last-plan.json"), JsonSerializer.Serialize(plan, Planner.Json));
                    if (plan.Applicable && sourceInstaller is not null)
                    {
                        confirmed = new(intent, plan, sourcePlanner, sourceRecipe!, sourceInstaller, previousPlanner);
                        if (automatic)
                        {
                            await ApplyConfirmed(confirmed);
                            break;
                        }
                    }
                    Post(new { kind = "plan", plan });
                    break;
                case "apply" when installer is not null && confirmed is { } choice:
                    await ApplyConfirmed(choice);
                    break;
                case "recover" when installer is not null && game.Status == "interrupted":
                    confirmed = null;
                    await ChangeGame(() => installer.Recover(game), "recovered");
                    break;
                case "play" when (stand is null || stand.GameUserDirectory is not null) && installer is not null:
                    confirmed = null;
                    busy = true;
                    try { await Task.Run(() => installer.Play(game, stand?.GameUserDirectory)); }
                    catch
                    {
                        game = await Task.Run(() => planner.Inspect(game.Root));
                        throw;
                    }
                    // Правило 26 Николая и паритет с Conan (строка 56): «Играть» запускает игру и закрывает лаунчер.
                    // Стенд оставляет окно открытым, чтобы прочитать результат. [NOT-TESTED]
                    if (stand is null)
                    {
                        busy = false;
                        Close();
                    }
                    break;
                case "minimize":
                    WindowState = FormWindowState.Minimized;
                    break;
                case "close":
                    Close();
                    break;

            }
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or InvalidDataException or JsonException or
            InvalidOperationException or ArgumentException or HttpRequestException or OperationCanceledException or System.ComponentModel.Win32Exception)
        {
            Post(new { kind = "game", game });
            Post(new { kind = "error", message = ex is HttpRequestException or OperationCanceledException
                ? "Скачивание прервалось. Проверьте подключение и повторите установку."
                : ex is IOException or UnauthorizedAccessException
                ? "Не удалось открыть файлы. Проверьте права доступа и закройте другие программы, работающие с папкой игры."
                : ex.Message });
            TraceOperation(command + " failed " + ex.GetType().Name + " " + ex.HResult);
        }
        finally { busy = false; searching = false; }
    }

    private async Task ApplyConfirmed(Choice choice)
    {
        confirmed = null;
        busy = true;
        if (choice.Plan.Target != "clean")
        {
            var meter = new Progress<Transfer>(value => Post(new { kind = "dependency-progress", value }));
            await Task.Run(() => downloads.Acquire(choice.Plan, choice.Catalog, meter, lifetime.Token));
            await Task.Run(() => downloads.Remember(choice.Catalog, choice.Planner, lifetime.Token));
        }
        var progress = new Progress<(string Phase, double? Percent)>(update =>
            Post(new { kind = "install-progress", phase = update.Phase, percent = update.Percent, target = choice.Plan.Target }));
        await ChangeGame(() => choice.Installer.Apply(game, choice.Intent, choice.Plan, choice.Previous,
            (phase, percent) => ((IProgress<(string, double?)>)progress).Report((phase, percent))),
            choice.Plan.Target, choice.Previous is null ? null : choice.Catalog);
    }

    private async Task UpdatePlan(string recipe)
    {
        var installed = game.Installed!;
        var next = Planner.Load(recipe);
        if (!next.Profiles.Any(p => p.Id == installed.Profile && p.Language == installed.Language))
            throw new InvalidOperationException("В этом выпуске пока нет вашего варианта сборки на выбранном языке.");
        var apply = InstallerFor(next, recipe) ?? throw new InvalidOperationException("Установка на стенде отключена.");
        var plan = await Task.Run(() => next.Plan(game, "install", installed.Profile, installed.Language, planner));
        if (stand is not null)
            File.WriteAllText(Path.Combine(stand.Output, "last-plan.json"), JsonSerializer.Serialize(plan, Planner.Json));
        if (plan.Applicable) confirmed = new("install", plan, next, recipe, apply, planner);
        Post(new { kind = "plan", plan });
    }

    private async Task ChangeGame(Func<Game> change, string target, string? activate = null)
    {
        busy = true;
        Post(new { kind = "working" });
        TraceOperation("begin " + target);
        try { game = await Task.Run(change); TraceOperation("complete " + target); }
        catch
        {
            game = await Task.Run(() => planner.Inspect(game.Root));
            throw;
        }
        if (activate is not null) ActivateCatalog(activate);
        Post(new { kind = "game", game });
        PostFeed();
        if (game.Status is not ("installed" or "ready"))
            throw new InvalidOperationException("Проверьте состояние сборки после операции.");
        Post(new { kind = "applied", target });
    }

    // Bug 01 (epic 78): an installation whose catalog left the download cache is recognised from the feed. Only the
    // installed release's manifest and catalog are fetched (PackDownload.FetchCatalog); the catalog digest must equal
    // the journal's recipe id. Runs once per game folder, when both the feed and the folder are known.
    // [NOT-TESTED]
    private string? recognisedRoot;
    private async Task RecogniseFromFeed()
    {
        if (releases is null || game.Root is not { } root || game.Status is not ("catalog-missing" or "outdated") ||
            recognisedRoot == root) return;
        recognisedRoot = root;
        InstalledPack? receipt;
        try { receipt = Planner.Read<InstalledPack>(Planner.At(root, Planner.Journal)); }
        catch (Exception ex) when (ex is IOException or JsonException or InvalidDataException or UnauthorizedAccessException) { return; }
        if (receipt?.RecipeId is not { } recipeId || receipt.Version is null) return;
        var release = releases.Packs.FirstOrDefault(p => Planner.Matches(p.Fingerprint, game.Fingerprint) && p.Asset.Version == receipt.Version);
        if (release is null) return;
        var wasBusy = busy;
        busy = true;
        try
        {
            var recipe = await Task.Run(() => downloads.FetchCatalog(release, recipeId, lifetime.Token));
            if (recipe is null) { TraceOperation("recognise skipped " + receipt.Version); return; }
            ActivateCatalog(recipe);
            game = await Task.Run(() => planner.Inspect(root, startup: true));
            TraceOperation("recognised " + receipt.Version + " " + game.Status);
            Post(new { kind = "game", game });
            PostFeed();
        }
        catch (Exception ex) when (ex is HttpRequestException or IOException or InvalidDataException or JsonException or
            OperationCanceledException or InvalidOperationException or KeyNotFoundException)
        {
            TraceOperation("recognise failed " + ex.GetType().Name);
        }
        finally { busy = wasBusy; }
    }

    private async Task RefreshFeed()
    {
        feedStatus = "checking";
        PostFeed();
        using var timeout = CancellationTokenSource.CreateLinkedTokenSource(lifetime.Token);
        timeout.CancelAfter(TimeSpan.FromSeconds(20));
        try
        {
            releases = await ReleaseFeed.Read(feed ?? new Uri(ReleaseFeed.Public), timeout.Token);
            feedStatus = "loaded";
        }
        catch (OperationCanceledException) when (lifetime.IsCancellationRequested) { return; }
        catch (Exception ex) when (ex is HttpRequestException or OperationCanceledException)
        {
            feedStatus = "offline";
        }
        catch (Exception ex) when (ex is JsonException or InvalidDataException or InvalidOperationException or
            KeyNotFoundException or FormatException or OverflowException)
        {
            feedStatus = "invalid";
        }
        PostFeed();
        if (!busy) await RecogniseFromFeed();
    }

    private async Task InspectFolder(string folder)
    {
        var initial = await Task.Run(() => initialPlanner.Inspect(folder, startup: true));
        string? cached = null;
        if (initial.Fingerprint is not null && initial.Root is not null && initial.Status != "installed")
        {
            var journal = Planner.At(initial.Root, Planner.Journal);
            InstalledPack? receipt = null;
            if (File.Exists(journal))
            {
                try { receipt = Planner.Read<InstalledPack>(journal); }
                catch (Exception ex) when (ex is IOException or JsonException or InvalidDataException)
                { game = new Game("incomplete", initial.Root, Fingerprint: initial.Fingerprint); return; }
            }
            cached = receipt?.RecipeId is not null ? downloads.InstalledRecipe(receipt.RecipeId)
                : downloads.Cached(initial.Fingerprint, receipt?.Version);
            // TEMP_MIGRATION 2026-12-28 | launcher 0.2.0 | from Dec10 and Manager 0.1.0 receipts | recover the matching bundled recipe by digest on cache miss | remove when both predecessor digests retire
            if (cached is null && initialPlanner.Succeeds(receipt))
            {
                foreach (var edition in new[] { "dec10-010", "manager-010" })
                {
                    var previous = Path.Combine(AppContext.BaseDirectory, "compat", edition, "catalog.json");
                    if (!Planner.Matches(Planner.TryHash(previous), receipt!.RecipeId)) continue;
                    cached = previous;
                    break;
                }
            }
            // TEMP_MIGRATION 2026-12-28 | launcher 0.2.0 | from local 0.1.0 receipts without recipeId | recognize local-010 after inspecting its files | remove when supported receipts all carry a recipe digest
            if (receipt is { RecipeId: null } && initial.Status != "interrupted" && cached is null)
            {
                var legacy = Path.Combine(AppContext.BaseDirectory, "compat", "local-010", "catalog.json");
                if (File.Exists(legacy) && (await Task.Run(() => Planner.Load(legacy).Inspect(folder))).Status == "installed")
                    cached = legacy;
            }
        }
        var next = cached ?? initialCatalog;
        if (next != catalogFile) ActivateCatalog(next);
        game = cached is null ? initial : await Task.Run(() => planner.Inspect(folder, startup: true));
    }

    private void ActivateCatalog(string? file)
    {
        var next = file == initialCatalog ? initialPlanner : Planner.Load(file!);
        installer = InstallerFor(next, file);
        planner = next;
        catalogFile = file;
        Post(new { kind = "catalog", canApply = installer is not null, release = planner.Release,
            profiles = planner.Profiles.Select(p => new { p.Id, p.Language }) });
    }

    private InstallTransaction? InstallerFor(Planner source, string? file) =>
        file is not null && (stand is null || stand.ApplyRoot is not null)
            ? new InstallTransaction(source, Path.Combine(Path.GetDirectoryName(Path.GetFullPath(file))!, "payload"),
                stand?.ApplyRoot, downloads.ArchiveCache) : null;

    private string? PickArchive()
    {
        if (stand is not null) return imports.Count > 0 ? imports.Dequeue() : null;
        using var picker = new OpenFileDialog { Title = "Выберите скачанный архив", CheckFileExists = true };
        return picker.ShowDialog(this) == DialogResult.OK ? picker.FileName : null;
    }

    private async void PostFeed()
    {
        if (IsDisposed) return;
        // TEMP_MIGRATION 2026-12-28 | launcher 0.2.0 | from recognized same-version recipes | offer a bundled revision as downloaded | remove when local revision upgrades retire
        if (initialCatalog is not null && initialPlanner.Succeeds(game.Installed))
        {
            ++feedView;
            var launcher = releases?.Launcher;
            Post(new { kind="feed", status="downloaded", root=game.Root, localRevision=true, downloadedVersion=initialPlanner.Release,
                launcher=launcher is not null && Version.Parse(launcher.Version)>Version.Parse(SelfUpdate.Version) ? launcher.Version : null });
            return;
        }
        if (feedStatus is null) { Post(new {kind="feed",status="current",root=game.Root}); return; }
        var view = ++feedView;
        var match = releases?.ForGame(game);
        var status = feedStatus;
        if (status is "offline" or "invalid" && game.Installed is not null && game.Fingerprint is { } fingerprint)
        {
            try
            {
                var saved = await Task.Run(() => downloads.SavedOffer(fingerprint));
                if (view != feedView || IsDisposed) return;
                if (saved is not null && Version.TryParse(game.Installed.Version, out var from) && Version.Parse(saved.Asset.Version) > from)
                { match = saved; status = "downloaded"; }
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or JsonException or InvalidDataException)
            { if (view != feedView || IsDisposed) return; }
        }
        if (status == "loaded")
        {
            if (releases!.Packs.Count == 0) status = releases.InvalidEntries ? "invalid" : "empty";
            else if (game.Fingerprint is null) status = "unselected";
            else if (match is null) status = "unsupported";
            else if (!File.Exists(Path.Combine(game.Root!, Planner.Data, "AltarDeluxe.esp"))) status = "deluxe-missing";
            else if (Version.TryParse(game.Installed?.Version, out var installed) && installed >= Version.Parse(match.Asset.Version))
                status = "current";
            else
            {
                var local = catalogFile;
                var selected = planner;
                var localVersion = selected.Release;
                var installedGame = game.Installed is not null;
                try
                {
                    if (game.Status == "ready" && local is not null && Version.TryParse(localVersion, out var localNumber) &&
                        localNumber >= Version.Parse(match.Asset.Version) && await Task.Run(() => PackDownload.HasPayload(local, selected)))
                        status = "current";
                    else if (installedGame && await Task.Run(() => downloads.Received(match))) status = "downloaded";
                    else status = "available";
                }
                catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or InvalidDataException or JsonException)
                { status = "available"; }
                if (view != feedView || IsDisposed) return;
            }
        }
        var latest = releases?.Launcher;
        offer = match;
        Post(new { kind = "feed", status, root = game.Root, availableVersion = status == "available" ? match?.Asset.Version : null,
            downloadedVersion = status == "downloaded" ? match?.Asset.Version : null,
            partial = status != "invalid" && feedStatus == "loaded" && releases!.InvalidEntries,
            launcher = latest is not null && Version.Parse(latest.Version) > Version.Parse(SelfUpdate.Version)
                ? latest.Version : null });
    }

    private string? ChooseFolder()
    {
        if (stand is not null) return picks.Count > 0 ? picks.Dequeue() : null;
        using var picker = new FolderBrowserDialog
        {
            Description = "Выберите папку Oblivion Remastered",
            SelectedPath = game.Root ?? "",
            ShowNewFolderButton = false,
            UseDescriptionForTitle = true,
        };
        return picker.ShowDialog(this) == DialogResult.OK ? picker.SelectedPath : null;
    }

    private void TraceOperation(string operation)
    {
        void Write(string file)
        {
            Planner.CheckRoot(Path.GetDirectoryName(file)!);
            Directory.CreateDirectory(Path.GetDirectoryName(file)!);
            Planner.CheckRoot(file);
            using var stream = new FileStream(file, FileMode.OpenOrCreate, FileAccess.Write, FileShare.Read);
            if (stream.Length >= 256 * 1024) stream.SetLength(0);
            stream.Seek(0, SeekOrigin.End);
            using var writer = new StreamWriter(stream);
            writer.WriteLine($"{DateTime.UtcNow:u} KOMP {SelfUpdate.Version} {operation}");
        }
        try
        {
            Write(diagnosticFile);
            if (game.Root is { } root && Directory.Exists(Path.Combine(root,".komp")))
            {
                var mirror = Planner.At(root,".komp/launcher.log");
                const string header = "KOMP local diagnostics";
                if (File.Exists(mirror))
                {
                    using var input = new StreamReader(mirror);
                    if (input.ReadLine() != header) return;
                }
                if (operation == "complete clean") File.Delete(mirror);
                else if (File.Exists(Planner.At(root,Planner.Journal)))
                {
                    if (!File.Exists(mirror) || new FileInfo(mirror).Length >= 256*1024)
                        File.WriteAllText(mirror,header+Environment.NewLine);
                    Write(mirror);
                }
            }
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException)
        { /* Diagnostics cannot prevent installation or recovery. */ }
    }

    private void Post<T>(T message)
    {
        if (!IsDisposed) web.CoreWebView2.PostWebMessageAsJson(JsonSerializer.Serialize(message, Planner.Json));
    }

    private static bool IsUi(string value) =>
        Uri.TryCreate(value, UriKind.Absolute, out var uri) && uri.Scheme == "https" &&
        uri.Host == "komp.test" && uri.IsDefaultPort && uri.AbsolutePath == "/round-two.html";

    private static bool AllowedLink(string value) => value is
        "https://github.com/MikalaiKryvusha/krinik-oblivion-mod-pack" or
        "https://github.com/MikalaiKryvusha" or "mailto:kotkrinik@yandex.ru";
}
