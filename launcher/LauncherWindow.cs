using System.Diagnostics;
using System.Text.Json;
using Microsoft.Web.WebView2.Core;
using Microsoft.Web.WebView2.WinForms;

namespace Komp.Launcher;

internal sealed class LauncherWindow : Form
{
    private const string UiAddress = "https://komp.test/round-two.html?screen=stronghold";
    private readonly Planner planner;
    private readonly Stand? stand;
    private readonly InstallTransaction? installer;
    private readonly Queue<string?> picks;
    private readonly Stopwatch startup = Stopwatch.StartNew();
    private readonly WebView2 web = new() { Dock = DockStyle.Fill };
    private Game game = new("unselected");
    private string[] copies = [];
    private bool busy;
    private bool searched;
    private readonly CancellationTokenSource lifetime = new();
    private ReleaseList? releases;
    private string? feedStatus;
    private (string Intent, FilePlan Plan)? confirmed;

    internal LauncherWindow(Planner planner, Stand? stand, InstallTransaction? installer)
    {
        this.planner = planner;
        this.stand = stand;
        this.installer = installer;
        picks = new Queue<string?>(stand?.Folders ?? []);
        Text = "Krinik Oblivion Mod Pack";
        FormBorderStyle = FormBorderStyle.None;
        AutoScaleMode = AutoScaleMode.None;
        BackColor = Color.FromArgb(21, 17, 15);
        var area = Screen.PrimaryScreen?.WorkingArea ?? new Rectangle(0, 0, 1280, 720);
        var width = stand?.Width ?? Math.Min(1280, area.Width);
        var height = stand?.Height ?? Math.Min(720, area.Height);
        ClientSize = new Size(width, height);
        if (stand is not null)
        {
            StartPosition = FormStartPosition.Manual;
            Location = new Point(SystemInformation.VirtualScreen.Right + 32, area.Top);
            ShowInTaskbar = false;
        }
        else StartPosition = FormStartPosition.CenterScreen;
        if (stand is null || stand.Feed is not null) feedStatus = "checking";
        Controls.Add(web);
        SizeChanged += (_, _) => FitArt();
        FormClosing += (_, e) => { if (busy) e.Cancel = true; };
        FormClosed += (_, _) => lifetime.Cancel();
        Shown += async (_, _) => await LoadUi();
    }

    protected override bool ShowWithoutActivation => stand is not null;

    private async Task LoadUi()
    {
        try
        {
            var data = stand is null
                ? Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "KOMP", "WebView")
                : Path.Combine(stand.Output, "webview");
            var options = new CoreWebView2EnvironmentOptions();
            if (stand is not null)
                options.AdditionalBrowserArguments = $"--remote-debugging-port={stand.Port} --disable-backgrounding-occluded-windows";
            var runtime = await CoreWebView2Environment.CreateAsync(
                browserExecutableFolder: stand?.RuntimeDirectory, userDataFolder: data, options: options);
            await web.EnsureCoreWebView2Async(runtime);
            var core = web.CoreWebView2;
            core.Settings.AreDevToolsEnabled = stand is not null;
            core.Settings.AreDefaultContextMenusEnabled = false;
            core.Settings.AreBrowserAcceleratorKeysEnabled = false;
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

    private void FitArt()
    {
        if (web.CoreWebView2 is null || ClientSize.Width == 0 || ClientSize.Height == 0) return;
        var scale = DeviceDpi / 96d;
        web.ZoomFactor = Math.Min(ClientSize.Width / (1280 * scale), ClientSize.Height / (720 * scale));
    }

    // The local page sends actions. It cannot provide a filesystem path or edit a calculated plan.
    private async Task Receive(CoreWebView2WebMessageReceivedEventArgs source)
    {
        if (!IsUi(source.Source) || busy) return;
        try
        {
            if (source.WebMessageAsJson.Length > 1024) return;
            using var request = JsonDocument.Parse(source.WebMessageAsJson);
            var payload = request.RootElement;
            if (payload.ValueKind != JsonValueKind.Object || !payload.TryGetProperty("action", out var action)) return;
            switch (action.GetString())
            {
                case "ready":
                    Post(new { kind = "ready", game, dpi = DeviceDpi, runtime = web.CoreWebView2.Environment.BrowserVersionString,
                        elapsedMs = startup.ElapsedMilliseconds, clientWidth = ClientSize.Width,
                        clientHeight = ClientSize.Height, zoom = web.ZoomFactor,
                        launcherVersion = Application.ProductVersion.Split('+')[0], release = planner.Release,
                        canApply = installer is not null, canPlay = stand is null, profiles = planner.Profiles.Select(p => new { p.Id, p.Language }) });
                    if (!searched)
                    {
                        searched = true;
                        if (feedStatus is not null) _ = RefreshFeed();
                        busy = true;
                        Post(new { kind = "game", game = new Game("searching") });
                        copies = await Task.Run(() => Discovery.Find(stand?.SearchRoots, stand?.SteamRoot));
                        if (copies.Length == 1) game = await Task.Run(() => planner.Inspect(copies[0]));
                        Post(new { kind = "game", game });
                        PostFeed();
                        if (copies.Length > 1) Post(new { kind = "copies", copies });
                    }
                    break;
                case "choose-folder":
                    confirmed = null;
                    var folder = ChooseFolder();
                    if (folder is null) { Post(new { kind = "cancelled", game }); PostFeed(); break; }
                    busy = true;
                    game = await Task.Run(() => planner.Inspect(folder));
                    Post(new { kind = "game", game });
                    PostFeed();
                    break;
                case "choose-copy":
                    confirmed = null;
                    var index = payload.GetProperty("index").GetInt32();
                    if (index < 0 || index >= copies.Length) return;
                    busy = true;
                    game = await Task.Run(() => planner.Inspect(copies[index]));
                    Post(new { kind = "game", game });
                    PostFeed();
                    break;
                case "retry-feed" when feedStatus is "offline" or "invalid" ||
                    (feedStatus == "loaded" && releases?.InvalidEntries == true):
                    _ = RefreshFeed();
                    break;
                case "plan":
                    confirmed = null;
                    var intent = payload.GetProperty("intent").GetString();
                    var target = payload.GetProperty("target").GetString();
                    var language = payload.GetProperty("language").GetString();
                    if (intent is not ("install" or "remove") || target is not ("fixed" or "full" or "clean")
                        || language is not ("ru" or "en")) return;
                    busy = true;
                    var plan = await Task.Run(() => planner.Plan(game, intent, target, language));
                    if (stand is not null)
                        File.WriteAllText(Path.Combine(stand.Output, "last-plan.json"), JsonSerializer.Serialize(plan, Planner.Json));
                    if (plan.Applicable && installer is not null) confirmed = (intent, plan);
                    Post(new { kind = "plan", plan });
                    break;
                case "apply" when installer is not null && confirmed is { } choice:
                    confirmed = null;
                    await ChangeGame(() => installer.Apply(game, choice.Intent, choice.Plan), choice.Plan.Target);
                    break;
                case "recover" when installer is not null && game.Status == "interrupted":
                    confirmed = null;
                    await ChangeGame(() => installer.Recover(game), "recovered");
                    break;
                case "play" when stand is null && installer is not null:
                    confirmed = null;
                    busy = true;
                    try { await Task.Run(() => installer.Play(game)); }
                    catch
                    {
                        game = await Task.Run(() => planner.Inspect(game.Root));
                        throw;
                    }
                    break;
                case "minimize":
                    WindowState = FormWindowState.Minimized;
                    break;
                case "close":
                    Close();
                    break;
                case "stand-capture" when stand is not null:
                    var frame = payload.GetProperty("frame").GetString();
                    if (frame is not ("native-home" or "native-install-dialog")) return;
                    using (var stream = File.Create(Path.Combine(stand.Output, frame + ".png")))
                        await web.CoreWebView2.CapturePreviewAsync(CoreWebView2CapturePreviewImageFormat.Png, stream);
                    Post(new { kind = "captured", frame });
                    break;
            }
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or InvalidDataException or JsonException or
            InvalidOperationException or ArgumentException or System.ComponentModel.Win32Exception)
        {
            Post(new { kind = "game", game });
            Post(new { kind = "error", message = ex is IOException or UnauthorizedAccessException
                ? "Не удалось открыть файлы. Проверьте права доступа и закройте другие программы, работающие с папкой игры."
                : ex.Message });
        }
        finally { busy = false; }
    }

    private async Task ChangeGame(Func<Game> change, string target)
    {
        busy = true;
        Post(new { kind = "working" });
        try { game = await Task.Run(change); }
        catch
        {
            game = await Task.Run(() => planner.Inspect(game.Root));
            throw;
        }
        Post(new { kind = "game", game });
        PostFeed();
        if (game.Status is not ("installed" or "ready"))
            throw new InvalidOperationException("Проверьте состояние сборки после операции.");
        Post(new { kind = "applied", target });
    }

    private async Task RefreshFeed()
    {
        feedStatus = "checking";
        PostFeed();
        using var timeout = CancellationTokenSource.CreateLinkedTokenSource(lifetime.Token);
        timeout.CancelAfter(TimeSpan.FromSeconds(20));
        try
        {
            releases = await ReleaseFeed.Read(new Uri(stand?.Feed ?? ReleaseFeed.Public), timeout.Token);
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
    }

    private void PostFeed()
    {
        if (feedStatus is null || IsDisposed) return;
        var match = releases?.ForGame(game);
        var status = feedStatus;
        if (status == "loaded")
        {
            if (releases!.Packs.Count == 0) status = releases.InvalidEntries ? "invalid" : "empty";
            else if (game.Fingerprint is null) status = "unselected";
            else if (match is null) status = "unsupported";
            else if (!File.Exists(Path.Combine(game.Root!, Planner.Data, "AltarDeluxe.esp"))) status = "deluxe-missing";
            else if (Version.TryParse(game.Installed?.Version, out var installed) && installed >= Version.Parse(match.Asset.Version))
                status = "current";
            else status = "available";
        }
        var latest = releases?.Launcher;
        Post(new { kind = "feed", status, root = game.Root, pack = status == "available" ? match : null,
            partial = status != "invalid" && feedStatus == "loaded" && releases!.InvalidEntries,
            launcher = latest is not null && Version.Parse(latest.Version) > Version.Parse(Application.ProductVersion.Split('+')[0])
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
