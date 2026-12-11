using System;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Threading.Tasks;
using System.Windows.Forms;

namespace Krinik.Feedback
{
    internal sealed class FeedbackWindow : Form
    {
        readonly TextBox note = new TextBox { Multiline=true, ScrollBars=ScrollBars.Vertical, Dock=DockStyle.Fill, MaxLength=8000 };
        readonly TextBox preview = new TextBox { Multiline=true, ReadOnly=true, ScrollBars=ScrollBars.Both, WordWrap=false, Dock=DockStyle.Fill };
        readonly ComboBox entries = new ComboBox { DropDownStyle=ComboBoxStyle.DropDownList, Dock=DockStyle.Fill };
        FeedbackReport report = new FeedbackReport();
        readonly bool en;
        readonly string game, saved, launcherLog, version;
        string T(string ru,string english){return en?english:ru;}
        public FeedbackWindow(string gameRoot,string savedDir,string log,string build,bool english,float visualScale=1f)
        {
            en=english;game=gameRoot;saved=savedDir;launcherLog=log;version=build;
            SuspendLayout();
            AutoScaleDimensions=new SizeF(96,96);
            AutoScaleMode=AutoScaleMode.Dpi;
            Text=T("Отзыв о сборке","Pack feedback")+" — Krinik Oblivion";
            Font=new Font("Segoe UI",11f*visualScale);MinimumSize=new Size(660,460);ClientSize=new Size(800,540);
            StartPosition=FormStartPosition.CenterScreen;
            BackColor=Color.FromArgb(245,239,222);ForeColor=Color.FromArgb(48,38,28);
            var body=new TableLayoutPanel{Dock=DockStyle.Fill,Padding=new Padding(20),ColumnCount=1,RowCount=7};
            body.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,100));
            foreach(var size in new[]{-1f,26f,-1f,-1f,74f,-1f,-1f})
                body.RowStyles.Add(size<0?new RowStyle(SizeType.AutoSize):new RowStyle(SizeType.Percent,size));
            Controls.Add(body);
            body.Controls.Add(new Label{Text=T("Ваш отзыв. Что произошло и как это повторить?","Your feedback. What happened, and how can we reproduce it?"),AutoSize=true},0,0);
            body.Controls.Add(note,0,1);
            var collect=Button(T("Собрать журналы","Collect logs"));
            body.Controls.Add(collect,0,2);body.Controls.Add(entries,0,3);body.Controls.Add(preview,0,4);
            var status=new Label{AutoSize=true,MaximumSize=new Size(700,0),Visible=false};
            status.TextChanged+=(a,b)=>{status.Visible=status.Text.Length>0;};
            body.Controls.Add(status,0,5);
            var bar=new FlowLayoutPanel{Dock=DockStyle.Fill,AutoSize=true,AutoSizeMode=AutoSizeMode.GrowAndShrink};
            var save=Button(T("Сохранить ZIP…","Save ZIP…"));var show=Button(T("Показать ZIP","Show ZIP"));show.Enabled=false;
            var mail=Button(T("Написать письмо","Compose email"));var issue=Button("GitHub Issues");
            string savedFile="";
            bar.Controls.AddRange(new Control[]{save,show,mail,issue});body.Controls.Add(bar,0,6);
            note.TextChanged+=(a,b)=>{savedFile="";show.Enabled=false;};
            entries.SelectedIndexChanged+=(a,b)=>{var name=entries.SelectedItem as string;if(name!=null)preview.Text=report.Files[name];};
            collect.Click+=async (a,b)=>{
                savedFile="";show.Enabled=false;
                collect.Enabled=false;save.Enabled=false;
                try {
                    var result=await Task.Run(()=>FeedbackReport.Collect(game,saved,launcherLog,version));
                    if(IsDisposed)return;report=result;entries.Items.Clear();foreach(var key in report.Files.Keys)entries.Items.Add(key);
                    entries.SelectedItem="summary.txt";status.Text=T("Выберите файл для просмотра. В ZIP войдут эти файлы и текст вашего отзыва.","Select a file to preview it. The ZIP will contain these files and your feedback.");
                }catch(Exception e){if(!IsDisposed)status.Text=e.Message;}
                finally{if(!IsDisposed){collect.Enabled=true;save.Enabled=true;}}
            };
            save.Click+=(a,b)=>{
                savedFile="";show.Enabled=false;
                if(report.Files.Count==0 && String.IsNullOrWhiteSpace(note.Text)){status.Text=T("Напишите отзыв или соберите журналы.","Write a note or collect logs first.");return;}
                using(var dialog=new SaveFileDialog{Filter="ZIP (*.zip)|*.zip",DefaultExt="zip",AddExtension=true,
                    FileName="KOMP-feedback-"+DateTime.Now.ToString("yyyyMMdd-HHmmss")+".zip",
                    InitialDirectory=Directory.Exists(game)?game:Environment.CurrentDirectory}){
                    if(dialog.ShowDialog(this)!=DialogResult.OK)return;
                    try{report.Save(dialog.FileName,note.Text);savedFile=dialog.FileName;show.Enabled=true;status.Text=T("ZIP сохранён. Приложите его к письму или сообщению на GitHub.","ZIP saved. Attach it to your email or GitHub issue.");}
                    catch(Exception e){status.Text=e.Message;}
                }
            };
            show.Click+=(a,b)=>{if(File.Exists(savedFile))try{Process.Start("explorer.exe","/select,\""+savedFile+"\"");}
                catch(System.ComponentModel.Win32Exception e){status.Text=e.Message;}};
            mail.Click+=(a,b)=>{
                var draft=note.Text.Length<=1000?note.Text:T("Полный текст отзыва приложен в ZIP.","The full feedback text is in the attached ZIP.");
                Open("mailto:kotkrinik@yandex.ru?subject="+Uri.EscapeDataString("Krinik Oblivion Mod Pack "+version)+
                    "&body="+Uri.EscapeDataString(draft),status);
            };
            issue.Click+=(a,b)=>Open("https://github.com/MikalaiKryvusha/krinik-oblivion-mod-pack/issues/new",status);
            if(visualScale!=1f)Scale(new SizeF(visualScale,visualScale));
            ResumeLayout(true);
        }
        static Button Button(string text){return new Button{Text=text,AutoSize=true,AutoSizeMode=AutoSizeMode.GrowAndShrink,
            Padding=new Padding(8,3,8,3),UseVisualStyleBackColor=true,Margin=new Padding(2,5,8,5)};}
        void Open(string address,Label status){
            try{Process.Start(new ProcessStartInfo(address){UseShellExecute=true});}
            catch(System.ComponentModel.Win32Exception){status.Text=T("Откройте GitHub Issues в браузере или напишите на kotkrinik@yandex.ru.","Open GitHub Issues in your browser or email kotkrinik@yandex.ru.");}
        }
    }
}
