# macOS Apple Silicon 1.0.4

## Changements

- Nouveau lanceur avec accès direct aux parties, à l’import de sauvegarde et à trois onglets de réglages.
- Correction des taches noires sur les modèles 3D dans l’intro sur Apple Silicon.
- Synchronisation verticale (VSync) activable dans les réglages d’affichage.
- Correction des recréations répétées de la chaîne de présentation en plein écran. Les vitesses ×2, ×4 et ×8 restent disponibles avec la VSync.
- Mise en mémoire tampon et adaptation de la lecture audio à ×2 pour réduire les coupures quand le jeu ralentit.

## Vérifications

Le bundle ARM64 est signé ad hoc. Sur un Apple M5, les 16 tests du runtime passent. Le rendu de l’intro, la sortie audio à ×2 et les transitions en plein écran de ×1 à ×2, ×4, ×8 puis ×1 ont été vérifiés. Illumis, les combats, les rencontres sauvages et les passages de porte restent à vérifier.

## Mise à jour

Quitte le jeu et le lanceur, puis extrais le ZIP et remplace `Pokémon X.app` dans Applications. Cette version requiert macOS 15 ou ultérieur sur Apple Silicon. Le lanceur retrouve les réglages, les sauvegardes et le jeu déjà compilé dans `~/Library/Application Support/Bergamota/Pokémon X`. Pour une première installation, sélectionne ton dump déchiffré dans le lanceur pour compiler le jeu localement.
