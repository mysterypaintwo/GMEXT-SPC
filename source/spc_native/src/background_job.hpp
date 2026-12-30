// SPDX-License-Identifier: MIT
// Copyright (c) 2026 mysterypaint
//
// Work that plays part of a song faster than it sounds, without making the game
// wait. Dropping the last reference does not stop a job; call cancel() first.
//
// With SPC_NO_THREADS (web browsers) there is no background: the game gets the
// work done bit by bit, by calling advance() until finished().
#pragma once
#include <atomic>
#include <memory>
#ifndef SPC_NO_THREADS
#include <thread>
#endif

class BackgroundJob {
public:
    virtual ~BackgroundJob() = default;
    void cancel() { cancelled = true; }
    bool finished() const { return done.load(std::memory_order_acquire); }

    // Handles about this much of the song.
    void advance(double seconds) {
        if (cancelled || work(seconds)) done.store(true, std::memory_order_release);
    }

protected:
    virtual bool work(double seconds) = 0; // true once there is nothing left to do

    static void start(const std::shared_ptr<BackgroundJob>& job) {
#ifdef SPC_NO_THREADS
        (void)job;
#else
        std::thread([job] {
            try {
                while (!job->finished()) job->advance(1);
            } catch (...) { // out of memory: the job reports its initial result
                job->done.store(true, std::memory_order_release);
            }
        }).detach();
#endif
    }

private:
    std::atomic<bool> cancelled{ false }, done{ false };
};
