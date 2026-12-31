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
    crcs = ()               # CRC32 of the versions that were tried, the preferred one first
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
    crcs = (0x777AAC2F, 0x3322EFFC)  # USA, Japan 1.0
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
    crcs = (0x8AEDD3A1,)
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
    crcs = (0x266C44ED,)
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
    crcs = (0x5940BD99,)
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


class KirbySuperStar(Game):
    header = ("KIRBY SUPER DELUXE",)
    crcs = (0x89D0F7DC,)
    folder = "kirbyss"
    name = "Kirby Super Star"
    # Port 0 is the song (0x72 is silence), 1 the effect, 2 the volume of songs and 3 is stereo.
    ready_ports = (0x72, 0, 0xFF, 1)
    songs = {
        0x01: "Victory Star 1", 0x02: "Peanut Plain", 0x03: "Grape Garden",
        0x04: "Going after Dynablade", 0x05: "Boss Battle", 0x06: "Battle Windows",
        0x07: "King Dedede's Theme", 0x08: "Candy Mountain", 0x09: "Kirby Dance",
        0x0A: "Kirby Dance (Short)", 0x0B: "Cocoa Cave", 0x0C: "He's Done For",
        0x0D: "Marshmallow Castle", 0x0E: "Game Over", 0x0F: "Green Greens", 0x10: "Float Islands",
        0x11: "Bubbly Clouds", 0x12: "Together with the Spring Breeze", 0x13: "Choose Your Weapon",
        0x14: "Invincibility", 0x15: "Kirby Super Star", 0x16: "Corkboard", 0x17: "Time to Learn",
        0x18: "Dyna's Chicks", 0x19: "Dynablade Overworld", 0x1A: "White Wing Dynablade",
        0x1B: "Interrupted Sleep", 0x1C: "Shooting Star", 0x1D: "Flying Through Outer Space",
        0x1E: "Victory Star 2", 0x1F: "Kirby Wins!", 0x20: "Counting the Wins", 0x21: "Winner!",
        0x22: "King Dedede Wins", 0x23: "Run, Kirby, Run!", 0x24: "Hilltop Chase",
        0x25: "Dreaming of Food", 0x26: "Crash! Gourmet Race", 0x27: "Nighttime Activities",
        0x28: "Crystal Field and Mystery Paradise", 0x29: "Trees in the Depths of the Earth",
        0x2A: "Save Hut", 0x2B: "Great Cave Offensive", 0x2C: "Mine Cart Riding",
        0x2D: "Marx's Theme", 0x2E: "Kirby's Triumphant Return", 0x2F: "Wishing with Nova",
        0x30: "Way of the Fighting King", 0x31: "Gladiator Kirby", 0x32: "Taking Over the Halberd",
        0x33: "Halberd - Nightmare Warship", 0x34: "Meta Knight's Theme", 0x35: "Halberd Escape",
        0x36: "Meta Knight's Scheme", 0x37: "Dynablade's Nest", 0x38: "Above the Halberd",
        0x39: "Revenge of Meta Knight", 0x3A: "Heart of Nova", 0x3B: "Floating Away",
        0x3C: "Milky Way Wishes", 0x3D: "Megaton Punch", 0x3E: "Instant Sword Death",
        0x3F: "Meta Knight Defeated", 0x40: "Victory Star 3", 0x41: "Staff Roll",
    }
    effect_names = {
        0x3E: "Extra Life", 0x86: "Treasure!", 0x98: "Microphone Scream 1",
        0x99: "Microphone Scream 2", 0x9A: "Microphone Scream 3",
    }

    def load(self):
        code = self.rom[:0x8000]
        engine = find(code, rb"\xA9(..)\x85\x95\xA9(.)\x00\x85\x97\xE2\x20\xA9\xCC", "the sound driver")
        songs = find(code, rb"\xBD(..)\x85\x95\x85\x99\xBD", "the songs")
        song_samples = find(code, rb"\xAE\xAA\x00\xCA\xBD(..)\xF0", "the samples of the songs")
        banks = find(code, rb"\xBD(..)\x85\x95\xBD..\x85\x97\x20", "the sound effects")
        effects = find(code, rb"\x85\x9D\xAA\xBF(...)\xAA\xBF(...)\xD0", "the list of sound effects")
        numbers = find(code, rb"\xA6\x9D\xBF(...)\xBB\xF0", "the numbers of the sound effects")
        self.song_table = lorom(0, word(songs[1], 0))
        self.song_samples = lorom(0, word(song_samples[1], 0))
        self.bank_table = lorom(0, word(banks[1], 0))  # bank 1 is 3 bytes after this
        self.effect_banks = self.linear(effects[1])
        self.bank_kinds = self.linear(effects[2])
        self.effect_numbers = self.linear(numbers[1])

        driver, entry = read_blocks(self.rom, self.linear(engine[1] + engine[2]))
        common = self.pointer(self.song_table + 3)
        self.no_effect = self.rom[common + 4:common + 6]  # fills tables of effects
        return driver + self.song_blocks(0) + self.song_blocks(1), entry

    @staticmethod
    def linear(address):
        return (address[2] << 16 | word(address, 0)) & 0x3FFFFF

    def pointer(self, at):
        return self.linear(self.rom[at:at + 3])

    def song_blocks(self, n):
        return read_blocks(self.rom, self.pointer(self.song_table + n * 3))[0]

    def effect_blocks(self, bank, kind):
        """Some effects come in banks with samples of their own, which the game puts
        in one of three places. It adjusts everything in them that depends on where."""
        rom, at = self.rom, self.pointer(self.bank_table + bank * 3)
        instrument, samples, scores, first = ((0x51, 0xF900, 0x6400, 40) if kind == 2
                                              else (0x49, 0xDCC0, 0x6000, 0))
        blocks = []

        def moved(count, distance):
            return b"".join((word(rom, at + i * 2) + distance & 0xFFFF).to_bytes(2, "little")
                            for i in range(count))

        count = rom[at]
        at += 1
        if count:
            table = b"".join(bytes((instrument + i,)) + rom[at + i * 5:at + i * 5 + 5]
                             for i in range(count))
            at += count * 5
            blocks.append((0x0500 + instrument * 6, table))
            blocks.append((0x0300 + instrument * 4, moved(count * 2, samples)))
            at += count * 4
            size = word(rom, at)
            blocks.append((samples, rom[at + 2:at + 2 + size]))
            at += 2 + size

        count, address = rom[at], word(rom, at + 1) + first
        at += 3
        room = 20 if kind == 3 else 10
        blocks.append((address, moved(count, scores) + self.no_effect * (room - count)))
        at += count * 2
        size, data = word(rom, at), bytearray()
        at += 2
        while len(data) < size:
            command = rom[at]
            at += 1
            if command < 0x80:      # as it is
                data += rom[at:at + command]
                at += command
            elif command & 1:       # the number of an instrument
                data.append(rom[at] + instrument & 0xFF)
                at += 1
            else:                   # an address
                data += moved(1, scores)
                at += 2
        blocks.append((scores, bytes(data)))
        return blocks

    def sounds(self):
        for n in range(0x01, 0x42):
            samples = self.rom[self.song_samples + n - 1]
            blocks = self.song_blocks(n + 10)
            if samples:
                blocks += self.song_blocks(samples + 1)
            yield Sound("music", title(n, self.songs), (0x73, 0, 0xFF, 1), blocks)
        for n in range(0x01, 0xF9):
            number, blocks = n + 0x1E, ()
            if number >= 0x72:
                bank = self.rom[self.effect_banks + number - 0x72]
                kind = self.rom[self.bank_kinds + bank]
                number = self.rom[self.effect_numbers + number - 0x72] + (20 if kind == 2 else 0)
                blocks = self.effect_blocks(bank, kind)
            yield Sound("sfx", title(n, self.effect_names), (0x72, number, 0xFF, 1), blocks)


class SuperMarioWorld(Game):
    header = ("SUPER MARIOWORLD",)
    crcs = (0xB19ED489,)
    folder = "smw"
    name = "Super Mario World"
    songs = {
        1: {  # the world map
            0x01: "Title", 0x02: "Donut Plains", 0x03: "Yoshi's Island", 0x04: "Vanilla Dome",
            0x05: "Star World", 0x06: "Forest of Illusion", 0x07: "Valley of Bowser",
            0x08: "Valley of Bowser Opens", 0x09: "Special World",
        },
        2: {  # levels
            0x01: "Athletic", 0x02: "Overworld", 0x03: "Underwater", 0x04: "Bowser Appears",
            0x05: "Boss Battle", 0x06: "Underground", 0x07: "Ghost House", 0x08: "Castle",
            0x09: "Player Down", 0x0A: "Game Over", 0x0B: "Boss Clear", 0x0C: "Course Clear",
            0x0D: "Invincible", 0x0E: "P Switch", 0x0F: "Keyhole", 0x11: "Goal Spotlight",
            0x12: "Bonus Game", 0x13: "Cutscene", 0x14: "Bonus Game Over", 0x15: "Introduction",
            0x17: "Bowser Zooms Out", 0x18: "Bowser Zooms In", 0x19: "Bowser Phase 2",
            0x1A: "Bowser Phase 3", 0x1B: "Bowser Defeated", 0x1C: "Peach Is Saved",
            0x1D: "Bowser Interlude",
        },
        3: {  # the credits
            0x09: "Staff Roll", 0x0A: "The Yoshis Are Home", 0x0B: "Cast List",
            0x0C: "Cast List (Looped)",
        },
    }
    effects = {
        0: {
            0x01: "Bonk", 0x02: "Splat", 0x03: "Kick", 0x04: "Pipe or Damage", 0x05: "Midway Gate",
            0x06: "Yoshi Gulps", 0x07: "Dry Bones Collapses", 0x08: "Spin Jump Kill", 0x09: "Cape",
            0x0A: "Mushroom", 0x0B: "Switch", 0x0C: "Item Through Goal", 0x0D: "Feather",
            0x0E: "Swim", 0x0F: "Hit While Flying", 0x10: "Magic", 0x11: "Pause", 0x12: "Unpause",
            0x13: "Stomp 1", 0x14: "Stomp 2", 0x15: "Stomp 3", 0x16: "Stomp 4", 0x17: "Stomp 5",
            0x18: "Stomp 6", 0x19: "Stomp 7", 0x1A: "Grinder", 0x1C: "Dragon Coin",
            0x1E: "P Balloon", 0x1F: "Boss Defeated", 0x20: "Spit", 0x21: "Rumbling",
            0x23: "Fall", 0x25: "Blargg", 0x26: "Firework 1", 0x27: "Firework Bang 1",
            0x28: "Firework 2", 0x29: "Firework Bang 2", 0x2A: "Peach Calls for Help",
        },
        1: {0x01: "Jump", 0x04: "Block Snake"},
        3: {
            0x01: "Coin", 0x02: "Item Block", 0x03: "Vine Block", 0x04: "Spin Jump", 0x05: "1-Up",
            0x06: "Fireball", 0x07: "Block Shatters", 0x08: "Springboard", 0x09: "Bullet Bill",
            0x0A: "Egg Hatches", 0x0B: "Item Reserved", 0x0C: "Reserve Item Drops",
            0x0E: "Screen Scroll", 0x0F: "Door Opens", 0x10: "Door Closes", 0x11: "Drum Roll",
            0x12: "Drum Roll Ends", 0x13: "Yoshi Hurt", 0x15: "New Level", 0x16: "Castle Crushed",
            0x17: "Fire Spit", 0x18: "Thunder", 0x19: "Clap", 0x1A: "Cutscene Bomb",
            0x1B: "Cutscene Fuse", 0x1C: "Switch Block", 0x1D: "Hurry Up", 0x1E: "Whistle",
            0x1F: "Yoshi", 0x20: "Boss in Lava", 0x21: "Yoshi's Tongue", 0x22: "Message",
            0x23: "Beep", 0x24: "Running Out", 0x25: "Yoshi Stomp", 0x26: "Swooper",
            0x27: "Podoboo", 0x28: "Enemy Hurt", 0x29: "Correct", 0x2A: "Wrong",
            0x2B: "Firework 3", 0x2C: "Firework Bang 3", 0x2D: "Bowser's Fire 1",
            0x2E: "Bowser's Fire 2", 0x2F: "Bowser's Fire 3", 0x30: "Bowser's Fire 4",
            0x31: "Bowser's Fire 5", 0x32: "Bowser's Fire 6", 0x33: "Bowser's Fire 7",
            0x34: "Bowser's Fire 8",
        },
    }

    def load(self):
        # The driver, the samples, and the songs of the world map, the levels and the credits.
        pointers = re.findall(rb"\xA9(.)\x8D\x00\x00\xA9(.)\x8D\x01\x00\xA9(.)\x8D\x02\x00",
                              self.rom[:0x8000], re.DOTALL)
        if len(pointers) != 5:
            raise UnsupportedRom("could not find the sound data")
        chains = [read_blocks(self.rom, lorom(bank[0], high[0] << 8 | low[0]))
                  for low, high, bank in pointers]
        self.song_banks = [blocks for blocks, _ in chains[2:]]
        return chains[0][0] + chains[1][0], chains[0][1]

    def sounds(self):
        for bank, blocks in enumerate(self.song_banks, 1):
            numbers, n, end = {}, 1, 0xFFFF
            table = next(data for address, data in blocks if address == 0x1360)
            while 0x1360 + n * 2 <= end:
                target = word(table, n * 2 - 2)
                end = min(end, target)  # the songs follow right after the table
                numbers.setdefault(target, []).append(n)
                n += 1
            # Some songs have several numbers. Prefer one that the game uses.
            for same in numbers.values():
                n = next((n for n in same if n in self.songs[bank]), same[0])
                yield Sound("music", "%d-%s" % (bank, title(n, self.songs[bank])), (0, 0, n, 0), blocks)
        for port, numbers in ((0, range(0x01, 0x2B)), (1, (0x01, 0x04)), (3, range(0x01, 0x35))):
            for n in numbers:
                if (port, n) == (3, 0x0D):
                    continue  # the same as 0x0C
                ports = [0] * 4
                ports[port] = n
                yield Sound("sfx", "%d-%s" % (port, title(n, self.effects[port])), tuple(ports))


class SuperMetroid(Game):
    header = ("Super Metroid",)
    crcs = (0xD63ED5F8,)
    folder = "smetroid"
    name = "Super Metroid"
    # The game numbers its sets of songs in threes. Each has samples of its own.
    songs = {
        0x00: {0x01: "Samus Appears", 0x02: "Item Acquired", 0x03: "Item Room and Elevator",
               0x04: "Before the Statues", 0x07: "Title (Unused Version)"},
        0x03: {0x05: "Title", 0x06: "Title Without Intro"},
        0x06: {0x05: "Empty Crateria (Storm)", 0x06: "Rainstorm", 0x07: "Empty Crateria"},
        0x09: {0x05: "Lower Crateria", 0x06: "Tourian Entrance"},
        0x0C: {0x05: "Upper Crateria"},
        0x0F: {0x05: "Green Brinstar"},
        0x12: {0x05: "Red Brinstar"},
        0x15: {0x05: "Upper Norfair"},
        0x18: {0x05: "Lower Norfair"},
        0x1B: {0x05: "Sandy Maridia", 0x06: "Maridia"},
        0x1E: {0x05: "Tourian"},
        0x21: {0x05: "Mother Brain"},
        0x24: {0x05: "Boss Battle 1", 0x06: "Chozo Statue Awakens", 0x07: "Escape"},
        0x27: {0x05: "Boss Battle 2", 0x06: "Boss Tension"},
        0x2A: {0x05: "Miniboss Battle"},
        0x2D: {0x05: "Flying to Ceres", 0x06: "Ceres", 0x07: "Flying to Zebes",
               0x08: "Ceres Time Up"},
        0x30: {0x05: "Wrecked Ship (Power Off)", 0x06: "Wrecked Ship"},
        0x33: {0x05: "Zebes Explodes"},
        0x36: {0x05: "Introduction"},
        0x39: {0x05: "Samus Dies"},
        0x3C: {0x05: "Credits"},
        0x3F: {0x05: "Last Metroid in Captivity"},
        0x42: {0x05: "Galaxy Is at Peace"},
    }
    # 0x00-05 and 0x00-06 are copies of the title, 0x45 starts with the songs of
    # 0x27, and 0x48 is 0x0C again.
    copies = ((0x00, 0x05), (0x00, 0x06), (0x45, 0x05), (0x45, 0x06), (0x48, 0x05))
    effects = {
        1: {
            0x01: "Power Bomb Explosion", 0x03: "Missile", 0x04: "Super Missile",
            0x05: "Grapple Start", 0x06: "Grappling", 0x07: "Grapple End", 0x08: "Charging Beam",
            0x09: "X-Ray", 0x0B: "Power Beam", 0x0C: "Ice Beam", 0x0D: "Wave Beam",
            0x0E: "Ice+Wave Beam", 0x0F: "Spazer", 0x10: "Spazer+Ice", 0x11: "Spazer+Ice+Wave",
            0x12: "Spazer+Wave", 0x13: "Plasma", 0x14: "Plasma+Ice", 0x15: "Plasma+Ice+Wave",
            0x16: "Plasma+Wave", 0x17: "Charged Power Beam", 0x18: "Charged Ice Beam",
            0x19: "Charged Wave Beam", 0x1A: "Charged Ice+Wave Beam", 0x1B: "Charged Spazer",
            0x1C: "Charged Spazer+Ice", 0x1D: "Charged Spazer+Ice+Wave",
            0x1E: "Charged Spazer+Wave", 0x1F: "Charged Plasma or Hyper",
            0x20: "Charged Plasma+Ice", 0x21: "Charged Plasma+Ice+Wave",
            0x22: "Charged Plasma+Wave", 0x23: "Ice Shield", 0x24: "Ice Shield End",
            0x25: "Spazer Shield", 0x26: "Spazer Shield End", 0x27: "Plasma Shield",
            0x28: "Wave Shield", 0x2A: "Save File Selected", 0x2E: "Saving",
            0x2F: "Underwater Spin Jump", 0x30: "Spin Jump Resumed", 0x31: "Spin Jump",
            0x33: "Screw Attack", 0x35: "Samus Hurt", 0x36: "Map Scrolls", 0x37: "Cursor Moves",
            0x38: "Menu Option Selected", 0x39: "HUD Item Switch", 0x3B: "Map Zooms In",
            0x3C: "Map Zooms Out", 0x3D: "Dud Shot", 0x3E: "Space Jump",
            0x3F: "Space Jump Resumed", 0x40: "Mother Brain's Rainbow Beam",
            0x41: "Charging Resumed",
        },
        2: {
            0x01: "Small Energy", 0x02: "Big Energy", 0x03: "Missile Drop",
            0x04: "Super Missile Drop", 0x05: "Power Bomb Drop", 0x06: "Block Broken by Contact",
            0x07: "Missile Hits Wall", 0x08: "Bomb Explosion", 0x09: "Enemy Killed",
            0x0A: "Block Crumbles", 0x0B: "Enemy Killed by Contact", 0x0C: "Beam Hits Wall",
            0x0D: "Splash In", 0x0E: "Splash Out", 0x0F: "Low Bubbles", 0x10: "Lava Hurts Samus",
            0x11: "High Bubbles", 0x12: "Lava Bubbling 1", 0x13: "Lava Bubbling 2",
            0x14: "Lava Bubbling 3", 0x16: "Fake Kraid Cries", 0x17: "Morph Ball Eye",
            0x18: "Beacon", 0x19: "Statue Unlocks", 0x1A: "Glass Tube Shatters",
            0x1B: "Spike Platform Stops", 0x1C: "Chozo Grabs Samus", 0x1D: "Dachora Cries",
            0x1F: "Fune Spits", 0x20: "Fly Hurt", 0x21: "Skree Hurt", 0x22: "Pipe Bug Hurt",
            0x23: "Sidehopper Hurt", 0x24: "Small Explosion", 0x25: "Big Explosion",
            0x26: "Bomb Torizo Swipes", 0x27: "Torizo Hurt", 0x29: "Mother Brain Rises",
            0x2B: "Ridley's Fire Hits", 0x2C: "Spore Spawn Hurt", 0x2D: "Kraid Roars",
            0x2E: "Kraid Dies", 0x2F: "Yapping Maw", 0x30: "Super Desgeega Hurt",
            0x31: "Brinstar Plant Chews", 0x32: "Etecoon Wall Jumps", 0x33: "Etecoon Cries",
            0x34: "Cacatac Spikes", 0x35: "Etecoon's Theme", 0x36: "Rio Hurt",
            0x37: "Refill Station On", 0x38: "Refill Station Off", 0x39: "Dachora Speed Boost",
            0x3A: "Tatori Spins", 0x3B: "Dachora Shinespark", 0x3C: "Dachora Shinespark End",
            0x3D: "Dachora Stores Shinespark", 0x3E: "Ripper Hurt", 0x3F: "Alcoon Spits",
            0x42: "Boulder Bounces", 0x43: "Boulder Explodes", 0x45: "Typewriter (Ceres)",
            0x46: "Lavaquake", 0x47: "Waver Hurt", 0x48: "Torizo Sonic Boom",
            0x49: "Skultera Hurt", 0x4A: "Evir Hurt", 0x4B: "Torizo Footsteps",
            0x4C: "Ki-Hunter Spits", 0x4D: "Gunship Hovers", 0x4E: "Ceres Ridley Flees",
            0x50: "Metroid Drains Samus", 0x51: "Coven Hurt", 0x52: "Baby Metroid's Remorse",
            0x53: "Mini-Crocomire Hurt", 0x55: "Beetom Hurt", 0x56: "Suit Acquired",
            0x57: "Shot Reflected", 0x58: "Mochtroid Hurt", 0x59: "Ridley Roars",
            0x5A: "Metroid Hurt", 0x5B: "Skree Attacks", 0x5C: "Skree Hits Ground",
            0x5D: "Sidehopper Jumps", 0x5E: "Sidehopper Lands", 0x5F: "Desgeega Hurt",
            0x61: "Dragon Spits", 0x63: "Mother Brain's Hand Beam", 0x64: "Holtz Cries",
            0x65: "Rio Cries", 0x66: "Space Pirate Hurt", 0x67: "Space Pirate Laser",
            0x68: "Work Robot", 0x69: "Shaktool Hurt", 0x6A: "Powamp Hurt", 0x6C: "Kago Bug",
            0x6D: "Ceres Tiles Fall", 0x6E: "Mother Brain Hurt", 0x6F: "Mother Brain Cries Low",
            0x70: "Yard Bounces", 0x72: "Baby Metroid Cries", 0x73: "Phantoon Cries",
            0x74: "Crocomire Cries", 0x75: "Crocomire's Bones Fall", 0x76: "Quake",
            0x77: "Crocomire Melts", 0x78: "Baby Metroid Drains", 0x79: "Phantoon Appears 1",
            0x7A: "Phantoon Appears 2", 0x7B: "Phantoon Appears 3", 0x7C: "Botwoon Spits",
            0x7D: "Baby Metroid's Guilt", 0x7E: "Mother Brain Cries High",
            0x7F: "Mother Brain Charges",
        },
        3: {
            0x02: "Low Energy", 0x03: "Speed Booster", 0x04: "Samus Lands Hard",
            0x05: "Samus Lands", 0x06: "Footsteps", 0x07: "Door Opens", 0x08: "Door Closes",
            0x09: "Missile Door Hit", 0x0A: "Enemy Frozen", 0x0B: "Elevator",
            0x0C: "Shinespark Stored", 0x0D: "Typewriter (Intro)", 0x0E: "Gate",
            0x0F: "Shinespark", 0x10: "Shinespark End", 0x11: "Shinespark End (Short)",
            0x13: "Projectile Explodes", 0x14: "Gunship Lift On", 0x15: "Gunship Lift Off",
            0x16: "Crunchy Footstep (Unused)", 0x17: "Mother Brain's Rings",
            0x19: "Baby Metroid Dies", 0x1B: "Draygon Dies", 0x1C: "Crocomire Spits",
            0x1D: "Phantoon's Flame", 0x1E: "Kraid's Earthquake", 0x1F: "Kraid Fires Lint",
            0x21: "Ridley's Tail", 0x22: "Crocomire in Acid", 0x23: "Baby Metroid 1",
            0x24: "Baby Metroid at Ceres", 0x26: "Baby Metroid 2", 0x27: "Baby Metroid 3",
            0x28: "Phantoon's Attack", 0x29: "Phantoon's Fury", 0x2A: "Pause Menu Beep",
            0x2B: "Speed Booster Resumed", 0x2C: "Ceres Door Opens", 0x2D: "Energy Counts",
            0x2E: "Mother Brain's Glass Breaks",
        },
    }
    # Effects that borrow a sample from the songs of the place they are heard in.
    effect_sets = {
        1: {0x40: 0x21},
        2: {0x12: 0x15, 0x13: 0x15, 0x14: 0x15, 0x15: 0x1B, 0x16: 0x27, 0x1A: 0x12, 0x1F: 0x15,
            0x2C: 0x2A, 0x2D: 0x27, 0x2E: 0x27, 0x30: 0x18, 0x32: 0x0F, 0x33: 0x0F, 0x35: 0x0F,
            0x4A: 0x1B, 0x50: 0x1E, 0x51: 0x30, 0x52: 0x45, 0x58: 0x1E, 0x59: 0x24, 0x5A: 0x1E,
            0x63: 0x21, 0x68: 0x30, 0x6E: 0x1E, 0x6F: 0x21, 0x70: 0x1B, 0x72: 0x45, 0x73: 0x27,
            0x74: 0x27, 0x77: 0x27, 0x78: 0x45, 0x79: 0x27, 0x7A: 0x27, 0x7B: 0x27, 0x7C: 0x2A,
            0x7D: 0x45, 0x7E: 0x21, 0x7F: 0x21},
        3: {0x19: 0x21, 0x1B: 0x24, 0x23: 0x36, 0x24: 0x24, 0x26: 0x36, 0x27: 0x36, 0x2E: 0x1E},
    }
    # Some of them are heard in two places, and sound different there.
    more_effects = ((2, 0x30, "Crocomire Breaks Wall", 0x27), (2, 0x73, "Draygon Cries", 0x24),
                    (2, 0x7E, "Phantoon Dies", 0x27))
    # The game never plays these, and which sample they were meant for is unknown.
    unknown_effects = ((1, 0x42), (2, 0x1E), (2, 0x60))

    def load(self):
        table = find(self.rom[:0x8000], rb"\xBF(..)(.)\x85\x00\xBF...\x85\x01\x22", "the songs")
        self.song_table = lorom(table[2][0], word(table[1], 0))
        self.sets = {}
        for number in range(0x00, 0x4B, 3):
            at = self.song_table + number
            self.sets[number], entry = read_blocks(self.rom, lorom(self.rom[at + 2], word(self.rom, at)))
        return self.sets[0], entry

    def sounds(self):
        for number, blocks in self.sets.items():
            # Songs 1 to 4 are always there. The set's own follow.
            first = 1 if number == 0 else 5
            start = 0x5820 + (first - 1) * 2
            table = next(data for address, data in blocks if address == start)
            n, end = first, 0xFFFF
            while 0x5820 + n * 2 <= end:
                target = word(table, (n - first) * 2)
                if target >= 0x5820:  # songs 1 to 4 are elsewhere
                    end = min(end, target)
                if (number, n) not in self.copies:
                    yield Sound("music", "%02X-%s" % (number, title(n, self.songs.get(number, {}))),
                                (n, 0, 0, 0), blocks)
                n += 1

        def effect(port, name, n, number):
            ports = [0] * 4
            ports[port] = n
            return Sound("sfx", "%d-%s" % (port, name), tuple(ports), self.sets[number])

        for port, count in ((1, 0x42), (2, 0x7F), (3, 0x2F)):
            for n in range(0x01, count + 1):
                if (port, n) not in self.unknown_effects:
                    yield effect(port, title(n, self.effects[port]), n,
                                 self.effect_sets[port].get(n, 0x00))
        for port, n, name, number in self.more_effects:
            yield effect(port, title(n, {n: name}), n, number)


class SuperMarioAllStars(Game):
    header = ("SUPER MARIO ALL_STARS",)
    crcs = (0x925637C7,)
    folder = "smas"
    name = "Super Mario All-Stars"
    set_names = ("Menu", "SMB1", "SMB2", "SMB3", "SMB3 Map")
    songs = {
        "Menu": {0x01: "Title", 0x02: "Game Select"},
        "SMB1": {  # and The Lost Levels
            0x01: "Bonus", 0x02: "Overworld", 0x03: "Swimming", 0x04: "King Bowser",
            0x05: "Last Battle", 0x06: "Underworld", 0x08: "Castle", 0x09: "Player Down",
            0x0A: "Game Over", 0x0B: "World Clear", 0x0C: "Course Clear", 0x0D: "Invincible",
            0x0E: "Ending", 0x10: "Lost Levels Ending", 0x13: "Going Underground", 0x14: "Title",
            0x15: "Lost Levels Title",
        },
        "SMB2": {
            0x01: "Overworld", 0x04: "Player Select", 0x05: "Subspace", 0x06: "Underworld",
            0x07: "Wart", 0x08: "Birdo", 0x09: "Player Down", 0x0A: "Game Over",
            0x0B: "World Clear", 0x0C: "Power Up Fanfare", 0x0D: "Invincible", 0x0E: "Ending",
            0x10: "Victory", 0x11: "Title", 0x12: "Bonus Game", 0x13: "Warp",
        },
        "SMB3": {
            0x01: "Athletic", 0x02: "Overworld", 0x03: "Swimming", 0x04: "Toad's House",
            0x05: "Evil King Bowser", 0x06: "Underworld", 0x08: "Fortress",
            0x09: "Player Down", 0x0A: "Game Over", 0x0B: "Fireworks", 0x0C: "Course Clear",
            0x0D: "Invincible", 0x0E: "Defeat of Bowser", 0x0F: "King's Chamber",
            0x10: "Airship", 0x11: "Enemy Battle", 0x12: "Boss Battle", 0x13: "World Clear",
            0x14: "In the Clouds", 0x15: "Title", 0x16: "Battle Mode",
            0x17: "Message From Bowser", 0x18: "Princess' Message",
        },
        "SMB3 Map": {
            0x01: "Ending", 0x02: "Grass Land", 0x03: "Desert Land", 0x04: "Ocean Land",
            0x05: "Giant Land", 0x06: "Sky Land", 0x07: "Bonus Win", 0x08: "Ice Land",
            0x09: "Pipe Land", 0x0A: "Dark Land", 0x0B: "Warp Zone", 0x0C: "Toad's House",
            0x0D: "Bonus Game", 0x0E: "Music Box", 0x10: "In the Clouds",
        },
    }
    effects = {
        0: {
            0x01: "Bump", 0x02: "Stomp", 0x03: "Kick", 0x04: "Pipe or Damage",
            0x07: "Dry Bones Collapses", 0x08: "High Score Reset", 0x09: "Cape", 0x0A: "Power-Up",
            0x0B: "Switch", 0x0E: "Swim", 0x10: "Magic", 0x13: "Stomp 1", 0x14: "Stomp 2",
            0x15: "Stomp 3", 0x16: "Stomp 4", 0x17: "Stomp 5", 0x18: "Stomp 6", 0x19: "Stomp 7",
            0x1F: "Boss Defeated", 0x20: "Spit", 0x23: "Fall", 0x25: "Bowser Hits Lava",
            0x29: "Firework", 0x2B: "Vegetable Picked Up", 0x30: "Climb", 0x37: "Hammer Thrown",
            0x39: "Chamber Opens", 0x3A: "Bowser Breathes Fire", 0x3B: "Save Menu",
            0x3E: "Crowd Chatter", 0x43: "Pause", 0x46: "Flagpole",
        },
        1: {0x01: "Jump", 0x10: "Wind"},
        3: {
            0x01: "Coin", 0x02: "Item Block", 0x03: "Vine", 0x04: "Spin Jump", 0x05: "1-Up",
            0x06: "Fireball", 0x07: "Block Shatters", 0x08: "Springboard", 0x0E: "Screen Scroll",
            0x0F: "Door Opens", 0x12: "Drum Roll Ends", 0x15: "Push Start",
            0x16: "Bridge Crumbles", 0x17: "Fire Spit", 0x18: "Lightning", 0x19: "Clap",
            0x1C: "Switch Block", 0x1D: "Hurry Up", 0x1E: "Whistle", 0x20: "Bowser in Lava",
            0x22: "Message", 0x23: "Beep", 0x24: "Running Out", 0x27: "Podoboo",
            0x29: "Correct", 0x2A: "Wrong", 0x40: "Screen Down", 0x41: "Screen Up",
            0x4A: "Bullet Bill", 0x4B: "Time Bonus", 0x4C: "Menu Zooms",
        },
    }
    # These play the same notes as the number before them.
    copies = ((0, 0x44), (3, 0x0D), (3, 0x2F))

    def load(self):
        # Three copies to RAM: what it sends when it is switched on, in two parts, and
        # the songs of the map of Super Mario Bros. 3.
        copied = [self.rom[lorom(bank[0], word(at, 0)):][:word(size, 0)] for size, at, bank in
                  re.findall(rb"\xA9(..)\x85\x00\xA9(..)\x85\x02\xA0(.)\x84\x04", self.rom[:0x8000], re.DOTALL)]
        # The rest goes straight from the ROM: the samples, the ones of the logo again,
        # and the songs of the first two games, of the second, and of the third.
        chains = re.findall(rb"(?:\xA9(.)\x85\x00|\x64\x00)\xA9(.)\x85\x01\xA9([^\x7F])\x85\x02",
                            self.rom[:0x8000], re.DOTALL)
        chains = list(dict.fromkeys(lorom(bank[0], high[0] << 8 | (low[0] if low else 0))
                                    for low, high, bank in chains))
        if len(copied) != 3 or len(chains) != 5:
            raise UnsupportedRom("could not find the sound data")
        blocks, entry = read_blocks(copied[0] + copied[1], 0)
        samples, _, *sets = (read_blocks(self.rom, at)[0] for at in chains)
        menu = [block for block in blocks if block[0] == 0xC000]
        self.logo_samples = [block for block in blocks if block[0] in (0x3C00, 0x4000)]
        self.sets = dict(zip(self.set_names, (menu, *sets, read_blocks(copied[2], 0)[0])))
        return blocks + samples, entry

    def sounds(self):
        for name, blocks in self.sets.items():
            table = blocks[0][1]
            numbers, n, end = {}, 1, 0xFFFF
            while 0xC000 + n * 2 <= end:
                target = word(table, n * 2 - 2)
                end = min(end, target)  # the songs follow right after the table
                numbers.setdefault(target, []).append(n)
                n += 1
            # Some songs have several numbers. Prefer one that the game uses.
            for same in numbers.values():
                n = next((n for n in same if n in self.songs[name]), same[0])
                yield Sound("music", "%s-%s" % (name, title(n, self.songs[name])), (0, 0, n, 0), blocks)
        for port, numbers in ((0, range(0x01, 0x48)), (1, (0x01, 0x04, 0x10)), (3, range(0x01, 0x4F))):
            for n in numbers:
                if (port, n) not in self.copies:
                    ports = [0] * 4
                    ports[port] = n
                    # The crowd is heard right after the logo, before the samples are replaced.
                    yield Sound("sfx", "%d-%s" % (port, title(n, self.effects[port])), tuple(ports),
                                self.logo_samples if (port, n) == (0, 0x3E) else ())


GAMES = (Zelda3, SimCity, Pilotwings, TurtlesInTime, KirbySuperStar, SuperMarioWorld, SuperMetroid,
         SuperMarioAllStars)


def without_copier_header(rom):
    """Old copiers added 512 bytes at the start."""
    return rom[0x200:] if len(rom) % 0x8000 == 0x200 else rom


def identify(rom):
    rom = without_copier_header(rom)
    name = rom[0x7FC0:0x7FD5].decode("latin-1").strip() if len(rom) >= 0x8000 else ""
    for game in GAMES:
        if name in game.header:
            return game(rom)
    raise UnsupportedRom('unknown game "%s"' % name if name.isprintable() and name else "not a supported SNES ROM")
