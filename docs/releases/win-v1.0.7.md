# Windows x64 1.0.7 · Réactivité du clavier et de la manette

## Ce qui change

- Le moteur continue de lire le clavier, les boutons et le stick pendant les attentes de synchronisation Vulkan. Un appui bref détecté entre deux lectures du jeu reste disponible à la lecture suivante.
- Après un ralentissement, le moteur affiche l’image la plus récente. Il évite de remettre une image identique dans la file quand le jeu prépare la suivante. La vitesse normale et les modes 30 et 60 FPS sont conservés.
- Le lanceur interroge la manette plus souvent dans les menus. Tu peux aussi régler la **Synchro verticale (VSync)** depuis **Paramètres → Affichage**. Commence avec tes réglages actuels. Si le décalage persiste, essaie **Désactivée**. Réactive-la si l’image se déchire.

## Mise à jour

Ferme le jeu et le lanceur. Fais une copie du dossier actuel, extrais **Pokemon-X-Windows-x64-1.0.7.zip**, puis copie le contenu du dossier `Pokemon X` dans le précédent. Conserve `profiles`, `user`, `player.toml` et `0004000000055D00.dll`. Si ta 1.0.6 est déjà prête, tu peux reprendre ta partie sans nouvelle compilation.

Pour une première installation, extrais tout le ZIP, ouvre **Pokemon X.exe** et choisis ton propre fichier de jeu déchiffré. Le compilateur est inclus. Le jeu et les sauvegardes restent sur ton PC.

## Tests et limites

Tests du moteur et du lanceur, essais sous Windows 11 en 1080p avec interpolation et VSync, parcours d’Illumis, passage de porte et rencontre sauvage sur la Route 2. Le test des commandes utilise des événements clavier simulés et une manette SDL virtuelle. Le délai réel dépend aussi de la manette, de sa connexion, de l’écran et de la scène.

Sur un écran 60 Hz, trois séries alternées des deux versions ont mesuré le temps entre l’envoi de la commande et la première lecture par le service d’entrée du jeu. Pour 240 appuis de 42 ms sur la manette virtuelle, la moyenne passe de **17,6 à 9,7 ms**. Sur 144 appuis de 7 ms, le jeu en a reçu **58 en 1.0.6 et 144 en 1.0.7**, au clavier comme à la manette. Ces mesures en local excluent la connexion physique et le temps d’affichage. La perte de focus annule les commandes en attente.

La logique du jeu reste à 30 ticks par seconde. Plusieurs pressions identiques reçues avant une même lecture peuvent compter pour une seule. Si Select sert de modificateur d’accélération, un appui bref sur Select seul est transmis au relâchement.
