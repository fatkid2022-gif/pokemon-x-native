# Windows x64 1.0.5

## Nouveautés

- Choisis le taux de shiny dans **Nouvelle partie** ou **Gérer**. Utilise l’un des 15 choix proposés ou sélectionne **Personnalisé** pour saisir un nombre entier de 1 à 4 096. Par exemple, saisis `123` pour 1 chance sur 123. Le choix reste propre à chaque partie, classique ou randomisée, et conserve sa graine.
- En ×2 et ×4, la musique et les bruitages gardent leur tempo normal. Par défaut, F6 active le ×2 et F7 le ×4. Répète le raccourci actif pour revenir à ×1. Le ×8 reste muet.
- Ce build utilise le même moteur et les mêmes préréglages shiny que macOS 1.0.5.

## Vérifications et limites

Le contrôle automatisé sur Windows x64 couvre le moteur, la cadence audio en ×1, ×2, ×4 puis ×1, le chargement du menu WPF et les 15 choix, la saisie personnalisée et la migration des anciens profils de test. La sortie audio et le rendu en combat de cette archive restent à vérifier en jeu sur PC. De brèves coupures audio sont possibles sous forte charge, notamment en ×4.

**Original** conserve les règles du jeu, y compris ses bonus. Un taux personnalisé remplace le taux de base pour les nouveaux tirages compatibles. Il ne modifie ni les Pokémon déjà obtenus ni les rencontres verrouillées par le jeu. Les taux très élevés, en particulier 1 sur 1, peuvent ralentir certains chargements. Si le code du jeu n’est pas reconnu, sélectionne **Original** pour démarrer sans modification.

## Installation et mise à jour

Télécharge **Pokemon-X-Windows-x64-1.0.5.zip**. Pour une première installation, extrais le dossier complet et suis `Install.txt` avec ton propre dump déchiffré.

Pour une mise à jour, ferme le jeu, sauvegarde ton dossier et copie le contenu du dossier extrait dans l’installation actuelle. Conserve `profiles`, `user`, `player.toml` et ta bibliothèque `0004000000055D00.dll`. Ouvre `Pokemon X.exe`. Si une ancienne bibliothèque nécessite une recompilation, mets `player.toml` de côté avant de relancer `Prepare-Game.ps1`, puis restaure tes réglages.
