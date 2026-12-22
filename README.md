# Pokémon X natif

Port de Pokémon X avec un runtime C/C++ et un rendu Vulkan. Le jeu est compilé localement à partir du dump déchiffré du joueur.

| Plateforme | Version actuelle | Statut |
|---|---|---|
| Windows x64 | [win-v1.0.5](https://github.com/arnaudlegoatdesdev/pokemon-x-native/releases/tag/win-v1.0.5) | Release |
| macOS Apple Silicon | [mac-v1.0.5](https://github.com/arnaudlegoatdesdev/pokemon-x-native/releases/tag/mac-v1.0.5) | Préversion testée sur Apple Silicon |

Les notes et l’historique sont dans [CHANGELOG.md](CHANGELOG.md). Sur les deux plateformes, choisis parmi 15 taux shiny ou saisis le tien dans **Gérer → Taux de shiny → Personnalisé**. Saisis par exemple `150` pour 1 chance sur 150. En ×2 et ×4, le son garde son tempo normal. Le ×8 reste muet.

## Développer

- [Compiler sur macOS Apple Silicon et configurer REA](docs/MACOS.md)
- [Préparer le jeu et recompiler le lanceur Windows](docs/WINDOWS.md)
- [Reprendre le projet dans Codex](AGENTS.md)
- [Publier une release et rédiger ses notes](docs/RELEASES.md)

Le dossier `runtime/` contient le code C, C++, assembleur et GLSL, dérivé de [Bergamota](https://github.com/ShiromiyaG/Bergamota), révision `21007338e0655b675ab116273e602ff7d37e28e6`. Les lanceurs et l’adaptateur pour [Universal Pokémon Randomizer ZX](https://github.com/Ajarmar/universal-pokemon-randomizer-zx) sont dans `ports/`. Les licences amont sont dans `runtime/`.
