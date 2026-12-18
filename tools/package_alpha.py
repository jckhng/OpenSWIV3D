"""Prepare asset-free standalone source, Windows and handheld test archives."""

import argparse
import hashlib
from pathlib import Path
import re
import shutil
import zipfile


PROJECT = Path(__file__).resolve().parents[1]
TITLE = "OpenSWIV3D"
VERSION = "0.1.0-alpha.11"
DOCS = ("README.md", "BUILDING.md", "NOTICE.md", "TESTING.md", "LICENSE", "Play.cmd", "CHANGELOG.md")
PLAYER_FILES = ("swiv3d_player.exe", "swiv3d_smacker.dll")
BUILD_PATH = re.compile(rb"[A-Z]:[\\/][ -~]+\.(?:pdb|cpp|c|hpp|h)\x00", re.IGNORECASE)
VC_RUNTIME = re.compile(rb"(?:vcruntime|msvcp|concrt|vcomp)\d+\w*\.dll\x00", re.IGNORECASE)
HANDHELD_FILES = ("swiv3d_player", "libswiv3d_smacker.so")
HANDHELD_PORT = ("Play.sh", "Test.sh", "h700.ini", "HANDHELD.md")
REIMPLEMENTATION = Path("reimplementation")
DECODER = REIMPLEMENTATION / "third_party/libsmacker"
DECODER_FILES = ("README.md", "COPYING", "smacker.c", "smacker.h", "smk_malloc.h")
DECODER_CMAKE = """cmake_minimum_required(VERSION 3.16)
project(swiv3d_smacker LANGUAGES C)
add_library(swiv3d_smacker SHARED smacker.c)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(swiv3d_smacker PRIVATE -fsigned-char)
endif()
set_target_properties(swiv3d_smacker PROPERTIES WINDOWS_EXPORT_ALL_SYMBOLS ON)
"""


def copy_files(source, target, files):
    for relative in files:
        item = source / relative
        if not item.is_file() or not item.resolve().is_relative_to(source.resolve()):
            raise ValueError(f"Missing or external release input: {item}")
        destination = target / relative
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(item, destination)


def archive(folder, path):
    files = sorted(item for item in folder.rglob("*") if item.is_file())
    with zipfile.ZipFile(path, "x") as output:
        for item in files:
            member = zipfile.ZipInfo(item.relative_to(folder.parent).as_posix())
            if item.suffix == ".sh" or item.name == "swiv3d_player":
                member.create_system = 3
                member.external_attr = 0o100755 << 16
            output.writestr(member, item.read_bytes(), compress_type=zipfile.ZIP_DEFLATED)
    with zipfile.ZipFile(path) as output:
        if output.testzip() is not None or len(output.namelist()) != len(files):
            raise ValueError(f"Archive verification failed: {path}")
    digest = hashlib.sha256(path.read_bytes()).hexdigest()
    path.with_suffix(".zip.sha256").write_text(f"{digest}  {path.name}\n", encoding="ascii")
    print(path.resolve())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("kind", choices=("source", "windows", "windows-sdl", "h700"))
    parser.add_argument("--out-dir", type=Path, required=True)
    parser.add_argument("--build-dir", type=Path, help="Directory containing the Release player and decoder library")
    parser.add_argument("--sdl-license", type=Path, help="License from the matching SDL2 distribution")
    args = parser.parse_args()
    if (args.kind != "source") != bool(args.build_dir):
        parser.error("--build-dir is required for binary packaging only")

    sdl = args.kind == "windows-sdl"
    if sdl != bool(args.sdl_license):
        parser.error("--sdl-license is required for windows-sdl only")
    if args.kind in ("windows", "windows-sdl"):
        player = (args.build_dir / "swiv3d_player.exe").read_bytes().lower()
        if (b"sdl2.dll" in player) != sdl:
            parser.error("Select windows for Win32 or windows-sdl for the shared SDL2 player")
    if sdl:
        if not (args.build_dir / "SDL2.dll").is_file():
            parser.error("Place the matching SDL2.dll beside the player")
        if not args.sdl_license.is_file() or b"Sam Lantinga" not in args.sdl_license.read_bytes():
            parser.error("Supply the SDL2 license file from the same build")

    if args.kind in ("windows", "windows-sdl"):
        binaries = PLAYER_FILES + (("SDL2.dll",) if sdl else ())
        for binary in binaries:
            contents = (args.build_dir / binary).read_bytes()
            if VC_RUNTIME.search(contents):
                parser.error(f"{binary} requires the Visual C++ redistributable. Use a static runtime for release.")
            if BUILD_PATH.search(contents):
                parser.error(f"{binary} contains an absolute source or symbol path. Use a clean release build.")

    name = f"{TITLE}-{VERSION}-{args.kind}"
    if args.kind in ("windows", "windows-sdl"):
        name += "-x64"
    elif args.kind == "h700":
        name += "-test"
    output = args.out_dir / name
    bundle = args.out_dir / (name + ".zip")
    if output.exists() or bundle.exists() or bundle.with_suffix(".zip.sha256").exists():
        parser.error("Release output must be fresh")
    docs = PROJECT / "release" if (PROJECT / "release").is_dir() else PROJECT
    output.mkdir(parents=True)
    copy_files(docs, output, (name for name in DOCS if name != "Play.cmd" or args.kind != "h700"))
    copy_files(PROJECT, output, (
        "docs/INSTALL.md", "docs/GAMEPLAY.md", "docs/CONTROLS.md",
        "docs/SETTINGS.md", "docs/SAVES.md",
        "docs/DEVELOPMENT.md", "docs/RELEASE_AUDIT.md",
        "docs/enhancement-plan.json", "docs/ASSET_PACKS.md",
    ))
    copy_files(PROJECT, output, (DECODER / name for name in DECODER_FILES))
    if args.kind == "source":
        copy_files(docs, output, (".gitignore", ".gitattributes"))
        copy_files(PROJECT, output, (REIMPLEMENTATION / "CMakeLists.txt", REIMPLEMENTATION / "translations/menus.tsv",
                                     REIMPLEMENTATION / "src/menu_catalog.hpp.in", Path("tools/package_alpha.py")))
        copy_files(PROJECT, output, (
            "reimplementation/cmake/aarch64-linux.cmake",
            *("ports/linux/" + name for name in HANDHELD_PORT),
        ))
        sources = (path.relative_to(PROJECT) for subtree in ("src", "include", "tests")
                   for path in (PROJECT / REIMPLEMENTATION / subtree).rglob("*")
                   if path.is_file() and path.suffix in {".c", ".cpp", ".h", ".hpp", ".rc"})
        copy_files(PROJECT, output, sources)
    else:
        if args.kind == "h700":
            copy_files(PROJECT / "ports/linux", output, HANDHELD_PORT)
            copy_files(args.build_dir, output, HANDHELD_FILES)
        else:
            copy_files(args.build_dir, output, PLAYER_FILES)
            shutil.copyfile(output / "swiv3d_player.exe", output / "OpenSWIV3D.exe")
            if sdl:
                copy_files(args.build_dir, output, ("SDL2.dll",))
                shutil.copyfile(args.sdl_license, output / "SDL2-LICENSE.txt")
                template = (output / "Play.cmd").read_bytes()
                marker = b'set "renderer="'
                if template.count(marker) != 1:
                    raise ValueError("Missing Windows launcher renderer setting")
                for launcher, flag in (("Play.cmd", "opengl"), ("Play-Software.cmd", "software")):
                    setting = f'set "renderer=--{flag}"'.encode("ascii")
                    (output / launcher).write_bytes(template.replace(marker, setting))
        (output / DECODER / "CMakeLists.txt").write_text(DECODER_CMAKE, encoding="ascii")
    archive(output, bundle)


if __name__ == "__main__":
    main()
