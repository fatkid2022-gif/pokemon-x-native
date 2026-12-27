# Publier une version

Les versions Windows utilisent `win-vX.Y.Z`. Les versions macOS Apple Silicon utilisent `mac-vX.Y.Z`. GitHub a un seul badge Latest par dépôt. Il pointe sur la version stable. Les préversions Mac sont marquées Prerelease jusqu’à validation sur Mac.

Pour chaque version, complète [CHANGELOG.md](../CHANGELOG.md) et ajoute une note dans `docs/releases/<tag>.md`. Résume les nouveautés, les corrections, les tests effectués, les problèmes connus et les étapes de mise à jour. Associe la version au commit publié et vérifie que l’archive contient uniquement le runtime, les outils et les ressources nécessaires. Les éléments générés à partir du dump et les données de parties restent sur la machine du joueur.

Sur Windows, mets à jour les versions d’assembly dans `ports/windows/Launcher.cs` puis récupère le ZIP du [workflow Windows x64](WINDOWS.md#recompiler-les-exécutables) au commit à publier. Sur Mac, mets à jour la version passée à `SDL_SetAppMetadata` dans le lanceur, lance `./ports/macos/build.sh`, puis `./ports/macos/package.sh 1.0.7 7`. Le second numéro correspond à `CFBundleVersion` et doit augmenter à chaque release. Le script signe et vérifie le nouveau bundle avant de créer le ZIP.

Le [workflow macOS ARM64](../.github/workflows/macos.yml) peut aussi générer le ZIP depuis une branche `release/*` qui modifie le runtime, le port Mac ou le workflow. Mets à jour `VERSION` et `BUILD_NUMBER` dans le workflow en même temps que le lanceur. Il vérifie l’archive de référence, recompile les trois exécutables et teste le moteur. Récupère l’artefact `macos-arm64` du commit à publier. Vérifie le SHA-256 du ZIP au regard du journal de compilation avant de le joindre à la préversion.

### Dépôt direct dans un brouillon

Pour éviter de consommer le quota de stockage des artefacts Actions, crée un brouillon pour le SHA complet de la branche `release/*` dès son envoi, avant la fin des tests. Par exemple, utilise `gh release create win-v1.0.7 --draft --target "$(git rev-parse HEAD)" --title "Windows x64 1.0.7" --notes-file docs/releases/win-v1.0.7.md`. Sur Mac, adapte le tag, le titre et les notes puis ajoute `--prerelease --latest=false`.

Les workflows peuvent joindre un ZIP au brouillon de la même version si son SHA correspond. Ils ne remplacent aucun fichier existant et ne publient rien automatiquement. Sans brouillon correspondant, le ZIP est envoyé comme artefact Actions. Pour publier un brouillon, télécharge et vérifie son ZIP, pousse le tag du commit contrôlé puis utilise `gh release edit <tag> --draft=false`. Réserve les commandes de création ci-dessous au cas où la release n’existe pas encore.

### Publication à partir des artefacts

```bash
git tag win-v1.0.7
git push origin win-v1.0.7
gh release create win-v1.0.7 dist/Pokemon-X-Windows-x64-1.0.7.zip --verify-tag --title "Windows x64 1.0.7 · Portable" --notes-file docs/releases/win-v1.0.7.md

git tag mac-v1.0.7
git push origin mac-v1.0.7
gh release create mac-v1.0.7 dist/Pokemon-X-macOS-ARM64-1.0.7.zip --verify-tag --title "macOS Apple Silicon 1.0.7" --notes-file docs/releases/mac-v1.0.7.md --prerelease --latest=false
```
