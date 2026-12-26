using System;
using System.Runtime.InteropServices;
using System.Text;

// The error box of the OBSE64 loader: found by its owner, its class and its title, answered as the player would. Used by Komp.CloseFailedStart. [NOT-TESTED]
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

    // A box with the one button OK takes the closing as that button.
    public static void Answer(IntPtr box) => PostMessage(box, Close, IntPtr.Zero, IntPtr.Zero);

    static string Read(Func<IntPtr, StringBuilder, int, int> read, IntPtr window)
    {
        var text = new StringBuilder(64);
        read(window, text, text.Capacity);
        return text.ToString();
    }
}
