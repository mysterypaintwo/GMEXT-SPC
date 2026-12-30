// SPDX-License-Identifier: MIT
// Copyright (c) 2026 mysterypaint
#include "loudness.hpp"
#include "apu.hpp"
#include "spc_file.hpp"
#include <cmath>
#ifndef SPC_NO_THREADS
#include <thread>
#endif

namespace {
const double kPi = 3.14159265358979323846;
const double kMeasureSeconds = 30;
double to_lufs(double energy) { return energy > 0 ? -0.691 + 10 * std::log10(energy) : -200; }
}

// The two K-weighting filters of BS.1770, derived for any sample rate.
LoudnessMeter::LoudnessMeter(int sample_rate) : hop(size_t(sample_rate) / 10) {
    {
        const double k = std::tan(kPi * 1681.974450955533 / sample_rate), q = 0.7071752369554196;
        const double high = std::pow(10, 3.999843853973347 / 20), band = std::pow(high, 0.4996667741545416);
        const double norm = 1 / (1 + k / q + k * k);
        shelf = { (high + band * k / q + k * k) * norm, 2 * (k * k - high) * norm,
                  (high - band * k / q + k * k) * norm, 2 * (k * k - 1) * norm, (1 - k / q + k * k) * norm };
    }
    {
        const double k = std::tan(kPi * 38.13547087602444 / sample_rate), q = 0.5003270373238773;
        const double norm = 1 / (1 + k / q + k * k);
        highpass = { 1, -2, 1, 2 * (k * k - 1) * norm, (1 - k / q + k * k) * norm };
    }
}

void LoudnessMeter::add(const int16_t* samples, size_t frames) {
    for (size_t i = 0; i < frames; i++) {
        for (int ch = 0; ch < 2; ch++) {
            const int s = samples[i * 2 + size_t(ch)];
            const int magnitude = s < 0 ? -s : s;
            if (magnitude > peak) peak = magnitude;
            const double weighted = highpass.run(shelf.run(s / 32768.0, ch), ch);
            hop_energy += weighted * weighted;
        }
        if (++in_hop == hop) {
            hops.push_back(hop_energy / double(hop));
            hop_energy = 0;
            in_hop = 0;
        }
    }
}

Loudness LoudnessMeter::result() const {
    Loudness out;
    out.peak = peak / 32768.0;

    std::vector<double> blocks; // 400 ms long, starting every 100 ms
    for (size_t i = 3; i < hops.size(); i++)
        blocks.push_back((hops[i] + hops[i - 1] + hops[i - 2] + hops[i - 3]) / 4);
    if (blocks.empty()) { // shorter than one block
        double sum = 0;
        for (double h : hops) sum += h;
        if (!hops.empty()) blocks.push_back(sum / double(hops.size()));
    }

    // Ignore silence, then everything well below the average of what is left.
    double gate = -70, average = 0;
    for (int pass = 0; pass < 2; pass++) {
        double sum = 0;
        int count = 0;
        for (double b : blocks)
            if (to_lufs(b) > gate) { sum += b; count++; }
        if (!count) return out;
        average = sum / count;
        gate = std::fmax(-70, to_lufs(average) - 10);
    }
    out.lufs = to_lufs(average);
    return out;
}

LoudnessJob::LoudnessJob() : apu(new Apu), meter(Apu::kSampleRate) {}
LoudnessJob::~LoudnessJob() = default;

std::shared_ptr<LoudnessJob> LoudnessJob::start(const std::vector<uint8_t>& file) {
    auto job = std::make_shared<LoudnessJob>();
    if (job->apu->load_spc(file.data(), file.size())) {
        double seconds = spc_file::read_tags(file.data(), file.size()).seconds;
        if (seconds <= 0 || seconds > kMeasureSeconds) seconds = kMeasureSeconds;
        job->left = size_t(seconds * Apu::kSampleRate);
    }
#ifndef SPC_NO_THREADS
    std::thread([job] {
        try {
            job->advance(kMeasureSeconds);
        } catch (...) { // out of memory: report silence, which means "leave as is"
            job->done.store(true, std::memory_order_release);
        }
    }).detach();
#endif
    return job;
}

void LoudnessJob::advance(double seconds) {
    const size_t kChunk = 1024;
    int16_t chunk[kChunk * 2];
    for (auto now = int64_t(seconds * Apu::kSampleRate); now > 0 && left && !cancelled; now -= kChunk) {
        apu->render(chunk, kChunk);
        meter.add(chunk, kChunk);
        left -= left < kChunk ? left : kChunk;
    }
    if (left && !cancelled) return;
    loudness = meter.result();
    done.store(true, std::memory_order_release);
}
