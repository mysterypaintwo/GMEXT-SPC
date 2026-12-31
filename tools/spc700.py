# SPDX-License-Identifier: MIT
# Copyright (c) 2026 mysterypaint
"""A small SNES audio unit: SPC700 CPU, RAM, timers and ports, but no sound.

It is only there to let a game's own sound driver set itself up, so that the
result can be saved as an .spc file. The CPU is a port of the extension's own
(source/spc_native/src/spc700.hpp), with every bus access taking one cycle.
"""

C, Z, I, H, B, P, V, N = 1, 2, 4, 8, 16, 32, 64, 128


class Apu:
    def __init__(self):
        self.ram = bytearray(0x10000)
        self.dsp = bytearray(128)
        self.dsp_address = 0
        self.keyed_on = 0           # every channel KON has been written for
        self.ports_in = [0] * 4     # written by the SNES
        self.ports_out = [0] * 4    # read by the SNES
        self.control = 0
        self.target = [0] * 3
        self.count = [0] * 3
        self.output = [0] * 3
        self.cycles = 0
        self.pc = self.a = self.x = self.y = self.psw = 0
        self.sp = 0xEF              # as the boot ROM leaves it
        self.halted = False

    # ---- Bus ----

    def clock(self):
        self.cycles += 1
        if self.cycles & 15 or not self.control & 7:
            return
        for i in range(3):
            if (i < 2 and self.cycles & 127) or not self.control >> i & 1:
                continue
            self.count[i] = (self.count[i] + 1) & 0xFF
            if self.count[i] == self.target[i]:
                self.count[i] = 0
                self.output[i] = (self.output[i] + 1) & 15

    def idle(self, n=1):
        for _ in range(n):
            self.clock()

    def read(self, addr):
        self.clock()
        if addr < 0xF0 or addr > 0xFF:
            return self.ram[addr]
        if addr == 0xF2:
            return self.dsp_address
        if addr == 0xF3:
            return self.dsp[self.dsp_address & 0x7F]
        if 0xF4 <= addr <= 0xF7:
            return self.ports_in[addr - 0xF4]
        if addr in (0xF8, 0xF9):
            return self.ram[addr]
        if addr >= 0xFD:
            value, self.output[addr - 0xFD] = self.output[addr - 0xFD], 0
            return value
        return 0

    def write(self, addr, value):
        self.clock()
        self.ram[addr] = value
        if addr < 0xF0 or addr > 0xFF:
            return
        if addr == 0xF1:
            for i in range(3):
                if value >> i & 1 and not self.control >> i & 1:
                    self.count[i] = self.output[i] = 0
            if value & 0x10:
                self.ports_in[0] = self.ports_in[1] = 0
            if value & 0x20:
                self.ports_in[2] = self.ports_in[3] = 0
            self.control = value
        elif addr == 0xF2:
            self.dsp_address = value
        elif addr == 0xF3:
            if self.dsp_address == 0x7C:
                self.dsp[0x7C] = 0
            elif self.dsp_address < 0x80:
                self.dsp[self.dsp_address] = value
                if self.dsp_address == 0x4C:
                    self.keyed_on |= value
        elif 0xF4 <= addr <= 0xF7:
            self.ports_out[addr - 0xF4] = value
        elif 0xFA <= addr <= 0xFC:
            self.target[addr - 0xFA] = value

    # ---- CPU helpers ----

    def fetch(self):
        value = self.read(self.pc)
        self.pc = (self.pc + 1) & 0xFFFF
        return value

    def fetch16(self):
        low = self.fetch()
        return low | self.fetch() << 8

    def dummy(self):
        self.read(self.pc)

    def dp(self, offset):
        return (0x100 if self.psw & P else 0) | (offset & 0xFF)

    def push(self, value):
        self.write(0x100 | self.sp, value)
        self.sp = (self.sp - 1) & 0xFF

    def pop(self):
        self.sp = (self.sp + 1) & 0xFF
        return self.read(0x100 | self.sp)

    def push_pc(self):
        self.push(self.pc >> 8)
        self.push(self.pc & 0xFF)

    def pop_pc(self):
        low = self.pop()
        self.pc = low | self.pop() << 8

    def read16(self, low_addr, high_addr):
        low = self.read(low_addr)
        return low | self.read(high_addr & 0xFFFF) << 8

    def dp_pointer(self, d):
        return self.read16(self.dp(d), self.dp(d + 1))

    def am_dp(self):
        return self.dp(self.fetch())

    def am_dp_index(self, i):
        d = self.fetch()
        self.idle()
        return self.dp(d + i)

    def am_abs_index(self, i):
        t = self.fetch16()
        self.idle()
        return (t + i) & 0xFFFF

    def am_x(self):
        self.dummy()
        return self.dp(self.x)

    def am_accumulator(self, op):
        """The eight memory modes share one column layout across the opcode map."""
        mode = op & 0x1F
        if mode == 0x04: return self.am_dp()
        if mode == 0x05: return self.fetch16()
        if mode == 0x06: return self.am_x()
        if mode == 0x07:
            d = self.fetch()
            self.idle()
            return self.dp_pointer(d + self.x)
        if mode == 0x14: return self.am_dp_index(self.x)
        if mode == 0x15: return self.am_abs_index(self.x)
        if mode == 0x16: return self.am_abs_index(self.y)
        d = self.fetch()
        self.idle()
        return (self.dp_pointer(d) + self.y) & 0xFFFF

    def flag(self, mask, on):
        self.psw = self.psw | mask if on else self.psw & ~mask

    def nz(self, value):
        value &= 0xFF
        self.psw = (self.psw & ~(N | Z)) | (value & N) | (0 if value else Z)
        return value

    def nz16(self, value):
        self.flag(N, value & 0x8000)
        self.flag(Z, not value & 0xFFFF)

    def adc(self, l, r):
        total = l + r + (self.psw & C)
        self.flag(H, (l ^ r ^ total) & 0x10)
        self.flag(V, ~(l ^ r) & (l ^ total) & 0x80)
        self.flag(C, total > 0xFF)
        return self.nz(total)

    def sbc(self, l, r):
        return self.adc(l, r ^ 0xFF)

    def cmp(self, l, r):
        self.flag(C, l >= r)
        self.nz(l - r)

    def alu(self, op, l, r):
        kind = op >> 5
        if kind == 0: return self.nz(l | r)
        if kind == 1: return self.nz(l & r)
        if kind == 2: return self.nz(l ^ r)
        if kind == 3:
            self.cmp(l, r)
            return l
        return self.adc(l, r) if kind == 4 else self.sbc(l, r)

    def alu_group(self, op):
        mode = op & 0x1F
        if mode == 0x08:
            self.a = self.alu(op, self.a, self.fetch())
            return
        if mode == 0x09:
            r = self.read(self.am_dp())
            target = self.am_dp()
        elif mode == 0x18:
            r = self.fetch()
            target = self.am_dp()
        elif mode == 0x19:
            self.dummy()
            r = self.read(self.dp(self.y))
            target = self.dp(self.x)
        else:
            self.a = self.alu(op, self.a, self.read(self.am_accumulator(op)))
            return
        value = self.alu(op, self.read(target), r)
        if op >> 5 == 3:
            self.idle()
        else:
            self.write(target, value)

    def shift(self, op, v):
        carry = self.psw & C
        kind = op >> 5
        if kind < 2:
            self.flag(C, v & 0x80)
            return self.nz(v << 1 | (carry if kind == 1 else 0))
        if kind < 4:
            self.flag(C, v & 1)
            return self.nz(v >> 1 | (carry << 7 if kind == 3 else 0))
        return self.nz(v - 1 if kind == 4 else v + 1)

    def shift_group(self, op):
        mode = op & 0x1F
        if mode == 0x1C:
            self.dummy()
            self.a = self.shift(op, self.a)
            return
        addr = (self.am_dp() if mode == 0x0B else self.fetch16() if mode == 0x0C
                else self.am_dp_index(self.x))
        self.write(addr, self.shift(op, self.read(addr)))

    def branch(self, taken):
        distance = self.fetch()
        if taken:
            self.idle(2)
            self.pc = (self.pc + distance - (distance << 1 & 0x100)) & 0xFFFF

    def store(self, addr, value):
        self.read(addr)
        self.write(addr, value)

    def step_word(self, delta):
        d = self.fetch()
        low = self.read(self.dp(d)) + delta
        self.write(self.dp(d), low & 0xFF)
        high = (self.read(self.dp(d + 1)) + (low >> 8)) & 0xFF
        self.write(self.dp(d + 1), high)
        self.nz16(high << 8 | low & 0xFF)

    def add_word(self, subtract):
        d = self.fetch()
        low = self.read(self.dp(d))
        self.idle()
        high = self.read(self.dp(d + 1))
        self.flag(C, subtract)
        add = self.sbc if subtract else self.adc
        self.a = add(self.a, low)
        self.y = add(self.y, high)
        self.flag(Z, not (self.a or self.y))

    def divide(self):
        self.dummy()
        self.idle(10)
        ya, x, y = self.y << 8 | self.a, self.x, self.y
        self.flag(H, (y & 15) >= (x & 15))
        self.flag(V, y >= x)
        if y < x * 2:
            self.a, self.y = ya // x & 0xFF, ya % x
        else:  # quotient needs more than 9 bits: the hardware divider wraps
            excess, span = ya - (x << 9), 256 - x
            self.a, self.y = (255 - excess // span) & 0xFF, (x + excess % span) & 0xFF
        self.nz(self.a)

    # ---- One instruction ----

    def step(self):
        if self.halted:
            self.idle()
            return
        op = self.fetch()
        low5, column = op & 0x1F, op & 0x0F
        if column == 1:
            self.dummy()
            self.idle()
            self.push_pc()
            self.idle()
            vector = 0xFFDE - 2 * (op >> 4)
            self.pc = self.read16(vector, vector + 1)
        elif column == 2:
            addr = self.am_dp()
            value, bit = self.read(addr), 1 << (op >> 5)
            self.write(addr, value & ~bit if op & 0x10 else value | bit)
        elif column == 3:
            value = self.read(self.am_dp())
            self.idle()
            self.branch(bool(value >> (op >> 5) & 1) != bool(op & 0x10))
        elif low5 == 0x10:
            mask = (N, V, C, Z)[op >> 6]
            self.branch(bool(self.psw & mask) == bool(op & 0x20))
        elif op < 0xC0 and 4 <= column <= 9:
            self.alu_group(op)
        elif op < 0xC0 and column in (0x0B, 0x0C):
            self.shift_group(op)
        else:
            self.misc(op)

    def absolute_bit(self):
        t = self.fetch16()
        return t & 0x1FFF, t >> 13

    def misc(self, op):
        # MOV with A
        if op in (0xE4, 0xE5, 0xE6, 0xE7, 0xF4, 0xF5, 0xF6, 0xF7):
            self.a = self.nz(self.read(self.am_accumulator(op)))
        elif op in (0xC4, 0xC5, 0xC6, 0xC7, 0xD4, 0xD5, 0xD6, 0xD7):
            self.store(self.am_accumulator(op), self.a)
        elif op == 0xBF:
            self.a = self.nz(self.read(self.am_x()))
            self.idle()
            self.x = (self.x + 1) & 0xFF
        elif op == 0xAF:
            addr = self.am_x()
            self.idle()
            self.write(addr, self.a)
            self.x = (self.x + 1) & 0xFF
        # MOV with X and Y
        elif op == 0xF8: self.x = self.nz(self.read(self.am_dp()))
        elif op == 0xF9: self.x = self.nz(self.read(self.am_dp_index(self.y)))
        elif op == 0xE9: self.x = self.nz(self.read(self.fetch16()))
        elif op == 0xEB: self.y = self.nz(self.read(self.am_dp()))
        elif op == 0xFB: self.y = self.nz(self.read(self.am_dp_index(self.x)))
        elif op == 0xEC: self.y = self.nz(self.read(self.fetch16()))
        elif op == 0xD8: self.store(self.am_dp(), self.x)
        elif op == 0xD9: self.store(self.am_dp_index(self.y), self.x)
        elif op == 0xC9: self.store(self.fetch16(), self.x)
        elif op == 0xCB: self.store(self.am_dp(), self.y)
        elif op == 0xDB: self.store(self.am_dp_index(self.x), self.y)
        elif op == 0xCC: self.store(self.fetch16(), self.y)
        # MOV immediate, memory to memory, register to register
        elif op == 0xE8: self.a = self.nz(self.fetch())
        elif op == 0xCD: self.x = self.nz(self.fetch())
        elif op == 0x8D: self.y = self.nz(self.fetch())
        elif op == 0x8F:
            value = self.fetch()
            self.store(self.am_dp(), value)
        elif op == 0xFA:
            value = self.read(self.am_dp())
            self.write(self.am_dp(), value)
        elif op in (0x7D, 0xDD, 0x5D, 0xFD, 0x9D, 0xBD):
            self.dummy()
            if op == 0x7D: self.a = self.nz(self.x)
            elif op == 0xDD: self.a = self.nz(self.y)
            elif op == 0x5D: self.x = self.nz(self.a)
            elif op == 0xFD: self.y = self.nz(self.a)
            elif op == 0x9D: self.x = self.nz(self.sp)
            else: self.sp = self.x
        # CMP with X and Y
        elif op == 0xC8: self.cmp(self.x, self.fetch())
        elif op == 0x3E: self.cmp(self.x, self.read(self.am_dp()))
        elif op == 0x1E: self.cmp(self.x, self.read(self.fetch16()))
        elif op == 0xAD: self.cmp(self.y, self.fetch())
        elif op == 0x7E: self.cmp(self.y, self.read(self.am_dp()))
        elif op == 0x5E: self.cmp(self.y, self.read(self.fetch16()))
        # INC and DEC
        elif op in (0x3D, 0x1D):
            self.dummy()
            self.x = self.nz(self.x + (1 if op == 0x3D else -1))
        elif op in (0xFC, 0xDC):
            self.dummy()
            self.y = self.nz(self.y + (1 if op == 0xFC else -1))
        # 16-bit
        elif op == 0x3A: self.step_word(1)
        elif op == 0x1A: self.step_word(-1)
        elif op == 0x7A: self.add_word(False)
        elif op == 0x9A: self.add_word(True)
        elif op == 0x5A:
            difference = (self.y << 8 | self.a) - self.dp_pointer(self.fetch())
            self.flag(C, difference >= 0)
            self.nz16(difference)
        elif op == 0xBA:
            d = self.fetch()
            self.a = self.read(self.dp(d))
            self.idle()
            self.y = self.read(self.dp(d + 1))
            self.nz16(self.y << 8 | self.a)
        elif op == 0xDA:
            d = self.fetch()
            self.store(self.dp(d), self.a)
            self.write(self.dp(d + 1), self.y)
        # Multiply, divide, decimal, nybble swap
        elif op == 0xCF:
            self.dummy()
            self.idle(7)
            product = self.y * self.a
            self.a, self.y = product & 0xFF, self.nz(product >> 8)
        elif op == 0x9E: self.divide()
        elif op == 0xDF:
            self.dummy()
            self.idle()
            if self.psw & C or self.a > 0x99:
                self.a = (self.a + 0x60) & 0xFF
                self.flag(C, True)
            if self.psw & H or self.a & 15 > 9:
                self.a = (self.a + 6) & 0xFF
            self.nz(self.a)
        elif op == 0xBE:
            self.dummy()
            self.idle()
            if not self.psw & C or self.a > 0x99:
                self.a = (self.a - 0x60) & 0xFF
                self.flag(C, False)
            if not self.psw & H or self.a & 15 > 9:
                self.a = (self.a - 6) & 0xFF
            self.nz(self.a)
        elif op == 0x9F:
            self.dummy()
            self.idle(3)
            self.a = self.nz(self.a >> 4 | self.a << 4)
        # Single bits anywhere in the first 8 KB
        elif op in (0x0A, 0x2A, 0x4A, 0x6A, 0x8A, 0xAA, 0xCA, 0xEA):
            addr, bit = self.absolute_bit()
            value = self.read(addr)
            is_set = value >> bit & 1
            if op in (0x0A, 0x2A, 0x8A, 0xCA):
                self.idle()
            if op == 0x0A: self.flag(C, self.psw & C or is_set)
            elif op == 0x2A: self.flag(C, self.psw & C or not is_set)
            elif op == 0x4A: self.flag(C, self.psw & C and is_set)
            elif op == 0x6A: self.flag(C, self.psw & C and not is_set)
            elif op == 0x8A: self.psw ^= is_set
            elif op == 0xAA: self.flag(C, is_set)
            elif op == 0xCA: self.write(addr, value & ~(1 << bit) | (self.psw & C) << bit)
            else: self.write(addr, value ^ 1 << bit)
        elif op in (0x0E, 0x4E):
            addr = self.fetch16()
            value = self.read(addr)
            self.nz(self.a - value)
            self.read(addr)
            self.write(addr, value | self.a if op == 0x0E else value & ~self.a)
        # Stack
        elif op in (0x0D, 0x2D, 0x4D, 0x6D):
            self.dummy()
            self.push({0x0D: self.psw, 0x2D: self.a, 0x4D: self.x, 0x6D: self.y}[op])
            self.idle()
        elif op in (0x8E, 0xAE, 0xCE, 0xEE):
            self.dummy()
            self.idle()
            value = self.pop()
            if op == 0x8E: self.psw = value
            elif op == 0xAE: self.a = value
            elif op == 0xCE: self.x = value
            else: self.y = value
        # Jumps, calls and loops
        elif op == 0x2F: self.branch(True)
        elif op in (0x2E, 0xDE):
            value = self.read(self.am_dp() if op == 0x2E else self.am_dp_index(self.x))
            self.idle()
            self.branch(self.a != value)
        elif op == 0x6E:
            addr = self.am_dp()
            value = (self.read(addr) - 1) & 0xFF
            self.write(addr, value)
            self.branch(value)
        elif op == 0xFE:
            self.dummy()
            self.idle()
            self.y = (self.y - 1) & 0xFF
            self.branch(self.y)
        elif op == 0x5F: self.pc = self.fetch16()
        elif op == 0x1F:
            addr = self.am_abs_index(self.x)
            self.pc = self.read16(addr, addr + 1)
        elif op == 0x3F:
            addr = self.fetch16()
            self.idle()
            self.push_pc()
            self.idle(2)
            self.pc = addr
        elif op == 0x4F:
            addr = 0xFF00 | self.fetch()
            self.idle()
            self.push_pc()
            self.idle()
            self.pc = addr
        elif op in (0x6F, 0x7F):
            self.dummy()
            self.idle()
            if op == 0x7F:
                self.psw = self.pop()
            self.pop_pc()
        elif op == 0x0F:
            self.dummy()
            self.push_pc()
            self.push(self.psw)
            self.idle()
            self.flag(B, True)
            self.flag(I, False)
            self.pc = self.read16(0xFFDE, 0xFFDF)
        # Flags and halts
        elif op == 0x00: self.dummy()
        elif op in (0x20, 0x40):
            self.dummy()
            self.flag(P, op == 0x40)
        elif op in (0x60, 0x80):
            self.dummy()
            self.flag(C, op == 0x80)
        elif op == 0xED:
            self.dummy()
            self.idle()
            self.psw ^= C
        elif op == 0xE0:
            self.dummy()
            self.flag(V | H, False)
        elif op in (0xA0, 0xC0):
            self.dummy()
            self.idle()
            self.flag(I, op == 0xA0)
        else:  # SLEEP and STOP
            self.dummy()
            self.idle()
            self.halted = True

    # ---- For the dumper ----

    def run(self, cycles):
        end = self.cycles + cycles
        while self.cycles < end:
            self.step()

    def run_until(self, condition, limit, what):
        """Runs until condition() holds. Cycles are 1.024 MHz."""
        end = self.cycles + limit
        while not condition():
            if self.cycles > end or self.halted:
                raise RuntimeError("the sound driver did not respond (%s)" % what)
            self.step()

    def save_spc(self, title="", game=""):
        """The whole machine as an .spc file."""
        header = bytearray(0x100)
        header[:33] = b"SNES-SPC700 Sound File Data v0.30"
        header[0x21:0x25] = bytes((26, 26, 26, 30))
        header[0x25:0x2C] = bytes((self.pc & 0xFF, self.pc >> 8, self.a, self.x, self.y,
                                   self.psw, self.sp))
        for at, text in ((0x2E, title), (0x4E, game)):
            header[at:at + 32] = text.encode()[:32].ljust(32, b"\0")
        ram = bytearray(self.ram)
        ram[0xF0:0x100] = bytes((
            0x0A, self.control & 0x07, self.dsp_address, self.dsp[self.dsp_address & 0x7F],
            *self.ports_in, ram[0xF8], ram[0xF9], *self.target, *self.output))
        # The control register is saved without the boot ROM bit, so FFC0-FFFF is
        # RAM. The copy of it at the end is for players that expect one.
        return bytes(header + ram + self.dsp + bytes(64) + self.ram[0xFFC0:])
