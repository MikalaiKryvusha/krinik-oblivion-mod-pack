using System.Diagnostics;
using System.IO.Compression;
using System.Security.Cryptography;
using System.Text;

namespace Komp.Launcher;

// Conan SelfUpdate.Run: keep the original process alive until the new window
// acknowledges readiness. A unique handshake also checks the release version.
internal static class SelfUpdate
{
    private const string Ticket = "KOMP_LAUNCHER_UPDATE";
    private const string Expected = "KOMP_LAUNCHER_EXPECTED_VERSION";
    private const string Parent = "KOMP_LAUNCHER_UPDATE_PARENT";
    private const long MaxLauncherBytes = 512L * 1024 * 1024;
    internal static string Version => typeof(Program).Assembly.GetName().Version!.ToString(3);

    internal static void ConfirmWindow()
    {
        var id = Environment.GetEnvironmentVariable(Ticket);
        if (!Guid.TryParseExact(id, "N", out _) || Environment.GetEnvironmentVariable(Expected) != Version) return;
        var parent = Environment.GetEnvironmentVariable(Parent);
        Environment.SetEnvironmentVariable(Ticket, null);
        Environment.SetEnvironmentVariable(Expected, null);
        Environment.SetEnvironmentVariable(Parent, null);
        if (!EventWaitHandle.TryOpenExisting("Local\\KOMP-ready-" + id, out var ready)) return;
        using (ready) ready.Set();
        _ = Task.Run(async () =>
        {
            try
            {
                if (!int.TryParse(parent, out var pid)) return;
                try { using var updating = Process.GetProcessById(pid); await updating.WaitForExitAsync(); }
                catch (ArgumentException) { }
                Clean(Workspace(id!));
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or InvalidOperationException) { }
        });
    }

    private static string Workspace(string id) => Planner.At(Program.PortableDirectory, ".komp-update-" + id);
    private static void Clean(string dir)
    {
        // Remove only this transaction's files; keep an unexpected neighbor.
        foreach (var file in new[] {"download.zip", "candidate.exe", "previous.exe"})
            File.Delete(Planner.At(dir, file));
        if (!Directory.EnumerateFileSystemEntries(dir).Any()) Directory.Delete(dir);
    }

    internal static async Task Apply(ReleaseAsset asset, Uri? standFeed, IProgress<Transfer> progress, CancellationToken token)
    {
        if (System.Version.Parse(asset.Version) <= System.Version.Parse(Version) || asset.Bytes > MaxLauncherBytes)
            throw new InvalidDataException("Проверьте версию и размер обновления лаунчера.");
        var self = Environment.ProcessPath!;
        Planner.CheckRoot(Program.PortableDirectory);
        var targetName = $"KrinikOblivion_{asset.Version}.exe";
        var target = Planner.At(Program.PortableDirectory, targetName);
        var key = Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(Program.PortableDirectory.ToUpperInvariant())));
        using var guard = new EventWaitHandle(false, EventResetMode.ManualReset, "Local\\KOMP-update-" + key, out var created);
        if (!created) throw new InvalidOperationException("Обновление лаунчера уже выполняется.");
        if (File.Exists(target) || Directory.Exists(target))
            throw new InvalidOperationException("Файл новой версии уже существует: " + targetName);
        var disk = FileVersionInfo.GetVersionInfo(self);
        if (new System.Version(disk.FileMajorPart, disk.FileMinorPart, disk.FileBuildPart).ToString() != Version)
            throw new InvalidOperationException("Другой экземпляр уже обновил лаунчер. Откройте его заново.");
        var id = Guid.NewGuid().ToString("N");
        var dir = Workspace(id);
        Directory.CreateDirectory(dir);
        var archive = Planner.At(dir, "download.zip");
        var fresh = Planner.At(dir, "candidate.exe");
        var old = Planner.At(dir, "previous.exe");
        var placed = false;
        var confirmed = false;
        try
        {
            var url = new Uri(asset.Url);
            if (standFeed is not null) url = new Uri(standFeed, url.AbsolutePath);
            await PackDownload.TransferFile(url, archive, asset, progress, token);
            using (var zip = ZipFile.OpenRead(archive))
            {
                if (zip.Entries.Count != 1 || zip.GetEntry(targetName) is not { } entry ||
                    entry.Length is <= 0 or > MaxLauncherBytes)
                    throw new InvalidDataException("В выпуске должен находиться один файл " + targetName);
                using var output = new FileStream(fresh, FileMode.CreateNew);
                using var input = entry.Open();
                var buffer = new byte[128 * 1024];
                int n;
                while ((n = await input.ReadAsync(buffer, token)) > 0)
                {
                    if (output.Length > entry.Length - n) throw new InvalidDataException("Неверный размер приложения.");
                    await output.WriteAsync(buffer.AsMemory(0, n), token);
                }
                if (output.Length != entry.Length) throw new InvalidDataException("Неполный файл приложения.");
                output.Flush(true);
            }
            token.ThrowIfCancellationRequested();
            using var ready = new EventWaitHandle(false, EventResetMode.ManualReset, "Local\\KOMP-ready-" + id);
            File.Move(fresh, target);
            placed = true;
            var start = new ProcessStartInfo(target) { UseShellExecute = false, WorkingDirectory = Environment.CurrentDirectory };
            foreach (var arg in Environment.GetCommandLineArgs().Skip(1)) start.ArgumentList.Add(arg);
            start.Environment[Ticket] = id;
            start.Environment[Expected] = asset.Version;
            start.Environment[Parent] = Environment.ProcessId.ToString();
            try
            {
                using var proc = Process.Start(start) ?? throw new InvalidOperationException();
                for (var waited = 0; waited < 30000; waited += 100)
                {
                    if (ready.WaitOne(100)) break;
                    if (proc.HasExited) break;
                }
                // Conan's final poll covers a window that signalled and immediately closed.
                try
                {
                    if (!ready.WaitOne(0)) throw new InvalidDataException("Новый лаунчер не подтвердил запуск.");
                    File.Move(self, old);
                    confirmed = true;
                }
                finally
                {
                    if (!confirmed && !proc.HasExited) { proc.Kill(); proc.WaitForExit(5000); }
                }
            }
            catch (System.ComponentModel.Win32Exception e) { throw new InvalidDataException("Новый лаунчер не подтвердил запуск.", e); }
        }
        finally
        {
            if (!confirmed)
            {
                // The original remains at its launch path until the new UI acknowledges readiness.
                if (placed) File.Delete(target);
                Clean(dir);
            }
        }
    }
}
