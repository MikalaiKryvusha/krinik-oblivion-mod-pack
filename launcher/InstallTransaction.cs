using System.Diagnostics;
using System.Text.Json;
using System.Text.Json.Serialization;
using static Komp.Launcher.Planner;

namespace Komp.Launcher;

internal sealed class InstallTransaction(Planner planner, string payloadRoot, string? standRoot)
{
    private const string Work = ".komp/transaction";
    internal const string Pending = Work + "/undo.json";
    private sealed record Change(
        [property: JsonRequired] string Path,
        [property: JsonRequired] string? Before,
        [property: JsonRequired] string? After);

    internal Game Apply(Game game, string intent, FilePlan confirmed)
    {
        var root = game.Root ?? throw new InvalidOperationException("Сначала выберите папку игры.");
        using var locked = Lock(root);
        RequireGameClosed(root);
        if (File.Exists(At(root, Pending)))
            throw new InvalidOperationException("Сначала восстановите прерванную установку.");

        var plan = planner.Plan(game, intent, confirmed.Target, confirmed.Target == "clean"
            ? game.Installed!.Language : confirmed.Language);
        if (!plan.Applicable || JsonSerializer.Serialize(plan, Json) != JsonSerializer.Serialize(confirmed, Json))
            throw new InvalidOperationException("Файлы изменились после расчёта. Проверьте новый план.");

        var prior = planner.Inspect(root).Installed;
        var next = plan.Target == "clean" ? null : planner.Installation(plan);
        var oldFiles = (prior?.Files ?? []).ToDictionary(file => file.Path, StringComparer.OrdinalIgnoreCase);
        var newFiles = (next?.Files ?? []).ToDictionary(file => file.Path, StringComparer.OrdinalIgnoreCase);
        var changes = new List<Change>();
        var work = At(root, Work);
        RemoveWork(work);
        Directory.CreateDirectory(work);
        using var payload = new PackPayload(payloadRoot);
        try
        {
            foreach (var op in plan.Operations)
            {
                oldFiles.TryGetValue(op.Path, out var oldFile);
                newFiles.TryGetValue(op.Path, out var newFile);
                var target = At(root, op.Path);
                var original = op.Kind == "restore" ? op.Sha256 : newFile?.Original ?? oldFile?.Original;
                var backupPath = Originals + op.Path;
                var backup = At(root, backupPath);
                if (oldFile is not null) RequireHash(backup, original);
                if (newFile is not null && oldFile is null && original is not null)
                    Stage(backupPath, null, target, original);

                switch (op.Kind)
                {
                    case "keep":
                        RequireHash(target, oldFile!.Sha256);
                        break;
                    case "write":
                    case "replace":
                        Stage(op.Path, oldFile?.Sha256 ?? original, null, op.Sha256, op);
                        break;
                    case "remove":
                    case "restore":
                        Stage(op.Path, oldFile!.Sha256, op.Kind == "restore" ? backup : null, op.Sha256);
                        if (original is not null) Stage(backupPath, original, null, null);
                        break;
                }
            }

            var journal = At(root, Journal);
            if (prior is null) RequireHash(journal, null);
            else if (JsonSerializer.Serialize(Read<InstalledPack>(journal), Json) != JsonSerializer.Serialize(prior, Json))
                throw new InvalidOperationException("Запись об установке изменилась. Рассчитайте план заново.");
            var nextJournal = Path.Combine(work, "next.json");
            if (next is not null) Save(nextJournal, next);
            Stage(Journal, TryHash(journal), next is null ? null : nextJournal, TryHash(nextJournal));

            RequireGameClosed(root);
            if (planner.Inspect(root).Status != game.Status)
                throw new InvalidOperationException("Состояние игры изменилось. Рассчитайте план заново.");

            Save(Path.Combine(work, "prepare.json"), changes);
            File.Move(Path.Combine(work, "prepare.json"), At(root, Pending));
            for (var index = 0; index < changes.Count; index++)
            {
                var change = changes[index];
                var destination = At(root, change.Path);
                RequireHash(destination, change.Before);
                var staged = At(work, index + ".new");
                var displaced = At(work, index + ".previous");
                if (change.After is not null) RequireHash(staged, change.After);
                if (change.Before is null && change.After is not null)
                {
                    Directory.CreateDirectory(Path.GetDirectoryName(destination)!);
                    File.Move(staged, destination);
                }
                else if (change.Before is not null)
                {
                    if (change.After is null) File.Move(destination, displaced);
                    else File.Replace(staged, destination, displaced);
                    if (!Matches(Hash(displaced), change.Before))
                    {
                        // Preserve the bytes changed by another program between verification and the move.
                        RequireHash(destination, change.After);
                        if (change.After is null) File.Move(displaced, destination);
                        else File.Replace(displaced, destination, staged);
                        throw new InvalidDataException("Файл изменился в момент установки: " + change.Path);
                    }
                }
                RequireHash(destination, change.After);
            }
            if (planner.Inspect(root, verifyPendingResult: true).Status != (next is null ? "ready" : "installed"))
                throw new InvalidDataException("Проверка результата установки не пройдена.");
            File.Move(At(root, Pending), Path.Combine(work, "done.json"));
        }
        catch
        {
            Undo(root, work);
            throw;
        }
        finally
        {
            if (!File.Exists(At(root, Pending))) TryRemoveWork(work);
        }

        return planner.Inspect(root);

        void Stage(string relative, string? before, string? source, string? after, Operation? operation = null)
        {
            var destination = At(root, relative);
            RequireHash(destination, before);
            var index = changes.Count;
            var staged = Path.Combine(work, index + ".new");
            if (operation is not null) payload.Stage(operation, staged);
            else if (after is not null) CopyVerified(source!, staged, after);
            changes.Add(new Change(relative, before, after));
        }
    }

    internal Game Recover(Game game)
    {
        var root = game.Root ?? throw new InvalidOperationException("Сначала выберите папку игры.");
        using var locked = Lock(root);
        RequireGameClosed(root);
        if (planner.Inspect(root).Status != "interrupted")
            throw new InvalidOperationException("Нет прерванной установки для восстановления.");
        var work = At(root, Work);
        Undo(root, work);
        TryRemoveWork(work);
        return planner.Inspect(root);
    }

    internal void Play(Game game)
    {
        var root = game.Root ?? throw new InvalidOperationException("Сначала выберите папку игры.");
        using var locked = Lock(root);
        RequireGameClosed(root);
        var installed = planner.Inspect(root).Installed
            ?? throw new InvalidOperationException("Проверьте состояние сборки перед запуском.");
        var loader = Path.GetDirectoryName(Shipping)!.Replace('\\', '/') + "/obse64_loader.exe";
        var path = At(root, installed.Files.Any(file => Matches(file.Path, loader)) ? loader : "OblivionRemastered.exe");
        using var process = Process.Start(new ProcessStartInfo(path)
        {
            WorkingDirectory = Path.GetDirectoryName(path)!,
            UseShellExecute = false,
            CreateNoWindow = true,
        });
    }

    private FileStream Lock(string root)
    {
        CheckRoot(root);
        if (standRoot is not null && !Program.Within(standRoot, root))
            throw new InvalidOperationException("Стенд может изменять только подготовленные копии игры.");
        if (!IsGameFolder(root)) throw new InvalidOperationException("Папка игры изменилась.");
        var lockFile = At(root, ".komp/operation.lock");
        Directory.CreateDirectory(Path.GetDirectoryName(lockFile)!);
        return new FileStream(lockFile, FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None, 1, FileOptions.DeleteOnClose);
    }

    private static void RequireGameClosed(string root)
    {
        foreach (var name in new[] { "OblivionRemastered", "OblivionRemastered-Win64-Shipping", "obse64_loader" })
        {
            var processes = Process.GetProcessesByName(name);
            try
            {
                if (processes.Any(process => IsRunningFrom(root, process)))
                    throw new InvalidOperationException("Закройте выбранную копию Oblivion Remastered.");
            }
            finally
            {
                foreach (var process in processes) process.Dispose();
            }
        }
    }

    private static bool IsRunningFrom(string root, Process process)
    {
        try
        {
            if (process.HasExited) return false;
            var executable = process.MainModule?.FileName;
            return executable is null || Program.Within(root, executable);
        }
        catch (System.ComponentModel.Win32Exception) { return !process.HasExited; }
        catch (InvalidOperationException) { return !process.HasExited; }
    }

    private static void Undo(string root, string work)
    {
        var pending = At(root, Pending);
        if (!File.Exists(pending)) return;
        Change[] changes;
        try { changes = Read<Change[]>(pending); }
        catch (JsonException ex) { throw new InvalidDataException("Запись о прерванной установке повреждена.", ex); }
        if (changes.Length == 0 || changes.Any(change => change is null || string.IsNullOrEmpty(change.Path) ||
            change.Before is null && change.After is null ||
            change.Before is not null && !IsDigest(change.Before) || change.After is not null && !IsDigest(change.After)))
            throw new InvalidDataException("Запись о прерванной установке повреждена.");
        var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        var restore = new List<(string Destination, string? Previous, string? Before, string? After)>();
        for (var index = 0; index < changes.Length; index++)
        {
            var change = changes[index];
            if (change.Path != Journal)
                CheckArtifactPath(change.Path.StartsWith(Originals, StringComparison.Ordinal)
                    ? change.Path[Originals.Length..] : change.Path);
            var destination = At(root, change.Path);
            if (!seen.Add(change.Path))
                throw new InvalidDataException("Повторяющийся путь в записи восстановления: " + change.Path);
            var previous = At(work, index + ".previous");
            var staged = At(work, index + ".new");
            if (change.Before is null && (change.After is null || File.Exists(staged)))
                continue;
            if (change.Before is not null && !File.Exists(previous))
            {
                if (!Directory.Exists(destination) && Matches(TryHash(destination), change.Before)) continue;
                if (change.After is null && File.Exists(destination)) continue;
                if (File.Exists(staged))
                {
                    RequireHash(staged, change.After);
                    continue;
                }
                RequireHash(destination, change.Before);
                continue;
            }
            if (!Directory.Exists(destination) && Matches(TryHash(destination), change.Before)) continue;
            if (change.Before is not null) RequireHash(previous, change.Before);
            RequireHash(destination, change.After);
            restore.Add((destination, change.Before is null ? null : previous, change.Before, change.After));
        }
        for (var index = restore.Count - 1; index >= 0; index--)
        {
            var change = restore[index];
            var temporary = At(work, index + ".undo");
            if (change.Before is not null)
            {
                if (File.Exists(temporary)) File.Delete(temporary);
                CopyVerified(change.Previous!, temporary, change.Before);
            }
            RequireHash(change.Destination, change.After);
            if (change.Before is null) File.Delete(change.Destination);
            else if (change.After is null) File.Move(temporary, change.Destination);
            else File.Replace(temporary, change.Destination, null);
        }
        File.Move(pending, Path.Combine(work, "done.json"));
    }

    private static void CopyVerified(string source, string destination, string digest)
    {
        using (var input = File.OpenRead(source))
        using (var output = new FileStream(destination, FileMode.CreateNew, FileAccess.Write, FileShare.None))
        {
            input.CopyTo(output);
            output.Flush(flushToDisk: true);
        }
        RequireHash(destination, digest);
    }

    private static void RequireHash(string path, string? expected)
    {
        if (Directory.Exists(path) || !Matches(TryHash(path), expected))
            throw new InvalidDataException("Неверная контрольная сумма файла: " + Path.GetFileName(path));
    }

    private static void Save<T>(string path, T data)
    {
        using var stream = new FileStream(path, FileMode.CreateNew, FileAccess.Write, FileShare.None);
        JsonSerializer.Serialize(stream, data, Json);
        stream.Flush(flushToDisk: true);
    }

    private static void RemoveWork(string work)
    {
        if (Directory.Exists(work)) Directory.Delete(work, recursive: true);
    }

    private static void TryRemoveWork(string work)
    {
        // The journal is committed or restored. A file handle can delay scratch cleanup until the next operation.
        try { RemoveWork(work); }
        catch (IOException) { }
        catch (UnauthorizedAccessException) { }
    }
}
