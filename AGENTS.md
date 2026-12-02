# Contexte du projet

Le projet vise Pokémon X sur Windows x64 et macOS ARM64. Le code ARM11 est recompilé en C puis assemblé dans une bibliothèque locale. Le runtime partagé se trouve dans `runtime/`. Les lanceurs WPF et SDL3/ImGui se trouvent respectivement dans `ports/windows` et `ports/macos`.

## Comportement attendu

- En vitesse normale, conserver la logique à 30 ticks/s. Le mode 60 FPS présente une image intermédiaire calculée par le runtime Vulkan. L’interpolation actuelle est dans `runtime/src/vk/between.cpp`, et la présentation dans `runtime/src/vk/present.cpp`.
- Réglages du lanceur pour le 30/60 FPS, le 1080p ou la définition native, et les commandes reconfigurables. La manette SDL est reconnue automatiquement.
- Jusqu’à cinq parties nommées. Afficher les parties utilisées et une commande Nouvelle partie. Chaque partie a ses données, ses options de randomisation et sa graine. Les suppressions passent par l’archivage du profil.
- Les modes ×2, ×4 et ×8 accélèrent volontairement le jeu. Sur la branche audio expérimentale, le DSP joue à sa vitesse d’origine en ×2 et ×4 dans Pokémon X. Les raccourcis clavier et manette sont configurables.
- Sur Mac, la compilation du dump au premier lancement est distincte du build incrémental du runtime. `ports/macos/build.sh` produit le lanceur de développement. Les données utilisateur sont sous `~/Library/Application Support/Bergamota/Pokémon X`.

## Validation et REA

- Valider en priorité Illumis avec rotation de caméra, combat 3D avec HUD, rencontre sauvage et passage de porte. Distinguer les résultats de captures et mesures Windows des vérifications sur Apple Silicon. Le cache des shaders peut modifier la fluidité au premier passage.
- Réserver REA sur `code.bin` aux matrices caméra/projection et aux routines de fondu/transition. Pour chaque adresse proposée, conserver la révision du dump et les instructions de preuve. Les dumps, sauvegardes et journaux locaux restent hors du dépôt.
- Maintenir les notes par plateforme dans [CHANGELOG.md](CHANGELOG.md) et `docs/releases/`. La version de référence Windows est `win-v1.0.0`. La préversion Mac importée est `mac-v1.0.3`.
