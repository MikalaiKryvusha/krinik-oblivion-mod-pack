using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;
using System.Runtime.InteropServices;
using Microsoft.Win32.SafeHandles;
using System.Xml;

namespace Krinik.Feedback
{
    // Shared by the Windows launcher and the in-game manager's small framework executable.
    internal sealed class FeedbackReport
    {
        internal readonly SortedDictionary<string,string> Files = new SortedDictionary<string,string>(StringComparer.Ordinal);
        // Поставленная сборка из журнала раскладки (.komp\installation.json): вариант full|fixed, язык ru|en, версия; null — журнала нет.
        // Окно отзыва подставляет их в письмо (Николай 2026-12-12 01:15: «сразу подставляй нужные данные о клиенте и его сборке»).
        internal string Profile, Language, PackVersion;
        internal bool HasReceipt;
        // Only numeric release labels and the launcher's RC spellings may enter the draft.
        const string ReleaseLabel = @"[0-9]{1,10}\.[0-9]{1,10}(?:\.[0-9]{1,10})?(?:-(?i:RC)\.?[1-9][0-9]{0,9})?";
        const int TailBytes = 192 * 1024;
        static readonly Encoding Utf8 = new UTF8Encoding(false);
        [StructLayout(LayoutKind.Sequential, Pack=4)] struct FileInfoByHandle {
            public uint Attributes; public long Created,Accessed,Written;
            public uint Volume,SizeHigh,SizeLow,Links,IndexHigh,IndexLow;
        }
        [DllImport("kernel32.dll",SetLastError=true)]
        static extern bool GetFileInformationByHandle(SafeFileHandle h,out FileInfoByHandle info);
        static void CheckHandle(FileStream stream){
            FileInfoByHandle info;
            if(!GetFileInformationByHandle(stream.SafeFileHandle,out info)||info.Links!=1)
                throw new IOException("Unverified diagnostic file");
        }
        static void CheckPlain(string file)
        {
            for (var item = new FileInfo(file) as FileSystemInfo; item != null;
                 item = item is FileInfo ? ((FileInfo)item).Directory : ((DirectoryInfo)item).Parent)
                if ((item.Attributes & FileAttributes.ReparsePoint) != 0) throw new IOException("Linked path");
        }
        static string ReadTail(string file)
        {
            CheckPlain(file);
            using (var stream = new FileStream(file, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete))
            {
                CheckHandle(stream);
                var dropFirst = stream.Length > TailBytes;
                if (dropFirst) stream.Seek(-TailBytes, SeekOrigin.End);
                var buffer = new byte[Math.Min((long)TailBytes, stream.Length)];
                int count = 0, n;
                while (count < buffer.Length && (n=stream.Read(buffer,count,buffer.Length-count))>0) count+=n;
                using (var reader = new StreamReader(new MemoryStream(buffer,0,count), Utf8, true))
                {
                    if (dropFirst) reader.ReadLine();
                    return reader.ReadToEnd();
                }
            }
        }

        static string Clean(string text)
        {
            var output = new StringBuilder();
            using (var input = new StringReader(text))
            {
                while (input.Peek() >= 0)
                {
                    var line=input.ReadLine();
                    if(line==null)break;
                    if (line.Length > 4096 || line.IndexOf('\0') >= 0) continue;
                    if (Regex.IsMatch(line, @"(?i)authorization|bearer\s|password|token[\s""':=]|api[_-]?key|cookie|secret|machineid|loginid|epicaccountid|accountid|loginit:\s*(user|computer)|\.sav\b")) continue;
                    line=Regex.Replace(line, @"(?i)(?:[A-Z]:[\\/]|\\\\|file://|https?://).*", "<path>");
                    line=Regex.Replace(line, @"(?i)[\w.+-]+@[\w.-]+\.[\w-]+|\b7656119\d{10}\b|\b[0-9a-f]{8}-(?:[0-9a-f]{4}-){3}[0-9a-f]{12}\b", "<id>");
                    line=Regex.Replace(line, @"(?i)\b(?:[a-z0-9_-]+[\\/])?users[\\/][^\s\\/]+", "<profile>");
                    line=Regex.Replace(line, @"(?<![\d.])(?:\d{1,3}\.){3}\d{1,3}(?![\d.])", m=>{
                        if(Uri.CheckHostName(m.Value)!=UriHostNameType.IPv4)return m.Value;
                        var prefix=line.Substring(Math.Max(0,m.Index-24),Math.Min(24,m.Index));
                        return Regex.IsMatch(prefix,@"(?i)\b(version|build|runtime|driver|library)\s*[:=]?\s*$")?m.Value:"<address>";
                    });
                    line=Regex.Replace(line, @"(?i)(?<![0-9a-f:])(?:[0-9a-f]{0,4}:){2,}[0-9a-f:]{0,30}(?![0-9a-f:])",m=>{
                        return Uri.CheckHostName(m.Value)==UriHostNameType.IPv6?"<address>":m.Value;
                    });
                    foreach (var id in new[]{Environment.UserName,Environment.MachineName})
                        if (!String.IsNullOrEmpty(id)) line=Regex.Replace(line,@"(?i)(?<!\w)"+Regex.Escape(id)+@"(?!\w)","<local>");
                    output.AppendLine(line);
                }
            }
            return output.ToString();
        }

        // Older crashes say nothing about the pack of today.
        static bool Recent(FileSystemInfo item) { return item.LastWriteTimeUtc>DateTime.UtcNow.AddDays(-7); }

        static IEnumerable<string> Newest(string folder,string pattern)
        {
            try { return new DirectoryInfo(folder).GetFiles(pattern).Where(f => f.Length > 0 && Recent(f))
                    .OrderByDescending(f => f.LastWriteTimeUtc).Take(3).Select(f => f.FullName).ToArray(); }
            catch (IOException) { return new string[0]; }
            catch (UnauthorizedAccessException) { return new string[0]; }
        }

        internal static FeedbackReport Collect(string game,string saved,string launcherLog,string version)
        {
            var report = new FeedbackReport();
            var summary = new StringBuilder("Krinik Oblivion Mod Pack\r\n");
            summary.AppendLine("Reporter: "+version);
            summary.AppendLine("UTC: "+DateTime.UtcNow.ToString("u",CultureInfo.InvariantCulture));
            Action<string,string> add = (name,file) => {
                if (String.IsNullOrEmpty(file) || !File.Exists(file)) {summary.AppendLine(name+" not found");return;}
                try { report.Files[name]=Clean(ReadTail(file)); }
                catch (Exception e) { if (!(e is IOException || e is UnauthorizedAccessException)) throw;
                    summary.AppendLine(name+" unavailable"); }
            };
            if (!String.IsNullOrEmpty(game))
            {
                var win=Path.Combine(game,@"OblivionRemastered\Binaries\Win64");
                add("mods/ue4ss.log",Path.Combine(win,@"ue4ss\UE4SS.log"));
                add("mods/mainspring.log",Path.Combine(win,@"MSPR\logs\MSPR.log"));
                add("mods/perffix.log",Path.Combine(win,"OblivionPerfFix.log"));
                // A crash leaves its stack here and nowhere else, the logs above end before it (KUMM bug 307). The newest three of each writer.
                foreach (var crash in Newest(win,"OblivionPerfFix-crash*.txt").Concat(Newest(Path.Combine(win,@"MSPR\logs"),"crash-*.txt")))
                    add("crash/"+Path.GetFileName(crash),crash);
                add("mods/magicloader.log",Path.Combine(game,@"MagicLoader\Log.txt"));
                add("mods/nl-tag-remover.log",Path.Combine(win,@"OBSE\Plugins\NLTagRemover.log"));
                add("mods/faster-sleep-wait.log",Path.Combine(win,@"OBSE\Plugins\FasterSleepWait.log"));
                add("pack/launcher-game.log",Path.Combine(game,@".komp\launcher.log"));
                add("pack/plugins.txt",Path.Combine(game,@"OblivionRemastered\Content\Dev\ObvData\Data\Plugins.txt"));
                // A lost or damaged receipt has a copy beside it since launcher 0.6.0.
                foreach (var receipt in new[]{"installation.json","installation.copy.json"}.Select(name=>Path.Combine(game,".komp",name)))
                {
                    if (report.PackVersion!=null || !File.Exists(receipt)) continue;
                    report.HasReceipt = true;
                    // This journal can be large. Only three constrained scalar values enter the report.
                    try {
                        CheckPlain(receipt);
                        using(var f=new FileStream(receipt,FileMode.Open,FileAccess.Read,FileShare.ReadWrite | FileShare.Delete))
                        using(var r=new StreamReader(f)) {
                            CheckHandle(f);
                            var chars=new char[4096];var header=new string(chars,0,r.ReadBlock(chars,0,chars.Length));
                            foreach(var spec in new[]{new[]{"profile","full|fixed"}, new[]{"language","ru|en"},new[]{"version",ReleaseLabel}}){
                                var m=Regex.Match(header,"\""+spec[0]+"\"\\s*:\\s*\"("+spec[1]+")\"");
                                if(!m.Success)continue;
                                summary.AppendLine(spec[0]+": "+m.Groups[1].Value);
                                if(spec[0]=="profile")report.Profile=m.Groups[1].Value;
                                else if(spec[0]=="language")report.Language=m.Groups[1].Value;
                                else report.PackVersion=m.Groups[1].Value;
                            }
                        }
                    } catch(IOException){summary.AppendLine("Installation receipt unavailable");}
                      catch(UnauthorizedAccessException){summary.AppendLine("Installation receipt unavailable");}
                }
            }
            add("pack/launcher.log",launcherLog);
            if (!String.IsNullOrEmpty(saved))
            {
                add("game/oblivion.log",Path.Combine(saved,@"Logs\OblivionRemastered.log"));
                add("game/cef3.log",Path.Combine(saved,@"Logs\cef3.log"));
                // OBSE 64 пишет журналы в «My Games\Oblivion Remastered\OBSE\Logs\*.txt» (стенд 2026-12-12 01:16: прежние пути «OBSE\obse64.log» пусты).
                add("game/obse64.log",Path.Combine(saved,@"..\OBSE\Logs\obse64.txt"));
                add("game/obse64-loader.log",Path.Combine(saved,@"..\OBSE\Logs\obse64_loader.txt"));
                var crashes=Path.Combine(saved,"Crashes");
                try {
                    if(Directory.Exists(crashes)){
                        CheckPlain(crashes);
                        int index=0;
                        foreach(var d in new DirectoryInfo(crashes).EnumerateDirectories("UECC-*")
                            .Where(x=>(x.Attributes & FileAttributes.ReparsePoint)==0 && Recent(x)).OrderByDescending(x=>x.LastWriteTimeUtc)){
                            if(index==3)break;
                            var file=Path.Combine(d.FullName,"CrashContext.runtime-xml");
                            try {
                                if(!File.Exists(file))continue;
                                CheckPlain(file);
                                if(new FileInfo(file).Length>TailBytes)continue;
                                var doc=new XmlDocument();doc.XmlResolver=null;
                                using(var r=XmlReader.Create(new StringReader(ReadTail(file)),new XmlReaderSettings{DtdProcessing=DtdProcessing.Prohibit,XmlResolver=null}))
                                    doc.Load(r);
                                var details=new StringBuilder();
                                foreach(var field in new[]{"CrashType","ErrorMessage","EngineVersion","BuildConfiguration"}){
                                    var node=doc.SelectSingleNode("//RuntimeProperties/"+field);
                                    if(node!=null)details.AppendLine(field+": "+node.InnerText);
                                }
                                if(details.Length>0)report.Files["crashes/"+(++index)+".txt"]=Clean(details.ToString());
                            } catch(Exception e){if(!(e is XmlException || e is IOException || e is UnauthorizedAccessException))throw;
                                summary.AppendLine("Unreadable crash description");}
                        }
                    }
                } catch(IOException){summary.AppendLine("Crash history unavailable");}
                  catch(UnauthorizedAccessException){summary.AppendLine("Crash history unavailable");}
            }
            summary.AppendLine("Available diagnostic files: "+report.Files.Count);
            report.Files.Add("summary.txt",summary.ToString());
            return report;
        }

        internal void Save(string path,string comment)
        {
            var contents=new SortedDictionary<string,string>(Files,StringComparer.Ordinal);
            if(!String.IsNullOrWhiteSpace(comment)) contents["feedback.txt"]=comment;
            var parent=new FileInfo(path).Directory;
            if(parent==null)throw new IOException("Missing report directory");
            var temporary=Path.Combine(parent.FullName,Guid.NewGuid().ToString("N")+".tmp");
            try{
                using(var f=new FileStream(temporary,FileMode.CreateNew,FileAccess.Write))
                using(var zip=new ZipArchive(f,ZipArchiveMode.Create))
                    foreach(var pair in contents)
                        using(var w=new StreamWriter(zip.CreateEntry(pair.Key).Open(),Utf8)) w.Write(pair.Value);
                using(var zip=ZipFile.OpenRead(temporary)){
                    if(zip.Entries.Count!=contents.Count)throw new InvalidDataException("Archive incomplete");
                    foreach(var entry in zip.Entries)
                        using(var r=new StreamReader(entry.Open(),Utf8)) {
                            string actual = r.ReadToEnd();
                            if(!contents.ContainsKey(entry.FullName)||actual!=contents[entry.FullName])
                                throw new InvalidDataException("Archive verification failed");
                            if(entry.FullName!="feedback.txt" && Regex.IsMatch(actual,
                                @"(?i)\b7656119\d{10}\b|\b[a-z]:[\\/]|[\w.+-]+@[\w-]+\.[\w.-]+|(?:machineid|loginid|epicaccountid)\s*="))
                                throw new InvalidDataException("Diagnostic archive did not pass the privacy check");
                        }
                }
                File.Move(temporary,path);
            }finally{if(File.Exists(temporary))File.Delete(temporary);}
        }
    }
}
