// SPDX-License-Identifier: MIT
// Copyright (c) 2026 mysterypaint
//
// Gets a song ready to start somewhere other than its beginning.
#pragma once
#include "apu.hpp"
#include "background_job.hpp"
#include "loop_finder.hpp"
#include <vector>

struct StartPoint {
    enum Kind { Frame, LoopPoint, Note };
    Kind kind = Frame;
    int64_t frame = 0;                  // for Frame
    int channel = 0, number = 1;        // for Note: 0..7, and 1 for the first note-on
};

// An SPC is a program, so the only way to a point in the song is to run it until
// there. That also leaves every note, echo and setting exactly as it should be.
class SeekJob : public BackgroundJob {
public:
    static std::shared_ptr<SeekJob> start(const std::vector<uint8_t>& spc_file, const StartPoint& start);

    // Once finished. If the song has no such point, it is ready to start from
    // the beginning, at frame 0.
    bool found() const { return was_found; }
    int64_t frame() const { return position; }
    const Apu& apu() const { return *machine; }

    SeekJob(const std::vector<uint8_t>& spc_file, const StartPoint& start);

private:
    bool work(double seconds) override;
    bool find_loop(int64_t frames);
    bool find_note(int64_t frames);
    bool song_is_over() const;
    bool give_up();
    void rewind();

    std::vector<uint8_t> file;
    StartPoint target;
    std::unique_ptr<Apu> machine;
    LoopFinder finder;
    int64_t position = 0, next_look = 0;
    bool was_found = true;
};
