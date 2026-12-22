import argparse
import hashlib
import shutil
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

TOOLCHAIN = "llvm-mingw-20261215-ucrt-x86_64"
TOOLCHAIN_SHA256 = "3a8a99a53ba23f48e8f9c41214e3170a97aeb1b0b7d9dd2eb4e2c514669a2797"

INSTALL = r"""Pokémon X pour Windows x64

1. Extrais tout le ZIP dans un dossier où tu peux écrire, par exemple C:\Jeux.
2. Ouvre Pokemon X.exe et clique sur « Choisir le fichier du jeu ».
3. Sélectionne ta copie déchiffrée de Pokémon X (.3ds ou .cxi).
   Le jeu reste sur ton PC. La première préparation peut prendre plusieurs minutes.
4. Choisis « Nouvelle partie » ou reprends ta sauvegarde.

Aux lancements suivants, ouvre simplement Pokemon X.exe. Garde le fichier
du jeu à son emplacement. Le compilateur est inclus. Aucun script à lancer.

Pour mettre à jour une ancienne installation, ferme le jeu, fais une copie
de sauvegarde et copie le contenu de ce dossier dans l’ancien. Conserve
profiles, user, player.toml et 0004000000055D00.dll s’ils existent.
"""


def add_compiler(archive, path):
    with path.open("rb") as source:
        digest = hashlib.sha256()
        for block in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(block)
    if digest.hexdigest() != TOOLCHAIN_SHA256:
        raise ValueError(f"Unexpected {TOOLCHAIN}.zip checksum")

    # Only the Windows x64 C compiler, headers and runtime used by recomp.h.
    # No C++ SDK, debugger, Python, other target architectures or build tools.
    files = {"LICENSE.TXT", "lib/clang/23/lib/windows/libclang_rt.builtins-x86_64.a"}
    files.update("bin/" + name for name in (
        "clang.exe", "clang-23.exe", "ld.lld.exe", "libLLVM-23.dll", "libclang-cpp.dll",
        "libc++.dll", "libunwind.dll",
        # Clang reads these to select the bundled LLD, compiler-rt and libunwind.
        "mingw32-common.cfg", "x86_64-w64-windows-gnu.cfg", "x86_64-pc-windows-gnu.cfg",
    ))
    files.update("include/" + name for name in (
        "math.h", "stdint.h", "stddef.h", "string.h", "vadefs.h", "limits.h", "float.h",
        "crtdefs.h", "assert.h", "errno.h", "stdlib.h", "malloc.h", "memory.h",
    ))
    files.update("x86_64-w64-mingw32/lib/" + name for name in (
        "crtbegin.o", "crtend.o", "dllcrt2.o", "crt2.o", "libmingw32.a", "libmingwex.a",
        "libmsvcrt.a", "libucrt.a", "libmoldname.a", "libunwind.a", "libunwind.dll.a",
        "libkernel32.a", "libuser32.a", "libadvapi32.a", "libshell32.a", "libm.a",
    ))
    with ZipFile(path) as toolchain:
        for member in toolchain.namelist():
            name = member.split("/", 1)[1]
            if name.startswith(("lib/clang/23/include/", "include/_mingw", "include/corecrt")) and name.endswith(".h"):
                files.add(name)
        for name in sorted(files):
            with toolchain.open(f"{TOOLCHAIN}/{name}") as source:
                with archive.open(f"Pokemon X/compiler/{name}", "w") as output:
                    shutil.copyfileobj(source, output)


def main():
    parser = argparse.ArgumentParser(description="Package the Windows runtime and launcher.")
    parser.add_argument("installation", type=Path)
    parser.add_argument("recompiler", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--toolchain", type=Path, required=True, help=f"Official {TOOLCHAIN}.zip")
    args = parser.parse_args()

    java = args.installation / "randomizer/java"
    if not (java / "bin/java.exe").is_file():
        parser.error("The installation has no bundled Windows randomizer JRE.")
    manifest = {name: args.installation / name for name in FILES}
    for path in java.rglob("*"):
        if path.is_file():
            manifest[path.relative_to(args.installation).as_posix()] = path
    manifest["3dsrecomp.exe"] = args.recompiler
    manifest["Licences/LLVM-MinGW.txt"] = PORT / "LLVM-MinGW.txt"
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
            add_compiler(archive, args.toolchain)
        temporary.replace(args.output)
    finally:
        temporary.unlink(missing_ok=True)
    print(args.output)


if __name__ == "__main__":
    main()
