using System;
using System.IO;
using System.Linq;
using System.Collections;
// Intentionally inert test executable. No game libraries are loaded.
static class Dummy {
    static int Main(string[] args) {
        if(Path.GetFileName(Environment.GetCommandLineArgs()[0]).StartsWith("Ghoulies HD")) {
            if(!File.Exists("fixture.tag"))return 98;
            File.WriteAllLines("hd.args",args);return 0;
        }
        if(!File.Exists(@"..\..\fixture.tag")||args.Length!=3)return 99;
        string menu=Environment.GetEnvironmentVariable("GH_MENU_SETTINGS");
        if(!String.Equals(menu,Path.GetFullPath(@"..\..\in-game-settings.txt"),StringComparison.OrdinalIgnoreCase))return 97;
        File.WriteAllLines("dummy.args",args.Concat(new[]{"cwd="+Environment.CurrentDirectory}).Concat(
            Environment.GetEnvironmentVariables().Cast<DictionaryEntry>().Where(x=>x.Key.ToString().StartsWith("GH_")).Select(x=>x.Key+"="+x.Value)));
        File.WriteAllText(menu,"Volume=56\nRayBounce=30\nRayShadows=1\nRoomEcho=67\n");
        Console.WriteLine("dummy stdout");Console.Error.WriteLine("dummy stderr");
        return 6;
    }
}
