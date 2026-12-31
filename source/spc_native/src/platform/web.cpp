// SPDX-License-Identifier: MIT
// Copyright (c) 2026 mysterypaint
//
// What the WebAssembly module offers to web.js on top of gm_api.cpp: memory to
// exchange data in, and sound at the browser's own sample rate.
#include "../apu.hpp"
#include "../spc_file.hpp"
#include <cmath>
#include <cstdlib>
#include <vector>

extern "C" double __spc_native_render(char* out, double frame_count);
extern "C" void spc_output_fill(int16_t* out, int frames); // these two are in gm_api.cpp
extern "C" int spc_prepare(double seconds);

namespace {

// GameMaker's HTML5 runner converts every queued buffer to the browser's sample
// rate on its own, which leaves a click at each join. Converting the sound here,
// in one continuous stream, avoids that.
class Resampler {
public:
    void set_rate(double out_rate) {
        const double new_step = Apu::kSampleRate / out_rate;
        if (new_step != step || kernel.empty()) {
            step = new_step;
            make_kernel();
        }
        history.assign(kTaps * 2, 0);
        phase = 0;
    }

    // Converts all of the input; returns the number of frames written.
    int run(const int16_t* in, int frames, int16_t* out) {
        history.insert(history.end(), in, in + frames * 2);
        int written = 0;
        size_t at = 0; // the input frame that `phase` counts from
        const size_t end = history.size() / 2 - kTaps;
        while (at < end) {
            const double exact = phase * kPhases;
            const int row = int(exact);
            const float blend = float(exact - row);
            const float* k = &kernel[size_t(row) * kTaps];
            float sum[2] = {};
            for (int t = 0; t < kTaps; t++) {
                const float weight = k[t] + (k[t + kTaps] - k[t]) * blend;
                sum[0] += weight * history[(at + size_t(t)) * 2];
                sum[1] += weight * history[(at + size_t(t)) * 2 + 1];
            }
            for (float s : sum) *out++ = int16_t(std::lrint(std::fmin(32767.f, std::fmax(-32768.f, s))));
            written++;
            phase += step;
            at += size_t(phase);
            phase -= std::floor(phase);
        }
        history.erase(history.begin(), history.begin() + std::ptrdiff_t(at * 2));
        return written;
    }

private:
    static const int kTaps = 32, kPhases = 256;

    // Windowed sinc. Lowered cutoff when converting down, to avoid aliasing.
    void make_kernel() {
        const double pi = 3.14159265358979323846, cutoff = step > 1 ? 1 / step : 1;
        kernel.resize(size_t(kPhases + 1) * kTaps);
        for (int p = 0; p <= kPhases; p++) {
            float* k = &kernel[size_t(p) * kTaps];
            double total = 0;
            for (int t = 0; t < kTaps; t++) {
                const double x = t - (kTaps / 2 - 1) - double(p) / kPhases, w = x / (kTaps / 2);
                const double sinc = x == 0 ? 1 : std::sin(pi * x * cutoff) / (pi * x * cutoff);
                const double window = std::fabs(w) >= 1 ? 0 : 0.42 + 0.5 * std::cos(pi * w) + 0.08 * std::cos(2 * pi * w);
                total += sinc * window;
                k[t] = float(sinc * window);
            }
            for (int t = 0; t < kTaps; t++) k[t] = float(k[t] / total);
        }
    }

    double step = 1, phase = 0; // in input frames
    std::vector<float> kernel;
    std::vector<int16_t> history; // stereo frames not fully used yet
};

Resampler& resampler = *new Resampler;
double rate = Apu::kSampleRate;
std::vector<int16_t>& raw = *new std::vector<int16_t>;
std::vector<int16_t>& converted = *new std::vector<int16_t>;
int converted_frames = 0;

// Brings `raw` to the rate set with web_set_rate().
void convert(int frames) {
    if (rate == Apu::kSampleRate) {
        converted = raw;
        converted_frames = frames;
    } else {
        converted.resize(size_t(std::ceil(frames * rate / Apu::kSampleRate) + 2) * 2);
        converted_frames = resampler.run(raw.data(), frames, converted.data());
    }
}

} // namespace

extern "C" {

void* web_alloc(int size) { return std::malloc(size_t(size)); }
void web_free(void* memory) { std::free(memory); }

// Also forgets sound left over from the previous song.
void web_set_rate(double new_rate) {
    rate = new_rate;
    resampler.set_rate(rate);
}

// Like __spc_native_render, which counts frames at the SNES's rate, but leaves
// the sound at the rate set above in web_sound().
double web_render(int frames) {
    raw.resize(size_t(frames) * 2);
    const double live = __spc_native_render(reinterpret_cast<char*>(raw.data()), frames);
    convert(frames);
    return live;
}

// The same with volume and pausing, for the extension's own sound output.
void web_play(int frames) {
    raw.resize(size_t(frames) * 2);
    spc_output_fill(raw.data(), frames);
    convert(frames);
}

int web_prepare(double seconds) { return spc_prepare(seconds); }

int web_is_spc(const uint8_t* file, int size) { return spc_file::is_valid(file, size_t(size)); }

const void* web_sound() { return converted.data(); }
int web_sound_bytes() { return converted_frames * 4; }

} // extern "C"
