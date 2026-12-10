using System.Diagnostics;
using System.IO.Compression;
using System.Security.Cryptography;
using static Komp.Launcher.Planner;

namespace Komp.Launcher;

// Archive files stay open for reading until staging ends. Only a pinned entry is streamed to disk.
internal sealed class PackPayload(string root, string? archiveCache = null) : IDisposable
{
    private readonly Dictionary<string, (FileStream File, bool Zip)> archives = new(StringComparer.OrdinalIgnoreCase);

    private string ArchivePath(string source, SourceArchive? archive)
    {
        CheckRoot(root);
        var path = At(root, source);
        if (archiveCache is not null && archive is not null)
        {
            CheckRoot(archiveCache);
            var imported = At(archiveCache, archive.Sha256.ToLowerInvariant());
            if (File.Exists(imported)) return imported;
        }
        return path;
    }

    internal FileStream OpenVerified(string name, SourceArchive archive)
    {
        var source = ArchivePath(name, archive);
        if (!File.Exists(source)) throw new InvalidDataException("Выберите скачанный архив: " + name);
        var file = File.OpenRead(source);
        try
        {
            if (file.Length != archive.Size || !Matches(Convert.ToHexString(SHA256.HashData(file)), archive.Sha256))
                throw new InvalidDataException("Неверная контрольная сумма архива: " + name);
            file.Position = 0;
            return file;
        }
        catch { file.Dispose(); throw; }
    }

    internal void Stage(Operation operation, string destination, Action<long>? progress = null)
    {
        var source = ArchivePath(operation.Source!, operation.Archive);
        if (!File.Exists(source))
            throw new InvalidDataException("Поместите файл в папку payload рядом с каталогом сборки: " + operation.Source);
        if (operation.Entry is null)
        {
            using var input = File.OpenRead(source);
            Copy(input, destination, operation, progress);
            return;
        }

        var archive = operation.Archive ?? throw new InvalidDataException("В каталоге отсутствует описание архива.");
        if (!archives.TryGetValue(source, out var inputArchive))
        {
            var file = OpenVerified(operation.Source!, archive);
            try
            {
                Span<byte> signature = stackalloc byte[4];
                file.ReadExactly(signature);
                file.Position = 0;
                inputArchive = (file, signature.SequenceEqual("PK\u0003\u0004"u8));
                archives.Add(source, inputArchive);
            }
            catch
            {
                file.Dispose();
                throw;
            }
        }

        if (inputArchive.Zip)
        {
            using var zip = new ZipArchive(inputArchive.File, ZipArchiveMode.Read, leaveOpen: true);
            var entry = zip.GetEntry(operation.Entry);
            if (entry is null || entry.Length != operation.Bytes)
                throw new InvalidDataException("Проверьте содержимое архива: " + operation.Source);
            using var input = entry.Open();
            Copy(input, destination, operation, progress);
            return;
        }

        var tar = Path.Combine(Environment.SystemDirectory, "tar.exe");
        if (!File.Exists(tar))
            throw new InvalidOperationException("Для распаковки архива обновите Windows до версии с tar.exe.");
        var start = new ProcessStartInfo(tar)
        {
            RedirectStandardOutput = true,
            RedirectStandardError = true,
            UseShellExecute = false,
            CreateNoWindow = true,
        };
        foreach (var argument in new[] { "-xOf", source, "--", operation.Entry })
            start.ArgumentList.Add(argument);
        using var process = Process.Start(start) ?? throw new InvalidOperationException("Не удалось открыть архив.");
        var errors = process.StandardError.ReadToEndAsync();
        try
        {
            Copy(process.StandardOutput.BaseStream, destination, operation, progress);
            process.WaitForExit();
            if (process.ExitCode != 0)
                throw new InvalidDataException("Не удалось прочитать файл из архива " + operation.Source + ": " +
                    errors.GetAwaiter().GetResult().Trim());
        }
        finally
        {
            if (!process.HasExited)
            {
                process.Kill();
                process.WaitForExit();
            }
        }
    }

    private static void Copy(Stream input, string destination, Operation operation, Action<long>? progress)
    {
        using (var output = new FileStream(destination, FileMode.CreateNew, FileAccess.Write, FileShare.None))
        {
            var buffer = new byte[128 * 1024];
            long total = 0;
            int read;
            while ((read = input.Read(buffer)) != 0)
            {
                total += read;
                if (total > operation.Bytes) break;
                output.Write(buffer, 0, read);
                progress?.Invoke(total);
            }
            if (total != operation.Bytes)
                throw new InvalidDataException("Неверный размер файла сборки: " + operation.Path);
            output.Flush(flushToDisk: true);
        }
        if (!Matches(Hash(destination), operation.Sha256))
            throw new InvalidDataException("Неверная контрольная сумма файла: " + operation.Path);
    }

    public void Dispose()
    {
        foreach (var archive in archives.Values) archive.File.Dispose();
    }
}
