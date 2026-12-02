import argparse
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile


PORT = Path(__file__).resolve().parent
RUNTIME = PORT.parent.parent / "runtime"
FILES = (
    "Pokemon X.exe",
    "Pokemon X.ico",
    "player.exe",
    "launcher-gamepad.dll",
    "libc++.dll",
    "libunwind.dll",
    "randomizer/LICENSE-Randomizer-ZX.txt",
    "randomizer/PokeRandoZX.jar",
    "randomizer/Sources.txt",
    "randomizer/XYRandomizer.class",
    "randomizer/XYRandomizer$PlayableStarterHandler.class",
    "randomizer/XYRandomizer.java",
)

INSTALL = """Pokémon X pour Windows x64

1. Extrais le dossier complet de l’archive.
2. Installe Clang ou GCC pour préparer ton dump déchiffré.
   Avec MSYS2 dans le terminal CLANG64, utilise
   pacman -S mingw-w64-clang-x86_64-clang
3. Lance Prepare-Game.ps1 depuis PowerShell et sélectionne ton dump.
   Si ton compilateur est hors du PATH, indique son chemin.
   .\\Prepare-Game.ps1 -Compiler 'C:\\msys64\\clang64\\bin\\clang.exe'
4. Après la compilation, ouvre Pokemon X.exe.

Pour une installation déjà préparée, garde ta bibliothèque locale, tes profils
et ton player.toml. Le ZIP contient le runtime, le lanceur et le randomizer.
"""


def main():
    parser = argparse.ArgumentParser(description="Package the Windows runtime and launcher.")
    parser.add_argument("installation", type=Path)
    parser.add_argument("recompiler", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()

    java = args.installation / "randomizer/java"
    if not (java / "bin/java.exe").is_file():
        parser.error("The installation has no bundled Windows randomizer JRE.")
    manifest = {name: args.installation / name for name in FILES}
    for path in java.rglob("*"):
        if path.is_file():
            manifest[path.relative_to(args.installation).as_posix()] = path
    manifest["3dsrecomp.exe"] = args.recompiler
    manifest["Prepare-Game.ps1"] = PORT / "Prepare-Game.ps1"
    for name in ("LICENSE", "LICENSE-3dsrecomp", "LICENSE-zakuro"):
        manifest[f"Licences/{name}.txt"] = RUNTIME / name

    for path in manifest.values():
        if not path.is_file():
            parser.error(f"Missing package file: {path}")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    temporary = args.output.with_suffix(".tmp")
    try:
        with ZipFile(temporary, "w", compression=ZIP_DEFLATED, compresslevel=6) as archive:
            for name, path in manifest.items():
                archive.write(path, f"Pokemon X/{name}")
            archive.writestr("Pokemon X/Install.txt", INSTALL)
        temporary.replace(args.output)
    finally:
        temporary.unlink(missing_ok=True)
    print(args.output)


if __name__ == "__main__":
    main()
