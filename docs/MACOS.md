# Développement sur Mac Apple Silicon

Utilise macOS 15 ou ultérieur et installe d’abord la préversion Mac dans Applications. Le premier lancement compile ton dump déchiffré. L’app de développement réutilise la même bibliothèque locale. [Préversion macOS](https://github.com/arnaudlegoatdesdev/pokemon-x-native/releases/tag/mac-v1.0.3)

```bash
xcode-select --install
brew install cmake ninja shaderc vulkan-headers
./ports/macos/build.sh
open "dist/Pokémon X Dev.app"
```

Le script accepte le chemin de l’app de référence en argument si elle se trouve ailleurs. CMake récupère les dépendances du runtime au premier build. Les suivants réutilisent `.build/macos-arm64` et recompilent les cibles modifiées. L’app de développement récupère les ressources, Zig et MoltenVK du paquet de référence, puis le script remplace et signe les exécutables compilés. Garde une copie de tes sauvegardes de test si tu fais évoluer les profils ou le système de fichiers.

Le journal de la compilation du dump est `~/Library/Application Support/Bergamota/Pokémon X/logs/compilation.log`. Les logs émis par Ninja concernent le build du runtime et du lanceur.

## REA et Ghidra

Installe Node.js natif ARM64, un JDK complet ARM64 et une installation officielle de Ghidra compatible. REA documente la combinaison Ghidra 12.2 et JDK 25. Node.js doit répondre aux [prérequis REA](https://github.com/morluto/rea/blob/main/docs/getting-started/installation.md).

```bash
brew install node
brew install --cask temurin@25
export JAVA_HOME="$(/usr/libexec/java_home -v 25)"
# Remplace ce chemin par celui du dossier Ghidra extrait.
export GHIDRA_INSTALL_DIR="$HOME/Applications/ghidra_12.2_PUBLIC"
npx rea-agents@latest doctor --provider ghidra --json
npx rea-agents@latest setup --client codex
npx rea-agents@latest doctor --client codex --json
```

Si le diagnostic signale un décompilateur natif manquant, applique la procédure [Ghidra 12.2 sur Mac ARM64](https://github.com/morluto/rea/blob/main/docs/getting-started/installation.md#macos-arm64-native-decompiler), puis relance le diagnostic. Accepte le plan d’installation REA et redémarre Codex. Vérifie la connexion avec `binary_session`, puis ouvre ton `code.bin` local avec les paramètres ARM confirmés pour ce dump. Les deux cibles d’analyse sont dans [AGENTS.md](../AGENTS.md).

Rizin est facultatif pour ce flux. Installe-le avec `brew install rizin` si tu en as besoin pour inspecter les instructions. Le test de connexion REA ci-dessus porte sur Ghidra.
