// SPDX-License-Identifier: MIT
// Runs the SPC700 core against SingleStepTests vectors converted to a flat text
// form by run_cpu_vectors.py. Checks registers, RAM and every bus cycle.
#include "../src/spc700.hpp"
#include <cstdio>
#include <vector>

struct Cycle { int addr, value; char kind; };
struct FlatBus {
    uint8_t ram[0x10000] = {};
    std::vector<Cycle> log;
    uint8_t read(uint16_t a) { log.push_back({ a, ram[a], 'r' }); return ram[a]; }
    void write(uint16_t a, uint8_t v) { ram[a] = v; log.push_back({ a, v, 'w' }); }
    void idle() { log.push_back({ 0, 0, 'i' }); }
};

int main() {
    static FlatBus bus;
    int op, total = 0, bad = 0, bad_by_op[256] = {};
    while (scanf("%d", &op) == 1) {
        int r[6], n, addr, val;
        std::vector<int> touched;
        Spc700<FlatBus> cpu(bus);
        for (int& v : r) if (scanf("%d", &v) != 1) return 2;
        cpu.pc = uint16_t(r[0]); cpu.a = uint8_t(r[1]); cpu.x = uint8_t(r[2]);
        cpu.y = uint8_t(r[3]); cpu.sp = uint8_t(r[4]); cpu.psw = uint8_t(r[5]);
        if (scanf("%d", &n) != 1) return 2;
        while (n--) { if (scanf("%d %d", &addr, &val) != 2) return 2; bus.ram[addr] = uint8_t(val); }
        bus.log.clear();
        cpu.step();
        for (int& v : r) if (scanf("%d", &v) != 1) return 2;
        bool ok = cpu.pc == r[0] && cpu.a == r[1] && cpu.x == r[2] && cpu.y == r[3] && cpu.sp == r[4] && cpu.psw == r[5];
        if (scanf("%d", &n) != 1) return 2;
        while (n--) { if (scanf("%d %d", &addr, &val) != 2) return 2; ok &= bus.ram[addr] == val; bus.ram[addr] = 0; }
        if (scanf("%d", &n) != 1) return 2;
        // SLEEP and STOP never finish, so only compare the cycles we ran.
        ok &= op == 0xEF || op == 0xFF || size_t(n) == bus.log.size();
        for (int i = 0; i < n; i++) {
            char k;
            if (scanf(" %c %d %d", &k, &addr, &val) != 3) return 2;
            if (size_t(i) >= bus.log.size()) continue;
            const Cycle& c = bus.log[size_t(i)];
            ok &= c.kind == k && (k == 'i' || (c.addr == addr && (val < 0 || c.value == val)));
        }
        total++;
        if (!ok) { bad++; bad_by_op[op]++; }
    }
    for (int i = 0; i < 256; i++) if (bad_by_op[i]) printf("opcode %02X: %d failures\n", i, bad_by_op[i]);
    printf("%d vectors, %d failures\n", total, bad);
    return bad || !total;
}
