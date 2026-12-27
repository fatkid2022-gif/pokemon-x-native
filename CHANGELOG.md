# Historique des versions

## Windows

### [win-v1.0.7](docs/releases/win-v1.0.7.md) · 27 décembre 2026

- Lecture du clavier et de la manette pendant les attentes Vulkan. Les pressions très courtes et les mouvements rapides du stick sont conservés pour la prochaine lecture du jeu.
- Affichage de l’image la plus récente après un ralentissement. La logique reste à 30 ticks par seconde, avec interpolation à 60 FPS au choix.
- Réglage de la VSync dans le lanceur Windows et lecture plus fréquente de la manette dans ses menus.

### [win-v1.0.6](docs/releases/win-v1.0.6.md) · 22 décembre 2026

- Première préparation intégrée à `Pokemon X.exe` avec sélection du fichier, vérification du titre, progression et annulation.
- Clang et l’éditeur de liens sont fournis dans le ZIP. Plus de script PowerShell à exécuter ni de compilateur à installer.
- Création automatique de `player.toml`, reprise des installations existantes et réparation des chemins manquants si le jeu a été déplacé.

### [win-v1.0.5](docs/releases/win-v1.0.5.md) · 22 décembre 2026

- Taux de shiny réglable par partie à la création et dans Gérer, avec 15 choix et un taux personnalisé de 1 sur 1 à 1 sur 4 096, en classique et en randomisé.
- Musiques et bruitages à vitesse normale en ×2 et ×4. Le ×8 reste muet. De brèves coupures restent possibles sous charge, notamment en ×4.
- Conservation du taux d’origine pour les profils Windows existants. La modification du taux préserve la graine et les options de randomisation.

### win-v1.0.0 · 2 décembre 2026 · stable

- Première publication GitHub du build Windows x64 existant.
- Rendu Vulkan avec 1080p et interpolation 30/60 FPS. Réglages du rendu et commandes reconfigurables.
- Lanceur WPF avec icône du jeu et manette reconnue automatiquement.
- Jusqu’à cinq profils nommés, affichage des parties utilisées et suppression par archivage.
- Randomisation par partie avec choix des catégories, via Universal Pokémon Randomizer ZX.
- Accélération ×2, ×4, ×8 avec raccourcis clavier et manette. Son maintenu à ×2.
- Le ZIP prépare le jeu localement à partir du dump déchiffré.

## macOS Apple Silicon

### [mac-v1.0.7](docs/releases/mac-v1.0.7.md) · 27 décembre 2026 · préversion

- Même correction des commandes et de la file d’affichage que sur Windows. Les raccourcis d’accélération et les réglages existants sont conservés.
- Compilation, tests du moteur et contrôle de la signature du paquet sur un exécuteur macOS ARM64. Les essais en jeu restent à faire sur Mac.

### [mac-v1.0.5](docs/releases/mac-v1.0.5.md) · 22 décembre 2026 · préversion

- Taux de shiny réglable par partie à la création et dans Gérer, avec 15 choix et un taux personnalisé de 1 sur 1 à 1 sur 4 096, en classique et en randomisé.
- Musiques et bruitages à vitesse normale en ×2 et ×4. Le ×8 reste muet. De brèves coupures restent possibles sous charge, notamment en ×4.

### mac-v1.0.4 · 2 décembre 2026 · préversion

- Stabilisation du rendu des personnages entre les passes graphiques sur Apple Silicon, en vitesse normale et accélérée.
- Accueil réorganisé autour des sauvegardes. Réglages d’affichage, d’accélération et de commandes regroupés par onglet.
- Option de synchronisation verticale (VSync) dans les réglages d’affichage du lanceur.
- Passage en plein écran plus stable et accélération plus fluide avec la VSync. Mise en mémoire tampon du son à ×2 pour réduire les coupures.

### mac-v1.0.3 · 2 décembre 2026 · préversion

- Coins transparents et arrondis dans le Dock, avec le visuel 3DS agrandi.
- Même icône dans le lanceur et dans le jeu.
- Paquet ARM64 et signature du bundle vérifiés depuis Windows. Démarrage et rendu à confirmer sur Mac physique.

### mac-v1.0.2 · version de travail antérieure

- Signature ad hoc de l’ensemble du bundle et préparation des dépendances ARM64.
- Icône d’origine agrandie pour les grandes tailles.

### mac-v1.0.1 · version de travail antérieure

- Correction du lancement des sous-processus sur macOS et prise en compte des chemins contenant des espaces.
- Lanceur ARM64 avec sélection du dump et compilation locale au premier lancement.
