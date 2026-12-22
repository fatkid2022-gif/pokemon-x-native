# Windows x64 1.0.5

## Nouveautés

- Choisis le taux de shiny dans **Nouvelle partie** ou **Gérer**. Les sept choix vont du taux d’origine (1 sur 4 096 hors bonus) à environ 1 sur 2. Le choix reste propre à chaque partie, classique ou randomisée, et conserve sa graine.
- En ×2 et ×4, la musique et les bruitages gardent leur tempo normal. Par défaut, F6 active le ×2 et F7 le ×4. Répète le raccourci actif pour revenir à ×1. Le ×8 reste muet.
- Ce build utilise le même moteur et les mêmes préréglages shiny que macOS 1.0.5.

## Vérifications et limites

Le contrôle automatisé sur Windows x64 couvre le moteur, la cadence audio en ×1, ×2, ×4 puis ×1, le chargement du menu WPF et les sept choix de taux sur des profils de test. La sortie audio et le rendu en combat de cette archive restent à vérifier en jeu sur PC. Des coupures brèves sont possibles en ×4 sous forte charge.

Le taux modifié s’applique aux nouveaux tirages compatibles. Il ne garantit aucune rencontre et ne supprime pas les restrictions du jeu. Si le code du jeu n’est pas reconnu, sélectionne **Original** pour démarrer sans modification.

## Installation et mise à jour

Télécharge **Pokemon-X-Windows-x64-1.0.5.zip**. Pour une première installation, extrais le dossier complet et suis `Install.txt` avec ton propre dump déchiffré.

Pour une mise à jour, ferme le jeu, sauvegarde ton dossier et copie le contenu du dossier extrait dans l’installation actuelle. Conserve `profiles`, `user`, `player.toml` et ta bibliothèque `0004000000055D00.dll`. Ouvre `Pokemon X.exe`. Si une ancienne bibliothèque nécessite une recompilation, mets `player.toml` de côté avant de relancer `Prepare-Game.ps1`, puis restaure tes réglages.
