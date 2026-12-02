# Publier une version

Les versions Windows utilisent `win-vX.Y.Z`. Les versions macOS Apple Silicon utilisent `mac-vX.Y.Z`. GitHub a un seul badge Latest par dépôt. Il pointe sur la version stable. Les préversions Mac sont marquées Prerelease jusqu’à validation sur Mac.

Pour chaque version, complète [CHANGELOG.md](../CHANGELOG.md) et ajoute une note dans `docs/releases/<tag>.md`. Résume les nouveautés, les corrections, les tests effectués, les problèmes connus et les étapes de mise à jour. Associe la version au commit publié et vérifie que l’archive contient uniquement le runtime, les outils et les ressources nécessaires. Les éléments générés à partir du dump et les données de parties restent sur la machine du joueur.

```bash
git tag win-v1.0.1
git push origin win-v1.0.1
gh release create win-v1.0.1 dist/Pokemon-X-Windows-x64.zip --verify-tag --title "Windows x64 1.0.1" --notes-file docs/releases/win-v1.0.1.md

git tag mac-v1.0.4
git push origin mac-v1.0.4
gh release create mac-v1.0.4 dist/Pokemon-X-macOS-ARM64.zip --verify-tag --title "macOS Apple Silicon 1.0.4" --notes-file docs/releases/mac-v1.0.4.md --prerelease --latest=false
```
