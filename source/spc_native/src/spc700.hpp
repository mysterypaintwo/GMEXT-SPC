// SPDX-License-Identifier: MIT
// Copyright (c) 2026 mysterypaint
//
// Sony SPC700 CPU core.
//
// Bus must provide, each taking exactly one CPU cycle:
//     uint8_t read(uint16_t addr);
//     void    write(uint16_t addr, uint8_t value);
//     void    idle();
//
// Every bus access, including the CPU's dummy reads, is made on the cycle on
// which the real chip makes it. That matters because reading a timer output
// clears it.
#pragma once
#include <cstdint>

template <class Bus>
class Spc700 {
public:
    enum Flag : uint8_t {
        C = 0x01, Z = 0x02, I = 0x04, H = 0x08,
        B = 0x10, P = 0x20, V = 0x40, N = 0x80
    };

    uint16_t pc = 0;
    uint8_t a = 0, x = 0, y = 0, sp = 0, psw = 0;
    bool halted = false; // set by SLEEP and STOP; nothing on an SPC can wake it

    explicit Spc700(Bus& b) : bus(b) {}

    // Runs one instruction (or one idle cycle when halted).
    void step() {
        if (halted) { bus.idle(); return; }
        const uint8_t op = fetch();
        switch (op & 0x1F) {
        case 0x01: case 0x11: call_vector(op >> 4); return;
        case 0x02: case 0x12: set_bit(op); return;
        case 0x03: case 0x13: branch_on_bit(op); return;
        case 0x10: branch(condition(op)); return;
        default: break;
        }
        // Rows 0x00-0xBF, columns 4-9: the six two-operand ALU instructions.
        const uint8_t col = op & 0x0F;
        if (op < 0xC0 && col >= 4 && col <= 9) { alu_group(op); return; }
        // Columns B and C: shifts, INC and DEC.
        if (op < 0xC0 && (col == 0xB || col == 0xC)) { rmw_group(op); return; }
        misc(op);
    }

private:
    Bus& bus;

    // ---- Bus helpers -----------------------------------------------------
    uint8_t fetch() { return bus.read(pc++); }
    uint16_t fetch16() { uint8_t lo = fetch(); return uint16_t(lo | fetch() << 8); }
    void dummy() { bus.read(pc); }
    void idle(int n = 1) { while (n--) bus.idle(); }
    uint16_t dp(uint8_t offset) const { return uint16_t((psw & P ? 0x100 : 0) | offset); }
    void push(uint8_t v) { bus.write(uint16_t(0x100 | sp--), v); }
    uint8_t pop() { return bus.read(uint16_t(0x100 | ++sp)); }
    void push_pc() { push(uint8_t(pc >> 8)); push(uint8_t(pc)); }
    uint16_t read16(uint16_t lo_addr, uint16_t hi_addr) {
        uint8_t lo = bus.read(lo_addr);
        return uint16_t(lo | bus.read(hi_addr) << 8);
    }
    uint16_t dp_pointer(uint8_t d) { return read16(dp(d), dp(uint8_t(d + 1))); }

    // ---- Addressing modes (return the effective address) ------------------
    uint16_t am_dp() { return dp(fetch()); }
    uint16_t am_dp_index(uint8_t i) { uint8_t d = fetch(); idle(); return dp(uint8_t(d + i)); }
    uint16_t am_abs() { return fetch16(); }
    uint16_t am_abs_index(uint8_t i) { uint16_t t = fetch16(); idle(); return uint16_t(t + i); }
    uint16_t am_x() { dummy(); return dp(x); }
    uint16_t am_ind_x() { uint8_t d = fetch(); idle(); return dp_pointer(uint8_t(d + x)); }
    // Reads spend the spare cycle before fetching the pointer; the store, after.
    uint16_t am_ind_y(bool is_store) {
        uint8_t d = fetch();
        if (!is_store) idle();
        uint16_t t = dp_pointer(d);
        if (is_store) idle();
        return uint16_t(t + y);
    }

    // The eight memory modes share one column layout across the opcode map.
    uint16_t am_accumulator(uint8_t op) {
        switch (op & 0x1F) {
        case 0x04: return am_dp();
        case 0x05: return am_abs();
        case 0x06: return am_x();
        case 0x07: return am_ind_x();
        case 0x14: return am_dp_index(x);
        case 0x15: return am_abs_index(x);
        case 0x16: return am_abs_index(y);
        default:   return am_ind_y(op == 0xD7);
        }
    }

    // ---- Flags -----------------------------------------------------------
    void flag(uint8_t mask, bool on) { psw = uint8_t(on ? psw | mask : psw & ~mask); }
    bool carry() const { return psw & C; }
    uint8_t nz(uint8_t v) { flag(N, v & 0x80); flag(Z, v == 0); return v; }
    void nz16(uint16_t v) { flag(N, v & 0x8000); flag(Z, v == 0); }

    // ---- ALU -------------------------------------------------------------
    uint8_t adc(uint8_t l, uint8_t r) {
        int sum = l + r + carry();
        flag(H, (l ^ r ^ sum) & 0x10);
        flag(V, ~(l ^ r) & (l ^ sum) & 0x80);
        flag(C, sum > 0xFF);
        return nz(uint8_t(sum));
    }
    uint8_t sbc(uint8_t l, uint8_t r) { return adc(l, uint8_t(~r)); }
    void cmp(uint8_t l, uint8_t r) { flag(C, l >= r); nz(uint8_t(l - r)); }

    static bool is_cmp(uint8_t op) { return (op >> 5) == 3; }
    uint8_t alu(uint8_t op, uint8_t l, uint8_t r) {
        switch (op >> 5) {
        case 0:  return nz(l | r);
        case 1:  return nz(l & r);
        case 2:  return nz(l ^ r);
        case 3:  cmp(l, r); return l;
        case 4:  return adc(l, r);
        default: return sbc(l, r);
        }
    }

    void alu_group(uint8_t op) {
        uint16_t dst;
        uint8_t l, r;
        switch (op & 0x1F) {
        case 0x08: a = alu(op, a, fetch()); return;                        // A,#i
        case 0x09: r = bus.read(am_dp()); dst = am_dp(); break;            // d,d
        case 0x18: r = fetch(); dst = am_dp(); break;                      // d,#i
        case 0x19: dummy(); r = bus.read(dp(y)); dst = dp(x); break;       // (X),(Y)
        default:   a = alu(op, a, bus.read(am_accumulator(op))); return;   // A,mem
        }
        l = bus.read(dst);
        l = alu(op, l, r);
        if (is_cmp(op)) idle(); else bus.write(dst, l);
    }

    uint8_t rmw(uint8_t op, uint8_t v) {
        const bool in = carry();
        switch (op >> 5) {
        case 0:  flag(C, v & 0x80); return nz(uint8_t(v << 1));                   // ASL
        case 1:  flag(C, v & 0x80); return nz(uint8_t(v << 1 | (in ? 1 : 0)));    // ROL
        case 2:  flag(C, v & 0x01); return nz(uint8_t(v >> 1));                   // LSR
        case 3:  flag(C, v & 0x01); return nz(uint8_t(v >> 1 | (in ? 0x80 : 0))); // ROR
        case 4:  return nz(uint8_t(v - 1));                                       // DEC
        default: return nz(uint8_t(v + 1));                                       // INC
        }
    }

    void rmw_group(uint8_t op) {
        uint16_t addr;
        switch (op & 0x1F) {
        case 0x0B: addr = am_dp(); break;
        case 0x0C: addr = am_abs(); break;
        case 0x1B: addr = am_dp_index(x); break;
        default:   dummy(); a = rmw(op, a); return;
        }
        uint8_t v = bus.read(addr);
        bus.write(addr, rmw(op, v));
    }

    // ---- Control flow ----------------------------------------------------
    bool condition(uint8_t op) const {
        static const uint8_t mask[4] = { N, V, C, Z };
        return bool(psw & mask[op >> 6]) == bool(op & 0x20);
    }
    void branch(bool taken) {
        int8_t rel = int8_t(fetch());
        if (taken) { idle(2); pc = uint16_t(pc + rel); }
    }
    void branch_on_bit(uint8_t op) {
        uint8_t v = bus.read(am_dp());
        idle();
        bool is_set = v >> (op >> 5) & 1;
        branch(is_set == !(op & 0x10));
    }
    void set_bit(uint8_t op) {
        uint16_t addr = am_dp();
        uint8_t v = bus.read(addr), bit = uint8_t(1 << (op >> 5));
        bus.write(addr, uint8_t(op & 0x10 ? v & ~bit : v | bit));
    }
    void call_vector(uint8_t n) {
        dummy(); idle();
        push_pc();
        idle();
        uint16_t v = uint16_t(0xFFDE - 2 * n);
        pc = read16(v, uint16_t(v + 1));
    }

    // ---- Everything else -------------------------------------------------
    void store(uint16_t addr, uint8_t v) { bus.read(addr); bus.write(addr, v); }

    // 13-bit address + 3-bit bit number operand.
    uint8_t absolute_bit(uint16_t& addr) {
        uint16_t t = fetch16();
        addr = t & 0x1FFF;
        return uint8_t(t >> 13);
    }

    void step_word(int delta) {
        uint8_t d = fetch();
        int lo = bus.read(dp(d)) + delta;
        bus.write(dp(d), uint8_t(lo));
        uint8_t hi = uint8_t(bus.read(dp(uint8_t(d + 1))) + (lo >> 8));
        bus.write(dp(uint8_t(d + 1)), hi);
        nz16(uint16_t(hi << 8 | (lo & 0xFF)));
    }

    void add_word(bool subtract) {
        uint8_t d = fetch();
        uint8_t lo = bus.read(dp(d));
        idle();
        uint8_t hi = bus.read(dp(uint8_t(d + 1)));
        flag(C, subtract);
        a = subtract ? sbc(a, lo) : adc(a, lo);
        y = subtract ? sbc(y, hi) : adc(y, hi);
        flag(Z, (a | y) == 0);
    }

    void divide() {
        dummy(); idle(10);
        const int ya = y << 8 | a;
        flag(H, (y & 15) >= (x & 15));
        flag(V, y >= x);
        if (y < x * 2) {
            a = uint8_t(ya / x);
            y = uint8_t(ya % x);
        } else { // quotient needs more than 9 bits: the hardware divider wraps
            const int excess = ya - (x << 9), span = 256 - x;
            a = uint8_t(255 - excess / span);
            y = uint8_t(x + excess % span);
        }
        nz(a);
    }

    void misc(uint8_t op) {
        uint16_t addr;
        uint8_t v, bit;
        switch (op) {
        // MOV A,mem / mem,A
        case 0xE4: case 0xE5: case 0xE6: case 0xE7:
        case 0xF4: case 0xF5: case 0xF6: case 0xF7: a = nz(bus.read(am_accumulator(op))); break;
        case 0xC4: case 0xC5: case 0xC6: case 0xC7:
        case 0xD4: case 0xD5: case 0xD6: case 0xD7: store(am_accumulator(op), a); break;
        case 0xBF: a = nz(bus.read(am_x())); idle(); x++; break;
        case 0xAF: addr = am_x(); idle(); bus.write(addr, a); x++; break;
        // MOV X / Y
        case 0xF8: x = nz(bus.read(am_dp())); break;
        case 0xF9: x = nz(bus.read(am_dp_index(y))); break;
        case 0xE9: x = nz(bus.read(am_abs())); break;
        case 0xEB: y = nz(bus.read(am_dp())); break;
        case 0xFB: y = nz(bus.read(am_dp_index(x))); break;
        case 0xEC: y = nz(bus.read(am_abs())); break;
        case 0xD8: store(am_dp(), x); break;
        case 0xD9: store(am_dp_index(y), x); break;
        case 0xC9: store(am_abs(), x); break;
        case 0xCB: store(am_dp(), y); break;
        case 0xDB: store(am_dp_index(x), y); break;
        case 0xCC: store(am_abs(), y); break;
        // MOV immediate and memory to memory
        case 0xE8: a = nz(fetch()); break;
        case 0xCD: x = nz(fetch()); break;
        case 0x8D: y = nz(fetch()); break;
        case 0x8F: v = fetch(); store(am_dp(), v); break;
        case 0xFA: v = bus.read(am_dp()); bus.write(am_dp(), v); break;
        // Register transfers
        case 0x7D: dummy(); a = nz(x); break;
        case 0xDD: dummy(); a = nz(y); break;
        case 0x5D: dummy(); x = nz(a); break;
        case 0xFD: dummy(); y = nz(a); break;
        case 0x9D: dummy(); x = nz(sp); break;
        case 0xBD: dummy(); sp = x; break;
        // Compare X / Y
        case 0xC8: cmp(x, fetch()); break;
        case 0x3E: cmp(x, bus.read(am_dp())); break;
        case 0x1E: cmp(x, bus.read(am_abs())); break;
        case 0xAD: cmp(y, fetch()); break;
        case 0x7E: cmp(y, bus.read(am_dp())); break;
        case 0x5E: cmp(y, bus.read(am_abs())); break;
        // INC / DEC X and Y
        case 0x3D: dummy(); nz(++x); break;
        case 0x1D: dummy(); nz(--x); break;
        case 0xFC: dummy(); nz(++y); break;
        case 0xDC: dummy(); nz(--y); break;
        // 16-bit
        case 0x3A: step_word(+1); break;
        case 0x1A: step_word(-1); break;
        case 0x7A: add_word(false); break;
        case 0x9A: add_word(true); break;
        case 0x5A: {
            int diff = (y << 8 | a) - dp_pointer(fetch());
            flag(C, diff >= 0);
            nz16(uint16_t(diff));
            break;
        }
        case 0xBA:
            v = fetch();
            a = bus.read(dp(v)); idle(); y = bus.read(dp(uint8_t(v + 1)));
            nz16(uint16_t(y << 8 | a));
            break;
        case 0xDA:
            v = fetch();
            store(dp(v), a); bus.write(dp(uint8_t(v + 1)), y);
            break;
        // Multiply, divide, decimal, nybble swap
        case 0xCF: { dummy(); idle(7); int r = y * a; a = uint8_t(r); y = nz(uint8_t(r >> 8)); break; }
        case 0x9E: divide(); break;
        case 0xDF:
            dummy(); idle();
            if (carry() || a > 0x99) { a = uint8_t(a + 0x60); flag(C, true); }
            if ((psw & H) || (a & 15) > 9) a = uint8_t(a + 0x06);
            nz(a);
            break;
        case 0xBE:
            dummy(); idle();
            if (!carry() || a > 0x99) { a = uint8_t(a - 0x60); flag(C, false); }
            if (!(psw & H) || (a & 15) > 9) a = uint8_t(a - 0x06);
            nz(a);
            break;
        case 0x9F: dummy(); idle(3); a = nz(uint8_t(a >> 4 | a << 4)); break;
        // Single-bit operations on absolute memory
        case 0x0A: bit = absolute_bit(addr); v = bus.read(addr); idle(); if (v >> bit & 1) flag(C, true); break;
        case 0x2A: bit = absolute_bit(addr); v = bus.read(addr); idle(); if (!(v >> bit & 1)) flag(C, true); break;
        case 0x4A: bit = absolute_bit(addr); if (!(bus.read(addr) >> bit & 1)) flag(C, false); break;
        case 0x6A: bit = absolute_bit(addr); if (bus.read(addr) >> bit & 1) flag(C, false); break;
        case 0x8A: bit = absolute_bit(addr); v = bus.read(addr); idle(); psw ^= v >> bit & 1; break;
        case 0xAA: bit = absolute_bit(addr); flag(C, bus.read(addr) >> bit & 1); break;
        case 0xCA:
            bit = absolute_bit(addr); v = bus.read(addr); idle();
            bus.write(addr, uint8_t((v & ~(1 << bit)) | (carry() ? 1 << bit : 0)));
            break;
        case 0xEA: bit = absolute_bit(addr); v = bus.read(addr); bus.write(addr, uint8_t(v ^ 1 << bit)); break;
        case 0x0E: case 0x4E: // TSET1 / TCLR1
            addr = am_abs(); v = bus.read(addr);
            nz(uint8_t(a - v));
            bus.read(addr);
            bus.write(addr, uint8_t(op == 0x0E ? v | a : v & ~a));
            break;
        // Stack
        case 0x0D: dummy(); push(psw); idle(); break;
        case 0x2D: dummy(); push(a); idle(); break;
        case 0x4D: dummy(); push(x); idle(); break;
        case 0x6D: dummy(); push(y); idle(); break;
        case 0x8E: dummy(); idle(); psw = pop(); break;
        case 0xAE: dummy(); idle(); a = pop(); break;
        case 0xCE: dummy(); idle(); x = pop(); break;
        case 0xEE: dummy(); idle(); y = pop(); break;
        // Jumps, calls and loops
        case 0x2F: branch(true); break;
        case 0x2E: v = bus.read(am_dp()); idle(); branch(a != v); break;
        case 0xDE: v = bus.read(am_dp_index(x)); idle(); branch(a != v); break;
        case 0x6E: addr = am_dp(); v = uint8_t(bus.read(addr) - 1); bus.write(addr, v); branch(v != 0); break;
        case 0xFE: dummy(); idle(); --y; branch(y != 0); break;
        case 0x5F: pc = fetch16(); break;
        case 0x1F: addr = am_abs_index(x); pc = read16(addr, uint16_t(addr + 1)); break;
        case 0x3F: addr = fetch16(); idle(); push_pc(); idle(2); pc = addr; break;
        case 0x4F: v = fetch(); idle(); push_pc(); idle(); pc = uint16_t(0xFF00 | v); break;
        case 0x6F: dummy(); idle(); v = pop(); pc = uint16_t(v | pop() << 8); break;
        case 0x7F: dummy(); idle(); psw = pop(); v = pop(); pc = uint16_t(v | pop() << 8); break;
        case 0x0F:
            dummy(); push_pc(); push(psw); idle();
            flag(B, true); flag(I, false);
            pc = read16(0xFFDE, 0xFFDF);
            break;
        // Flags and halts
        case 0x00: dummy(); break;
        case 0x20: dummy(); flag(P, false); break;
        case 0x40: dummy(); flag(P, true); break;
        case 0x60: dummy(); flag(C, false); break;
        case 0x80: dummy(); flag(C, true); break;
        case 0xED: dummy(); idle(); psw ^= C; break;
        case 0xE0: dummy(); flag(V, false); flag(H, false); break;
        case 0xA0: dummy(); idle(); flag(I, true); break;
        case 0xC0: dummy(); idle(); flag(I, false); break;
        case 0xEF: case 0xFF: dummy(); idle(); halted = true; break;
        default: break; // unreachable: all 256 opcodes are decoded above
        }
    }
};
