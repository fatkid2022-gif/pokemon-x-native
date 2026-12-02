# Windows x64

Extrais la release stable et prépare ton dump local avec `Prepare-Game.ps1`. Le script utilise Clang ou GCC et propose un sélecteur de fichier. Il accepte aussi les chemins en paramètres. [Release Windows](https://github.com/arnaudlegoatdesdev/pokemon-x-native/releases/tag/win-v1.0.0)

```powershell
.\Prepare-Game.ps1 -Rom 'C:\Jeux\Pokemon X.3ds' -Compiler 'C:\msys64\clang64\bin\clang.exe'
```

Ouvre ensuite `Pokemon X.exe`. Sur une installation existante, garde le dossier `profiles` et ton `player.toml`, qui contient les chemins locaux du jeu et les réglages. Pour installer Clang dans [MSYS2](https://www.msys2.org/), utilise le terminal CLANG64 et `pacman -S mingw-w64-clang-x86_64-clang`.

## Recompiler les exécutables

Avec CMake, Ninja, Clang et le Vulkan SDK dans l’environnement, configure le dossier de build une première fois.

```powershell
cmake -S runtime -B .build/windows -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DRUNTIME_VULKAN=ON
cmake --build .build/windows --target player 3dsrecomp
.\ports\windows\Build.ps1 -BaseApp 'C:\Jeux\Pokemon X'
```

Le build du lanceur lit les ressources visuelles déjà présentes dans la release de base. Il écrit le lanceur et la DLL de manette dans `dist/windows`. Pour les tester, copie ces deux fichiers et les exécutables reconstruits dans une copie de travail de la release.

Pour recréer le ZIP de release, lance `python ports/windows/package.py <installation-de-travail> <3dsrecomp.exe> dist/Pokemon-X-Windows-x64.zip`. Le dossier de travail doit contenir les exécutables Windows et le randomizer issus de la release précédente ou reconstruits.
