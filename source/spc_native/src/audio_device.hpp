// SPDX-License-Identifier: MIT
// Copyright (c) 2026 mysterypaint
//
// The computer's sound output, on a thread of its own: sound goes on while the
// game is busy. Only on Windows, macOS and Linux; elsewhere open() returns false.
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

// False also if it was open but has stopped, such as when the device is gone.
bool running();

} // namespace audio_device
