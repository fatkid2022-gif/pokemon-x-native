# Publier une version

Les versions Windows utilisent `win-vX.Y.Z`. Les versions macOS Apple Silicon utilisent `mac-vX.Y.Z`. GitHub a un seul badge Latest par dépôt. Il pointe sur la version stable. Les préversions Mac sont marquées Prerelease jusqu’à validation sur Mac.

Pour chaque version, complète [CHANGELOG.md](../CHANGELOG.md) et ajoute une note dans `docs/releases/<tag>.md`. Résume les nouveautés, les corrections, les tests effectués, les problèmes connus et les étapes de mise à jour. Associe la version au commit publié et vérifie que l’archive contient uniquement le runtime, les outils et les ressources nécessaires. Les éléments générés à partir du dump et les données de parties restent sur la machine du joueur.

Sur Windows, mets à jour les versions d’assembly dans `ports/windows/Launcher.cs` puis récupère le ZIP du [workflow Windows x64](WINDOWS.md#recompiler-les-exécutables) au commit à publier. Sur Mac, mets à jour la version passée à `SDL_SetAppMetadata` dans le lanceur, lance `./ports/macos/build.sh`, puis `./ports/macos/package.sh 1.0.5 6`. Le second numéro correspond à `CFBundleVersion` et doit augmenter à chaque release. Le script signe et vérifie le nouveau bundle avant de créer le ZIP.

```bash
git tag win-v1.0.6
git push origin win-v1.0.6
gh release create win-v1.0.6 dist/Pokemon-X-Windows-x64-1.0.6.zip --verify-tag --title "Windows x64 1.0.6 · Portable" --notes-file docs/releases/win-v1.0.6.md

git tag mac-v1.0.5
git push origin mac-v1.0.5
gh release create mac-v1.0.5 dist/Pokemon-X-macOS-ARM64-1.0.5.zip --verify-tag --title "macOS Apple Silicon 1.0.5" --notes-file docs/releases/mac-v1.0.5.md --prerelease --latest=false
```
