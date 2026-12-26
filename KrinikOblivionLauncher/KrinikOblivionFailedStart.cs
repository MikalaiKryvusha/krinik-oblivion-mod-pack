using System;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Text;

// What a start by the OBSE64 loader leaves behind. A failed one shows a box, found by its owner, its class and its title and answered as the player
// would. One that hangs has no window at all, it is known by the game the loader still holds. Used by Komp.CloseFailedStart and Komp.StartHeld.
// [TESTED: 2026-12-26 · KUMM komp060_failed_start.py]
static class FailedStart
{
    // The loader ends the game behind the box and itself at once, the time is for a machine under load.
    public const int Patience = 5000;
    const string Title = "OBSE64 Loader", DialogClass = "#32770";
    const uint Close = 0x0010;

    delegate bool Visit(IntPtr window, IntPtr data);
    [DllImport("user32.dll")] static extern bool EnumWindows(Visit visit, IntPtr data);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr window, out int process);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetClassName(IntPtr window, StringBuilder name, int max);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetWindowText(IntPtr window, StringBuilder text, int max);
    [DllImport("user32.dll")] static extern bool PostMessage(IntPtr window, uint message, IntPtr w, IntPtr l);
    [DllImport("ntdll.dll")] static extern int NtQueryInformationProcess(IntPtr process, int kind, [Out] IntPtr[] data, int size, IntPtr got);

    // The number of the process that made this one, 0 when Windows does not tell. The sixth field of PROCESS_BASIC_INFORMATION.
    public static int Parent(Process process)
    {
        var handle = Komp.OpenProcess(Komp.LookOnly, false, process.Id);
        if (handle == IntPtr.Zero) return 0;
        try
        {
            var basic = new IntPtr[6];
            return NtQueryInformationProcess(handle, 0, basic, basic.Length * IntPtr.Size, IntPtr.Zero) == 0 ? (int)basic[5].ToInt64() : 0;
        }
        finally { Komp.CloseHandle(handle); }
    }

    // The loader makes the game with its main thread suspended and lets it go as its last act (main.cpp of 0.2.2, CREATE_SUSPENDED and ResumeThread).
    // Windows lists the threads of a process in the order they were made. Until then not one line of the game has run, no save can be lost.
    public static bool Held(Process game)
    {
        game.Refresh();
        if (game.HasExited || game.Threads.Count == 0) return false;
        var main = game.Threads[0];
        return main.ThreadState == System.Diagnostics.ThreadState.Wait && main.WaitReason == ThreadWaitReason.Suspended;
    }

    public static IntPtr Box(int process)
    {
        var found = IntPtr.Zero;
        EnumWindows((window, _) =>
        {
            GetWindowThreadProcessId(window, out int owner);
            if (owner != process || Read(GetClassName, window) != DialogClass || Read(GetWindowText, window) != Title) return true;
            found = window;
            return false;
        }, IntPtr.Zero);
        return found;
    }

    // The text of the box, the one child of the class Static that has words. The other one holds the sign.
    public static string Words(IntPtr box)
    {
        for (var part = IntPtr.Zero; (part = FindWindowEx(box, part, "Static", null)) != IntPtr.Zero;)
        {
            var text = new StringBuilder(2048);
            SendMessageTimeout(part, 0x000D, new IntPtr(text.Capacity), text, 2, 1000, IntPtr.Zero);   // WM_GETTEXT, SMTO_ABORTIFHUNG
            if (text.Length > 0) return text.ToString().Trim();
        }
        return "";
    }
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern IntPtr FindWindowEx(IntPtr parent, IntPtr after, string name, string title);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    static extern IntPtr SendMessageTimeout(IntPtr window, uint message, IntPtr w, StringBuilder l, uint how, uint ms, IntPtr answer);

    // A box with the one button OK takes the closing as that button.
    public static void Answer(IntPtr box) => PostMessage(box, Close, IntPtr.Zero, IntPtr.Zero);

    static string Read(Func<IntPtr, StringBuilder, int, int> read, IntPtr window)
    {
        var text = new StringBuilder(64);
        read(window, text, text.Capacity);
        return text.ToString();
    }
}
