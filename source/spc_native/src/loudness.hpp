// SPDX-License-Identifier: MIT
// Copyright (c) 2026 mysterypaint
//
// Song loudness, measured by playing the start of the song in the background.
#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

class Apu;

struct Loudness {
    double lufs = -70;  // integrated loudness (ITU-R BS.1770); -70 means silent
    double peak = 0;    // highest absolute sample, 1.0 = full scale
};

// Loudness of interleaved 16-bit stereo.
class LoudnessMeter {
public:
    explicit LoudnessMeter(int sample_rate);
    void add(const int16_t* samples, size_t frames);
    Loudness result() const;

private:
    struct Biquad {
        double b0, b1, b2, a1, a2;
        double z1[2] = {}, z2[2] = {};
        double run(double x, int ch) {
            const double y = b0 * x + z1[ch];
            z1[ch] = b1 * x - a1 * y + z2[ch];
            z2[ch] = b2 * x - a2 * y;
            return y;
        }
    };
    Biquad shelf, highpass;
    size_t hop;                  // 100 ms
    size_t in_hop = 0;
    double hop_energy = 0;
    std::vector<double> hops;    // mean-square per hop, both channels summed
    int peak = 0;
};

// One background measurement. Dropping the last reference does not stop it;
// call cancel() first. Nothing ever has to wait for the thread.
//
// With SPC_NO_THREADS (web browsers) there is no background: the game gets the
// work done bit by bit, by calling advance() until finished().
class LoudnessJob {
public:
    LoudnessJob();
    ~LoudnessJob();
    static std::shared_ptr<LoudnessJob> start(const std::vector<uint8_t>& spc_file);
    void advance(double seconds);
    void cancel() { cancelled = true; }
    bool finished() const { return done.load(std::memory_order_acquire); }
    const Loudness& result() const { return loudness; } // once finished

private:
    std::unique_ptr<Apu> apu;
    LoudnessMeter meter;
    size_t left = 0; // frames still to measure
    std::atomic<bool> cancelled{ false }, done{ false };
    Loudness loudness;
};
