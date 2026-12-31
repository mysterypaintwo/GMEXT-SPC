// SPDX-License-Identifier: MIT
// Copyright (c) 2026 mysterypaint
#include "sfx_mixer.hpp"
#include <algorithm>
#include <cmath>

namespace {
const int kSecond = Apu::kSampleRate;
// A channel goes back to the song after this much silence, so that short rests
// within an effect don't let the song through.
const int kHold = kSecond / 10;
// An effect that has been silent for this long is over. The longest rest within
// one, in the four games this was tried with, is half a second.
const int kOver = kSecond;
// The same if it has not made any sound yet.
const int kNeverHeard = 3 * kSecond;
// Games take a moment to start a note. That much is left out.
const int kLeadIn = kSecond / 10;
const double kGlide = 1.0 / 800; // of what is left to the new gain, per sample
// Below this gain an effect is not worth taking a channel from the song.
const double kUnheard = 1e-3;
// More than this, unless its own gain is higher, would overload the echo.
const double kMostEchoGain = 4;
const int kRepeatFade = 64; // samples before it starts over, against clicks
}

int SfxMixer::play(const uint8_t* file, size_t size, int channel, double gain) {
    std::unique_ptr<Effect> effect(new Effect);
    if (!file) return 0;
    effect->file.assign(file, file + size);
    if (!start(*effect)) return 0;
    std::fill(effect->target, effect->target + 8, -1);
    effect->channel = channel;
    effect->gain = effect->gain_target = gain;
    if (effects.size() >= kMost) remove(effects.front()->id);
    last_id = last_id == 0x7FFFFFFF ? 1 : last_id + 1;
    effect->id = last_id;
    effects.push_back(std::move(effect));
    return last_id;
}

// From the beginning of the file, or rather from its first note.
bool SfxMixer::start(Effect& e) {
    if (!e.apu.load_spc(e.file.data(), e.file.size())) return false;
    bool note = false;
    for (int i = 0; i < kLeadIn && !note; i++) {
        e.apu.skip(true);
        for (int v = 0; v < 8; v++) note |= e.apu.note_count(v) > 0;
    }
    if (!note) e.apu.load_spc(e.file.data(), e.file.size()); // a later start is on purpose
    std::fill(e.notes, e.notes + 8, 0);
    e.since_start = 0;
    e.silence = 0;
    return true;
}

bool SfxMixer::set(int id, int setting, double value) {
    for (const auto& e : effects) {
        if (e->id != id) continue;
        switch (setting) {
        case Pitch: e->apu.dsp.set_pitch(e->pitch = value); return true;
        case Speed:
            e->apu.set_speed(e->speed = value);
            e->pace = std::min(value, 1.0);
            return true;
        case Pan: e->apu.dsp.set_pan(e->pan = value); return true;
        case Gain: e->gain_target = value; e->gain_left = e->gain_time; return true;
        case Paused: e->paused = value != 0; return true;
        case Delay: e->delay = std::llround(value * kSecond); return true;
        case Length: e->length = std::llround(value * kSecond); return true;
        case Repeat: e->repeat = std::llround(value * kSecond); return true;
        case GainTime: e->gain_time = int(std::lround(value * kSecond)); return true;
        case Echo: e->echo = int(value); return true;
        default: return false;
        }
    }
    return false;
}

void SfxMixer::release_channels(int id) {
    for (Owner& owner : owners) if (owner.id == id) owner = Owner();
}

void SfxMixer::remove(int id) {
    release_channels(id);
    effects.erase(std::remove_if(effects.begin(), effects.end(),
        [id](const std::unique_ptr<Effect>& e) { return e->id == id; }), effects.end());
}

void SfxMixer::stop(int id) {
    for (const auto& e : effects)
        if ((id == 0 || e->id == id) && e->fade == kFade) e->fade--;
}

bool SfxMixer::playing(int id) const {
    for (const auto& e : effects) if ((id == 0 || e->id == id) && e->fade == kFade) return true;
    return false;
}

const SDsp* SfxMixer::chip_on(int channel, int& voice) const {
    for (const auto& e : effects) {
        if (e->id != owners[channel].id) continue;
        voice = owners[channel].voice;
        return &e->apu.dsp;
    }
    return nullptr;
}

bool SfxMixer::new_note(Effect& effect, int voice) {
    const int count = effect.apu.note_count(voice);
    if (count == effect.notes[voice]) return false;
    effect.notes[voice] = count;
    return true;
}

int SfxMixer::free_channel(const Effect& effect) const {
    int oldest = -1;
    for (int c = 7; c >= 0; c--)
        for (const auto& e : effects) if (e->id == owners[c].id && e->fade < kFade) return c;
    for (int c = 7; c >= 0; c--) {
        // Not one of its own either, even if that is silent at the moment.
        if (std::find(effect.target, effect.target + 8, c) != effect.target + 8) continue;
        if (owners[c].id == 0) return c;
        if (oldest < 0 || owners[c].id < owners[oldest].id) oldest = c;
    }
    return oldest < 0 ? 7 : oldest;
}

// Newer effects win, and an older one can't take its channel back from them.
void SfxMixer::claim(Effect& effect, int voice) {
    int& target = effect.target[voice];
    if (effect.channel == kFreeChannel) {
        const bool lost = target >= 0 && owners[target].id != 0 && owners[target].id != effect.id;
        if (target < 0 || lost) target = free_channel(effect);
    }
    if (target < 0) target = effect.channel < 0 ? voice : (effect.channel + effect.voices_used++) % 8;
    Owner& owner = owners[target];
    if (owner.id > effect.id) return;
    owner.id = effect.id;
    owner.voice = voice;
    owner.silence = 0;
}

void SfxMixer::glide(Effect& e) {
    if (e.gain_left > 0) e.gain += (e.gain_target - e.gain) / e.gain_left--;
    else e.gain += (e.gain_target - e.gain) * kGlide;
    if (std::fabs(e.gain_target - e.gain) < 1e-4) e.gain = e.gain_target;
}

void SfxMixer::tick(SDsp::Takeover& takeover, int dry[2]) {
    takeover.taken = takeover.sends = takeover.follows = 0;
    int over = 0;
    for (const auto& pointer : effects) {
        Effect& e = *pointer;
        if (e.fade < kFade && --e.fade <= 0) over = e.id;
        if (e.paused && e.presence == 0) continue;
        e.presence += e.paused ? -1 : e.presence < kFade;
        if (e.presence == 0) { release_channels(e.id); continue; }
        glide(e);
        if (e.length > 0 && e.age >= e.length && e.fade == kFade) e.fade--;
        e.age++;
        if (e.delay > 0) { e.delay--; continue; }
        if (e.repeat > 0 && e.since_start >= e.repeat) {
            start(e);
            e.apu.dsp.set_pitch(e.pitch);
            e.apu.dsp.set_pan(e.pan);
            e.apu.set_speed(e.speed);
        }
        const int64_t left = e.repeat > 0 ? e.repeat - e.since_start : kRepeatFade;
        e.since_start++;
        int16_t unused[2];
        e.apu.render(unused, 1);
        const SDsp& dsp = e.apu.dsp;
        bool sounds = false;
        int sum[2] = {};
        double gain = e.gain * e.fade / kFade * e.presence / kFade;
        if (left < kRepeatFade) gain = gain * double(left) / kRepeatFade;
        const bool turned_down = e.gain < kUnheard;
        const double echo_gain = echo_scale == 1 ? gain
            : std::min(gain * echo_scale, std::max(gain, kMostEchoGain));
        for (int v = 0; v < 8; v++) {
            const int* const amp = dsp.voice_output(v);
            const bool audible = amp[0] || amp[1];
            sounds |= audible;
            const bool starts = new_note(e, v);
            if (turned_down) {
                if (e.target[v] >= 0 && owners[e.target[v]].id == e.id) owners[e.target[v]] = Owner();
                continue;
            }
            // A note can also go silent and swell up again, or the whole effect.
            const bool back = audible && e.notes[v] > 0 && (e.target[v] < 0 || owners[e.target[v]].id == 0);
            if ((starts || back) && e.fade == kFade) claim(e, v);
            if (e.target[v] < 0) continue;
            Owner& owner = owners[e.target[v]];
            const uint8_t voice_bit = uint8_t(1 << v);
            if (owner.id != e.id || owner.voice != v) {
                // Once stopped, it still fades out when another effect has its channel.
                if (e.fade == kFade) e.on &= uint8_t(~voice_bit);
                if (e.on & voice_bit)
                    for (int ch = 0; ch < 2; ch++) sum[ch] = std::max(-0x8000, std::min(0x7FFF, sum[ch] + amp[ch]));
                continue;
            }
            e.on |= voice_bit;
            owner.silence = audible ? 0 : owner.silence + 1;
            if (owner.silence * e.pace > kHold) { owner = Owner(); continue; }

            const uint8_t bit = uint8_t(1 << e.target[v]);
            takeover.taken |= bit;
            if (e.echo == EchoAsSong) takeover.follows |= bit;
            else if (e.echo == EchoOn) takeover.sends |= bit;
            else if (e.echo == EchoAsMade && dsp.echo_setting(SDsp::EchoChannel0 + v)) takeover.sends |= bit;
            for (int ch = 0; ch < 2; ch++) {
                takeover.amp[e.target[v]][ch] = int(amp[ch] * gain);
                takeover.echo_amp[e.target[v]][ch] = int(amp[ch] * echo_gain);
                // The chip clips the sum of its voices. Some effects make use of that.
                sum[ch] = std::max(-0x8000, std::min(0x7FFF, sum[ch] + amp[ch]));
            }
        }
        for (int ch = 0; ch < 2; ch++) dry[ch] += int(dsp.with_main_volume(sum[ch], ch) * gain);
        e.heard |= sounds;
        e.silence = sounds ? 0 : e.silence + 1;
        // Played slowly, its rests are longer too.
        const bool goes_on = e.length > 0 || e.repeat > 0;
        if (!goes_on && e.silence * e.pace > (e.heard ? kOver : kNeverHeard)) over = e.id;
    }
    if (over) remove(over); // others, if any, in the next sample
}
