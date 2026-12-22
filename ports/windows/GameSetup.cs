using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Text;
using System.Threading;

// First run is entirely local. Only the finished library and settings survive a build.
internal sealed class GameSetup
{
    private const string Library = "0004000000055D00.dll";
    private readonly string folder;
    private readonly string config;

    internal GameSetup(string folder)
    {
        this.folder = folder;
        config = Path.Combine(folder, "player.toml");
    }

    internal bool IsReady()
    {
        if (!File.Exists(config)) return false;
        var game = TomlSettings.Read(File.ReadAllLines(config), "game");
        foreach (var key in new[] { "game", "library" })
        {
            var name = TomlSettings.StringValue(game, key, "");
            if (string.IsNullOrWhiteSpace(name)) return false;
            var file = new FileInfo(Path.Combine(folder, name));
            if (!file.Exists || file.Length == 0) return false;
        }
        return !string.IsNullOrWhiteSpace(TomlSettings.StringValue(game, "user", ""));
    }

    private static void CheckTitle(string path)
    {
        using (var stream = File.OpenRead(path))
        using (var reader = new BinaryReader(stream))
        {
            // A cartridge contains the executable partition at an offset in 512-byte units.
            long offset = 0;
            stream.Position = 0x100;
            if (stream.Length >= 0x200 && Encoding.ASCII.GetString(reader.ReadBytes(4)) == "NCSD")
            {
                stream.Position = 0x120;
                offset = 512L * reader.ReadUInt32();
            }
            stream.Position = offset + 0x100;
            var magic = Encoding.ASCII.GetString(reader.ReadBytes(4));
            stream.Position = offset + 0x118;
            if (magic != "NCCH" || stream.Length < offset + 0x200 || reader.ReadUInt64() != 0x0004000000055D00UL)
                throw new InvalidDataException("Ce fichier ne correspond pas à Pokémon X. Choisis ton jeu déchiffré au format .3ds ou .cxi.");
        }
    }

    internal void Prepare(string path, IProgress<int> progress, CancellationToken token)
    {
        var dump = Path.GetFullPath(path);
        CheckTitle(dump);
        var compiler = Path.Combine(folder, @"compiler\bin\clang.exe");
        var builder = Path.Combine(folder, "3dsrecomp.exe");
        if (!File.Exists(compiler) || !File.Exists(builder) || !File.Exists(Path.Combine(folder, "player.exe")))
            throw new FileNotFoundException("Installation incomplète. Extrais tout le ZIP, y compris le dossier compiler, puis ouvre Pokemon X.exe.");
        var work = Path.Combine(folder, ".setup-" + Guid.NewGuid().ToString("N"));
        token.ThrowIfCancellationRequested();
        try { Directory.CreateDirectory(work); }
        catch (UnauthorizedAccessException)
        {
            throw new IOException("Impossible d’écrire dans ce dossier. Extrais le ZIP dans tes Documents et relance Pokemon X.exe.");
        }
        try
        {
            var start = new ProcessStartInfo(builder, "build \"" + dump + "\" \"" + work + "\"")
            {
                WorkingDirectory = folder,
                UseShellExecute = false,
                CreateNoWindow = true,
                RedirectStandardOutput = true,
                RedirectStandardError = true,
                StandardOutputEncoding = Encoding.UTF8,
                StandardErrorEncoding = Encoding.UTF8,
            };
            start.EnvironmentVariables["CC"] = compiler;
            start.EnvironmentVariables.Remove("CCACHE");
            start.EnvironmentVariables["PATH"] = Path.GetDirectoryName(compiler) + ";" + Environment.SystemDirectory;
            using (var process = Process.Start(start))
            using (token.Register(() =>
            {
                try { if (!process.HasExited) process.Kill(); }
                catch (InvalidOperationException) { }
                catch (System.ComponentModel.Win32Exception) { }
            }))
            {
                var errors = process.StandardError.ReadToEndAsync();
                string line;
                while ((line = process.StandardOutput.ReadLine()) != null)
                {
                    if (line.StartsWith("wrote ", StringComparison.Ordinal)) progress.Report(0);
                    var parts = line.Split(' ');
                    int done, total;
                    if (parts.Length == 4 && parts[0] == "compiled" && int.TryParse(parts[1], out done)
                        && int.TryParse(parts[3], out total) && total > 0)
                        progress.Report(done * 100 / total);
                }
                process.WaitForExit();
                var error = errors.GetAwaiter().GetResult().Trim();
                token.ThrowIfCancellationRequested();
                if (process.ExitCode != 0)
                {
                    if (error.Contains("dump is encrypted"))
                        throw new InvalidDataException("Ce fichier est chiffré. Choisis une copie déjà déchiffrée de Pokémon X.");
                    var log = Path.Combine(folder, "preparation.log");
                    File.WriteAllText(log, "3dsrecomp (" + process.ExitCode + ")" + Environment.NewLine + error);
                    throw new IOException("La préparation a échoué. Vérifie ton fichier et l’espace libre. Détails dans preparation.log.");
                }
            }

            var library = Path.Combine(work, Library);
            if (!File.Exists(library) || new FileInfo(library).Length == 0)
                throw new IOException("La bibliothèque de Pokémon X n’a pas été créée. Vérifie ton fichier de jeu.");
            token.ThrowIfCancellationRequested();
            Install(dump, library);
        }
        finally
        {
            try { Directory.Delete(work, true); }
            catch (IOException) { }
            catch (UnauthorizedAccessException) { }
        }
    }

    private void Install(string dump, string library)
    {
        var lines = File.Exists(config) ? new List<string>(File.ReadAllLines(config)) : new List<string>();
        var paths = new Dictionary<string, string>
        {
            { "game", TomlSettings.Quote(dump.Replace('\\', '/')) },
            { "library", TomlSettings.Quote(Library) },
        };
        if (string.IsNullOrWhiteSpace(TomlSettings.StringValue(TomlSettings.Read(lines, "game"), "user", "")))
            paths.Add("user", "'user'");
        var fresh = lines.Count == 0;
        TomlSettings.Apply(lines, "game", paths);
        if (fresh)
            TomlSettings.Apply(lines, "video", new Dictionary<string, string>
            {
                { "layout", "'side'" }, { "resolution", "'1920x1080'" }, { "between", "true" }, { "vsync", "true" },
            });

        var target = Path.Combine(folder, Library);
        var backup = target + "." + Guid.NewGuid().ToString("N") + ".bak";
        if (File.Exists(target)) File.Replace(library, target, backup);
        else File.Move(library, target);
        try { TomlSettings.Write(config, lines); }
        catch
        {
            if (File.Exists(backup)) File.Replace(backup, target, null);
            else File.Delete(target);
            throw;
        }
        if (File.Exists(backup)) File.Delete(backup);
    }
}
