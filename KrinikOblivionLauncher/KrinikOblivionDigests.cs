using System;
using System.Collections.Generic;
using System.IO;

// What the launcher has read once it does not read again. The installer asks for the digest of the same file before, between and after its steps: an
// update of one file of 4 KB read the pack 3.4 times, a removal nine times (KUMM testcases/tools/komp_arch045.py, D6).
// A body on the disk is the same as long as its number on the volume, its size and its time of writing are. A renamed file and a second name of the
// body keep all of it, a file that somebody has written or put in its place does not. The launch goes by size and time of writing as well.
// «Проверить» does not ask here, it reads every file (Feed.Sha256), and what it has read is known afterwards.
// Work: one opening of the file and one entry of about 200 bytes for each body. The memory ends with the process.
static class Digests
{
    static readonly Dictionary<(uint Volume, ulong Index, long Size, long Written), string> known =
        new Dictionary<(uint, ulong, long, long), string>();

    // null: nobody has read this body yet. The file is opened as for a reading, so a file another program is writing is refused as before.
    public static string Of(string file)
    {
        using (var fs = new FileStream(file, FileMode.Open, FileAccess.Read, FileShare.Read, 1))
        {
            if (!Delta.Mark(fs.SafeFileHandle, out var mark)) return null;
            lock (known) return known.TryGetValue(mark, out var digest) ? digest : null;
        }
    }

    // Called with the file still open, nobody can write it meanwhile.
    public static void Keep(FileStream open, string digest)
    {
        if (!Delta.Mark(open.SafeFileHandle, out var mark)) return;
        lock (known) known[mark] = digest;
    }
}
