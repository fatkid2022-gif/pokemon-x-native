using System;
using System.Collections.Generic;
using System.IO;
using System.Text;
using System.Text.RegularExpressions;

internal sealed class Binding
{
    internal readonly string Name;
    internal readonly string Label;
    internal readonly string DefaultKey;
    internal readonly string DefaultPad;

    internal Binding(string name, string label, string defaultKey, string defaultPad = "")
    {
        Name = name;
        Label = label;
        DefaultKey = defaultKey;
        DefaultPad = defaultPad;
    }
}

internal sealed class GameSettings
{
    internal static readonly Binding[] Circle =
    {
        new Binding("circle_up", "Haut", "I"), new Binding("circle_down", "Bas", "K"),
        new Binding("circle_left", "Gauche", "J"), new Binding("circle_right", "Droite", "L"),
    };

    internal static readonly Binding[] DPad =
    {
        new Binding("up", "Haut", "Up"), new Binding("down", "Bas", "Down"),
        new Binding("left", "Gauche", "Left"), new Binding("right", "Droite", "Right"),
    };

    internal static readonly Binding[] Buttons =
    {
        new Binding("a", "A", "X"), new Binding("b", "B", "Z"),
        new Binding("x", "X", "S"), new Binding("y", "Y", "A"),
        new Binding("l", "L", "Q"), new Binding("r", "R", "W"),
        new Binding("start", "Start", "Return"), new Binding("select", "Select", "Backspace"),
    };

    internal static readonly Binding[] Speed =
    {
        new Binding("speed_2", "×2", "F6", "back+x"),
        new Binding("speed_4", "×4", "F7", "back+y"),
        new Binding("speed_8", "×8", "F8", "back+b"),
    };

    internal static readonly Binding[][] Groups = { Circle, DPad, Buttons, Speed };

    internal readonly bool Between;
    internal readonly bool VSync;
    internal readonly string Resolution;
    internal readonly Dictionary<string, string> Keys = new Dictionary<string, string>();
    internal readonly Dictionary<string, string> PadSpeed = new Dictionary<string, string>();

    internal GameSettings(string[] lines)
    {
        var video = TomlSettings.Read(lines, "video");
        string between;
        Between = video.TryGetValue("between", out between) && TomlSettings.ValueWithoutComment(between) == "true";
        string vsync;
        VSync = video.TryGetValue("vsync", out vsync) && TomlSettings.ValueWithoutComment(vsync) == "true";
        Resolution = TomlSettings.StringValue(video, "resolution", "native");

        var keyboard = TomlSettings.Read(lines, "keyboard");
        foreach (var group in Groups)
            foreach (var button in group)
                Keys.Add(button.Name, TomlSettings.StringValue(keyboard, button.Name, button.DefaultKey));
        var gamepad = TomlSettings.Read(lines, "gamepad");
        foreach (var binding in Speed)
            PadSpeed.Add(binding.Name, TomlSettings.StringValue(gamepad, binding.Name, binding.DefaultPad));
    }

    internal Dictionary<string, string> VideoValues()
    {
        return new Dictionary<string, string>
        {
            { "between", Between ? "true" : "false" },
            { "vsync", VSync ? "true" : "false" },
            { "resolution", TomlSettings.Quote(Resolution) },
        };
    }

    internal Dictionary<string, string> ButtonValues()
    {
        var values = new Dictionary<string, string>();
        foreach (var binding in Keys)
            values.Add(binding.Key, TomlSettings.Quote(binding.Value));
        return values;
    }

    internal Dictionary<string, string> SpeedPadValues()
    {
        var values = new Dictionary<string, string>();
        foreach (var binding in PadSpeed)
            values.Add(binding.Key, TomlSettings.Quote(binding.Value));
        return values;
    }
}

internal sealed class PadShortcut
{
    public string Label { get; private set; }
    public string Value { get; private set; }

    private PadShortcut(string value, string label)
    {
        Label = label;
        Value = value;
    }

    internal static readonly PadShortcut[] Choices =
    {
        new PadShortcut("", "Aucun"),
        new PadShortcut("back+a", "Select + A"), new PadShortcut("back+b", "Select + B"),
        new PadShortcut("back+x", "Select + X"), new PadShortcut("back+y", "Select + Y"),
        new PadShortcut("back+leftshoulder", "Select + LB"), new PadShortcut("back+rightshoulder", "Select + RB"),
        new PadShortcut("back+dpup", "Select + Haut"), new PadShortcut("back+dpdown", "Select + Bas"),
        new PadShortcut("back+dpleft", "Select + Gauche"), new PadShortcut("back+dpright", "Select + Droite"),
        new PadShortcut("misc1", "Partager"), new PadShortcut("touchpad", "Pavé tactile"),
        new PadShortcut("paddle1", "Palette 1"), new PadShortcut("paddle2", "Palette 2"),
        new PadShortcut("paddle3", "Palette 3"), new PadShortcut("paddle4", "Palette 4"),
    };
}

internal static class TomlSettings
{
    // The player writes flat TOML tables with identifiers and single-line values.
    private static readonly Regex Table = new Regex(@"^\s*\[([^\]]+)\]\s*(?:#.*)?$");
    private static readonly Regex Entry = new Regex(@"^\s*([a-zA-Z0-9_-]+)\s*=\s*(.*)$");
    private static readonly Regex StringEntry = new Regex("^(?:'(?<literal>[^']*)'|\"(?<basic>(?:[^\"\\\\]|\\\\.)*)\")\\s*(?:#.*)?$");

    internal static Dictionary<string, string> Read(IEnumerable<string> lines, string section)
    {
        var values = new Dictionary<string, string>();
        var within = false;
        foreach (var line in lines)
        {
            var header = Table.Match(line);
            if (header.Success)
            {
                if (within) break;
                within = header.Groups[1].Value.Trim() == section;
            }
            if (!within) continue;
            var assignment = Entry.Match(line);
            if (assignment.Success)
                values[assignment.Groups[1].Value] = assignment.Groups[2].Value;
        }
        return values;
    }

    internal static string StringValue(Dictionary<string, string> values, string name, string fallback)
    {
        string value;
        if (!values.TryGetValue(name, out value)) return fallback;
        var match = StringEntry.Match(value);
        if (!match.Success) return fallback;
        return match.Groups["literal"].Success ? match.Groups["literal"].Value : Regex.Unescape(match.Groups["basic"].Value);
    }

    internal static string ValueWithoutComment(string value)
    {
        return value.Split('#')[0].Trim();
    }

    internal static string Quote(string value)
    {
        if (value.IndexOf('\'') < 0 && value.IndexOfAny(new[] { '\r', '\n', '\t' }) < 0)
            return "'" + value + "'";
        return "\"" + value.Replace("\\", "\\\\").Replace("\"", "\\\"")
            .Replace("\r", "\\r").Replace("\n", "\\n").Replace("\t", "\\t") + "\"";
    }

    internal static bool Apply(List<string> lines, string section, Dictionary<string, string> values)
    {
        var start = lines.FindIndex(line =>
        {
            var header = Table.Match(line);
            return header.Success && header.Groups[1].Value.Trim() == section;
        });
        if (start < 0)
        {
            if (lines.Count > 0 && lines[lines.Count - 1].Length > 0) lines.Add("");
            start = lines.Count;
            lines.Add("[" + section + "]");
        }

        var end = lines.FindIndex(start + 1, line => line.TrimStart().StartsWith("[", StringComparison.Ordinal));
        if (end < 0) end = lines.Count;
        var pending = new Dictionary<string, string>(values);
        var changed = false;
        for (var index = start + 1; index < end; index++)
        {
            var entry = Entry.Match(lines[index]);
            if (!entry.Success) continue;
            var key = entry.Groups[1].Value;
            string value;
            if (!pending.TryGetValue(key, out value)) continue;
            if (entry.Groups[2].Value.TrimEnd() != value)
            {
                lines[index] = key + " = " + value;
                changed = true;
            }
            pending.Remove(key);
        }

        while (end > start + 1 && string.IsNullOrWhiteSpace(lines[end - 1])) end--;
        foreach (var entry in pending)
            lines.Insert(end++, entry.Key + " = " + entry.Value);
        return changed || pending.Count != 0;
    }

    internal static void Write(string path, List<string> lines)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(path));
        var temporary = path + "." + Guid.NewGuid().ToString("N") + ".tmp";
        try
        {
            File.WriteAllLines(temporary, lines, new UTF8Encoding(false));
            if (File.Exists(path)) File.Replace(temporary, path, null);
            else File.Move(temporary, path);
        }
        finally
        {
            if (File.Exists(temporary)) File.Delete(temporary);
        }
    }
}
