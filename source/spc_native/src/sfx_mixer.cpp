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
}

int SfxMixer::play(const uint8_t* file, size_t size, int channel, double gain) {
    std::unique_ptr<Effect> effect(new Effect);
    if (!effect->apu.load_spc(file, size)) return 0;
    std::fill(effect->target, effect->target + 8, -1);
    effect->channel = channel;
    effect->gain = effect->gain_target = gain;
    if (effects.size() >= kMost) remove(effects.front()->id);
    last_id = last_id == 0x7FFFFFFF ? 1 : last_id + 1;
    effect->id = last_id;

    bool note = false;
    for (int i = 0; i < kLeadIn && !note; i++) {
        effect->apu.skip(true);
        for (int v = 0; v < 8; v++) note |= effect->apu.note_count(v) > 0;
    }
    if (!note) effect->apu.load_spc(file, size); // a later start is on purpose
    effects.push_back(std::move(effect));
    return last_id;
}

bool SfxMixer::set(int id, int setting, double value) {
    for (const auto& e : effects) {
        if (e->id != id) continue;
        switch (setting) {
        case Pitch: e->apu.dsp.set_pitch(value); return true;
        case Speed:
            e->apu.set_speed(value);
            e->pace = std::min(value, 1.0);
            return true;
        case Pan: e->apu.dsp.set_pan(value); return true;
        case Gain: e->gain_target = value; return true;
        case Paused: e->paused = value != 0; return true;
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

void SfxMixer::tick(SDsp::Takeover& takeover, int dry[2]) {
    takeover.taken = takeover.sends = 0;
    int over = 0;
    for (const auto& pointer : effects) {
        Effect& e = *pointer;
        if (e.fade < kFade && --e.fade <= 0) over = e.id;
        if (e.paused && e.presence == 0) continue;
        e.presence += e.paused ? -1 : e.presence < kFade;
        if (e.presence == 0) { release_channels(e.id); continue; }
        e.gain += (e.gain_target - e.gain) * kGlide;
        if (std::fabs(e.gain_target - e.gain) < 1e-4) e.gain = e.gain_target;
        int16_t unused[2];
        e.apu.render(unused, 1);
        const SDsp& dsp = e.apu.dsp;
        bool sounds = false;
        int sum[2] = {};
        const double gain = e.gain * e.fade / kFade * e.presence / kFade;
        for (int v = 0; v < 8; v++) {
            const int* const amp = dsp.voice_output(v);
            const bool audible = amp[0] || amp[1];
            sounds |= audible;
            // A note can also go silent and swell up again.
            const bool back = audible && e.target[v] >= 0 && owners[e.target[v]].id == 0;
            if (new_note(e, v) || back) claim(e, v);
            if (e.target[v] < 0) continue;
            Owner& owner = owners[e.target[v]];
            if (owner.id != e.id || owner.voice != v) continue;
            owner.silence = audible ? 0 : owner.silence + 1;
            if (owner.silence * e.pace > kHold) { owner = Owner(); continue; }

            const uint8_t bit = uint8_t(1 << e.target[v]);
            takeover.taken |= bit;
            if (dsp.echo_setting(SDsp::EchoChannel0 + v)) takeover.sends |= bit;
            for (int ch = 0; ch < 2; ch++) {
                takeover.amp[e.target[v]][ch] = int(amp[ch] * gain);
                // The chip clips the sum of its voices. Some effects make use of that.
                sum[ch] = std::max(-0x8000, std::min(0x7FFF, sum[ch] + amp[ch]));
            }
        }
        for (int ch = 0; ch < 2; ch++) dry[ch] += int(dsp.with_main_volume(sum[ch], ch) * gain);
        e.heard |= sounds;
        e.silence = sounds ? 0 : e.silence + 1;
        // Played slowly, its rests are longer too.
        if (e.silence * e.pace > (e.heard ? kOver : kNeverHeard)) over = e.id;
    }
    if (over) remove(over); // others, if any, in the next sample
}
