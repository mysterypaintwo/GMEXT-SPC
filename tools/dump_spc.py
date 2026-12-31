#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 mysterypaint
"""Makes .spc files of all the music and sound effects in a SNES game, straight
from a ROM of your own. Needs Python 3.8 or newer and nothing else.

    python3 dump_spc.py game.sfc [more.sfc ...] [-o folder]
"""
import argparse
import copy
import pathlib
import re
import sys

from games import UnsupportedRom, identify
from spc700 import Apu

SECOND = 1024000  # cycles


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


def lowercase(name):
    """"0A Ganon's Message" as "0a_ganons_message"."""
    return re.sub(r"[^a-z0-9-]+", "_", re.sub(r"['.!]", "", name.lower())).strip("_")


def dump(path, out, only, lower):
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
        target = out / game.folder / sound.folder / ((lowercase(sound.name) if lower else sound.name) + ".spc")
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data)
        counts[sound.folder] += 1
    print("%s: %d songs and %d sound effects in %s"
          % (path.name, counts["music"], counts["sfx"], out / game.folder))
    if silent:
        print("  skipped, because nothing is heard: " + ", ".join(silent))


def main():
    parser = argparse.ArgumentParser(description="Dumps the music and sound effects of a SNES ROM as .spc files.",
                                     epilog="Games: A Link to the Past, SimCity, Pilotwings, Turtles in Time, "
                                            "Kirby Super Star, Super Mario World, Super Metroid, "
                                            "Super Mario All-Stars.")
    parser.add_argument("roms", nargs="+", type=pathlib.Path, metavar="rom")
    parser.add_argument("-o", "--out", type=pathlib.Path, default=pathlib.Path("spc"),
                        help="folder to write to (default: spc)")
    parser.add_argument("--only", choices=("music", "sfx"))
    parser.add_argument("--lowercase", action="store_true",
                        help="name files like 02_hyrule_field.spc instead of 02 Hyrule Field.spc, "
                             "as Dungeons of Infinity does")
    args = parser.parse_args()
    failed = False
    for path in args.roms:
        try:
            dump(path, args.out, args.only, args.lowercase)
        except (UnsupportedRom, OSError, RuntimeError) as error:
            print("%s: %s" % (path.name, error), file=sys.stderr)
            failed = True
    return failed


if __name__ == "__main__":
    sys.exit(main())
