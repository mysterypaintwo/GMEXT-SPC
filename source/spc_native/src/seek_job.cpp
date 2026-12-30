// SPDX-License-Identifier: MIT
// Copyright (c) 2026 mysterypaint
#include "seek_job.hpp"

namespace {
const int64_t kSecond = Apu::kSampleRate;
const int64_t kLongestSearch = 15 * 60 * kSecond;
const int64_t kLongestSilence = 20 * kSecond; // no note for this long: it's over
}

SeekJob::SeekJob(const std::vector<uint8_t>& spc_file, const StartPoint& start)
    : file(spc_file), target(start), next_look(12 * kSecond) {
    rewind();
}

std::shared_ptr<SeekJob> SeekJob::start(const std::vector<uint8_t>& spc_file, const StartPoint& start) {
    auto job = std::make_shared<SeekJob>(spc_file, start);
    BackgroundJob::start(job);
    return job;
}

void SeekJob::rewind() {
    machine.reset(new Apu);
    machine->load_spc(file.data(), file.size());
    position = 0;
    if (target.kind == StartPoint::LoopPoint) machine->watch(&finder);
}

bool SeekJob::give_up() {
    target = StartPoint();
    rewind();
    was_found = false;
    return true;
}

bool SeekJob::song_is_over() const {
    return position - machine->last_note() > kLongestSilence || position > kLongestSearch;
}

bool SeekJob::work(double seconds) {
    const auto frames = int64_t(seconds * kSecond);
    switch (target.kind) {
    case StartPoint::LoopPoint: return find_loop(frames);
    case StartPoint::Note: return find_note(frames);
    default: break;
    }
    for (int64_t i = 0; i < frames && position < target.frame; i++, position++) machine->skip(true);
    return position >= target.frame;
}

bool SeekJob::find_loop(int64_t frames) {
    for (int64_t i = 0; i < frames; i++, position++) machine->skip(false);
    if (position >= next_look) {
        next_look = position + position / 4;
        const LoopFinder::Loop loop = finder.find(position);
        if (loop.found) { // that was far past it: go there
            target.kind = StartPoint::Frame;
            target.frame = loop.start;
            finder = LoopFinder();
            rewind();
            return target.frame == 0;
        }
    }
    return song_is_over() && give_up();
}

bool SeekJob::find_note(int64_t frames) {
    for (int64_t i = 0; i < frames; i++, position++) {
        if (machine->note_count(target.channel) >= target.number) return true;
        machine->skip(true);
    }
    return song_is_over() && give_up();
}
