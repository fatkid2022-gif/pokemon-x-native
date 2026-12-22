# macOS Apple Silicon 1.0.5

## Nouveautés

- Choisis le taux de shiny dans **Nouvelle partie** ou **Gérer**. Utilise l’un des 15 choix proposés ou sélectionne **Personnalisé** pour saisir un nombre entier de 1 à 4 096. Par exemple, saisis `123` pour 1 chance sur 123. Le choix reste propre à chaque partie, classique ou randomisée, et conserve sa graine.
- En ×2 et ×4, la musique et les bruitages gardent leur tempo normal. Par défaut, F6 active le ×2 et F7 le ×4. Répète le raccourci actif pour revenir à ×1. Le ×8 reste muet.
- Ce build utilise le même moteur et les mêmes préréglages shiny que Windows 1.0.5.

## Vérifications et limites

Les 16 tests du moteur passent sur Apple Silicon. Les essais en jeu sur Mac ont couvert le réglage de taux, une rencontre shiny et la musique de la Route 2 à l’entrée et à la sortie d’un combat sauvage en ×2 et ×4, puis au retour en ×1. Les valeurs 1 sur 123 et 1 sur 1 ont été testées en jeu. De brèves coupures audio ont été mesurées sous charge, notamment en ×4 et lors du premier chargement des shaders. Le paquet ARM64 est signé localement (signature ad hoc).

**Original** conserve les règles du jeu, y compris ses bonus. Un taux personnalisé remplace le taux de base pour les nouveaux tirages compatibles. Il ne modifie ni les Pokémon déjà obtenus ni les rencontres verrouillées par le jeu. Les taux très élevés, en particulier 1 sur 1, peuvent ralentir certains chargements. Si le code du jeu n’est pas reconnu, sélectionne **Original** pour démarrer sans modification.

## Installation et mise à jour

Télécharge **Pokemon-X-macOS-ARM64-1.0.5.zip** pour macOS 15 ou ultérieur sur Apple Silicon. Ferme le jeu et le lanceur, extrais l’archive et remplace `Pokémon X.app` dans Applications. Tes parties et ta bibliothèque restent dans `~/Library/Application Support/Bergamota/Pokémon X`. Pour une première installation, sélectionne ton dump déchiffré dans le lanceur.
