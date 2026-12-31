#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 mysterypaint
"""Makes .spc files of all the music and sound effects in a SNES game, straight
from a ROM of your own. Needs Python 3.8 or newer and nothing else.

    python3 dump_spc.py [game.sfc ...]

Without a ROM, it takes the ones it knows from the folder that this script is in and
from the current folder. This puts them in all the projects of this repository. Each gets the files that it
lists as Included Files. To get everything in a
folder of your own instead, add -o folder.
"""
import argparse
import copy
import pathlib
import re
import sys
import zlib

from games import GAMES, UnsupportedRom, identify, without_copier_header
from spc700 import Apu

SECOND = 1024000  # cycles
TOOLS = pathlib.Path(__file__).resolve().parent
SOURCE = TOOLS.parent / "source"
PROJECTS = ("spc_gml", "spc_sfx_demo", "zdoi_sound_test")


class Project:
    """A GameMaker project, which gets the files that it lists."""

    def __init__(self, folder):
        found = [*folder.glob("*.yyp"), *folder.glob("game/*.yyp")]
        if not found:
            raise OSError("no GameMaker project in %s" % folder)
        self.name = found[0].stem
        self.out = found[0].parent / "datafiles/spc"
        self.listed = {"/".join(path) for path in re.findall(
            r'"filePath":"datafiles/spc/([^"]*)","name":"([^"]*[.]spc)"', found[0].read_text(encoding="utf-8"))}
        self.written = 0

    def wants(self, name):
        return name in self.listed

    def report(self):
        missing = sorted(path for path in self.listed if not (self.out / path).exists())
        print("%s: wrote %d files" % (self.name, self.written)
              + (", still lacks %d of %d (%s)" % (len(missing), len(self.listed),
                 ", ".join(sorted({path.split("/")[0] for path in missing}))) if missing else ", has all %d" % len(self.listed)))


class Folder:
    """A plain folder, which gets everything."""

    def __init__(self, out):
        self.name, self.out, self.written = out, out, 0

    def wants(self, name):
        return True

    def report(self):
        print("%s: wrote %d files" % (self.name, self.written))


def boot(game):
    """Lets the game's sound driver start up, until it waits for something to do."""
    apu = Apu()
    for address, data in game.blocks:
        apu.ram[address:address + len(data)] = data
    apu.ports_in = list(game.ready_ports)
    apu.pc = game.entry
    # Drivers empty the ports when they start, so insist.
    apu.run_until(lambda: apu.control & 1, SECOND, "starting")
    apu.ports_in = list(game.ready_ports)
    apu.run(SECOND // 20)
    apu.keyed_on = 0
    return apu


def start(ready, sound):
    """A copy of the machine at the moment the game asks for this sound."""
    apu = copy.deepcopy(ready)
    for address, data in sound.blocks:
        apu.ram[address:address + len(data)] = data
    apu.ports_in = list(sound.ports)
    return apu


def makes_sound(apu, seconds):
    """Whether any note is heard in this time. Tables have unused entries, and
    some effects only play a note at volume 0, to cut off others."""
    def heard():
        return apu.keyed_on and any(apu.keyed_on >> voice & 1 and (apu.dsp[voice * 16] or apu.dsp[voice * 16 + 1])
                                    for voice in range(8))
    try:
        apu.run_until(heard, SECOND * seconds, "")
    except RuntimeError:
        return False
    return True


def file_name(name):
    """"0A Ganon's Message" as "0a_ganons_message.spc". GameMaker changes capitals and
    spaces in the names of included files on some systems."""
    return re.sub(r"[^a-z0-9-]+", "_", re.sub(r"['.!]", "", name.lower())).strip("_") + ".spc"


def dump(path, targets, only):
    game = identify(path.read_bytes())
    ready = boot(game)
    counts, silent = {"music": 0, "sfx": 0}, []
    for sound in game.sounds():
        if only and sound.folder != only:
            continue
        apu = start(ready, sound)
        data = apu.save_spc(sound.name, game.name)
        if not makes_sound(apu, 10 if sound.folder == "music" else 3):  # some songs fade in
            silent.append("%s/%s" % (sound.folder, sound.name))
            continue
        name = "%s/%s/%s" % (game.folder, sound.folder, file_name(sound.name))
        for target in targets:
            if target.wants(name):
                file = target.out / name
                file.parent.mkdir(parents=True, exist_ok=True)
                file.write_bytes(data)
                target.written += 1
        counts[sound.folder] += 1
    print("%s: %d songs and %d sound effects"
          % (path.name, counts["music"], counts["sfx"]))
    if silent:
        print("  skipped, because nothing is heard: " + ", ".join(silent))


def find_roms(folders):
    """One ROM for every game, recognized by its CRC32, so not hacks of it."""
    found = {}
    for folder in folders:
        for path in sorted(folder.iterdir()):
            if path.suffix.lower() in (".sfc", ".smc") and path.is_file():
                found.setdefault(zlib.crc32(without_copier_header(path.read_bytes())), path)
    return [next(found[crc] for crc in game.crcs if crc in found)
            for game in GAMES if any(crc in found for crc in game.crcs)]


def main():
    parser = argparse.ArgumentParser(description="Dumps the music and sound effects of a SNES ROM as .spc files.",
                                     epilog="Games: A Link to the Past, SimCity, Pilotwings, Turtles in Time, "
                                            "Kirby Super Star, Super Mario World, Super Metroid, "
                                            "Super Mario All-Stars.")
    parser.add_argument("roms", nargs="*", type=pathlib.Path, metavar="rom",
                        help="without any, takes the .sfc and .smc files with a known CRC32 from "
                             "the folder of this script and from the current folder")
    parser.add_argument("-o", "--out", type=pathlib.Path,
                        help="write everything to this folder instead of to the projects")
    parser.add_argument("--also", type=pathlib.Path, action="append", default=[], metavar="PROJECT",
                        help="folder of another GameMaker project to fill as well, "
                             "such as ../dungeons-of-infinity")
    parser.add_argument("--only", choices=("music", "sfx"))
    args = parser.parse_args()
    if args.out and args.also:
        parser.error("--also cannot be used with -o")
    try:
        targets = ([Folder(args.out)] if args.out
                   else [Project(folder) for folder in [SOURCE / name for name in PROJECTS] + args.also])
    except OSError as error:
        sys.exit(str(error))
    roms = args.roms
    if not roms:
        folders = list(dict.fromkeys((TOOLS, pathlib.Path.cwd())))
        roms = find_roms(folders)
        if not roms:
            sys.exit("No .sfc or .smc file with a known CRC32 in %s\nPut your ROMs there, or name them: "
                     "python3 dump_spc.py game.sfc" % " or ".join(map(str, folders)))
    failed = False
    for path in roms:
        try:
            dump(path, targets, args.only)
        except (UnsupportedRom, OSError, RuntimeError) as error:
            print("%s: %s" % (path.name, error), file=sys.stderr)
            failed = True
    for target in targets:
        target.report()
    return failed


if __name__ == "__main__":
    sys.exit(main())
