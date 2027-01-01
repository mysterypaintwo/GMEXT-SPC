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

    // Sound effects have a gain of their own, so that levelling songs leaves them alone.
    void set_effects_gain(double linear, bool immediate) {
        effects_target = linear;
        if (immediate) effects_gain = linear;
    }

    // The echo of effects comes out with the song, so it gets the song's gain. What
    // goes into it is multiplied by this, which keeps it in proportion to the effects.
    // It is never made louder, though, as that would overflow the echo's 16 bits: a
    // song that is turned down takes the echo with it, as on a real chip.
    double echo_correction() const {
        return gain > effects_gain ? effects_gain / gain : 1;
    }

    // Adds the effects, if any, to the song. Without a song, `samples` is just the
    // echo of the effects. Leaves the samples exactly as they are when there is
    // nothing to add and the gain is 1.
    void process(int16_t* samples, size_t frames, const int* effects, bool song) {
        for (; frames; frames--, samples += 2) {
            if (!effects && gain == target && gain == 1 && limit == 1) return;

            glide(gain, target);
            glide(effects_gain, effects_target);
            const double level = song ? gain : effects_gain;
            double l = samples[0] * level, r = samples[1] * level;
            if (effects) {
                l += *effects++ * effects_gain;
                r += *effects++ * effects_gain;
            }
            const double loudest = std::fmax(std::fabs(l), std::fabs(r));
            limit += (1 - limit) * kRelease;
            if (limit > 0.9999) limit = 1;
            if (loudest * limit > kCeiling) limit = kCeiling / loudest;

            samples[0] = int16_t(std::lrint(l * limit));
            samples[1] = int16_t(std::lrint(r * limit));
        }
    }

private:
    static void glide(double& value, double goal) {
        value += (goal - value) * kGlide;
        if (std::fabs(goal - value) < 1e-4) value = goal;
    }

    static constexpr double kCeiling = 32440;         // just under full scale
    static constexpr double kGlide = 1.0 / 800;       // about 25 ms at 32 kHz
    static constexpr double kRelease = 1.0 / 3200;    // about 100 ms
    double gain = 1, target = 1, limit = 1;
    double effects_gain = 1, effects_target = 1;
};
