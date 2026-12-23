// makemod — generates a minimal valid Kenshi .mod file so our plugin's mod folder
// appears in Kenshi's mod list (required for RE_Kenshi's plugin loader to find
// RE_Kenshi.json). Uses OpenConstructionSet, the community library for Kenshi's
// binary mod format.
//
// Usage:
//   dotnet run -- dump            reflection-dump the relevant OCS types
//   dotnet run -- make <out.mod>  write a minimal empty mod
//   dotnet run -- chars <file.base|.mod> <word...>   list CHARACTER templates whose name holds a word, with their clothing lists
//   dotnet run -- clothmiss <out.mod> [gamedata.base] TEST ONLY: 4 bandit/drifter templates each get one clothing entry naming a missing record
//   dotnet run -- longid <out.mod> [gamedata.base] [shirt name] TEST ONLY: three new copies of a plain-game shirt under ids of 60, 130 and 300 characters

using System.Reflection;

if (args.Length == 0) { Console.WriteLine("usage: dump | make <out.mod> | chars <file> <word...> | clothmiss <out.mod> [gamedata.base] | longid <out.mod> [gamedata.base] [shirt name]"); return; }

var ocs = AppDomain.CurrentDomain.GetAssemblies()
    .Concat(new[] { Assembly.Load("OpenConstructionSet") })
    .First(a => a.GetName().Name == "OpenConstructionSet");

if (args[0] == "dump")
{
    foreach (var t in ocs.GetExportedTypes().OrderBy(t => t.FullName))
    {
        if (!t.FullName!.Contains("Mod") && !t.FullName.Contains("Data")) continue;
        Console.WriteLine($"\n=== {t.FullName} ===");
        foreach (var c in t.GetConstructors())
            Console.WriteLine("  ctor(" + string.Join(", ", c.GetParameters().Select(p => $"{p.ParameterType.Name} {p.Name}")) + ")");
        foreach (var p in t.GetProperties())
            Console.WriteLine($"  prop {p.PropertyType.Name} {p.Name}{(p.CanWrite ? " {set}" : "")}");
        foreach (var m in t.GetMethods(BindingFlags.Public | BindingFlags.Instance | BindingFlags.DeclaredOnly))
            if (!m.IsSpecialName) Console.WriteLine($"  method {m.ReturnType.Name} {m.Name}(" + string.Join(", ", m.GetParameters().Select(p => p.ParameterType.Name)) + ")");
    }
    return;
}

// list CHARACTER templates in a data file (.base or .mod) whose name holds a word, with their 'clothing' lists
if (args[0] == "chars" && args.Length > 2)
{
    var d = await new OpenConstructionSet.Mods.ModFile(args[1]).ReadDataAsync();
    Console.WriteLine("ItemChangeType: " + string.Join(", ", Enum.GetValues<OpenConstructionSet.Data.ItemChangeType>().Select(v => $"{v}={(int)v}")));
    foreach (var it in d.Items.Where(i => i.Type == OpenConstructionSet.Data.ItemType.Character
                                          && args.Skip(2).Any(w => i.Name.Contains(w, StringComparison.OrdinalIgnoreCase))))
    {
        var cl = it.ReferenceCategories.FirstOrDefault(c => c.Name == "clothing");
        Console.WriteLine($"{it.StringId} id={it.Id} '{it.Name}' {it.ChangeType} clothing=" +
            (cl == null ? "-" : string.Join(" ", cl.References.Select(r => $"[{r.TargetId} {r.Value0},{r.Value1},{r.Value2}]"))));
    }
    return;
}

// TEST ONLY: a mod whose chosen plain-game CHARACTER templates each get ONE extra 'clothing' entry naming a record that exists nowhere,
// with a non-zero first number and a positive second (the values the engine's clothing pick 0x580390 looks up, and the clothing sweep clears)
if (args[0] == "clothmiss" && args.Length > 1)
{
    var outPath = args[1];
    var basePath = args.Length > 2 ? args[2] : @"C:\Program Files (x86)\Steam\steamapps\common\Kenshi\data\gamedata.base";
    const string missing = "swtest-clothmiss-missing-1";
    const int v0 = 1, v1 = 100, v2 = 0;
    string[] templates = { "510-gamedata.base", "1304-gamedata.base", "1303-gamedata.base", "2205-gamedata.base" };   // Dust bandit, Hungry bandit, Hungry bandit leader, Drifter
    var src = await new OpenConstructionSet.Mods.ModFile(basePath).ReadDataAsync();
    var items = new List<OpenConstructionSet.Data.Item>();
    foreach (var sid in templates)
    {
        var b = src.Items.Single(i => i.StringId == sid && i.Type == OpenConstructionSet.Data.ItemType.Character);
        if (src.Items.Any(i => i.StringId == missing)) throw new Exception("the missing id exists in the base");
        var cat = new OpenConstructionSet.Data.ReferenceCategory("clothing");
        cat.References.Add(new OpenConstructionSet.Data.Reference(missing, v0, v1, v2));
        items.Add(new OpenConstructionSet.Data.Item(b.Type, b.Id, b.Name, b.StringId, OpenConstructionSet.Data.ItemChangeType.Changed,
            new Dictionary<string, object>(), new[] { cat }, Array.Empty<OpenConstructionSet.Data.Instance>()));
        Console.WriteLine($"changed {b.StringId} '{b.Name}' (+ clothing [{missing} {v0},{v1},{v2}])");
    }
    var header = new OpenConstructionSet.Data.Header(1, "swtest",
        "TEST ONLY - a clothing entry naming a missing item, for the clothing sweep's run; never for players.");
    var data = new OpenConstructionSet.Mods.ModFileData(header, 0, items, Activator.CreateInstance<OpenConstructionSet.Mods.ModInfoData>());
    await new OpenConstructionSet.Mods.ModFile(outPath).WriteDataAsync(data);
    Console.WriteLine($"wrote {outPath} ({new FileInfo(outPath).Length} bytes)");
    return;
}

// TEST ONLY (T-1579): a mod with three NEW items, each a copy of one plain-game shirt (its values and reference lists) under a
// game-data id of exactly 60, 130 and 300 characters - two inside the 255 characters the mod carries between games, one past it
if (args[0] == "longid" && args.Length > 1)
{
    var outPath = args[1];
    var basePath = args.Length > 2 ? args[2] : @"C:\Program Files (x86)\Steam\steamapps\common\Kenshi\data\gamedata.base";
    var shirtName = args.Length > 3 ? args[3] : "Rag Shirt";
    var src = await new OpenConstructionSet.Mods.ModFile(basePath).ReadDataAsync();
    var shirts = src.Items.Where(i => i.Type == OpenConstructionSet.Data.ItemType.Armour && i.Name == shirtName).ToList();
    if (shirts.Count != 1)
    {
        Console.WriteLine($"'{shirtName}': {shirts.Count} armour records by that name; shirts in the base:");
        foreach (var s in src.Items.Where(i => i.Type == OpenConstructionSet.Data.ItemType.Armour && i.Name.Contains("Shirt", StringComparison.OrdinalIgnoreCase)))
            Console.WriteLine($"  {s.StringId} '{s.Name}'");
        Environment.Exit(1);
    }
    var b = shirts[0];
    int[] lengths = { 60, 130, 300 };
    var items = new List<OpenConstructionSet.Data.Item>();
    for (int k = 0; k < lengths.Length; ++k)
    {
        var prefix = $"swtest-longid-{lengths[k]:D3}-";
        var sid = prefix + new string('x', lengths[k] - prefix.Length);
        if (src.Items.Any(i => i.StringId == sid)) throw new Exception("the id exists in the base: " + sid);
        var values = new Dictionary<string, object>();
        foreach (var kv in b.Values) values[kv.Key] = kv.Value;
        var cats = b.ReferenceCategories.Select(c => new OpenConstructionSet.Data.ReferenceCategory(c)).ToList();
        items.Add(new OpenConstructionSet.Data.Item(b.Type, k + 1, $"Long id shirt {lengths[k]}", sid, OpenConstructionSet.Data.ItemChangeType.New,
            values, cats, Array.Empty<OpenConstructionSet.Data.Instance>()));
        Console.WriteLine($"new {sid.Length}-character id {sid} 'Long id shirt {lengths[k]}' (a copy of {b.StringId} '{b.Name}')");
    }
    var header = new OpenConstructionSet.Data.Header(1, "swtest",
        "TEST ONLY - copies of a plain-game shirt under game-data ids of 60, 130 and 300 characters; never for players.");
    var data = new OpenConstructionSet.Mods.ModFileData(header, lengths.Length, items, Activator.CreateInstance<OpenConstructionSet.Mods.ModInfoData>());
    await new OpenConstructionSet.Mods.ModFile(outPath).WriteDataAsync(data);
    var check = await new OpenConstructionSet.Mods.ModFile(outPath).ReadDataAsync();
    Console.WriteLine($"wrote {outPath} ({new FileInfo(outPath).Length} bytes); read back {check.Items.Count} items, ids "
        + string.Join(", ", check.Items.Select(i => i.StringId.Length.ToString())));
    return;
}

if (args[0] == "make" && args.Length > 1)
{
    var outPath = args[1];
    // the text Kenshi's mod list shows for "Shared Wastelands.mod" (the name repeats src/common/names.h kModName)
    var header = new OpenConstructionSet.Data.Header(1, "Shared Wastelands",
        "Play Kenshi together: several players in one shared world.");
    OpenConstructionSet.Mods.ModInfoData? info = null;
    try { info = Activator.CreateInstance<OpenConstructionSet.Mods.ModInfoData>(); }
    catch { Console.WriteLine("note: ModInfoData has no public ctor; writing with null info"); }

    var data = new OpenConstructionSet.Mods.ModFileData(
        header, 0, Array.Empty<OpenConstructionSet.Data.Item>(), info!);
    var mod = new OpenConstructionSet.Mods.ModFile(outPath);
    await mod.WriteDataAsync(data);
    Console.WriteLine($"wrote {outPath} ({new FileInfo(outPath).Length} bytes)");

    // verify by re-read
    var verifyHeader = await new OpenConstructionSet.Mods.ModFile(outPath).ReadHeaderAsync();
    var verifyData = await new OpenConstructionSet.Mods.ModFile(outPath).ReadDataAsync();
    Console.WriteLine($"verify: version={verifyHeader.Version} author='{verifyHeader.Author}' items={verifyData.Items.Count} lastId={verifyData.LastId}");
    return;
}
