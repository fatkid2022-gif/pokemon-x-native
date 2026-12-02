#!/usr/bin/env bash
set -euo pipefail

if [[ $# != 2 || ! "$1" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ || ! "$2" =~ ^[0-9]+$ ]]; then
    echo "Usage: $0 version numéro-de-build" >&2
    exit 2
fi

root="$(cd -- "$(dirname -- "$0")/../.." && pwd)"
dist="$root/dist"
source_app="$dist/Pokémon X Dev.app"
if [[ ! -d "$source_app" ]]; then
    echo "Génère d’abord l’application avec ports/macos/build.sh." >&2
    exit 1
fi

temporary="$(mktemp -d "$dist/.package-macos.XXXXXXXX")"
trap 'rm -rf -- "$temporary"' EXIT
mkdir "$temporary/release"
app="$temporary/release/Pokémon X.app"
ditto "$source_app" "$app"
plist="$app/Contents/Info.plist"
/usr/libexec/PlistBuddy -c "Set :CFBundleShortVersionString $1" "$plist"
/usr/libexec/PlistBuddy -c "Set :CFBundleVersion $2" "$plist"
codesign --force --sign - "$app"
codesign --verify --deep --strict "$app"

output="$dist/Pokemon-X-macOS-ARM64-$1.zip"
ditto -c -k --sequesterRsrc "$temporary/release" "$temporary/app.zip"
mv -- "$temporary/app.zip" "$output"
echo "$output"
