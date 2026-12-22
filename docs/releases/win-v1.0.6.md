# Windows x64 1.0.6 · Plug & Play

## Premier lancement

1. Télécharge **Pokemon-X-Windows-x64-1.0.6.zip** et choisis **Extraire tout** dans un dossier où tu peux écrire.
2. Ouvre **Pokemon X.exe**. Clique sur **Choisir le fichier du jeu**.
3. Sélectionne ta copie déchiffrée de Pokémon X au format `.3ds` ou `.cxi`. Laisse la préparation se terminer, puis choisis **Nouvelle partie** ou ta sauvegarde.

Le ZIP inclut le compilateur. Tu n’as plus de commande PowerShell à lancer, de fichier `player.toml` à créer ni de logiciel de développement à installer. La première compilation peut prendre plusieurs minutes. Ensuite, ouvre simplement **Pokemon X.exe**.

Le fichier du jeu reste sur ton PC et doit rester accessible. Il n’est pas inclus dans le ZIP. Le rendu nécessite un pilote graphique compatible Vulkan.

## Mise à jour depuis la 1.0.5

Ferme le jeu, fais une copie de sauvegarde et copie le contenu du nouveau dossier `Pokemon X` dans l’ancien. Conserve `profiles`, `user`, `player.toml` et `0004000000055D00.dll` s’ils existent. Les installations déjà prêtes ouvrent directement le menu. Si tu as déplacé le jeu, sélectionne à nouveau le fichier.

La randomisation, les taux de shiny personnalisés et le son à vitesse normale en ×2 et ×4 restent disponibles.

## Vérifications et limites

Les tests automatisés sous Windows x64 couvrent le moteur, le menu, les profils et la préparation depuis le ZIP avec le compilateur fourni. Les tests de premier lancement utilisent des fichiers synthétiques, avec des espaces et des accents dans les chemins. Une partie réelle sur PC reste à vérifier.
