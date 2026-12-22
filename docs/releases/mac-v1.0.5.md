# macOS Apple Silicon 1.0.5

## Nouveautés

- Choisis le taux de shiny dans **Nouvelle partie** ou **Gérer**. Les sept choix vont du taux d’origine (1 sur 4 096 hors bonus) à environ 1 sur 2. Le choix reste propre à chaque partie, classique ou randomisée, et conserve sa graine.
- En ×2 et ×4, la musique et les bruitages gardent leur tempo normal. Par défaut, F6 active le ×2 et F7 le ×4. Répète le raccourci actif pour revenir à ×1. Le ×8 reste muet.
- Ce build utilise le même moteur et les mêmes préréglages shiny que Windows 1.0.5.

## Vérifications et limites

Les 16 tests du moteur passent sur Apple Silicon. Les essais en jeu sur Mac ont couvert le réglage de taux, une rencontre shiny et la musique de la Route 2 à l’entrée et à la sortie d’un combat sauvage en ×2 et ×4, puis au retour en ×1. De brèves coupures audio ont été mesurées en ×4 sous charge. Le paquet ARM64 est signé localement (signature ad hoc).

Le taux modifié s’applique aux nouveaux tirages compatibles. Il ne garantit aucune rencontre et ne supprime pas les restrictions du jeu. Si le code du jeu n’est pas reconnu, sélectionne **Original** pour démarrer sans modification.

## Installation et mise à jour

Télécharge **Pokemon-X-macOS-ARM64-1.0.5.zip** pour macOS 15 ou ultérieur sur Apple Silicon. Ferme le jeu et le lanceur, extrais l’archive et remplace `Pokémon X.app` dans Applications. Tes parties et ta bibliothèque restent dans `~/Library/Application Support/Bergamota/Pokémon X`. Pour une première installation, sélectionne ton dump déchiffré dans le lanceur.
