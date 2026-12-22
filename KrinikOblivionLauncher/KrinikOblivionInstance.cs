// One interactive owner per Windows session. The installation lock remains independent.
// [TESTED: 2026-12-21 · komp159_instance.py and komp040_selfupdate.py on disposable processes]
using System;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using System.Windows.Forms;

sealed class LauncherInstance : IDisposable
{
    const string Name = @"Local\KrinikOblivionLauncher.Window";
    const string Pass = "KOMP_LAUNCHER_SUCCESSOR";
    readonly EventWaitHandle activate;
    RegisteredWaitHandle registration;
    static EventWaitHandle transfer;

    [DllImport("user32.dll")] static extern IntPtr GetLastActivePopup(IntPtr hwnd);
    [DllImport("user32.dll")] static extern bool SetForegroundWindow(IntPtr hwnd);

    LauncherInstance(EventWaitHandle signal) { activate = signal; }

    internal static LauncherInstance Enter()
    {
        string scope = Name;
        string state = Environment.GetEnvironmentVariable("KRINIK_LAUNCHER_STATE_DIR");
        if (KrinikOblivionLauncher.Dry)
            scope += ".test." + Komp.HashBytes(Encoding.UTF8.GetBytes(state ?? ""));
        var signal = new EventWaitHandle(false, EventResetMode.AutoReset, scope, out bool first);
        string pass = Environment.GetEnvironmentVariable(Pass);
        Environment.SetEnvironmentVariable(Pass, null);
        if (first) return new LauncherInstance(signal);
        // Only a child launched explicitly by the current updater receives this one-use permit.
        if (Guid.TryParseExact(pass, "N", out _) && EventWaitHandle.TryOpenExisting(Name + "." + pass, out var permit))
            using (permit) if (permit.WaitOne(0)) return new LauncherInstance(signal);
        using (signal) signal.Set();
        return null;
    }

    internal static Process StartSuccessor(ProcessStartInfo start)
    {
        string pass = Guid.NewGuid().ToString("N");
        var permit = new EventWaitHandle(true, EventResetMode.AutoReset, Name + "." + pass);
        Interlocked.Exchange(ref transfer, permit)?.Dispose();
        start.EnvironmentVariables[Pass] = pass;
        return Process.Start(start);
    }

    internal void Run(Form form)
    {
        form.Shown += (s,e) => registration = ThreadPool.RegisterWaitForSingleObject(activate, (_, timedOut) =>
        {
            try
            {
                form.BeginInvoke((Action)(() =>
                {
                    if (form.IsDisposed || !form.IsHandleCreated) return;
                    if (form.WindowState == FormWindowState.Minimized) form.WindowState = FormWindowState.Normal;
                    SetForegroundWindow(GetLastActivePopup(form.Handle));
                }));
            }
            catch (InvalidOperationException) { } // The form closed between the signal and dispatch.
        }, null, Timeout.Infinite, false);
        Application.Run(form);
    }

    public void Dispose()
    {
        registration?.Unregister(null);
        activate.Dispose();
        Interlocked.Exchange(ref transfer, null)?.Dispose();
    }
}
