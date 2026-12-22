using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text;
using System.Threading;
using System.Xml.Linq;

internal sealed class ShinyRate
{
    internal const int Maximum = 4096;
    internal static readonly ShinyRate[] Choices =
        new[] { 0, 2048, 1024, 512, 256, 128, 100, 64, 32, 16, 10, 8, 4, 2, 1 }
        .Select(n => new ShinyRate(n)).ToArray();

    internal readonly int Denominator;
    public string Label { get; private set; }

    private ShinyRate(int denominator)
    {
        Denominator = denominator;
        Label = denominator == 0 ? "Original (1 sur 4 096)"
            : "1 sur " + denominator.ToString("N0", CultureInfo.InvariantCulture).Replace(',', ' ');
    }

    private static ShinyRate FromDenominator(int denominator)
    {
        return Array.Find(Choices, rate => rate.Denominator == denominator) ?? new ShinyRate(denominator);
    }

    internal static ShinyRate ParseCustom(string value)
    {
        int denominator;
        if (string.IsNullOrEmpty(value) || value.Any(c => c < '0' || c > '9') ||
            !int.TryParse(value, NumberStyles.None, CultureInfo.InvariantCulture, out denominator) ||
            denominator < 1 || denominator > Maximum) return null;
        return FromDenominator(denominator);
    }

    internal static ShinyRate Read(XElement metadata)
    {
        var value = (string)metadata.Attribute("shiny_denominator");
        if (value != null) return ParseCustom(value) ?? Choices[0];

        // Development builds stored the approximate roll count for each preset.
        switch ((string)metadata.Attribute("shiny_rolls"))
        {
            case "4": return FromDenominator(1024);
            case "16": return FromDenominator(256);
            case "65": return FromDenominator(64);
            case "264": return FromDenominator(16);
            case "1184": return FromDenominator(4);
            case "2848": return FromDenominator(2);
            default: return Choices[0];
        }
    }

    internal Dictionary<string, string> GameValues()
    {
        return new Dictionary<string, string> { { "shiny_denominator", Denominator.ToString(CultureInfo.InvariantCulture) } };
    }
}

internal sealed class SaveProfile
{
    internal int Slot;
    internal string Name;
    internal DateTime? LastSaved;
    internal RandomOptions Options;
    internal long Seed;
    internal ShinyRate Rate = ShinyRate.Choices[0];
    internal bool NeedsAttention;
}

internal sealed class Profiles
{
    internal const int Count = 5;
    private const string TitleId = "0004000000055D00";
    private const int SaveLength = 0x65600;
    // Pokémon X/Y save footer, as documented by PKHeX's format detector.
    private const int FooterFromEnd = 0x1F0;
    private const uint SaveFooter = 0x42454546;
    internal readonly string Folder;
    internal readonly string Player;
    private readonly string slotsFolder;
    private readonly string rootSettings;

    internal Profiles(string folder)
    {
        Folder = folder;
        Player = Path.Combine(folder, "player.exe");
        slotsFolder = Path.Combine(folder, "profiles");
        rootSettings = Path.Combine(folder, "player.toml");
    }

    private string SlotDirectory(int slot)
    {
        if (slot < 1 || slot > Count) throw new ArgumentOutOfRangeException("slot");
        return Path.Combine(slotsFolder, "slot-" + slot);
    }

    private string SettingsPath(int slot)
    {
        var path = Path.Combine(SlotDirectory(slot), "player.toml");
        return slot == 1 && !File.Exists(path) ? rootSettings : path;
    }

    private string UserDirectory(string config)
    {
        var profile = TomlSettings.StringValue(TomlSettings.Read(File.ReadAllLines(config), "game"), "user", null);
        if (string.IsNullOrEmpty(profile)) throw new FormatException("Le chemin de sauvegarde est illisible.");
        // Match the player's handling of a Zakuro data directory.
        var root = Path.GetFullPath(Path.Combine(Folder, profile));
        var nested = Path.Combine(root, "user");
        return Directory.Exists(nested) && !Directory.Exists(Path.Combine(root, "savedata")) ? nested : root;
    }

    private string GameSaveDirectory(string config)
    {
        return Path.Combine(UserDirectory(config), "savedata", TitleId);
    }

    private DateTime? LastSaved(string config)
    {
        var save = new FileInfo(Path.Combine(GameSaveDirectory(config), "main"));
        if (!save.Exists || save.Length == 0) return null;
        using (var stream = save.Open(FileMode.Open, FileAccess.Read, FileShare.ReadWrite))
        using (var reader = new BinaryReader(stream))
        {
            if (stream.Length != SaveLength) throw new FormatException("La taille du fichier de sauvegarde est inattendue.");
            stream.Seek(-FooterFromEnd, SeekOrigin.End);
            var footer = reader.ReadUInt32();
            if (footer == 0) return null;
            if (footer != SaveFooter) throw new FormatException("Le format du fichier de sauvegarde est inattendu.");
        }
        return save.LastWriteTime;
    }

    internal SaveProfile Get(int slot)
    {
        var profile = new SaveProfile { Slot = slot, Name = "Partie " + slot };
        var metadata = Path.Combine(SlotDirectory(slot), "partie.xml");
        var config = SettingsPath(slot);
        try
        {
            if (!File.Exists(config))
            {
                if (!File.Exists(metadata)) return null;
                profile.NeedsAttention = true;
            }
            else
            {
                profile.LastSaved = LastSaved(config);
                if (!profile.LastSaved.HasValue && (config == rootSettings || !File.Exists(metadata))) return null;
            }

            if (File.Exists(metadata))
            {
                var document = XElement.Load(metadata);
                profile.Name = ValidateName((string)document.Attribute("name"));
                profile.Options = (RandomOptions)((int?)document.Attribute("options") ?? 0);
                profile.Seed = (long?)document.Attribute("seed") ?? 0;
                profile.Rate = ShinyRate.Read(document);
            }
            if (profile.Options != 0 && !File.Exists(Path.Combine(SlotDirectory(slot), Randomizer.CxiName)))
                profile.NeedsAttention = true;
        }
        catch (Exception)
        {
            profile.NeedsAttention = true;
        }
        return profile;
    }

    internal int FirstFree()
    {
        for (var slot = 1; slot <= Count; slot++)
            if (Get(slot) == null) return slot;
        return 0;
    }

    private string ArchivePath(int slot)
    {
        return Path.Combine(slotsFolder, "archives", "partie-" + slot + "-" +
            DateTime.Now.ToString("yyyyMMdd-HHmmss", CultureInfo.InvariantCulture) + "-" +
            Guid.NewGuid().ToString("N").Substring(0, 8));
    }

    internal int Create(string name, RandomOptions options, ShinyRate rate, CancellationToken cancellation)
    {
        RequireIdle();
        name = ValidateName(name);
        var slot = FirstFree();
        if (slot == 0) throw new InvalidOperationException("Les cinq emplacements sont occupés.");
        var final = SlotDirectory(slot);
        var draft = Path.Combine(slotsFolder, ".creation-" + Guid.NewGuid().ToString("N"));
        var lines = new List<string>(File.ReadAllLines(rootSettings));
        var game = TomlSettings.Read(lines, "game");
        var relative = "profiles/slot-" + slot + "/";
        // The shared template can also be the original slot's configuration.
        var overrides = rate.GameValues();
        overrides.Add("user", TomlSettings.Quote(relative + "user"));

        Directory.CreateDirectory(draft);
        string previous = null;
        try
        {
            var profile = new SaveProfile { Slot = slot, Name = name, Options = options, Rate = rate };
            if (options != 0)
            {
                foreach (var key in new[] { "code", "exheader", "update", "mods", "decomp" })
                    if (!string.IsNullOrEmpty(TomlSettings.StringValue(game, key, "")))
                        throw new InvalidOperationException("Le mode randomisé nécessite le jeu de base sans mise à jour ni patch externe.");
                var dump = TomlSettings.StringValue(game, "game", "");
                if (string.IsNullOrEmpty(dump)) throw new FileNotFoundException("Le dump du jeu est introuvable.");
                profile.Seed = Randomizer.NewSeed();
                new Randomizer(Folder).Generate(Path.GetFullPath(Path.Combine(Folder, dump)), draft, options, profile.Seed, cancellation);
                overrides.Add("game", TomlSettings.Quote(relative + Randomizer.CxiName));
            }

            cancellation.ThrowIfCancellationRequested();
            TomlSettings.Apply(lines, "game", overrides);
            TomlSettings.Write(Path.Combine(draft, "player.toml"), lines);
            WriteMetadata(draft, profile);
            if (Directory.Exists(final))
            {
                // Older versions could create a provisional slot even before its first save.
                previous = ArchivePath(slot);
                Directory.CreateDirectory(Path.GetDirectoryName(previous));
                Directory.Move(final, previous);
            }
            try
            {
                Directory.Move(draft, final);
            }
            catch
            {
                if (previous != null) Directory.Move(previous, final);
                throw;
            }
            return slot;
        }
        finally
        {
            if (Directory.Exists(draft) && Path.GetDirectoryName(draft) == slotsFolder
                && Path.GetFileName(draft).StartsWith(".creation-", StringComparison.Ordinal))
            {
                try { Directory.Delete(draft, true); }
                catch (IOException) { }
                catch (UnauthorizedAccessException) { }
            }
        }
    }

    internal void Update(int slot, string name, ShinyRate rate)
    {
        RequireIdle();
        var profile = Get(slot);
        if (profile == null) throw new InvalidOperationException("Cette partie est introuvable.");
        profile.Name = ValidateName(name);
        profile.Rate = rate;
        WriteMetadata(SlotDirectory(slot), profile);
    }

    internal void Archive(int slot)
    {
        RequireIdle();
        if (Get(slot) == null) throw new InvalidOperationException("Cette partie est introuvable.");
        var config = SettingsPath(slot);
        var archive = ArchivePath(slot);
        Directory.CreateDirectory(Path.GetDirectoryName(archive));
        if (config == rootSettings)
        {
            // The original slot shares the base configuration. Move only this title's saved game.
            Directory.Move(GameSaveDirectory(config), archive);
        }
        else
        {
            if (File.Exists(config) && !string.Equals(UserDirectory(config), Path.Combine(SlotDirectory(slot), "user"),
                StringComparison.OrdinalIgnoreCase))
                throw new InvalidOperationException("Cette partie utilise un dossier de sauvegarde externe.");
            Directory.Move(SlotDirectory(slot), archive);
        }
    }

    private static string ValidateName(string name)
    {
        name = (name ?? "").Trim();
        if (name.Length == 0 || name.Length > 40 || name.Any(char.IsControl))
            throw new ArgumentException("Choisis un nom de 1 à 40 caractères.");
        return name;
    }

    private static void WriteMetadata(string directory, SaveProfile profile)
    {
        var metadata = new XElement("partie", new XAttribute("name", profile.Name),
            new XAttribute("options", (int)profile.Options), new XAttribute("seed", profile.Seed),
            new XAttribute("shiny_denominator", profile.Rate.Denominator));
        TomlSettings.Write(Path.Combine(directory, "partie.xml"), new List<string> { metadata.ToString(SaveOptions.DisableFormatting) });
    }

    internal string Prepare(int slot)
    {
        var profile = Get(slot);
        if (profile == null) throw new FileNotFoundException("Cette partie est introuvable.");
        var config = SettingsPath(slot);
        if (profile.Options != 0 && !File.Exists(Path.Combine(SlotDirectory(slot), Randomizer.CxiName)))
            throw new FileNotFoundException("Le jeu randomisé de cette partie est introuvable.");
        var lines = new List<string>(File.ReadAllLines(config));
        var update = TomlSettings.Apply(lines, "game", profile.Rate.GameValues());
        if (config != rootSettings)
        {
            // Older slots copied the absolute game path. Repair missing links after a move,
            // keeping existing custom libraries and each randomizer's own image.
            var local = TomlSettings.Read(lines, "game");
            var root = TomlSettings.Read(File.ReadAllLines(rootSettings), "game");
            foreach (var key in new[] { "game", "library" })
            {
                if (key == "game" && profile.Options != 0) continue;
                var existing = TomlSettings.StringValue(local, key, "");
                var replacement = TomlSettings.StringValue(root, key, "");
                if (!File.Exists(Path.Combine(Folder, existing)) && File.Exists(Path.Combine(Folder, replacement)))
                    update |= TomlSettings.Apply(lines, "game", new Dictionary<string, string> { { key, root[key] } });
            }
            var shared = ReadSettings();
            update |= TomlSettings.Apply(lines, "video", shared.VideoValues());
            update |= TomlSettings.Apply(lines, "keyboard", shared.ButtonValues());
            update |= TomlSettings.Apply(lines, "gamepad", shared.SpeedPadValues());
        }
        if (update) TomlSettings.Write(config, lines);
        return config;
    }

    internal GameSettings ReadSettings()
    {
        return new GameSettings(File.ReadAllLines(rootSettings));
    }

    internal void UpdateSettings(string section, Dictionary<string, string> values)
    {
        RequireIdle();
        var lines = new List<string>(File.ReadAllLines(rootSettings));
        if (TomlSettings.Apply(lines, section, values)) TomlSettings.Write(rootSettings, lines);
    }

    private void RequireIdle()
    {
        if (IsPlayerOpen())
            throw new InvalidOperationException("Ferme la fenêtre du jeu pour modifier les parties ou les paramètres.");
    }

    internal bool IsPlayerOpen()
    {
        foreach (var process in Process.GetProcessesByName(Path.GetFileNameWithoutExtension(Player)))
        {
            using (process)
            {
                try
                {
                    if (!process.HasExited && string.Equals(process.MainModule.FileName, Player, StringComparison.OrdinalIgnoreCase))
                        return true;
                }
                catch (InvalidOperationException) { }
                catch (Win32Exception) { }
            }
        }
        return false;
    }
}
