// SPDX-License-Identifier: MIT
// Copyright (c) 2026 mysterypaint
#include "sdsp.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace {

int clamp16(int v) { return v < -0x8000 ? -0x8000 : v > 0x7FFF ? 0x7FFF : v; }
int wrap16(int v) { return int16_t(v); }

// The chip's 512-entry interpolation kernel: a windowed sinc, normalised so that
// the four taps used together sum to 2048. Generated rather than stored.
struct Kernel {
    int16_t tap[512];
    Kernel() {
        const double pi = 3.14159265358979323846;
        double raw[512];
        for (int n = 0; n < 512; n++) {
            const double k = n + 0.5;
            const double sinc = std::sin(pi * k * 1.280 / 1024) / k;
            const double window = 1.0 + 0.50 * (std::cos(pi * k * 2.0 / 1023) - 1)
                                      + 0.08 * (std::cos(pi * k * 4.0 / 1023) - 1);
            raw[511 - n] = sinc * window;
        }
        for (int i = 0; i < 128; i++) {
            const int group[4] = { i, 255 - i, 256 + i, 511 - i };
            double sum = 0;
            for (int g : group) sum += raw[g];
            for (int g : group) tap[g] = int16_t(std::floor(raw[g] * 2048 / sum + 0.5));
        }
    }
};
const Kernel kernel;

// How many samples pass between envelope or noise steps at each 5-bit rate.
const int kPeriod[32] = {
    0, 2048, 1536, 1280, 1024, 768, 640, 512, 384, 320, 256, 192, 160, 128, 96, 80,
    64, 48, 40, 32, 24, 20, 16, 12, 10, 8, 6, 5, 4, 3, 2, 1
};
const int kCounterRange = 30720; // common multiple of every period

} // namespace

void SDsp::load(const uint8_t* registers128) {
    uint8_t* const memory = ram;
    const int level = echo_target;
    const UserSettings settings = user;
    *this = SDsp(memory);
    echo_level = echo_target = level;
    user = settings;
    for (int i = 0; i < 8; i++) if (user.muted[i]) loudness_of[i] = 0;
    std::memcpy(regs, registers128, sizeof regs);
    kon_pending = regs[KON];
    echo_page = regs[ESA];
    refresh_echo();
}

void SDsp::write(uint8_t reg, uint8_t value) {
    if (reg & 0x80) return; // upper half is a read-only mirror
    regs[reg] = value;
    refresh_echo();
    if (reg == KON) kon_pending = value;
    else if (reg == ENDX) regs[ENDX] = 0; // any write acknowledges all voices
}

void SDsp::set_echo_level(double level, bool immediate) {
    if (!(level > 0)) level = 0;
    if (level > 1) level = 1;
    echo_target = int(level * kEchoUnity + 0.5);
    if (immediate) echo_level = echo_target;
}

uint8_t SDsp::song_echo_setting(int setting) const {
    switch (setting) {
    case EchoVolumeLeft:  return regs[EVOLL];
    case EchoVolumeRight: return regs[EVOLR];
    case EchoFeedback:    return regs[EFB];
    case EchoDelay:       return regs[EDL] & 15;
    default:
        if (setting < EchoChannel0) return regs[FIR + (setting - EchoFir0) * 16];
        return regs[EON] >> (setting - EchoChannel0) & 1;
    }
}

void SDsp::refresh_echo() {
    bool any = false;
    for (int i = 0; i < EchoSettingCount; i++) {
        any |= user.overridden[i];
        echo[i] = user.overridden[i] ? user.value[i] : song_echo_setting(i);
    }
    if (any != echo_is_private) move_echo_buffer(any);
}

void SDsp::override_echo(int setting, uint8_t value) {
    if (setting == EchoDelay) value &= 15;
    if (setting >= EchoChannel0) value = value != 0;
    user.overridden[setting] = true;
    user.value[setting] = value;
    refresh_echo();
}

void SDsp::release_echo(int setting) {
    user.overridden[setting] = false;
    refresh_echo();
}

// Carries the sound still in the buffer across, so the switch is seamless.
void SDsp::move_echo_buffer(bool to_private) {
    const bool song_uses_echo = !(regs[FLG] & 0x20);
    if (to_private) {
        std::memset(private_echo, 0, sizeof private_echo);
        const int length = echo_length > 4 ? echo_length : 4;
        for (int i = 0; song_uses_echo && i < length; i++)
            private_echo[i] = ram[uint16_t(echo_page * 256 + i)];
    } else {
        const int length = (regs[EDL] & 15) * 0x800;
        set_echo_length(length);
        for (int i = 0; song_uses_echo && i < length; i++)
            ram[uint16_t(echo_page * 256 + i)] = private_echo[i];
    }
    echo_is_private = to_private;
}

void SDsp::set_echo_length(int length) {
    // Never let old sound from beyond the previous end be heard again.
    if (echo_is_private && length > echo_length)
        std::memset(private_echo + echo_length, 0, size_t(length - echo_length));
    echo_length = length;
    if (echo_offset >= length) echo_offset = 0;
}

void SDsp::record(int row, int left, int right) {
    if (meter_frames <= 0) return;
    const int point = meter_pos * kScopePoints / meter_frames;
    if (point < kScopePoints) meters.scope[row][point] = int16_t((left + right) / 2);
}

// All rates come from one down-counter. Three families of periods (2^n, 3*2^n,
// 5*2^n) are phase-shifted relative to each other.
bool SDsp::rate_fires(int rate) const {
    static const int family_shift[3] = { 536, 0, 1040 };
    if (rate == 0) return false;
    const int shift = rate >= 30 ? 0 : family_shift[rate % 3];
    return (rate_counter + shift) % kPeriod[rate] == 0;
}

int SDsp::interpolate(const Voice& v) const {
    const int frac = v.phase >> 4 & 0xFF;
    const int first = v.head + (v.phase >> 12);
    const int s0 = v.history[first % 12], s1 = v.history[(first + 1) % 12];
    const int s2 = v.history[(first + 2) % 12], s3 = v.history[(first + 3) % 12];
    // The first three products may wrap; only the last addition saturates.
    int sum = s0 * kernel.tap[255 - frac] >> 11;
    sum += s1 * kernel.tap[511 - frac] >> 11;
    sum += s2 * kernel.tap[256 + frac] >> 11;
    sum = wrap16(sum) + (s3 * kernel.tap[frac] >> 11);
    return clamp16(sum) & ~1;
}

void SDsp::decode_four(Voice& v, uint8_t header) {
    const int shift = header >> 4, filter = header >> 2 & 3;
    for (int i = 0; i < 4; i++) {
        const uint8_t byte = ram[uint16_t(v.block + v.next_byte + i / 2)];
        const int nybble = int8_t(i & 1 ? byte << 4 : byte) >> 4;
        int s = shift <= 12 ? (nybble * (1 << shift)) >> 1 : (nybble < 0 ? -2048 : 0);

        const int p1 = v.history[(v.head + 11) % 12];
        const int p2 = v.history[(v.head + 10) % 12] >> 1;
        switch (filter) {
        case 0: break;
        case 1: s += (p1 >> 1) + (-p1 >> 5); break;
        case 2: s += p1 + (p1 * -3 >> 6) - p2 + (p2 >> 4); break;
        case 3: s += p1 + (p1 * -13 >> 7) - p2 + (p2 * 3 >> 4); break;
        }
        v.history[v.head] = wrap16(clamp16(s) * 2);
        v.head = (v.head + 1) % 12;
    }
}

void SDsp::run_envelope(Voice& v, const uint8_t* r) {
    if (v.stage == Stage::Release) {
        v.env = v.env > 8 ? v.env - 8 : 0;
        return;
    }

    int env = v.env, rate;
    const auto exponential_fall = [&env] { env--; env -= env >> 8; };
    // In GAIN mode the chip still compares the sustain level, but against the
    // GAIN register's bits.
    int sustain_source = r[ADSR2];

    if (r[ADSR1] & 0x80) {
        if (v.stage == Stage::Attack) {
            rate = (r[ADSR1] & 15) * 2 + 1;
            env += rate == 31 ? 0x400 : 0x20;
        } else {
            exponential_fall();
            rate = v.stage == Stage::Decay ? (r[ADSR1] >> 4 & 7) * 2 + 16 : r[ADSR2] & 31;
        }
    } else {
        const uint8_t gain = r[GAIN];
        sustain_source = gain;
        rate = gain & 31;
        switch (gain >> 5) {
        case 4: env -= 0x20; break;
        case 5: exponential_fall(); break;
        case 6: env += 0x20; break;
        case 7: env += unsigned(v.env_unclamped) >= 0x600 ? 0x08 : 0x20; break;
        default: env = gain * 16; rate = 31; break; // direct
        }
    }

    if (v.stage == Stage::Decay && env >> 8 == sustain_source >> 5) v.stage = Stage::Sustain;
    v.env_unclamped = env;
    if (env < 0 || env > 0x7FF) {
        env = env < 0 ? 0 : 0x7FF;
        if (v.stage == Stage::Attack) v.stage = Stage::Decay;
    }
    if (rate_fires(rate)) v.env = env;
}

// Advances one voice by a sample and returns its output before volume.
int SDsp::run_voice(int index, int previous_output) {
    Voice& v = voices[index];
    uint8_t* const r = &regs[index * 16];
    const uint8_t bit = uint8_t(1 << index);

    int pitch = r[PITCHL] | (r[PITCHH] & 0x3F) << 8;
    if (index > 0 && (regs[PMON] & bit)) pitch += (previous_output >> 5) * pitch >> 10;

    const uint16_t directory = uint16_t(regs[DIR] * 256 + r[SRCN] * 4);
    uint8_t header = ram[v.block];

    if (v.start_delay > 0) {
        if (v.start_delay == 5) {
            v.block = ram16(directory);
            v.next_byte = 1;
            v.head = 0;
            header = 0;
        }
        v.start_delay--;
        v.env = v.env_unclamped = 0;
        // Three groups of four samples are decoded before the voice sounds.
        v.phase = v.start_delay & 3 ? 0x4000 : 0;
        pitch = 0;
    }

    int output = 0;
    if (v.env > 0) {
        const int source = regs[NON] & bit ? wrap16(noise * 2) : interpolate(v);
        output = (source * v.env >> 11) & ~1;
    }
    r[ENVX] = uint8_t(v.env >> 4);
    r[OUTX] = uint8_t(output >> 8);

    const bool ends_here = (header & 3) == 1; // end flag without loop flag
    if ((regs[FLG] & 0x80) || ends_here) {
        v.stage = Stage::Release;
        v.env = 0;
    }
    if (poll_keys) {
        if (koff_now & bit) v.stage = Stage::Release;
        if (kon_now & bit) {
            v.start_delay = 5;
            v.stage = Stage::Attack;
            regs[ENDX] &= uint8_t(~bit);
        }
    }
    if (v.start_delay == 0) run_envelope(v, r);

    if (v.phase >= 0x4000) {
        decode_four(v, header);
        v.next_byte += 2;
        if (v.next_byte > 8) {
            v.next_byte = 1;
            if (header & 1) {
                v.block = ram16(uint16_t(directory + 2));
                if (v.start_delay != 5) regs[ENDX] |= bit;
            } else {
                v.block = uint16_t(v.block + 9);
            }
        }
    }
    v.phase = (v.phase & 0x3FFF) + pitch;
    if (v.phase > 0x7FFF) v.phase = 0x7FFF;
    return output;
}

void SDsp::run_echo(const int dry[2], const int send[2], int16_t out[2]) {
    if (echo_level != echo_target) { // full sweep in 1024 samples, so no clicks
        const int gap = echo_target - echo_level;
        echo_level += gap > 32 ? 32 : gap < -32 ? -32 : gap;
    }

    const uint16_t address = uint16_t(echo_page * 256 + echo_offset);
    uint8_t* const own = private_echo + echo_offset;
    int wet[2], back[2], heard[2];
    for (int ch = 0; ch < 2; ch++) {
        const uint16_t stored = echo_is_private ? uint16_t(own[ch * 2] | own[ch * 2 + 1] << 8)
                                                : ram16(uint16_t(address + ch * 2));
        fir_history[fir_pos][ch] = int16_t(stored) >> 1;
        int sum = 0;
        for (int tap = 0; tap < 8; tap++) { // tap 0 is the oldest sample
            const int product = fir_history[(fir_pos + 1 + tap) & 7][ch] * int8_t(echo[EchoFir0 + tap]) >> 6;
            sum = tap < 7 ? sum + product : wrap16(sum) + wrap16(product);
        }
        wet[ch] = clamp16(sum) & ~1;
        back[ch] = clamp16(send[ch] + wrap16(wet[ch] * int8_t(echo[EchoFeedback]) >> 7)) & ~1;

        const int main_part = wrap16(dry[ch] * s8(uint8_t(MVOLL + ch * 16)) >> 7);
        int echo_part = wrap16(wet[ch] * int8_t(echo[EchoVolumeLeft + ch]) >> 7);
        if (echo_level != kEchoUnity) echo_part = echo_part * echo_level / kEchoUnity;
        heard[ch] = regs[FLG] & 0x40 ? 0 : echo_part;
        out[ch] = regs[FLG] & 0x40 ? int16_t(0) : int16_t(clamp16(main_part + echo_part));
    }
    fir_pos = (fir_pos + 1) & 7;
    meters.echo_left = std::max(meters.echo_left, std::abs(heard[0]));
    meters.echo_right = std::max(meters.echo_right, std::abs(heard[1]));
    record(8, heard[0], heard[1]);

    if (echo_is_private) {
        for (int ch = 0; ch < 2; ch++) {
            own[ch * 2] = uint8_t(back[ch]);
            own[ch * 2 + 1] = uint8_t(back[ch] >> 8);
        }
    } else if (!(regs[FLG] & 0x20)) {
        for (int ch = 0; ch < 2; ch++) {
            ram[uint16_t(address + ch * 2)] = uint8_t(back[ch]);
            ram[uint16_t(address + ch * 2 + 1)] = uint8_t(back[ch] >> 8);
        }
    }

    // A new start page applies from the next sample, but a new length only once
    // the current pass over the buffer is complete. A delay set by the user does
    // not wait for that.
    echo_page = regs[ESA];
    const int wanted = echo[EchoDelay] * 0x800;
    if (echo_length != wanted && (echo_offset == 0 || user.overridden[EchoDelay])) set_echo_length(wanted);
    echo_offset += 4;
    if (echo_offset >= echo_length) echo_offset = 0;
}

void SDsp::tick(int16_t out[2]) {
    poll_keys = !poll_keys;
    if (poll_keys) {
        kon_now = kon_pending;
        koff_now = regs[KOFF];
    } else {
        kon_pending &= uint8_t(~kon_now);
    }
    rate_counter = rate_counter == 0 ? kCounterRange - 1 : rate_counter - 1;
    if (rate_fires(regs[FLG] & 31)) {
        noise = noise >> 1 | ((noise << 14 ^ noise << 13) & 0x4000);
    }

    int dry[2] = {}, send[2] = {}, output = 0;
    for (int i = 0; i < 8; i++) {
        output = run_voice(i, output);
        int& loudness = loudness_of[i];
        loudness += user.muted[i] ? -(loudness > 0) : loudness < kMuteSteps;
        const bool sends = echo[EchoChannel0 + i];
        int amp[2];
        for (int ch = 0; ch < 2; ch++) {
            amp[ch] = output * s8(uint8_t(i * 16 + VOLL + ch)) >> 7;
            if (loudness < kMuteSteps) amp[ch] = amp[ch] * loudness / kMuteSteps;
            dry[ch] = clamp16(dry[ch] + amp[ch]);
            if (sends) send[ch] = clamp16(send[ch] + amp[ch]);
        }
        Monitor::Channel& m = meters.channel[i];
        const int l = std::abs(amp[0]), r = std::abs(amp[1]);
        m.left = std::max(m.left, l);
        m.right = std::max(m.right, r);
        if (sends) {
            m.send_left = std::max(m.send_left, l);
            m.send_right = std::max(m.send_right, r);
        }
        record(i, amp[0], amp[1]);
    }
    run_echo(dry, send, out);
    meter_pos++;
}
