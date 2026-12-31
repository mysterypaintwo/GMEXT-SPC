// SPDX-License-Identifier: MIT
// Copyright (c) 2026 mysterypaint
#include "audio_device.hpp"

#ifdef SPC_AUDIO_DEVICE

#define MINIAUDIO_IMPLEMENTATION
#define MA_API static
#define MA_NO_DECODING
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_NODE_GRAPH
#define MA_NO_ENGINE
#ifdef __APPLE__
#define MA_NO_RUNTIME_LINKING // Apple's notarization prefers it this way
#endif
#if defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "../third_party/miniaudio/miniaudio.h"

namespace {

const int kPeriod = 10; // milliseconds of sound per call

// Null when closed. Not destroyed when the game exits, as the thread may still run.
ma_device* device = nullptr;
audio_device::Fill filler = nullptr;

void on_data(ma_device*, void* out, const void*, ma_uint32 frames) {
    filler(static_cast<int16_t*>(out), int(frames));
}

} // namespace

bool audio_device::open(int sample_rate, Fill fill) {
    if (device) return true;
#ifdef _WIN32
    // The thread must not outlive its code, so the library stays until the game exits.
    HMODULE self;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
        reinterpret_cast<LPCSTR>(&on_data), &self);
#endif
    filler = fill;
    ma_device_config config = ma_device_config_init(ma_device_type_playback);
    config.playback.format = ma_format_s16;
    config.playback.channels = 2;
    config.sampleRate = ma_uint32(sample_rate);
    config.periodSizeInMilliseconds = kPeriod;
    config.dataCallback = on_data;
    config.resampling.linear.lpfOrder = MA_MAX_FILTER_ORDER;

    ma_device* opened = new ma_device;
    if (ma_device_init(nullptr, &config, opened) != MA_SUCCESS) {
        delete opened;
        return false;
    }
    if (ma_device_start(opened) != MA_SUCCESS) {
        ma_device_uninit(opened);
        delete opened;
        return false;
    }
    device = opened;
    return true;
}

void audio_device::close() {
    if (!device) return;
    ma_device_uninit(device);
    delete device;
    device = nullptr;
}

bool audio_device::running() { return device && ma_device_is_started(device); }

#else

bool audio_device::open(int, Fill) { return false; }
void audio_device::close() {}
bool audio_device::running() { return false; }

#endif
