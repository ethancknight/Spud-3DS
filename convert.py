"""Reads a decompiled Brotato project and reports what can be converted.

This program contains no Brotato code, art or stats. Everything it writes
comes from the project folder you point it at.
"""
import argparse
import json
import math
import os
import shutil
import sys

from converter.extract import ITEM_SERVICE, Extractor
from converter.image import ImageError
from converter.pack import Pack, PackError
from converter.project import Project
from converter.report import build
from converter import compare, unused

HERE = os.path.dirname(os.path.abspath(__file__))


def tidy(value):
    """JSON has no infinity, so write it as text."""
    if isinstance(value, float) and not math.isfinite(value):
        return str(value)
    if isinstance(value, dict):
        return {k: tidy(v) for k, v in value.items()}
    if isinstance(value, list):
        return [tidy(v) for v in value]
    return value


def copy_music(project, folder, wanted):
    """The 3DS plays 1.mp3, 2.mp3 and so on. Songs in subfolders are for streamers, so they stay out."""
    if os.path.isdir(folder):
        for name in os.listdir(folder):
            if name.endswith(".mp3"):
                os.remove(os.path.join(folder, name))
    source = os.path.join(project.root, "resources", "music")
    songs = sorted(n for n in os.listdir(source) if n.lower().endswith(".mp3")) if wanted and os.path.isdir(source) else []
    for number, name in enumerate(songs, 1):
        os.makedirs(folder, exist_ok=True)
        shutil.copyfile(os.path.join(source, name), os.path.join(folder, "%d.mp3" % number))
    return len(songs)


def main():
    sys.stdout.reconfigure(errors="replace")    # some terminals can't show every letter
    options = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    options.add_argument("project", nargs="?", default=os.path.join(HERE, "..", "brotato-full"),
                         help="decompiled Brotato folder (default: ../brotato-full)")
    options.add_argument("--dlc", action="append", default=[], metavar="ID",
                         help="include a DLC you own, for example --dlc abyssal_terrors")
    options.add_argument("--output", default=os.path.join(HERE, "output"))
    options.add_argument("--pack", metavar="FILE", help="also write the 3DS data pack here")
    options.add_argument("--character", default="character_well_rounded",
                         help="who comes first on the character screen")
    args = options.parse_args()

    project = Project(args.project)
    if not project.exists(ITEM_SERVICE):
        sys.exit("That doesn't look like a decompiled Brotato project:\n  %s" % project.root)
    print("Reading %s" % project.root)
    extractor = Extractor(project, args.dlc)
    extractor.run()
    unknown = set(args.dlc) - set(extractor.known_dlc)
    if unknown:
        sys.exit("No DLC called %s. This copy knows: %s" % (
            ", ".join(sorted(unknown)), ", ".join(extractor.known_dlc)))
    text, summary = build(extractor)

    os.makedirs(args.output, exist_ok=True)
    with open(os.path.join(args.output, "report.txt"), "w", encoding="utf-8") as handle:
        handle.write(text)
    with open(os.path.join(args.output, "gamedata.json"), "w", encoding="utf-8") as handle:
        json.dump(tidy(extractor.tables), handle, indent=1, ensure_ascii=False, allow_nan=False)

    for name, rows in extractor.tables.items():
        print("  %4d %s" % (len(rows), name))
    print("Unreadable files: %(errors)d   Missing files: %(missing)d" % summary)
    print("Wrote report.txt and gamedata.json to %s" % os.path.abspath(args.output))

    if args.pack:
        extractor.tables, looked_up = unused.watch_tables(extractor.tables)
        pack = Pack(extractor, os.path.join(HERE, "settings.ini"), args.character)
        try:
            data = pack.build()
        except (PackError, ImageError) as problem:
            sys.exit("Could not build the data pack: %s" % problem)
        os.makedirs(os.path.dirname(os.path.abspath(args.pack)), exist_ok=True)
        with open(args.pack, "wb") as handle:
            handle.write(data)
        print("Wrote %s (%d KB)" % (os.path.abspath(args.pack), len(data) // 1024))
        with open(os.path.join(os.path.dirname(os.path.abspath(args.pack)), "sharp.pak"), "wb") as handle:
            handle.write(pack.high)
        print("Wrote the sharper art for high resolution (%d KB)" % (len(pack.high) // 1024))
        songs = copy_music(project, os.path.join(os.path.dirname(os.path.abspath(args.pack)), "music"),
                           pack.settings.getfloat("sound", "music_volume", fallback=0) > 0)
        print("Copied %d songs" % songs)
        compare.write(pack, os.path.join(args.output, "compare.html"))
        ignored = unused.find(extractor.tables, looked_up)
        unused.write(ignored, os.path.join(args.output, "unused.txt"))
        print("Wrote compare.html, to hold next to the PC game")
        print("Settings in your files that aren't used yet: %d (listed in unused.txt)" % len(ignored))
        print("Not on the 3DS yet:")
        for note in pack.skipped:
            print("  %s" % note)


if __name__ == "__main__":
    main()
