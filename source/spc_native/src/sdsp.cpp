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
int count_down(int counter, int steps) { return (counter + kCounterRange - steps) % kCounterRange; }

} // namespace

void SDsp::continue_from(const SDsp& other) {
    uint8_t* const memory = ram;
    const int level = echo_target;
    const UserSettings settings = user;
    const Takeover effects = takeover;
    *this = other;
    ram = memory;
    echo_level = echo_target = level;
    user = settings;
    takeover = effects;
    waiting = uint8_t(effects.taken); // or the channels would never come back if the effects are over by now
    for (int i = 0; i < 8; i++) yielded[i] = effects.taken >> i & 1 ? kMuteSteps : 0;
    for (int i = 0; i < 8; i++) if (user.muted[i]) loudness_of[i] = 0;
    refresh_echo();
    if (tweaked) { // nothing has been heard yet to crossfade from
        start_user_echo();
        user_mix = kUserMix;
    }
}

void SDsp::load(const uint8_t* registers128) {
    SDsp fresh(ram);
    std::memcpy(fresh.regs, registers128, sizeof regs);
    fresh.kon_pending = fresh.regs[KON];
    fresh.echo_page = fresh.regs[ESA];
    for (int i = 0; i < 8; i++) fresh.refresh_volume(i);
    continue_from(fresh);
}

void SDsp::write(uint8_t reg, uint8_t value) {
    if (reg & 0x80) return; // upper half is a read-only mirror
    regs[reg] = value;
    refresh_echo();
    if ((reg & 15) <= VOLR) refresh_volume(reg >> 4);
    if (reg == KON) kon_pending = value;
    else if (reg == ENDX) regs[ENDX] = 0; // any write acknowledges all voices
}

void SDsp::set_echo_level(double level, bool immediate) {
    if (!(level > 0)) level = 0;
    if (level > 1) level = 1;
    echo_target = int(level * kEchoUnity + 0.5);
    if (immediate) echo_level = echo_target;
}

void SDsp::set_pan(double offset) {
    pan = offset;
    for (int i = 0; i < 8; i++) refresh_volume(i);
}

// Left and right are seen as the sides of a right triangle, so that a voice is
// about equally loud wherever it goes. Its angle can't leave the quarter turn
// between far left and far right, nor a volume the register's range.
void SDsp::refresh_volume(int voice) {
    const int left = s8(uint8_t(voice * 16 + VOLL)), right = s8(uint8_t(voice * 16 + VOLR));
    volume[voice][0] = left;
    volume[voice][1] = right;
    if (pan == 0 || (left == 0 && right == 0)) return;

    const double middle = 0.78539816339744831; // pi / 4
    const double loudness = std::hypot(left, right);
    double angle = std::atan2(std::abs(right), std::abs(left)) + pan * middle;
    angle = std::fmax(0, std::fmin(2 * middle, angle));
    const int new_left = std::min(127, int(std::lrint(loudness * std::cos(angle))));
    const int new_right = std::min(127, int(std::lrint(loudness * std::sin(angle))));
    // Inverted sides stay inverted. A side that was silent goes along with the other.
    volume[voice][0] = (left ? left : right) < 0 ? -new_left : new_left;
    volume[voice][1] = (right ? right : left) < 0 ? -new_right : new_right;
}

int SDsp::playback_pitch(int voice) const {
    const int pitch = regs[voice * 16 + PITCHL] | (regs[voice * 16 + PITCHH] & 0x3F) << 8;
    return pitch_factor == 1 ? pitch : int(std::fmin(pitch * pitch_factor, kHighestPitch));
}

void SDsp::copy_echo_setup(const SDsp& other) {
    static const uint8_t globals[] = { EVOLL, EVOLR, EFB, EDL, FLG };
    for (uint8_t reg : globals) if (regs[reg] != other.regs[reg]) write(reg, other.regs[reg]);
    for (uint8_t reg = FIR; reg < 0x80; reg += 16) if (regs[reg] != other.regs[reg]) write(reg, other.regs[reg]);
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
    tweaked = false;
    for (bool muted : user.muted) tweaked |= muted;
    for (int i = 0; i < EchoSettingCount; i++) {
        tweaked |= user.overridden[i];
        song_echo[i] = song_echo_setting(i);
        echo[i] = user.overridden[i] ? user.value[i] : song_echo[i];
    }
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

// Starts out as a copy of the song's echo, so that the change is seamless.
void SDsp::start_user_echo() {
    user_unit = song_unit;
    std::memset(user_echo_ram, 0, sizeof user_echo_ram);
    if (regs[FLG] & 0x20) return; // echo writes off: the buffer is not in use
    const int length = std::max(song_unit.length, 4);
    for (int i = 0; i < length; i++) user_echo_ram[i] = ram[uint16_t(echo_page * 256 + i)];
}

void SDsp::record(int row, int left, int right) {
    if (meter_frames <= 0) return;
    const int point = meter_pos * kScopePoints / meter_frames;
    if (point < kScopePoints) meters.scope[row][point] = int16_t((left + right) / 2);
}

// All rates come from one down-counter. Three families of periods (2^n, 3*2^n,
// 5*2^n) are phase-shifted relative to each other.
bool SDsp::rate_fires(int rate, int counter) {
    static const int family_shift[3] = { 536, 0, 1040 };
    if (rate == 0) return false;
    const int shift = rate >= 30 ? 0 : family_shift[rate % 3];
    return (counter + shift) % kPeriod[rate] == 0;
}

// The pitch of noise is how often it changes: once per sample at most.
void SDsp::clock_noise() {
    const int rate = regs[FLG] & 31;
    if (pitch_factor == 1) {
        if (!rate_fires(rate, rate_counter)) return;
    } else {
        if (rate == 0) return;
        noise_due += std::fmin(pitch_factor / kPeriod[rate], 1);
        if (noise_due < 1) return;
        noise_due -= 1;
    }
    noise = noise >> 1 | ((noise << 14 ^ noise << 13) & 0x4000);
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

void SDsp::run_envelope(Voice& v, const uint8_t* r, int counter) {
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
    if (rate_fires(rate, counter)) v.env = env;
}

// Advances one voice by a sample and returns its output before volume.
int SDsp::run_voice(int index, int previous_output) {
    Voice& v = voices[index];
    uint8_t* const r = &regs[index * 16];
    const uint8_t bit = uint8_t(1 << index);

    int pitch = playback_pitch(index);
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
        const int source = silent ? 0 : regs[NON] & bit ? wrap16(noise * 2) : interpolate(v);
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
    if (v.start_delay == 0)
        for (int i = 1; i <= envelope_steps; i++) run_envelope(v, r, count_down(envelope_counter, i));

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

// The part both echo units share: filters what comes out of the buffer, and
// works out what goes back in.
void SDsp::filter_echo(EchoUnit& unit, const uint8_t* settings, const int16_t stored[2],
                       const int send[2], int wet[2], int16_t back[2]) {
    for (int ch = 0; ch < 2; ch++) {
        unit.fir_history[unit.fir_pos][ch] = stored[ch] >> 1;
        int sum = 0;
        for (int tap = 0; tap < 8; tap++) { // tap 0 is the oldest sample
            const int product = unit.fir_history[(unit.fir_pos + 1 + tap) & 7][ch] * int8_t(settings[EchoFir0 + tap]) >> 6;
            sum = tap < 7 ? sum + product : wrap16(sum) + wrap16(product);
        }
        wet[ch] = clamp16(sum) & ~1;
        back[ch] = int16_t(clamp16(send[ch] + wrap16(wet[ch] * int8_t(settings[EchoFeedback]) >> 7)) & ~1);
    }
    unit.fir_pos = (unit.fir_pos + 1) & 7;
}

void SDsp::run_song_echo(const int send[2], int part[2]) {
    const uint16_t address = uint16_t(echo_page * 256 + song_unit.offset);
    const int16_t stored[2] = { int16_t(ram16(address)), int16_t(ram16(uint16_t(address + 2))) };
    int wet[2];
    int16_t back[2];
    filter_echo(song_unit, song_echo, stored, send, wet, back);
    for (int ch = 0; ch < 2; ch++) {
        part[ch] = wrap16(wet[ch] * int8_t(song_echo[EchoVolumeLeft + ch]) >> 7);
        if (regs[FLG] & 0x20) continue;
        ram[uint16_t(address + ch * 2)] = uint8_t(back[ch]);
        ram[uint16_t(address + ch * 2 + 1)] = uint8_t(back[ch] >> 8);
    }

    // A new start page applies from the next sample, but a new length only once
    // the current pass over the buffer is complete.
    echo_page = regs[ESA];
    if (song_unit.offset == 0) song_unit.length = song_echo[EchoDelay] * 0x800;
    song_unit.offset += 4;
    if (song_unit.offset >= song_unit.length) song_unit.offset = 0;
}

void SDsp::run_user_echo(const int send[2], int part[2]) {
    EchoUnit& unit = user_unit;
    uint8_t* const cell = user_echo_ram + unit.offset;
    const int16_t stored[2] = { int16_t(cell[0] | cell[1] << 8), int16_t(cell[2] | cell[3] << 8) };
    int wet[2];
    int16_t back[2];
    filter_echo(unit, echo, stored, send, wet, back);
    for (int ch = 0; ch < 2; ch++) {
        part[ch] = wrap16(wet[ch] * int8_t(echo[EchoVolumeLeft + ch]) >> 7);
        cell[ch * 2] = uint8_t(back[ch]);
        cell[ch * 2 + 1] = uint8_t(back[ch] >> 8);
    }

    // A delay set by the user applies at once.
    const int wanted = echo[EchoDelay] * 0x800;
    if (unit.length != wanted && (unit.offset == 0 || user.overridden[EchoDelay])) {
        // Never let old sound from beyond the previous end be heard again.
        if (wanted > unit.length) std::memset(user_echo_ram + unit.length, 0, size_t(wanted - unit.length));
        unit.length = wanted;
    }
    unit.offset += 4;
    if (unit.offset >= unit.length) unit.offset = 0;
}

void SDsp::mix(const int dry[2], const int song_send[2], const int user_send[2], int16_t out[2]) {
    if (echo_level != echo_target) { // full sweep in 1024 samples, so no clicks
        const int gap = echo_target - echo_level;
        echo_level += gap > 32 ? 32 : gap < -32 ? -32 : gap;
    }

    if (tweaked && user_mix == 0) start_user_echo();
    user_mix += tweaked ? user_mix < kUserMix : -(user_mix > 0);

    int part[2];
    run_song_echo(song_send, part);
    if (tweaked || user_mix > 0) {
        int user_part[2];
        run_user_echo(user_send, user_part);
        for (int ch = 0; ch < 2; ch++) part[ch] += (user_part[ch] - part[ch]) * user_mix / kUserMix;
    }

    const bool mute_all = regs[FLG] & 0x40;
    for (int ch = 0; ch < 2; ch++) {
        if (echo_level != kEchoUnity) part[ch] = part[ch] * echo_level / kEchoUnity;
        if (mute_all) part[ch] = 0;
        const int main_part = wrap16(dry[ch] * s8(uint8_t(MVOLL + ch * 16)) >> 7);
        out[ch] = mute_all ? int16_t(0) : int16_t(clamp16(main_part + part[ch]));
    }
    meters.echo_left = std::max(meters.echo_left, std::abs(part[0]));
    meters.echo_right = std::max(meters.echo_right, std::abs(part[1]));
    record(8, part[0], part[1]);
}

// The effect's voice goes through the song's echo; its direct sound is added
// elsewhere. Returns whether it is sent to the echo.
bool SDsp::send_effect(int channel, int song_send[2], int user_send[2]) {
    const int voice = channel % 8;
    const bool wants = takeover.sends >> channel & 1 || (takeover.follows >> channel & regs[EON] >> voice & 1);
    const int setting = EchoChannel0 + voice;
    const bool sends = user.overridden[setting] ? user.value[setting] : wants;
    for (int ch = 0; ch < 2; ch++) {
        const int echoed = takeover.echo_amp[channel][ch];
        if (wants) song_send[ch] = clamp16(song_send[ch] + echoed);
        if (sends) user_send[ch] = clamp16(user_send[ch] + echoed);
    }
    return sends;
}

void SDsp::tick(int16_t out[2]) {
    poll_keys = !poll_keys;
    if (poll_keys) {
        kon_now = kon_pending;
        koff_now = regs[KOFF];
    } else {
        kon_pending &= uint8_t(~kon_now);
    }
    rate_counter = count_down(rate_counter, 1);
    clock_noise();
    if (envelope_speed != 1) {
        envelope_due += envelope_speed;
        envelope_steps = int(envelope_due);
        envelope_due -= envelope_steps;
    } else {
        envelope_steps = 1;
    }

    int dry[2] = {}, song_send[2] = {}, user_send[2] = {}, output = 0;
    for (int i = 0; i < 8; i++) {
        output = run_voice(i, output);
        if (silent) continue;
        int& loudness = loudness_of[i];
        loudness += user.muted[i] ? -(loudness > 0) : loudness < kMuteSteps;
        bool sends = echo[EchoChannel0 + i];
        const uint8_t bit = uint8_t(1 << i);
        const bool taken = takeover.taken & bit;
        if (taken) {
            waiting |= bit;
            yielded[i] += yielded[i] < kMuteSteps;
        } else if (waiting & notes_started() & bit) {
            waiting &= uint8_t(~bit);
            yielded[i] = 0;
        }
        int amp[2];
        for (int ch = 0; ch < 2; ch++) {
            amp[ch] = output * volume[i][ch] >> 7;
            last_amp[i][ch] = amp[ch];
            if (yielded[i]) amp[ch] = amp[ch] * (kMuteSteps - yielded[i]) / kMuteSteps;
            if (song_echo[EchoChannel0 + i]) song_send[ch] = clamp16(song_send[ch] + amp[ch]);
            if (loudness < kMuteSteps) amp[ch] = amp[ch] * loudness / kMuteSteps;
            dry[ch] = clamp16(dry[ch] + amp[ch]);
            if (sends) user_send[ch] = clamp16(user_send[ch] + amp[ch]);
        }
        if (taken) {
            sends = send_effect(i, song_send, user_send);
            for (int ch = 0; ch < 2; ch++) amp[ch] = clamp16(amp[ch] + takeover.amp[i][ch]); // for the meters
        }
        Monitor::Channel& m = meters.channel[i];
        m.sends = sends;
        const int l = std::abs(amp[0]), r = std::abs(amp[1]);
        m.left = std::max(m.left, l);
        m.right = std::max(m.right, r);
        if (sends) {
            m.send_left = std::max(m.send_left, l);
            m.send_right = std::max(m.send_right, r);
        }
        record(i, amp[0], amp[1]);
    }
    envelope_counter = count_down(envelope_counter, envelope_steps);
    if (silent) return;
    for (int i = 8; i < kTakeoverChannels; i++)
        if (takeover.taken >> i & 1) send_effect(i, song_send, user_send);
    mix(dry, song_send, user_send, out);
    meter_pos++;
}
