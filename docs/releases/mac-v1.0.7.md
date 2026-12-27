# macOS Apple Silicon 1.0.7 · Réactivité des commandes

## Ce qui change

Le moteur lit les commandes pendant les attentes d’affichage. Les appuis brefs détectés au clavier ou à la manette restent disponibles jusqu’à la prochaine lecture du jeu. Le moteur privilégie l’image la plus récente quand plusieurs attendent après un ralentissement.

Le 60 FPS interpolé et les raccourcis d’accélération restent disponibles. Si les commandes semblent encore lentes, essaie de désactiver la synchronisation verticale dans **Réglages → Affichage**. Réactive-la si l’image se déchire.

## Mise à jour

Télécharge **Pokemon-X-macOS-ARM64-1.0.7.zip** pour macOS 15 ou ultérieur sur Apple Silicon. Ferme le jeu et le lanceur, extrais le ZIP et remplace `Pokémon X.app` dans Applications. Conserve le dossier `~/Library/Application Support/Bergamota/Pokémon X` qui contient les parties et la bibliothèque compilée.

Pour une première installation, choisis ta propre copie déchiffrée dans le lanceur.

## Tests et limites

Préversion compilée sur macOS ARM64 avec les tests du moteur, dont la manette virtuelle SDL. Le paquet utilise une signature ad hoc vérifiée après extraction. Les essais en jeu ont été réalisés sur Windows 11. La latence en jeu et le rendu sur un Mac physique restent à confirmer.
