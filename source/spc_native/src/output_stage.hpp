// SPDX-License-Identifier: MIT
// Copyright (c) 2026 mysterypaint
//
// Gain with a limiter behind it, so that boosting never clips.
#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>

class OutputStage {
public:
    void set_gain(double linear, bool immediate) {
        target = linear;
        if (immediate) { gain = linear; limit = 1; }
    }

    // Leaves the samples exactly as they are when the gain is 1.
    void process(int16_t* samples, size_t frames) {
        for (; frames; frames--, samples += 2) {
            if (gain == target && gain == 1 && limit == 1) return;

            gain += (target - gain) * kGlide;
            if (std::fabs(target - gain) < 1e-4) gain = target;

            const double l = samples[0] * gain, r = samples[1] * gain;
            const double loudest = std::fmax(std::fabs(l), std::fabs(r));
            limit += (1 - limit) * kRelease;
            if (limit > 0.9999) limit = 1;
            if (loudest * limit > kCeiling) limit = kCeiling / loudest;

            samples[0] = int16_t(std::lrint(l * limit));
            samples[1] = int16_t(std::lrint(r * limit));
        }
    }

private:
    static constexpr double kCeiling = 32440;         // just under full scale
    static constexpr double kGlide = 1.0 / 800;       // about 25 ms at 32 kHz
    static constexpr double kRelease = 1.0 / 3200;    // about 100 ms
    double gain = 1, target = 1, limit = 1;
};
