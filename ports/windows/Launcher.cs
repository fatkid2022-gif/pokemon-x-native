using System;
using System.Reflection;
using System.Security.Cryptography;
using System.Text;
using System.Threading;
using System.Windows;

[assembly: AssemblyVersion("1.0.7.0")]
[assembly: AssemblyFileVersion("1.0.7.0")]
[assembly: AssemblyInformationalVersion("1.0.7")]

internal static class Launcher
{
    [STAThread]
    private static void Main()
    {
        var folder = AppDomain.CurrentDomain.BaseDirectory;
        string folderId;
        using (var hash = SHA256.Create())
            folderId = BitConverter.ToString(hash.ComputeHash(Encoding.Unicode.GetBytes(folder.ToUpperInvariant())));
        bool firstInstance;
        using (var instance = new Mutex(false, @"Local\PokemonXLauncher-" + folderId, out firstInstance))
        {
            if (!firstInstance)
            {
                MessageBox.Show("Le lanceur ou le jeu est déjà ouvert.", "Pokémon X");
                return;
            }

            try
            {
                new Application().Run(new SaveMenu(new Profiles(folder)).Window);
            }
            catch (Exception error)
            {
                MessageBox.Show(error.Message, "Pokémon X", MessageBoxButton.OK, MessageBoxImage.Error);
            }
        }
    }
}
