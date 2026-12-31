#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 mysterypaint
"""Copies what the sound test needs from the game: its sound scripts, its table of
sounds, and the SPC files in that table. Run it again whenever those have changed,
with GameMaker closed.

    python3 sync_from_game.py [folder of the game's repository]
"""
import json
import re
import shutil
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
SCRIPTS = ["scr_sound_data", "scr_sound_functions", "scr_sound_asset_functions",
           "scr_sound_spc_functions", "scr_sound_spc_song_functions"]


def files_of(value):
    """Every "File" in the table."""
    if isinstance(value, dict):
        if "File" in value:
            yield value["File"]
        value = list(value.values())
    if isinstance(value, list):
        for part in value:
            yield from files_of(part)


def included_file(path):
    folder, _, name = ("datafiles/" + path).rpartition("/")
    return ('    {"$GMIncludedFile":"","%%Name":"%s","CopyToMask":-1,"filePath":"%s","name":"%s",'
            '"resourceType":"GMIncludedFile","resourceVersion":"2.0",},\n' % (name, folder, name))


def main():
    repository = Path(sys.argv[1]) if len(sys.argv) > 1 else HERE.parents[2] / "dungeons-of-infinity"
    game = repository.resolve() / "game"
    table = game / "datafiles/data/sounds.json"
    if not table.exists():
        sys.exit("Not the game's repository: %s\nPass its folder as an argument." % repository)

    for name in SCRIPTS:
        shutil.copyfile(game / "scripts" / name / (name + ".gml"), HERE / "scripts" / name / (name + ".gml"))

    data = HERE / "datafiles"
    songs = sorted(set(files_of(json.loads(table.read_text(encoding="utf-8")))))
    missing = [song for song in songs if not (game / "datafiles/spc" / song).exists()]
    if missing:
        sys.exit("The game has no " + ", ".join(missing))
    shutil.rmtree(data / "spc", ignore_errors=True)
    for song in songs:
        target = data / "spc" / song
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(game / "datafiles/spc" / song, target)
    (data / "data").mkdir(parents=True, exist_ok=True)
    shutil.copyfile(table, data / "data/sounds.json")
    # So that the sound test can open and save the game's own table.
    (data / "game_table.txt").write_text(str(table), encoding="utf-8")

    project = HERE / "ZDoI_Sound_Test.yyp"
    text = project.read_bytes().decode("utf-8")
    newline = "\r\n" if "\r\n" in text else "\n"
    entries = "".join(included_file(path) for path in
                      ["data/sounds.json", "game_table.txt"] + ["spc/" + song for song in songs])
    entries = ('  "IncludedFiles":[\n' + entries + "  ],").replace("\n", newline)
    text, count = re.subn(r'  "IncludedFiles":\[(?:\],|.*?\n  \],)', lambda _: entries, text, count=1, flags=re.S)
    if count != 1:
        sys.exit("Could not find the included files in " + project.name)
    project.write_bytes(text.encode("utf-8"))
    print("Copied %d scripts, the table and %d SPC files from %s" % (len(SCRIPTS), len(songs), game))


main()
