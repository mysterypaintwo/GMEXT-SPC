# SPDX-License-Identifier: MIT
# Copyright (c) 2026 mysterypaint
"""Where each supported game keeps its sound data, and how its driver is told to
play something. Nothing here is the games' own data: that all comes from the ROM.
"""
import re


class UnsupportedRom(Exception):
    pass


class Sound:
    """One thing to dump: the port values that start it, and what has to be in
    sound RAM on top of what the game always keeps there."""

    def __init__(self, folder, name, ports, blocks=()):
        self.folder, self.name, self.ports, self.blocks = folder, name, ports, blocks


def lorom(bank, address):
    return (bank & 0x7F) << 15 | address & 0x7FFF


def word(data, offset):
    return data[offset] | data[offset + 1] << 8


def read_blocks(data, offset):
    """Reads the list of blocks that Nintendo's upload routine takes: a size, an
    address and the data, over and over, until a size of 0 and the entry point."""
    blocks = []
    while True:
        if offset + 4 > len(data):
            raise UnsupportedRom("the sound data is not where it should be")
        size, address = word(data, offset), word(data, offset + 2)
        offset += 4
        if size == 0:
            return blocks, address
        if address + size > 0x10000 or offset + size > len(data):
            raise UnsupportedRom("the sound data is not where it should be")
        blocks.append((address, data[offset:offset + size]))
        offset += size


def find(rom, pattern, what):
    match = re.search(pattern, rom, re.DOTALL)
    if not match:
        raise UnsupportedRom("could not find " + what)
    return match


def title(number, titles):
    return "%02X %s" % (number, titles[number]) if number in titles else "%02X" % number


class Game:
    header = ()             # titles in the ROM's internal header
    folder = ""
    name = ""
    ready_ports = (0, 0, 0, 0)

    def __init__(self, rom):
        self.rom = rom
        self.blocks, self.entry = self.load()

    def load(self):
        """What the game puts in sound RAM when it is switched on, and where the driver starts."""
        raise NotImplementedError

    def sounds(self):
        raise NotImplementedError


class Zelda3(Game):
    header = ("THE LEGEND OF ZELDA", "ZELDANODENSETSU")
    folder = "zelda3"
    name = "Zelda: A Link to the Past"
    songs = {
        0x01: "Title", 0x02: "Hyrule Field", 0x03: "Time of the Falling Rain",
        0x04: "The Silly Pink Rabbit", 0x05: "Forest of Mystery", 0x06: "Seal of Seven Maidens",
        0x07: "Kakariko Village", 0x08: "Mirror Warp", 0x09: "Dark Golden Land",
        0x0A: "Unsealing the Master Sword", 0x0B: "Beginning of the Journey",
        0x0C: "Soldiers of Kakariko Village", 0x0D: "Black Mist", 0x0E: "Guessing-Game House",
        0x0F: "Intro Fanfare", 0x10: "Majestic Castle", 0x11: "Lost Ancient Ruins",
        0x12: "Dank Dungeons", 0x13: "Great Victory", 0x14: "Safety in the Sanctuary",
        0x15: "Anger of the Guardians", 0x16: "Dungeon of Shadows", 0x17: "Fortune Teller",
        0x19: "Princess Zelda's Rescue", 0x1A: "Meeting the Maidens",
        0x1B: "The Goddess Appears", 0x1C: "Priest of the Dark Order", 0x1D: "Release of Ganon",
        0x1E: "Ganon's Message", 0x1F: "The Prince of Darkness", 0x20: "Power of the Gods",
        0x21: "Epilogue", 0x22: "Staff Roll",
    }

    def load(self):
        # The four places that call LoadSongBank with a pointer: everything the
        # game starts with, then the songs of the overworld, the underworld and
        # the credits.
        pointers = re.findall(rb"\xA9(.)\x85\x00\xA9(.)\x85\x01\xA9(.)(?=\x85\x02|\x80)",
                              self.rom[:0x8000], re.DOTALL)
        if len(pointers) != 4:
            raise UnsupportedRom("could not find the song banks")
        chains = [read_blocks(self.rom, lorom(bank[0], high[0] << 8 | low[0]))
                  for low, high, bank in pointers]
        self.song_banks = [blocks for blocks, _ in chains[1:]]
        return chains[0]

    def sounds(self):
        # Every bank has the whole table of songs, with zeros for those it lacks,
        # and sometimes stand-ins for songs that are really in another bank.
        overworld, underworld, credits = self.song_banks
        found = set()
        for blocks in (overworld, credits, underworld):
            table = next(data for address, data in blocks if address == 0xD000)
            n, end, targets = 1, 0xFFFF, set()
            while 0xD000 + n * 2 <= end:
                target = word(table, n * 2 - 2)
                if target > 0xD000:
                    end = min(end, target)  # the songs follow right after the table
                if target and target not in targets and n not in found:
                    found.add(n)
                    yield Sound("music", title(n, self.songs), (n, 0, 0, 0), blocks)
                targets.add(target)
                n += 1
        for n in range(0x01, 0x21):
            yield Sound("sfx", "1-%02X" % n, (0, n, 0, 0))
        for port in (2, 3):
            for n in range(0x01, 0x40):
                ports = [0] * 4
                ports[port] = n
                yield Sound("sfx", "%d-%02X" % (port, n), tuple(ports))


class SimCity(Game):
    header = ("SIMCITY",)
    folder = "simcity"
    name = "SimCity"
    songs = {
        0x01: "Village", 0x02: "Town", 0x03: "City", 0x04: "Capital", 0x05: "Metropolis",
        0x06: "Megalopolis", 0x07: "Title", 0x08: "Menu", 0x09: "Budget", 0x0A: "Bonus",
        0x0B: "Growth", 0x0C: "Problem", 0x0D: "Good Evaluation", 0x0E: "Bad Evaluation",
        0x0F: "Dr. Wright", 0x10: "Congratulations on Megalopolis", 0x11: "Congratulations",
        0x12: "Fired", 0x13: "Good Night",
    }

    def load(self):
        data = b""
        for start in (0x6D77C, 0x74242):
            data += self.decompress(start)[:0x8000]
        return read_blocks(data, 0)

    def decompress(self, at):
        rom, out = self.rom, bytearray()
        while True:
            command = rom[at]
            at += 1
            if command == 0xFF:
                return bytes(out)
            kind, count = command >> 5, (command & 31) + 1
            if kind == 7:
                kind, count = command >> 2 & 7, ((command & 3) << 8 | rom[at]) + 1
                at += 1
            if len(out) + count > 0x10000:
                raise UnsupportedRom("the sound data is not where it should be")
            if kind == 0:       # as it is
                out += rom[at:at + count]
                at += count
            elif kind == 1:     # one byte repeated
                out += rom[at:at + 1] * count
                at += 1
            elif kind == 2:     # two bytes alternating
                out += (rom[at:at + 2] * count)[:count]
                at += 2
            elif kind == 3:     # counting up
                out += bytes((rom[at] + i) & 0xFF for i in range(count))
                at += 1
            else:               # something from earlier, inverted if the kind is odd
                if kind < 6:
                    source = word(rom, at)
                    at += 2
                else:
                    source = len(out) - rom[at]
                    at += 1
                if not 0 <= source < len(out):
                    raise UnsupportedRom("the sound data is not where it should be")
                for i in range(count):
                    out.append(out[source + i] ^ (0xFF if kind & 1 else 0))

    def sounds(self):
        table = next(data for address, data in self.blocks if address == 0x1B10)
        n, end = 1, 0xFFFF
        while 0x1B10 + n * 2 <= end:
            target = word(table, n * 2 - 2)
            if 0x1B10 < target < 0x3400:
                end = min(end, target)
            yield Sound("music", title(n, self.songs), (n, 0, 0, 0))
            n += 1
        for n in range(0x01, 0x0F):
            yield Sound("sfx", "2-%02X" % n, (0, 0, n, 0))
        for n in range(0x01, 0x27):
            yield Sound("sfx", "3-%02X" % n, (0, 0, 0, n))


class Pilotwings(Game):
    header = ("PILOTWINGS",)
    folder = "pilotwings"
    name = "Pilotwings"
    songs = {
        0x01: "Choose Aircraft", 0x02: "Failure", 0x03: "Light Plane", 0x04: "Hang Glider",
        0x05: "Rocketbelt", 0x06: "Skydiving", 0x07: "Helicopter", 0x08: "Successfully Rescued",
        0x09: "Licence", 0x0A: "Game Over", 0x0B: "Flight Club", 0x0C: "Opening",
        0x0D: "Great Landing", 0x0E: "Mission Finished", 0x0F: "Secret Command",
        0x10: "Pilotwing Medal", 0x11: "Rough Landing", 0x12: "Staff Roll",
        0x13: "Bonus Game", 0x14: "Good Points", 0x15: "Bad Points",
    }

    def load(self):
        samples, _ = read_blocks(self.rom, 0x28000)
        rest, entry = read_blocks(self.rom, 0x60000)
        return samples + rest, entry

    def sounds(self):
        for n in range(0x01, 0x16):
            yield Sound("music", title(n, self.songs), (n, 0, 0, 0))
        # Port 1 holds two independent effects, one in each half.
        for n in list(range(0x01, 0x10)) + list(range(0x10, 0x100, 0x10)):
            yield Sound("sfx", "1-%02X" % n, (0, n, 0, 0))
        # The rest never end by themselves. Wind:
        for n in (0x20, 0x40, 0x60):
            yield Sound("sfx", "0-%02X" % n, (n, 0, 0, 0))
        # Port 2 is two kinds of engine, each with 63 pitches. These are in the middle.
        for n in (0x20, 0x60):
            yield Sound("sfx", "2-%02X" % n, (0, 0, n, 0))
        for n in (0x80, 0x81, 0xC0):
            yield Sound("sfx", "2-%02X" % n, (0, 0, n, 0))


class TurtlesInTime(Game):
    header = ("T.M.N.T. 4",)
    folder = "tmnt4"
    name = "TMNT IV: Turtles in Time"
    # The driver takes what is in port 3 for an upload unless this is there first.
    ready_ports = (0, 0, 0, 0xBB)
    songs = {
        0: "Big Apple 3 AM", 1: "Climactic Battle", 2: "All Clear", 3: "Bummer",
        4: "Alleycat Blues", 5: "Turtle Select", 6: "Turtle Power", 7: "Sparring Match",
        8: "The Lady Liberty Vanishes", 9: "Sewer Surfin'", 11: "Prehistoric Turtlesaurus",
        12: "Skull and Crossbones", 13: "Bury My Shell at Wounded Knee", 14: "Neon Night-Riders",
        15: "Star Base", 16: "Technodrome - The Final Shell Shock",
        18: "Let's Do the Time Warp Again", 20: "Bouncing Back", 21: "Signing Off",
        22: "Flying High", 23: "Technodrome - Let's Kick Shell", 24: "Warming Up",
        25: "The Technodrome Appears", 26: "Turning Back the Clock", 27: "Going Up",
        28: "Thanks for the Memories", 29: "Shredder's Trump Card", 30: "Try Harder",
        31: "Eye of the Turtle", 32: "Boss Explosion", 33: "Crowd Cheer",
        34: "Super Shredder Scream", 35: "Konami Logo", 36: "In the Nick of Time",
        37: "Under Pressure",
    }
    voice_names = {
        0x74: "Alleycat Blues", 0x75: "Sewer Surfin'", 0x76: "Prehistoric Turtlesaurus",
        0x77: "Skull and Crossbones", 0x78: "Bury My Shell at Wounded Knee",
        0x79: "Neon Night-Riders", 0x7A: "Star Base", 0x7B: "The Final Shell Shock",
        0x7C: "Big Apple 3 AM", 0x7D: "Let's Kick Shell", 0x72: "Cowabunga",
    }

    def load(self):
        # The routine that announces a stage, and the one that starts a song.
        voices = find(self.rom, rb"\x29\xFF\x7F\x0A\x0A\x0A\x69(..)\xAA\xBF\x06\x00(.)", "the voices")
        songs = find(self.rom, rb"\x18\x69(..)\xAA\x9C\x30\x1E", "the songs")
        bank = voices[2][0]
        self.voices = lorom(bank, word(voices[1], 0))
        self.song_table = lorom(bank, word(songs[1], 0))
        self.song_count = (self.voices - self.song_table) // 3 - 1

        # After the voices comes the list of what is loaded when the game starts.
        at, blocks = self.voices + 12 * 8 + 2, []
        for _ in range(5):
            address, (compressed, source) = word(self.rom, at), self.pointer(at + 2)
            blocks.append((address, self.decompress(source) if compressed else self.stored(source)))
            at += 5
        if address != 0x0400:  # the driver itself comes last
            raise UnsupportedRom("the sound data is not where it should be")
        return blocks, address

    def pointer(self, at):
        bank = self.rom[at + 2]
        return not bank & 0x80, lorom(bank & 0x3F, word(self.rom, at))

    def stored(self, at):
        return self.rom[at + 2:at + word(self.rom, at)]

    def decompress(self, at):
        rom, out = self.rom, bytearray()
        end = at + word(rom, at)
        at += 2
        while at < end:
            command = rom[at]
            at += 1
            count = (command & 31) + 2
            if command < 0x80:      # from the last 1024 bytes, by position in a ring
                position = ((command << 8 | rom[at]) - 0x3DF) & 0x3FF
                at += 1
                for _ in range((command >> 2) + 2):
                    source = len(out) - ((len(out) - position - 1) & 0x3FF) - 1
                    out.append(out[source] if source >= 0 else 0)
                    position += 1
            elif command < 0xA0:    # as it is
                out += rom[at:at + count - 2]
                at += count - 2
            elif command < 0xC0:    # with a zero before every byte
                for value in rom[at:at + count]:
                    out += bytes((0, value))
                at += count
            elif command < 0xE0:    # one byte repeated
                out += rom[at:at + 1] * count
                at += 1
            elif command < 0xFF:    # zeros
                out += bytes(count)
            else:
                out += bytes(rom[at] + 2)
                at += 1
        return bytes(out)

    def sounds(self):
        seen = set()
        for n in range(self.song_count):
            _, source = self.pointer(self.song_table + n * 3)
            if source in seen:
                continue
            seen.add(source)
            # Songs in six channels leave two free for effects. Some use all eight.
            command = 0xA0 if self.rom[self.song_table + n * 3 + 2] & 0x80 else 0x80
            yield Sound("music", title(n, self.songs), (command, 0, 0, 0xBB),
                        [(0x3000, self.decompress(source))])

        # Stage announcements bring samples of their own, and say which effect plays
        # them. The last bank only says 0x82, which plays nothing. It must belong to
        # 0x7E, the one other effect that is put together like an announcement.
        voices = {}
        for i in range(1, 12):
            at = self.voices + i * 8
            number = self.rom[at + 6]
            voices[0x7E if number == 0x82 else number] = [
                (0x3E00, self.stored(self.pointer(at)[1])),
                (0xFE00, self.stored(self.pointer(at + 3)[1]))]
        for n in range(0x01, 0x80):
            yield Sound("sfx", title(n, self.voice_names), (n, 0, 0, 0xBB), voices.get(n, ()))


GAMES = (Zelda3, SimCity, Pilotwings, TurtlesInTime)


def identify(rom):
    if len(rom) % 0x8000 == 0x200:
        rom = rom[0x200:]  # added by old copiers
    name = rom[0x7FC0:0x7FD5].decode("latin-1").strip() if len(rom) >= 0x8000 else ""
    for game in GAMES:
        if name in game.header:
            return game(rom)
    raise UnsupportedRom('unknown game "%s"' % name if name.isprintable() and name else "not a supported SNES ROM")
