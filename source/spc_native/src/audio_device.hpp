// SPDX-License-Identifier: MIT
// Copyright (c) 2026 mysterypaint
//
// The computer's sound output, on a thread of its own: sound goes on while the
// game is busy. The web has its own, in platform/web.js; there open() returns false.
#pragma once
#include <cstdint>

namespace audio_device {

// Fills `out` with 16-bit stereo frames. Called on the audio thread.
using Fill = void (*)(int16_t* out, int frames);

// Starts the output. Does nothing if it is open already. False if there is none.
bool open(int sample_rate, Fill fill);

// Afterwards `fill` is not called any more. The caller must not hold a lock that
// `fill` waits for.
void close();

// Silent while the player has left the app, on mobile devices. May be called on any
// thread, also before open(). The caller must not hold a lock that `fill` waits for.
void suspend(bool suspended);

// False also if it was open but has stopped, such as when the device is gone.
// Being suspended does not count as stopped.
bool running();

} // namespace audio_device
