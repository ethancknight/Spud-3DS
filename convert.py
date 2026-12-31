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


class Problem(Exception):
    """Something the person running this can fix. The text says what."""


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


def convert(folder, output, pack_file=None, dlc=(), character="character_well_rounded",
            settings=os.path.join(HERE, "settings.ini"), say=print):
    """Reads the project in folder. Reports go to output, and the 3DS files next to pack_file."""
    project = Project(folder)
    if not project.exists(ITEM_SERVICE):
        raise Problem("That doesn't look like a decompiled Brotato project:\n  %s" % project.root)
    say("Reading %s" % project.root)
    extractor = Extractor(project, list(dlc))
    extractor.run()
    unknown = set(dlc) - set(extractor.known_dlc)
    if unknown:
        raise Problem("No DLC called %s. This copy knows: %s" % (
            ", ".join(sorted(unknown)), ", ".join(extractor.known_dlc)))
    text, summary = build(extractor)

    os.makedirs(output, exist_ok=True)
    with open(os.path.join(output, "report.txt"), "w", encoding="utf-8") as handle:
        handle.write(text)
    with open(os.path.join(output, "gamedata.json"), "w", encoding="utf-8") as handle:
        json.dump(tidy(dict(extractor.tables, challenges=extractor.challenges)), handle, indent=1, ensure_ascii=False, allow_nan=False)

    for name, rows in extractor.tables.items():
        say("  %4d %s" % (len(rows), name))
    say("Unreadable files: %(errors)d   Missing files: %(missing)d" % summary)
    say("Wrote report.txt and gamedata.json to %s" % os.path.abspath(output))
    if not pack_file:
        return

    place = os.path.dirname(os.path.abspath(pack_file))
    extractor.tables, looked_up = unused.watch_tables(extractor.tables)
    pack = Pack(extractor, settings, character)
    say("Making the 3DS art, sounds and data. This is the slow part.")
    try:
        data = pack.build()
    except (PackError, ImageError) as problem:
        raise Problem("Could not build the data pack: %s" % problem)
    except Exception as problem:
        if not (project.missing or project.errors):
            raise
        raise Problem("This decompiled copy isn't complete: %d files are missing and %d can't be read. "
                      "report.txt lists them. Decompile Brotato again, then try once more.\n(%s: %s)" % (
                          len(project.missing), len(project.errors), type(problem).__name__, problem))
    os.makedirs(place, exist_ok=True)
    with open(pack_file, "wb") as handle:
        handle.write(data)
    say("Wrote %s (%d KB)" % (os.path.abspath(pack_file), len(data) // 1024))
    with open(os.path.join(place, "sharp.pak"), "wb") as handle:
        handle.write(pack.high)
    say("Wrote the sharper art for high resolution (%d KB)" % (len(pack.high) // 1024))
    songs = copy_music(project, os.path.join(place, "music"), pack.settings.getfloat("sound", "music_volume", fallback=0) > 0)
    say("Copied %d songs" % songs)
    compare.write(pack, os.path.join(output, "compare.html"))
    ignored = unused.find(extractor.tables, looked_up)
    unused.write(ignored, os.path.join(output, "unused.txt"))
    say("Wrote compare.html, to hold next to the PC game")
    say("Settings in your files that aren't used yet: %d (listed in unused.txt)" % len(ignored))
    say("Not on the 3DS yet:")
    for note in pack.skipped:
        say("  %s" % note)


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
    try:
        convert(args.project, args.output, args.pack, args.dlc, args.character)
    except Problem as problem:
        sys.exit(str(problem))


if __name__ == "__main__":
    main()
