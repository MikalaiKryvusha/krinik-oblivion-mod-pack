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
                    using(var current=Process.GetCurrentProcess())
                        foreach(var p in Process.GetProcessesByName(current.ProcessName))using(p){
                            if(p.Id!=current.Id && p.SessionId==current.SessionId && p.MainWindowHandle!=IntPtr.Zero){
                                ShowWindowAsync(p.MainWindowHandle,9);SetForegroundWindow(p.MainWindowHandle);break;
                            }
                        }
                    return;
                }
                bool english=Array.IndexOf(args,"--en")>=0;
                int index=Array.IndexOf(args,"--saved");
                if(index>=0 && index+1<args.Length && Path.IsPathRooted(args[index+1]) && Directory.Exists(args[index+1]))
                    saved=Path.GetFullPath(args[index+1]);
                var version=typeof(ManagerEntry).Assembly.GetName().Version.ToString(3);
                using(var form=new FeedbackWindow(dir==null?null:dir.FullName,saved,null,version,english)){
                    form.Shown+=(s,e)=>{form.TopMost=true;form.Activate();form.TopMost=false;};
                    Application.Run(form);
                }
            }
        }
    }
}
