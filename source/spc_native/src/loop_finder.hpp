// SPDX-License-Identifier: MIT
// Copyright (c) 2026 mysterypaint
//
// Finds where a song loops back to. SPC files don't say, and every game has its
// own music program, but all of them read their notes from memory: once a song
// has jumped back, the same addresses are read again in the same order. The
// first read that is repeated later marks the loop point.
#pragma once
#include <cstdint>
#include <unordered_map>
#include <vector>

class LoopFinder {
public:
    // To be told while the song plays; `frame` is the current time.
    void on_read(uint16_t instruction, uint16_t address, int64_t frame) {
        std::vector<Read>& reads = reads_by[instruction];
        if (reads.size() < kMostReads) reads.push_back({ uint32_t(frame), address });
    }
    void on_write(uint16_t address) { written[address] = true; }
    void on_note(int64_t frame) { notes.push_back(uint32_t(frame)); }

    struct Loop {
        bool found = false;
        int64_t start = 0, length = 0; // in frames
    };
    // Looks for a loop in everything reported up to now.
    Loop find(int64_t now) const;

private:
    struct Read { uint32_t frame; uint16_t address; };
    // An instruction that reads more than this has nothing to do with notes.
    static const size_t kMostReads = 100000;

    struct Repeat {
        size_t weight = 0;  // number of different addresses
        int64_t start = 0, length = 0;
    };
    Repeat find_repeat(const std::vector<Read>& reads) const;

    std::unordered_map<uint16_t, std::vector<Read>> reads_by; // by instruction
    std::vector<bool> written = std::vector<bool>(0x10000);
    std::vector<uint32_t> notes;
};
