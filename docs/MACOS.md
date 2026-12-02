# Développement sur Mac Apple Silicon

Utilise macOS 15 ou ultérieur et installe d’abord la préversion Mac dans Applications. Le premier lancement compile ton dump déchiffré. L’app de développement réutilise la même bibliothèque locale. [Préversion macOS](https://github.com/arnaudlegoatdesdev/pokemon-x-native/releases/tag/mac-v1.0.4)

```bash
xcode-select --install
brew install cmake ninja shaderc vulkan-headers
./ports/macos/build.sh
open "dist/Pokémon X Dev.app"
```

Le script accepte le chemin de l’app de référence en argument si elle se trouve ailleurs. CMake récupère les dépendances du runtime au premier build. Les suivants réutilisent `.build/macos-arm64` et recompilent les cibles modifiées. L’app de développement récupère les ressources, Zig et MoltenVK du paquet de référence, puis le script remplace et signe les exécutables compilés. Garde une copie de tes sauvegardes de test si tu fais évoluer les profils ou le système de fichiers.

Le journal de la compilation du dump est `~/Library/Application Support/Bergamota/Pokémon X/logs/compilation.log`. Les logs émis par Ninja concernent le build du runtime et du lanceur.

## REA et Ghidra

Le script installe Node.js et Ghidra ARM64 via Homebrew, qui fournit aussi le JDK requis. Il vérifie Ghidra, lance l’installation de REA pour Codex et vérifie l’enregistrement MCP. La formule Ghidra actuelle fournit le décompilateur natif et dépend d’OpenJDK 25. [Formule Homebrew](https://formulae.brew.sh/formula/ghidra)

```bash
./ports/macos/setup-rea.sh
```

Accepte le plan affiché par REA et redémarre Codex. Vérifie la connexion avec `binary_session`, puis ouvre ton `code.bin` local avec les paramètres ARM confirmés pour ce dump. Les deux cibles d’analyse sont dans [AGENTS.md](../AGENTS.md). Pour utiliser une installation de Ghidra existante, renseigne `GHIDRA_INSTALL_DIR` et `JAVA_HOME` avant de lancer le script. [Guide officiel REA](https://github.com/morluto/rea/blob/main/docs/getting-started/installation.md#macos-arm64-native-decompiler)

Rizin est facultatif pour ce flux. Installe-le avec `brew install rizin` si tu en as besoin pour inspecter les instructions. Le test de connexion REA ci-dessus porte sur Ghidra.
