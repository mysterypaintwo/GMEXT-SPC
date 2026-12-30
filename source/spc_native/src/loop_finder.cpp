// SPDX-License-Identifier: MIT
// Copyright (c) 2026 mysterypaint
#include "loop_finder.hpp"
#include "apu.hpp"
#include <algorithm>
#include <cstdlib>

// The longest stretch at the end of `reads` that also occurs earlier, that is,
// the smallest `first` for which reads[i] equals reads[i + period] from there on.
LoopFinder::Repeat LoopFinder::find_repeat(const std::vector<Read>& all) const {
    Repeat out;
    if (all.size() >= kMostReads) return out;

    // Song data never changes. Whatever gets written to is the program's own.
    std::vector<Read> reads;
    std::vector<uint16_t> different;
    for (const Read& r : all) {
        if (written[r.address]) continue;
        reads.push_back(r);
        different.push_back(r.address);
    }
    std::sort(different.begin(), different.end());
    different.erase(std::unique(different.begin(), different.end()), different.end());
    if (different.size() < 3) return out;
    out.weight = different.size();

    // Z-function of the reversed list: match[p] is for how long the end of the
    // list equals the part that lies p reads before it.
    const size_t n = reads.size();
    const auto from_end = [&](size_t i) { return reads[n - 1 - i].address; };
    std::vector<uint32_t> match(n);
    size_t best = 0;
    for (size_t i = 1, left = 0, right = 0; i < n; i++) {
        size_t k = i < right ? std::min(right - i, size_t(match[i - left])) : 0;
        while (i + k < n && from_end(k) == from_end(i + k)) k++;
        match[i] = uint32_t(k);
        if (i + k > right) { left = i; right = i + k; }
        if (k > match[best]) best = i;
    }
    if (best) {
        const size_t first = n - best - match[best];
        out.start = reads[first].frame;
        out.length = int64_t(reads[first + best].frame) - out.start;
    }
    return out;
}

LoopFinder::Loop LoopFinder::find(int64_t now) const {
    std::vector<Repeat> repeats;
    size_t total = 0;
    for (const auto& entry : reads_by) {
        const Repeat r = find_repeat(entry.second);
        total += r.weight;
        if (r.length > 0) repeats.push_back(r);
    }

    // Some instructions depend on timing and never repeat exactly, or repeat
    // something small. The song's loop is what most of the data agrees on.
    size_t best_weight = 0;
    Repeat best;
    for (const Repeat& candidate : repeats) {
        size_t weight = 0;
        Repeat leader; // reads the most different addresses: the notes themselves
        for (const Repeat& r : repeats) {
            if (std::llabs(r.length - candidate.length) > Apu::kSampleRate / 50 + candidate.length / 500) continue;
            weight += r.weight;
            if (r.weight > leader.weight || (r.weight == leader.weight && r.start < leader.start)) leader = r;
        }
        if (weight > best_weight) { best_weight = weight; best = leader; }
    }

    // Hear enough of the second time round to tell the loop from a phrase that
    // is only played a few times over.
    Loop loop;
    const int64_t heard_again = now - best.start - best.length;
    const int64_t enough = std::max<int64_t>(10 * Apu::kSampleRate, std::min<int64_t>(best.length, 20 * Apu::kSampleRate));
    if (best_weight * 2 < total || !best_weight || heard_again < enough) return loop;
    // A song that is over may keep reading the same rest. One that loops has
    // played notes the last time round.
    loop.found = !notes.empty() && notes.back() >= std::max(best.start, now - 2 * best.length) + best.length;
    // SPC files are recorded with the music under way, so when the loop starts
    // right away, its first notes were read before that. Don't lose them.
    loop.start = best.start < Apu::kSampleRate / 4 ? 0 : best.start;
    loop.length = best.length;
    return loop;
}
