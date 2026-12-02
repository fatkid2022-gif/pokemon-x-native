#!/usr/bin/env bash
set -euo pipefail

root="$(cd -- "$(dirname -- "$0")/../.." && pwd)"
base="${1:-/Applications/Pokémon X.app}"
build="$root/.build/macos-arm64"
destination="$root/dist/Pokémon X Dev.app"

if [[ "$(uname -s)" != Darwin || "$(uname -m)" != arm64 ]]; then
    echo "Ce build doit tourner sur un Mac Apple Silicon en mode ARM64." >&2
    exit 1
fi

for tool in cmake ninja brew git ditto codesign xcode-select; do
    if ! command -v "$tool" >/dev/null; then
        echo "Outil manquant : $tool. Voir docs/MACOS.md." >&2
        exit 1
    fi
done
xcode-select -p >/dev/null
if [[ ! -f "$base/Contents/Resources/MoltenVK_icd.json" ||
      ! -f "$base/Contents/Frameworks/libvulkan.1.dylib" ||
      ! -x "$base/Contents/Resources/zig/zig" ]]; then
    echo "Indique le chemin de l’application extraite de la release macOS." >&2
    exit 1
fi
base="$(cd -- "$base" && pwd)"
headers="$(brew --prefix vulkan-headers)/include"
glslc="$(brew --prefix shaderc)/bin/glslc"
if [[ ! -f "$headers/vulkan/vulkan.h" || ! -x "$glslc" ]]; then
    echo "Installe vulkan-headers et shaderc avec Homebrew." >&2
    exit 1
fi

cmake -S "$root/runtime" -B "$build" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_OSX_ARCHITECTURES=arm64 \
    -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0 \
    -DRUNTIME_VULKAN=ON \
    "-DVulkan_INCLUDE_DIR=$headers" \
    "-DVulkan_LIBRARY=$base/Contents/Frameworks/libvulkan.1.dylib" \
    "-DVulkan_GLSLC_EXECUTABLE=$glslc" \
    "-DRUNTIME_XY_LAUNCHER=$root/ports/macos/launcher.cpp"
cmake --build "$build" --target player 3dsrecomp xy_launcher

mkdir -p "$root/dist"
temporary="$(mktemp -d "$root/dist/.build-macos.XXXXXXXX")"
trap 'rm -rf -- "$temporary"' EXIT
app="$temporary/Pokémon X Dev.app"
ditto "$base" "$app"
for executable in player 3dsrecomp xy_launcher; do
    install -m 755 "$build/$executable" "$app/Contents/MacOS/$executable"
done
for executable in player 3dsrecomp; do
    codesign --force --sign - "$app/Contents/MacOS/$executable"
done
codesign --force --sign - "$app"
codesign --verify --deep --strict "$app"

if [[ -e "$destination" ]]; then
    mv -- "$destination" "$temporary/previous.app"
fi
if ! mv -- "$app" "$destination"; then
    if [[ -d "$temporary/previous.app" ]]; then
        mv -- "$temporary/previous.app" "$destination"
    fi
    exit 1
fi
echo "$destination"
