using System;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Text;
using System.Threading;
using System.Threading.Tasks;

[Flags]
internal enum RandomOptions
{
    None = 0, Starters = 1, Wild = 2, Trainers = 4, Static = 8, FieldItems = 16, Shops = 32,
}

internal sealed class Randomizer
{
    internal const string CxiName = "randomized.cxi";
    private readonly string tools;

    internal Randomizer(string launcher)
    {
        tools = Path.Combine(launcher, "randomizer");
    }

    internal static long NewSeed()
    {
        var bytes = new byte[8];
        using (var random = RandomNumberGenerator.Create()) random.GetBytes(bytes);
        return BitConverter.ToInt64(bytes, 0) & long.MaxValue;
    }

    internal void Generate(string rom, string draft, RandomOptions options, long seed, CancellationToken cancellation)
    {
        var java = Path.Combine(tools, "java", "bin", "java.exe");
        var jar = Path.Combine(tools, "PokeRandoZX.jar");
        var adapter = Path.Combine(tools, "XYRandomizer.class");
        if (!File.Exists(java) || !File.Exists(jar) || !File.Exists(adapter))
            throw new FileNotFoundException("Les fichiers de Universal Pokémon Randomizer ZX sont introuvables.");

        var source = new FileInfo(rom);
        if (!source.Exists) throw new FileNotFoundException("Le dump du jeu est introuvable.");
        var drive = new DriveInfo(Path.GetPathRoot(draft));
        if (drive.AvailableFreeSpace < source.Length + 256L * 1024 * 1024)
            throw new IOException("Libère de la place sur le disque pour créer le jeu randomisé.");

        // ZX bases its extraction cache on the JAR's location. Keep it inside this draft.
        var engine = Path.Combine(draft, "engine");
        Directory.CreateDirectory(engine);
        var localJar = Path.Combine(engine, "PokeRandoZX.jar");
        File.Copy(jar, localJar);
        foreach (var type in Directory.EnumerateFiles(tools, "XYRandomizer*.class"))
            File.Copy(type, Path.Combine(engine, Path.GetFileName(type)));
        var image = Path.Combine(draft, CxiName);
        var log = Path.Combine(draft, "randomizer.log");
        var arguments = "-Xmx3072m -Djava.awt.headless=true -cp \"" + engine + ";" + localJar + "\" XYRandomizer \"" +
            rom + "\" \"" + image + "\" \"" + log + "\" " + ((int)options).ToString(CultureInfo.InvariantCulture) + " " +
            seed.ToString(CultureInfo.InvariantCulture);

        cancellation.ThrowIfCancellationRequested();
        using (var process = Process.Start(new ProcessStartInfo(java, arguments)
        {
            WorkingDirectory = engine,
            UseShellExecute = false,
            RedirectStandardOutput = true,
            RedirectStandardError = true,
            CreateNoWindow = true,
        }))
        using (cancellation.Register(() =>
        {
            try { if (!process.HasExited) process.Kill(); }
            catch (InvalidOperationException) { }
            catch (System.ComponentModel.Win32Exception) { }
        }))
        {
            var stdout = process.StandardOutput.ReadToEndAsync();
            var stderr = process.StandardError.ReadToEndAsync();
            process.WaitForExit();
            Task.WaitAll(stdout, stderr);
            cancellation.ThrowIfCancellationRequested();
            if (process.ExitCode != 0)
            {
                var cause = stderr.Result.Split('\n').FirstOrDefault(line => line.StartsWith("Exception", StringComparison.Ordinal));
                throw new IOException("La génération de la partie a échoué." +
                    (string.IsNullOrEmpty(cause) ? "" : Environment.NewLine + cause.Trim()));
            }
        }

        // A CXI preserves the original title ID while supplying ZX's code and RomFS together.
        using (var stream = File.OpenRead(image))
        using (var reader = new BinaryReader(stream))
        {
            stream.Position = 0x100;
            var magic = Encoding.ASCII.GetString(reader.ReadBytes(4));
            stream.Position = 0x118;
            if (magic != "NCCH" || reader.ReadUInt64() != 0x0004000000055D00UL)
                throw new IOException("Le fichier généré ne correspond pas à Pokémon X.");
        }

        if (Path.GetDirectoryName(engine) == draft && Path.GetFileName(engine) == "engine")
            Directory.Delete(engine, true);
    }
}
