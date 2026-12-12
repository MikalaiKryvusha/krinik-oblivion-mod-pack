using System;
using System.IO;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Windows.Forms;

namespace Krinik.Feedback
{
    internal static class ManagerEntry
    {
        [DllImport("user32.dll")] static extern bool SetForegroundWindow(IntPtr window);
        [DllImport("user32.dll")] static extern bool ShowWindowAsync(IntPtr window, int command);
        [DllImport("user32.dll")] static extern bool EnumWindows(WindowCallback callback, IntPtr param);
        [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr window, out int pid);
        [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr window);
        delegate bool WindowCallback(IntPtr window, IntPtr param);

        // Owned dialogs have no Process.MainWindowHandle. Wait briefly for a simultaneous first launch.
        static void ActivateExisting(bool waitForClose)
        {
            using (var current = Process.GetCurrentProcess())
            for (int attempt = 0; attempt < 20; ++attempt)
            {
                foreach (var other in Process.GetProcessesByName(current.ProcessName))
                using (other)
                {
                    if (other.Id == current.Id || other.HasExited || other.SessionId != current.SessionId) continue;
                    IntPtr found = IntPtr.Zero;
                    EnumWindows(delegate(IntPtr window, IntPtr unused) {
                        int pid;
                        GetWindowThreadProcessId(window, out pid);
                        if (pid != other.Id || !IsWindowVisible(window)) return true;
                        found = window;
                        return false;
                    }, IntPtr.Zero);
                    if (found == IntPtr.Zero) continue;
                    ShowWindowAsync(found, 9);
                    SetForegroundWindow(found);
                    if (waitForClose) other.WaitForExit();
                    return;
                }
                System.Threading.Thread.Sleep(50);
            }
        }

        sealed class Owner : IWin32Window
        {
            public IntPtr Handle { get; set; }
        }

        [STAThread] static void Main(string[] args)
        {
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            var dir=new DirectoryInfo(AppDomain.CurrentDomain.BaseDirectory);
            while(dir!=null && !File.Exists(Path.Combine(dir.FullName,"OblivionRemastered.exe")))dir=dir.Parent;
            var saved=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments),@"My Games\Oblivion Remastered\Saved");
            bool created;
            using(var guard=new System.Threading.Mutex(false,"Local\\KrinikOblivionFeedback",out created)){
                if(!created){
                    ActivateExisting(Array.IndexOf(args, "--launcher") >= 0);
                    return;
                }
                bool english=Array.IndexOf(args,"--en")>=0;
                int index=Array.IndexOf(args,"--saved");
                if(index>=0 && index+1<args.Length && Path.IsPathRooted(args[index+1]) && Directory.Exists(args[index+1]))
                    saved=Path.GetFullPath(args[index+1]);
                var version=typeof(ManagerEntry).Assembly.GetName().Version.ToString(3);
                if (Array.IndexOf(args, "--launcher") >= 0)
                {
                    long handle;
                    float zoom;
                    if (!long.TryParse(Environment.GetEnvironmentVariable("KOMP_FEEDBACK_OWNER"), out handle) ||
                        !float.TryParse(Environment.GetEnvironmentVariable("KOMP_FEEDBACK_ZOOM"), System.Globalization.NumberStyles.Float,
                                        System.Globalization.CultureInfo.InvariantCulture, out zoom) || !(zoom > 0 && zoom <= 8)) return;
                    using (var dialog = new FeedbackWindow(Environment.GetEnvironmentVariable("KOMP_FEEDBACK_GAME"), saved,
                        Path.Combine(Path.GetTempPath(), "KrinikOblivionLauncher.log"), version, english, zoom,
                        Environment.GetEnvironmentVariable("KOMP_FEEDBACK_VERSION")))
                        dialog.ShowDialog(new Owner { Handle = new IntPtr(handle) });
                    return;
                }
                using(var form=new FeedbackWindow(dir==null?null:dir.FullName,saved,null,version,english)){
                    form.Shown+=(s,e)=>{form.TopMost=true;form.Activate();form.TopMost=false;};
                    Application.Run(form);
                }
            }
        }
    }
}
