// Сведения о сборке и лаунчере Krinik Oblivion Mod Pack 0.4.0 (план 84). У Conan этот файл пишет build-docs.py из modpack.json и author_links.txt;
// у KOMP генератора пока нет — файл правится руками вместе с номером выпуска. Адреса автора — те же, что в окне «О сборке» KOMP (кадр KUIPS
// stronghold-about). GuidePdf — имя руководства уточняется в плане 82 (тексты). [NOT-TESTED]
[assembly: System.Reflection.AssemblyVersion(BuildInfo.LauncherVersion + ".0")]
[assembly: System.Reflection.AssemblyFileVersion(BuildInfo.LauncherVersion + ".0")]
[assembly: System.Reflection.AssemblyInformationalVersion(BuildInfo.LauncherVersion)]
[assembly: System.Reflection.AssemblyTitle("Krinik Oblivion Launcher")]
[assembly: System.Reflection.AssemblyProduct("Krinik Oblivion Mod Pack")]
static class BuildInfo
{
    public const string PackVersion = "0.4.0";
    public const string LauncherVersion = "0.4.0";
    public const string GameVersion = "1.512.105.0";
    public const string GameNotes = "https://github.com/MikalaiKryvusha/krinik-oblivion-mod-pack/releases";
    public const string FeedRepo = "MikalaiKryvusha/krinik-oblivion-mod-pack";
    public const string UninstallCmd = "";
    public const string GuidePdf = "Krinik_Oblivion_Mod_Pack_guide.pdf";
    public const string Separator = ": ";
    public sealed class Link { public readonly string Text, Label, Url; public Link(string t, string l, string u) { Text = t; Label = l; Url = u; } }
    public static readonly Link[] AuthorLinks =
    {
        new Link("Почта", "kotkrinik@yandex.ru", "mailto:kotkrinik@yandex.ru"),
        new Link("Репозиторий проекта", "github.com/MikalaiKryvusha/krinik-oblivion-mod-pack", "https://github.com/MikalaiKryvusha/krinik-oblivion-mod-pack"),
        new Link("GitHub автора", "github.com/MikalaiKryvusha", "https://github.com/MikalaiKryvusha")
    };
}
