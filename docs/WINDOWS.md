# Windows x64

À la première installation, extrais la release et prépare ton dump local avec `Prepare-Game.ps1`. Le script utilise Clang ou GCC et propose un sélecteur de fichier. Il accepte aussi les chemins en paramètres. [Release Windows](https://github.com/arnaudlegoatdesdev/pokemon-x-native/releases/tag/win-v1.0.5)

```powershell
.\Prepare-Game.ps1 -Rom 'C:\Jeux\Pokemon X.3ds' -Compiler 'C:\msys64\clang64\bin\clang.exe'
```

Ouvre ensuite `Pokemon X.exe`. Sur une installation existante, garde le dossier `profiles` et ton `player.toml`, qui contient les chemins locaux du jeu et les réglages. Pour installer Clang dans [MSYS2](https://www.msys2.org/), utilise le terminal CLANG64 et `pacman -S mingw-w64-clang-x86_64-clang`.

Pour changer le taux de shiny, ouvre **Nouvelle partie** ou **Gérer**. Les 15 choix et le champ **Personnalisé** sont disponibles avec et sans randomisation. Entre un nombre entier de 1 à 4 096 pour fixer le taux à 1 sur ce nombre. Les profils existants gardent le taux d’origine jusqu’à modification.

## Recompiler les exécutables

Le workflow [Windows x64](../.github/workflows/windows.yml) construit et teste le ZIP sur GitHub Actions pour les branches `release/*` ou sur déclenchement manuel. Il utilise les ressources de la version 1.0.0 vérifiées par SHA-256 et recompile le lanceur, la DLL de manette, le moteur et le compilateur. Il ne nécessite aucun dump.

Avec CMake, Ninja, Clang et le Vulkan SDK dans l’environnement, configure le dossier de build une première fois.

```powershell
cmake -S runtime -B .build/windows -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DRUNTIME_VULKAN=ON
cmake --build .build/windows --target player 3dsrecomp
.\ports\windows\Build.ps1 -BaseApp 'C:\Jeux\Pokemon X'
```

Le build du lanceur lit les ressources visuelles déjà présentes dans la release de base. Il écrit le lanceur et la DLL de manette dans `dist/windows`. Pour les tester, copie ces deux fichiers et les exécutables reconstruits dans une copie de travail de la release.

Pour recréer le ZIP de release, lance `python ports/windows/package.py <installation-de-travail> <3dsrecomp.exe> dist/Pokemon-X-Windows-x64.zip`. Le dossier de travail doit contenir les exécutables Windows et le randomizer issus de la release précédente ou reconstruits.
