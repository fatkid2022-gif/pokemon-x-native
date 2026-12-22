# Tester le son en ×2 et ×4 sur Windows et Mac

Sur Windows, ouvre `Pokemon X.exe` depuis [l’installation préparée](WINDOWS.md) et passe aux étapes numérotées. Sur Mac, ouvre le lanceur installé.

Pour tester depuis ton clone sur Mac, avec les dépendances décrites dans le [guide macOS](MACOS.md) et Pokémon X installé dans Applications, lance ces commandes.

```bash
git fetch origin
git switch main
git pull --ff-only
./ports/macos/build.sh
open "dist/Pokémon X Dev.app"
```

1. Charge une partie de test près des hautes herbes de la Route 2. Écoute quelques notes de la musique et ouvre le menu pour entendre ses bruitages.
2. Appuie sur F6 pour passer en ×2, puis sur F7 pour passer en ×4. À chaque passage, le déplacement s’accélère et le morceau continue au même tempo. Les clics du menu gardent leur timbre.
3. En ×4, entre dans les herbes. Écoute l’arrivée de la musique de combat et le cri du Pokémon. Fuis avec le bouton de l’écran du bas et écoute la reprise de la musique de la route.
4. Appuie de nouveau sur F7 pour revenir à ×1. Écoute la continuité de la musique pendant que le déplacement retrouve sa vitesse normale. Sur un clavier Apple qui réserve les touches de fonction aux actions système, utilise aussi Fn.

Pour enregistrer les changements de vitesse et les sources audio, quitte l’app puis lance la version de développement avec les traces actives.

```bash
RUNTIME_AUDIO_TRACE=1 RUNTIME_SPEED_STATS=1 "./dist/Pokémon X Dev.app/Contents/MacOS/xy_launcher"
```

Le journal de la partie se trouve dans `~/Library/Application Support/Bergamota/Pokémon X/logs/jeu.log`. Les sources `aac-stream` correspondent aux tampons écrits par le décodeur AAC. Les sources `adpcm-sample` correspondent aux échantillons ADPCM des voix du DSP. Pour un replay automatisé avec `RUNTIME_PLAY_INPUT`, `RUNTIME_PLAY_SPEED_INPUT` accepte un fichier de lignes `vblank multiplicateur`.

Le replay Windows de référence a enchaîné ×1, ×2, ×4 et ×1 sur la Route 2. Le jeu a atteint environ 60, 120 et 239 rafraîchissements internes par seconde, avec environ 205 blocs DSP par seconde à chaque vitesse. Les paquets AAC identifient la musique de la route, celle du combat sauvage et la reprise de la route. Les échantillons ADPCM ont été observés sur des voix distinctes avant le mixage.
