# Windows x64

## Jouer

1. Télécharge [Pokemon-X-Windows-x64-1.0.7.zip](https://github.com/arnaudlegoatdesdev/pokemon-x-native/releases/download/win-v1.0.7/Pokemon-X-Windows-x64-1.0.7.zip) et choisis **Extraire tout**. Utilise un dossier où tu peux écrire, par exemple `C:\Jeux`.
2. Dans le dossier extrait, ouvre **Pokemon X.exe**. Le ZIP contient les outils de compilation. Tu peux ignorer l’ancien script `Prepare-Game.ps1` si tu l’as encore.
3. Clique sur **Choisir le fichier du jeu** et sélectionne ta propre copie déchiffrée de Pokémon X (`.3ds` ou `.cxi`). La préparation locale peut prendre plusieurs minutes.
4. Choisis **Nouvelle partie** ou reprends une sauvegarde. Garde le fichier de jeu à son emplacement. Aux prochains lancements, le menu des parties s’ouvre directement.

Le jeu et les sauvegardes ne sont pas inclus. Le rendu utilise Vulkan. Si la compilation échoue, consulte le fichier local `preparation.log` lorsqu’il est indiqué. Il peut contenir des chemins personnels.

## Réactivité des commandes

Avec la version 1.0.7, commence par garder tes réglages habituels. Le clavier et la manette sont lus pendant les attentes de l’affichage. Dans **Paramètres → Affichage → Synchro verticale (VSync)**, choisis **Désactivée** pour tester le délai sur ta configuration. Si l’image se déchire, réactive-la. Le choix s’applique à toutes les parties. Le réglage 30 ou 60 FPS reste indépendant.

Lorsque Select sert aussi à l’accélération, un appui bref sur Select seul est transmis au relâchement. Cela laisse le temps de faire la combinaison sans envoyer une commande parasite au jeu.

## Mettre à jour

Ferme l’application, sauvegarde le dossier actuel, puis copie le contenu du nouveau dossier `Pokemon X` dans le précédent. Conserve `profiles`, `user`, `player.toml` et `0004000000055D00.dll` s’ils existent. Si le jeu a été déplacé, sélectionne son nouvel emplacement au prochain démarrage. La compilation recrée la bibliothèque et les parties classiques récupèrent le nouveau chemin à l’ouverture. Les parties randomisées gardent leur propre `randomized.cxi`.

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

Pour recréer le ZIP de release, télécharge [LLVM-MinGW x64 UCRT 20261215](https://github.com/mstorsjo/llvm-mingw/releases/download/20261215/llvm-mingw-20261215-ucrt-x86_64.zip) sous le nom `llvm.zip`. Le script de packaging vérifie son SHA-256 et copie les composants Windows x64 utilisés pour compiler le C généré. Le dossier de travail doit contenir les exécutables Windows et le randomizer issus de la release précédente ou reconstruits.

```powershell
python ports/windows/package.py 'C:\Jeux\Pokemon X' .build/windows/3dsrecomp.exe dist/Pokemon-X-Windows-x64.zip --toolchain llvm.zip
.\ports\windows\Test-Portable.ps1 -Archive dist/Pokemon-X-Windows-x64.zip
```

Le test du ZIP s’exécute dans Windows PowerShell 64 bits en mode STA. Il extrait le paquet dans un répertoire temporaire, retire les compilateurs système du PATH et utilise un programme de test synthétique pour vérifier les deux formats, la création du profil, le redémarrage et le déplacement du fichier.
