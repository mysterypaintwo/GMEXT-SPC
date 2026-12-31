// SPDX-License-Identifier: MIT
// Copyright (c) 2026 mysterypaint
//
// The SNES audio unit: SPC700, S-DSP, 64 KB of RAM, three timers and I/O.
#pragma once
#include "sdsp.hpp"
#include "spc700.hpp"
#include <cstddef>

class LoopFinder;

class Apu {
public:
    static constexpr int kSampleRate = 32000;
    static constexpr int kCyclesPerSample = 32;

    Apu() : dsp(ram), cpu(*this) {}
    Apu(const Apu&) = delete;
    Apu& operator=(const Apu&) = delete;

    // Restores the machine from an .spc image. False if it is not one.
    bool load_spc(const uint8_t* file, size_t size);

    // Renders interleaved 16-bit stereo at 32 kHz.
    void render(int16_t* out, size_t frames);

    // Runs for one frame that nobody hears. Leaving the sound out is faster, but
    // then the echo is missing if the song is heard afterwards.
    void skip(bool with_sound);

    // Runs the program, and with it the envelopes, faster or slower than the chip
    // plays samples: another tempo at the same pitch. Loading a file undoes it.
    void set_speed(double factor) {
        speed = factor;
        dsp.set_envelope_speed(factor);
    }

    // Carries on exactly where another machine is, but with this one's user settings.
    void continue_from(const Apu& other);

    // Reports what the song does while it plays; null to stop.
    void watch(LoopFinder* new_watcher) { watcher = new_watcher; }

    // Notes started since loading: on one channel, and the frame of the last one.
    int note_count(int channel) const { return notes[channel]; }
    int64_t last_note() const { return last_note_frame; }

    // Bus interface for the CPU; each call is one cycle.
    uint8_t read(uint16_t addr);
    void write(uint16_t addr, uint8_t value);
    void idle() { clock(); }

    uint8_t ram[0x10000] = {};
    SDsp dsp;

private:
    struct Timer {
        int count = 0;
        uint8_t target = 0, output = 0;
        bool enabled = false;

        void clock() {
            if (!enabled) return;
            count = (count + 1) & 0xFF; // a target of 0 therefore means 256
            if (count == target) { count = 0; output = (output + 1) & 15; }
        }
    };

    // All dividers run off one free-running cycle count, so nothing can happen
    // except on every 16th cycle.
    void clock() { if ((++cycle & 15) == 0) clock_devices(); }
    void clock_devices();
    void make_sample();
    void write_control(uint8_t value);
    void run_frame();

    Spc700<Apu> cpu;
    Timer timers[3];
    uint8_t input_ports[4] = {};
    uint8_t boot_view[64] = {};   // what FFC0-FFFF read as with the boot ROM mapped
    bool boot_mapped = false;
    uint8_t dsp_address = 0;

    unsigned cycle = 0;
    // An instruction can straddle the end of a render call, so finished samples
    // go through a tiny queue. The longest instruction is 12 cycles, so at most
    // one sample is ever waiting.
    int16_t ready[2] = {};
    bool has_ready = false;

    double speed = 1;
    double cycles_due = 0;      // at another speed: how far the program may still run

    int64_t frame = 0;          // since loading
    int notes[8] = {};
    int64_t last_note_frame = 0;
    LoopFinder* watcher = nullptr;
    uint16_t instruction = 0;   // address of the current one
};
