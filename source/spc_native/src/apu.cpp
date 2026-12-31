// SPDX-License-Identifier: MIT
// Copyright (c) 2026 mysterypaint
#include "apu.hpp"
#include "loop_finder.hpp"
#include "spc_file.hpp"
#include <cstring>

void Apu::clock_devices() {
    timers[2].clock();                    // 64 kHz
    if (cycle % 128 == 0) {               // 8 kHz
        timers[0].clock();
        timers[1].clock();
    }
    if (speed == 1 && cycle % kCyclesPerSample == 0) make_sample();
}

void Apu::make_sample() {
    dsp.tick(ready);
    has_ready = true;
    if (const uint8_t started = dsp.notes_started()) {
        for (int i = 0; i < 8; i++) notes[i] += started >> i & 1;
        last_note_frame = frame;
        if (watcher) watcher->on_note(frame);
    }
    frame++;
}

void Apu::run_frame() {
    if (speed != 1) {
        cycles_due += kCyclesPerSample * speed;
        while (cycles_due > 0) {
            const unsigned before = cycle;
            instruction = cpu.pc;
            cpu.step();
            cycles_due -= cycle - before;
        }
        make_sample();
    }
    while (!has_ready) {
        instruction = cpu.pc;
        cpu.step();
    }
    has_ready = false;
}

void Apu::skip(bool with_sound) {
    dsp.set_silent(!with_sound);
    run_frame();
    dsp.set_silent(false);
}

void Apu::continue_from(const Apu& other) {
    std::memcpy(ram, other.ram, sizeof ram);
    dsp.continue_from(other.dsp);
    cpu.pc = other.cpu.pc;
    cpu.a = other.cpu.a; cpu.x = other.cpu.x; cpu.y = other.cpu.y;
    cpu.psw = other.cpu.psw; cpu.sp = other.cpu.sp;
    cpu.halted = other.cpu.halted;
    for (int i = 0; i < 3; i++) timers[i] = other.timers[i];
    std::memcpy(input_ports, other.input_ports, sizeof input_ports);
    std::memcpy(boot_view, other.boot_view, sizeof boot_view);
    boot_mapped = other.boot_mapped;
    dsp_address = other.dsp_address;
    cycle = other.cycle;
    speed = other.speed;
    cycles_due = other.cycles_due;
    ready[0] = other.ready[0];
    ready[1] = other.ready[1];
    has_ready = other.has_ready;
    frame = other.frame;
    std::memcpy(notes, other.notes, sizeof notes);
    last_note_frame = other.last_note_frame;
}

void Apu::render(int16_t* out, size_t frames) {
    for (; frames; frames--, out += 2) {
        run_frame();
        out[0] = ready[0];
        out[1] = ready[1];
    }
}

uint8_t Apu::read(uint16_t addr) {
    clock();
    // The program itself is read at pc, or just before it once pc has moved on.
    if (watcher && addr != cpu.pc && addr != uint16_t(cpu.pc - 1)) watcher->on_read(instruction, addr, frame);
    if (addr >= 0xFFC0) return boot_mapped ? boot_view[addr - 0xFFC0] : ram[addr];
    if (addr < 0xF0 || addr > 0xFF) return ram[addr];
    switch (addr) {
    case 0xF2: return dsp_address;
    case 0xF3: return dsp.read(dsp_address);
    case 0xF4: case 0xF5: case 0xF6: case 0xF7: return input_ports[addr - 0xF4];
    case 0xF8: case 0xF9: return ram[addr];
    case 0xFD: case 0xFE: case 0xFF: {
        uint8_t& output = timers[addr - 0xFD].output;
        const uint8_t v = output;
        output = 0;
        return v;
    }
    default: return 0; // write-only registers
    }
}

void Apu::write(uint16_t addr, uint8_t value) {
    clock();
    if (watcher) watcher->on_write(addr);
    ram[addr] = value; // RAM lies under both the registers and the boot ROM
    if (addr < 0xF0 || addr > 0xFF) return;
    switch (addr) {
    case 0xF1: write_control(value); break;
    case 0xF2: dsp_address = value; break;
    case 0xF3: dsp.write(dsp_address, value); break;
    case 0xFA: case 0xFB: case 0xFC: timers[addr - 0xFA].target = value; break;
    default: break; // F4-F7 go to the SNES, which is not there to listen
    }
}

void Apu::write_control(uint8_t value) {
    for (int i = 0; i < 3; i++) {
        const bool enable = value >> i & 1;
        if (enable && !timers[i].enabled) timers[i].count = timers[i].output = 0;
        timers[i].enabled = enable;
    }
    if (value & 0x10) input_ports[0] = input_ports[1] = 0;
    if (value & 0x20) input_ports[2] = input_ports[3] = 0;
    boot_mapped = value & 0x80;
}

bool Apu::load_spc(const uint8_t* file, size_t size) {
    if (!spc_file::is_valid(file, size)) return false;

    std::memcpy(ram, file + spc_file::kRam, sizeof ram);
    const uint8_t control = ram[0xF1];

    // The RAM image shows whatever was mapped at FFC0. If that was the boot ROM,
    // the RAM hidden beneath it is stored separately at the end of the file.
    std::memcpy(boot_view, ram + 0xFFC0, sizeof boot_view);
    boot_mapped = control & 0x80;
    if (boot_mapped && size >= spc_file::kHiddenRam + 64)
        std::memcpy(ram + 0xFFC0, file + spc_file::kHiddenRam, 64);

    for (int i = 0; i < 3; i++) {
        timers[i] = Timer();
        timers[i].enabled = control >> i & 1;
        timers[i].target = ram[0xFA + i];
        timers[i].output = ram[0xFD + i] & 15;
    }
    std::memcpy(input_ports, ram + 0xF4, sizeof input_ports);
    dsp_address = ram[0xF2];

    const uint8_t* const registers = file + spc_file::kDspRegisters;
    dsp.load(registers);

    // If echo is running, its buffer holds the tail of whatever played before
    // the song was captured. Silence it: the DSP owns that memory anyway.
    if (!(registers[0x6C] & 0x20)) {
        const int start = registers[0x6D] * 256, length = (registers[0x7D] & 15) * 0x800;
        for (int i = 0; i < length; i++) ram[uint16_t(start + i)] = 0;
    }

    const uint8_t* const r = file + spc_file::kCpuRegisters;
    cpu.pc = uint16_t(r[0] | r[1] << 8);
    cpu.a = r[2]; cpu.x = r[3]; cpu.y = r[4]; cpu.psw = r[5]; cpu.sp = r[6];
    cpu.halted = false;
    cycle = 0;
    speed = 1; // the chip's own settings went when it was loaded
    cycles_due = 0;
    has_ready = false;
    frame = last_note_frame = 0;
    std::memset(notes, 0, sizeof notes);
    return true;
}
