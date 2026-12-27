using System;
using System.Collections.Generic;
using Kiln;
using WorstMap;
using FindModControls;

class TestScreen
{
    static object Scope(KeyBinding row) => typeof(KeyBinding).GetField("Scope",
        System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.NonPublic)!.GetValue(row)!;
    static bool Excluded(KeyBinding a, KeyBinding b) =>
        (bool)Scope(a).GetType().GetMethod("Excludes")!.Invoke(Scope(a), new[]{Scope(b)})!;
    static void Main(string[] args)
    {
        var map = args.Length == 0 ? null : new MapControls.ShortcutContexts();
        map?.Update(3, new List<KeyBinding?>());
        var find = KeyBindings.Register("find.Search", "Shift+F", null, "Search off map", "Find");
        Companion.SetSearchContext(find);
        var screen = (KeyContext)AppDomain.CurrentDomain.GetData("Greeneye.Kiln.Screen.v1")!;
        if (find.Consume || screen.Active != (map == null ? "play" : "map")) throw new Exception("Screen reset");
        map ??= new MapControls.ShortcutContexts();
        var search = map.Register("FindOnMap", "Shift+F", "Search the world map")!;
        var play = map.Register("Glow", "Shift+F", "Same-screen conflict")!;
        if (!Excluded(find, search) || Excluded(find, play)) throw new Exception("Incorrect conflict");
        map.Update(3, new List<KeyBinding?>());
        if (screen.Active != "map") throw new Exception("Map did not take ownership");
        map.ReleaseScreen();
        if (screen.Active != "play") throw new Exception("Play not restored");
        Console.WriteLine("PASS Find and TWMM, map first=" + (args.Length != 0));
    }
}
