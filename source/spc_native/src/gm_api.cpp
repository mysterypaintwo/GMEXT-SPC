// SPDX-License-Identifier: MIT
// Copyright (c) 2026 mysterypaint
//
// Functions exported to GameMaker. GameMaker only passes doubles and strings;
// buffer addresses arrive as char*. All calls come from the game thread. Where the
// extension has an audio thread, that uses the player too, so every function that
// touches it has to lock it first.
#include "apu.hpp"
#include "audio_device.hpp"
#include "loudness.hpp"
#include "output_stage.hpp"
#include "seek_job.hpp"
#include "sfx_mixer.hpp"
#include "spc_file.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <tuple>
#include <unordered_map>
#include <vector>

#if defined(_WIN32)
#define GM_EXPORT extern "C" __declspec(dllexport)
#else
#define GM_EXPORT extern "C" __attribute__((visibility("default")))
#endif

namespace {

const int kTicksPerFrame = 2; // the time unit of xid6 tags, 1/64000 s

struct Player {
    Apu apu;
    OutputStage output;
    std::vector<uint8_t> file;      // the loaded song; empty if none
    double echo_level = 1;

    // Sound effects need a chip to play on, whose echo they go through. That is the
    // song's, or while there is none, one that does nothing else.
    SfxMixer effects;
    std::vector<int> effects_sound;     // their direct sound, in stereo
    std::vector<uint8_t> idle_ram = std::vector<uint8_t>(0x10000);
    SDsp idle{idle_ram.data()};
    SDsp* heard = &apu.dsp;             // the one that made the last sound

    // Song end, in frames, when not looping. Negative means play forever.
    int64_t position = 0, fade_start = -1, fade_length = 0;
    bool started = false;           // some of it has been rendered

    // Set while looking for the place to start from. Places that took a search
    // are remembered per song, as { file, kind, channel, number }; -1 is nowhere.
    using Place = std::tuple<uint64_t, int, int, int>;
    std::shared_ptr<SeekJob> seek;
    Place seeking;
    std::map<Place, int64_t> places;
    int64_t start_frame = 0;        // -1 if the song has no such place

    double gain_db = 0;
    bool normalize = false;
    double target_lufs = -18;
    double normalize_db = 0;
    std::shared_ptr<LoudnessJob> job; // set while the song is being measured
    uint64_t file_hash = 0;
    std::unordered_map<uint64_t, Loudness> measured;

    void update_gain() {
        // Snap before the first sample; glide if already playing.
        output.set_gain(std::pow(10, (gain_db + normalize_db) / 20), !started);
    }

    void stop_measuring() {
        if (job) job->cancel();
        job.reset();
    }

    void stop_seeking() {
        if (seek) seek->cancel();
        seek.reset();
    }

    void start_seeking(StartPoint start) {
        stop_seeking();
        start_frame = 0;
        if (file.empty()) return;
        seeking = Place(file_hash, start.kind, start.channel, start.number);
        if (start.kind != StartPoint::Frame) {
            const auto known = places.find(seeking);
            if (known != places.end()) {
                start_frame = known->second;
                start = StartPoint();
                start.frame = start_frame;
            }
        }
        if (start.kind == StartPoint::Frame && start.frame <= 0) return;
#ifdef SPC_NO_THREADS
        seek = SeekJob::start(file, start);
#else
        try {
            seek = SeekJob::start(file, start);
        } catch (...) { // no thread to be had: play it from the beginning
            start_frame = 0;
        }
#endif
    }

    // Recomputes the normalizing gain, first starting a measurement if needed.
    void update_normalize() {
        if (!normalize || file.empty()) {
            stop_measuring();
            normalize_db = 0;
        } else {
            const auto known = measured.find(file_hash);
            if (known != measured.end()) {
                const Loudness& m = known->second;
                normalize_db = 0;
                if (m.lufs > -70 && m.peak > 0) { // else silent
                    // Never raise the song's own peak above -1 dBFS.
                    const double headroom = -1 - 20 * std::log10(m.peak);
                    normalize_db = std::fmin(target_lufs - m.lufs, headroom);
                }
            } else if (!job) {
#ifdef SPC_NO_THREADS
                job = LoudnessJob::start(file);
#else
                try {
                    job = LoudnessJob::start(file);
                } catch (...) { // no thread to be had: play it as it is
                    measured[file_hash] = Loudness();
                }
#endif
            }
        }
        update_gain();
    }

    // True once the song can be heard at its final level.
    bool poll() {
        if (job && job->finished()) {
            measured[file_hash] = job->result();
            job.reset();
            update_normalize();
        }
        if (seek && seek->finished()) {
            apu.continue_from(seek->apu());
            position = seek->frame();
            start_frame = seek->found() ? position : -1;
            if (std::get<1>(seeking) != StartPoint::Frame) places[seeking] = start_frame;
            seek.reset();
        }
        return !job && !seek;
    }

    // Renders sound with the song, or only its effects.
    void render(int16_t* out, int64_t frames, bool with_song) {
        SDsp& dsp = with_song ? apu.dsp : idle;
        if (!with_song) {
            apu.dsp.takeover.taken = 0; // the next song starts with all its channels
            if (heard != &idle) { // start afresh, without old echo
                static const uint8_t registers[128] = {};
                std::fill(idle_ram.begin(), idle_ram.end(), uint8_t(0));
                idle.load(registers);
            }
        }
        heard = &dsp;
        dsp.clear_monitor(int(frames));
        const bool adding = effects.active();
        effects.echo_scale = with_song ? output.echo_correction() : 1;
        if (adding) {
            effects_sound.assign(size_t(frames) * 2, 0);
            for (int64_t i = 0; i < frames; i++) {
                effects.tick(dsp.takeover, &effects_sound[size_t(i) * 2]);
                if (with_song) { apu.render(out + i * 2, 1); continue; }
                if (effects.newest()) idle.copy_echo_setup(*effects.newest());
                idle.tick(out + i * 2);
            }
        } else {
            dsp.takeover.taken = 0;
            apu.render(out, size_t(frames));
        }
        if (with_song && fade_start >= 0) fade(out, frames);
        output.process(out, size_t(frames), adding ? effects_sound.data() : nullptr, with_song);
    }

    // Renders the song and its effects, and silence where there are neither. Returns
    // for how many frames there was a song.
    int64_t render_all(int16_t* out, int64_t frames) {
        const bool ready = poll();
        int64_t live = file.empty() || !ready ? 0 : frames;
        if (live && fade_start >= 0) {
            const int64_t left = fade_start + fade_length - position;
            if (left < live) live = left > 0 ? left : 0;
        }
        if (live) {
            started = true;
            render(out, live, true);
            position += live;
        }
        if (live < frames) {
            if (effects.active()) render(out + live * 2, frames - live, false);
            else std::memset(out + live * 2, 0, size_t(frames - live) * 4);
        }
        return live;
    }

    bool song_over() const {
        return !file.empty() && fade_start >= 0 && position >= fade_start + fade_length;
    }

    // The end of a song that doesn't loop.
    void fade(int16_t* out, int64_t frames) const {
        for (int64_t i = 0; i < frames; i++) {
            const int64_t into = position + i - fade_start;
            if (into <= 0) continue;
            const double level = 1.0 - double(into) / double(fade_length);
            out[i * 2] = int16_t(out[i * 2] * level);
            out[i * 2 + 1] = int16_t(out[i * 2 + 1] * level);
        }
    }
};

// Never destroyed: a measurement may still be running when the game exits.
Player& player = *new Player;
spc_file::Tags& info = *new spc_file::Tags;

#ifdef SPC_NO_THREADS
#define LOCK_PLAYER()
#else
// Recursive, so that the game can hold it during several calls. See Output::Hold.
std::recursive_mutex& player_mutex = *new std::recursive_mutex;
#define LOCK_PLAYER() const std::lock_guard<std::recursive_mutex> player_lock(player_mutex)
#endif

uint64_t hash(const std::vector<uint8_t>& data) { // FNV-1a
    uint64_t h = 14695981039346656037u;
    for (uint8_t b : data) h = (h ^ b) * 1099511628211u;
    return h;
}

// What the audio thread plays: the player's sound, with a volume. When it is cut
// off or set in at some point, a short slope takes the place of the click.
struct Output {
    enum Command { Open, Close, Running, Hold, Release, Pause, Volume, Position, SongOver, Suspend };

    static const int kSlope = 160; // frames

    bool paused = false;
    double volume = 1, volume_target = 1, volume_step = 0;
    bool cut = false;               // the next frame does not follow from the last
    double last[2] = {}, slope[2] = {};
    int slope_left = 0;

    void set_volume(double target, double seconds) {
        volume_target = target;
        const double frames = seconds * Apu::kSampleRate;
        volume_step = frames >= 1 ? (target - volume) / frames : 0;
        if (frames < 1) volume = target;
    }

    void fill(int16_t* out, int frames) {
        if (paused) std::memset(out, 0, size_t(frames) * 4);
        else player.render_all(out, frames);

        for (int i = 0; i < frames; i++, out += 2) {
            volume += volume_step;
            if (volume_step > 0 ? volume >= volume_target : volume <= volume_target) {
                volume = volume_target;
                volume_step = 0;
            }
            for (int ch = 0; ch < 2; ch++) {
                double value = out[ch] * volume;
                if (cut) slope[ch] = last[ch] - value;
                if (cut || slope_left > 0) value += slope[ch] * (cut ? kSlope : slope_left) / kSlope;
                last[ch] = std::fmax(-32768, std::fmin(32767, value));
                out[ch] = int16_t(std::lrint(last[ch]));
            }
            if (cut) slope_left = kSlope;
            cut = false;
            if (slope_left > 0) slope_left--;
        }
    }
};

Output& output = *new Output;

} // namespace

// Loads a song and rewinds to its start. Returns 1 on success, 0 if the data is
// not an SPC file (in which case nothing is loaded).
GM_EXPORT double __spc_native_load(const char* data, double size, double loop) {
    LOCK_PLAYER();
    Player& p = player;
    output.cut = true;
    const auto* bytes = reinterpret_cast<const uint8_t*>(data);
    p.stop_measuring();
    p.stop_seeking();
    p.file.clear();
    if (!(size > 0) || !p.apu.load_spc(bytes, size_t(size))) return 0;

    p.file.assign(bytes, bytes + size_t(size));
    p.file_hash = hash(p.file);
    p.apu.dsp.set_echo_level(p.echo_level, true);
    p.position = p.start_frame = 0;
    p.started = false;
    p.fade_start = -1;
    if (loop < 0.5) {
        const spc_file::Tags t = spc_file::read_tags(bytes, size_t(size));
        if (t.seconds > 0) {
            p.fade_start = int64_t(t.seconds * Apu::kSampleRate);
            p.fade_length = int64_t(t.fade_seconds * Apu::kSampleRate);
        }
    }
    p.update_normalize();
    return 1;
}

// Makes the song just loaded start somewhere else. It is ready a little later.
// Kinds, numbered as in StartPoint: 0 is the tick `a` (1/64000 s), 1 the loop
// point, 2 the note-on number `b` (from 1) of channel `a`.
GM_EXPORT double __spc_native_start_at(double kind, double a, double b) {
    LOCK_PLAYER();
    StartPoint start;
    if (kind == 1) {
        start.kind = StartPoint::LoopPoint;
    } else if (kind == 2) {
        if (!(a >= 0 && a < 8 && b >= 1 && b < 1e9)) {
            player.stop_seeking();
            player.start_frame = -1;
            return 0;
        }
        start.kind = StartPoint::Note;
        start.channel = int(a);
        start.number = int(b);
    } else if (a > 0) {
        start.frame = int64_t(std::fmin(a, 1e12) / kTicksPerFrame);
    }
    player.start_seeking(start);
    return 1;
}

// The tick the song started at, once it is ready. -1 if it has no loop, or not
// that many notes; then it plays from the beginning.
GM_EXPORT double __spc_native_start_tick() {
    LOCK_PLAYER();
    player.poll();
    return player.start_frame < 0 ? -1 : double(player.start_frame) * kTicksPerFrame;
}

// Gives up on any work in progress; the song is over.
GM_EXPORT double __spc_native_unload() {
    LOCK_PLAYER();
    output.cut = true;
    player.stop_measuring();
    player.stop_seeking();
    player.file.clear();
    return 1;
}

// Fills `out` with 16-bit stereo frames of the song and the effects, and silence
// where there are neither. Returns for how many frames there was a song: none
// before it is ready, and fewer than asked for once it is over.
GM_EXPORT double __spc_native_render(char* out, double frame_count) {
    if (!out || !(frame_count > 0)) return 0;
    LOCK_PLAYER();
    return double(player.render_all(reinterpret_cast<int16_t*>(out), int64_t(frame_count)));
}

// The extension's own sound output, which goes on while the game is busy. Commands
// are numbered as in Output::Command:
//   0 opens it. Returns 0 if there is none; then the game has to play what
//     __spc_native_render() returns
//   1 closes it
//   2 returns whether it is running. It stops if the device is gone
//   3 holds the sound for as short as possible, so that the calls up to
//   4 take effect at the same time
//   5 pauses (a = 1) or resumes (a = 0) everything
//   6 sets the volume to `a`, 0 to 1, within `b` seconds
//   7 returns the position in the song, in frames
//   8 returns whether the song has come to its end
//   9 falls silent (a = 1) while the player has left the app, or goes on (a = 0).
//     The mobile versions of the extension do that by themselves
// On the web, platform/web.js does 0 to 4 and 9.
GM_EXPORT double __spc_native_output(double command, double a, double b) {
#ifndef SPC_NO_THREADS
    // These wait for the audio thread, which may be waiting for the player.
    if (command == Output::Open) {
        return audio_device::open(Apu::kSampleRate, [](int16_t* out, int frames) {
            LOCK_PLAYER();
            output.fill(out, frames);
        });
    }
    if (command == Output::Close) { audio_device::close(); return 1; }
    if (command == Output::Running) return audio_device::running();
    if (command == Output::Suspend) { audio_device::suspend(a >= 0.5); return 1; }
    if (command == Output::Hold) { player_mutex.lock(); return 1; }
    if (command == Output::Release) { player_mutex.unlock(); return 1; }
#endif
    LOCK_PLAYER();
    switch (int(command)) {
    case Output::Pause:
        if (output.paused != (a >= 0.5)) output.cut = true;
        output.paused = a >= 0.5;
        return 1;
    case Output::Volume: output.set_volume(a, b); return 1;
    case Output::Position: return double(player.position);
    case Output::SongOver: return player.song_over();
    default: return 0;
    }
}

#ifdef SPC_NO_THREADS
// What the audio thread plays elsewhere, for platform/web.cpp.
extern "C" void spc_output_fill(int16_t* out, int frames) { output.fill(out, frames); }

// Like __spc_native_ready(), but works on only this many seconds of the song.
extern "C" int spc_prepare(double seconds) {
    if (player.job) player.job->advance(seconds);
    if (player.seek) player.seek->advance(seconds);
    return player.poll();
}
#endif

// ---- Sound effects ----

// Plays an .spc file on top of the song. See SfxMixer::play. Returns a number for
// it, or 0 if the data is not an SPC file.
GM_EXPORT double __spc_native_sfx_play(const char* data, double size, double channel, double gain) {
    LOCK_PLAYER();
    if (!data || !(size > 0)) return 0;
    const bool known = channel == SfxMixer::kFreeChannel || channel == SfxMixer::kExtraChannel || (channel >= 0 && channel < 8);
    const int first = known ? int(channel) : -1;
    return player.effects.play(reinterpret_cast<const uint8_t*>(data), size_t(size), first, gain);
}

// For one effect, or for all with 0. With -1, `playing` also counts effects that
// have been stopped but are still fading out.
GM_EXPORT double __spc_native_sfx_stop(double id) {
    LOCK_PLAYER();
    player.effects.stop(int(id));
    return 1;
}
GM_EXPORT double __spc_native_sfx_playing(double id) {
    LOCK_PLAYER();
    return (id < 0 ? player.effects.active() : player.effects.playing(int(id))) ? 1 : 0;
}

// Changes one effect. Settings are numbered as in SfxMixer::Setting: 0 is the pitch,
// 1 the speed, 2 the pan, 3 the gain, 4 whether it is paused, 5 the delay, 6 the length,
// 7 the repeat interval, 8 the time for gain changes, 9 when it goes to the
// echo, as in SfxMixer::EchoMode. Returns 0 if the effect is over.
GM_EXPORT double __spc_native_sfx_set(double id, double setting, double value) {
    LOCK_PLAYER();
    const int i = int(setting);
    if (std::isnan(value)) return 0;
    switch (i) {
    case SfxMixer::Pitch: value = std::fmax(1.0 / 16, std::fmin(16, value)); break;
    case SfxMixer::Speed: value = std::fmax(1.0 / 4, std::fmin(4, value)); break;
    case SfxMixer::Pan: value = std::fmax(-1, std::fmin(1, value)); break;
    case SfxMixer::Gain: value = std::fmax(0, std::fmin(16, value)); break;
    case SfxMixer::Paused: break;
    case SfxMixer::Echo: value = value >= 0 && value <= 3 ? std::floor(value) : 0; break;
    case SfxMixer::Delay: case SfxMixer::Length: case SfxMixer::GainTime:
        value = std::fmax(0, std::fmin(3600, value));
        break;
    case SfxMixer::Repeat: value = value > 0 ? std::fmax(0.02, std::fmin(3600, value)) : 0; break;
    default: return 0;
    }
    return player.effects.set(int(id), i, value) ? 1 : 0;
}

GM_EXPORT double __spc_native_sfx_set_gain(double db) {
    LOCK_PLAYER();
    player.output.set_effects_gain(std::pow(10, db / 20), !player.effects.active());
    return 1;
}

// ---- Settings ----

GM_EXPORT double __spc_native_set_echo(double level) {
    LOCK_PLAYER();
    player.echo_level = level;
    for (SDsp* dsp : { &player.apu.dsp, &player.idle }) dsp->set_echo_level(level, false);
    return 1;
}

// Settings are numbered as in SDsp::EchoSetting. With `enabled` 0 the song's own
// value applies again.
GM_EXPORT double __spc_native_set_echo_param(double setting, double value, double enabled) {
    LOCK_PLAYER();
    const int i = int(setting);
    if (i < 0 || i >= SDsp::EchoSettingCount) return 0;
    for (SDsp* dsp : { &player.apu.dsp, &player.idle }) {
        if (enabled >= 0.5) dsp->override_echo(i, uint8_t(int(value)));
        else dsp->release_echo(i);
    }
    return 1;
}

// The value in effect now, whoever set it: 0..255.
GM_EXPORT double __spc_native_echo_param(double setting) {
    LOCK_PLAYER();
    const int i = int(setting);
    return i < 0 || i >= SDsp::EchoSettingCount ? 0 : player.apu.dsp.echo_setting(i);
}

GM_EXPORT double __spc_native_set_channel_mute(double channel, double muted) {
    LOCK_PLAYER();
    const int i = int(channel);
    if (i < 0 || i > 7) return 0;
    for (SDsp* dsp : { &player.apu.dsp, &player.idle }) dsp->set_mute(i, muted >= 0.5);
    return 1;
}

// Describes the sound made by the last render call, as 32-bit floats. A channel
// that a sound effect has taken over is described as the effect plays it.
//   8 x { left, right, echo send left, echo send right, envelope,
//         playback rate, sample number, echo on }
//   echo left, echo right
//   9 x 64 waveform points: the eight channels, then the echo
//   8 x the number of the sound effect on the channel, 0 if none
GM_EXPORT double __spc_native_monitor(char* out, double byte_offset) {
    LOCK_PLAYER();
    if (!out || !(byte_offset >= 0)) return 0;
    const SDsp& dsp = *player.heard;
    const SDsp::Monitor& m = dsp.monitor();
    float f[8 * 8 + 2 + 9 * SDsp::kScopePoints + 8];
    float* p = f;
    for (int i = 0; i < 8; i++) {
        int voice = i;
        const SDsp* effect = player.effects.chip_on(i, voice);
        const SDsp& chip = effect ? *effect : dsp;
        const auto reg = [&](int r) { return chip.read(uint8_t(voice * 16 + r)); };
        *p++ = float(m.channel[i].left) / 32768;
        *p++ = float(m.channel[i].right) / 32768;
        *p++ = float(m.channel[i].send_left) / 32768;
        *p++ = float(m.channel[i].send_right) / 32768;
        *p++ = float(chip.envelope(voice)) / 2047;
        *p++ = float(chip.playback_pitch(voice)) / 4096;
        *p++ = reg(4);
        *p++ = m.channel[i].sends;
    }
    *p++ = float(m.echo_left) / 32768;
    *p++ = float(m.echo_right) / 32768;
    for (const auto& row : m.scope)
        for (int16_t point : row) *p++ = float(point) / 32768;
    for (int i = 0; i < 8; i++) *p++ = float(player.effects.on_channel(i));
    std::memcpy(out + size_t(byte_offset), f, sizeof f);
    return sizeof f;
}

GM_EXPORT double __spc_native_set_gain(double db) {
    LOCK_PLAYER();
    player.gain_db = db;
    player.update_gain();
    return 1;
}

GM_EXPORT double __spc_native_set_normalize(double enabled, double target_lufs) {
    LOCK_PLAYER();
    player.normalize = enabled >= 0.5;
    player.target_lufs = target_lufs;
    player.update_normalize();
    return 1;
}

// 0 while the loaded song is still being measured for normalizing, or on its way
// to where it should start.
// The player calls this every step.
GM_EXPORT double __spc_native_ready() {
    LOCK_PLAYER();
#ifdef SPC_NO_THREADS
    if (player.job) player.job->advance(0.5);
    if (player.seek) player.seek->advance(1);
#endif
    return player.poll() ? 1 : 0;
}

// The gain normalizing applies to the loaded song, in dB.
GM_EXPORT double __spc_native_normalize_db() {
    LOCK_PLAYER();
    player.poll();
    return player.normalize_db;
}

// Parses tags without touching the song that is playing.
GM_EXPORT double __spc_native_info_load(const char* data, double size) {
    const auto* file = reinterpret_cast<const uint8_t*>(data);
    if (!(size > 0) || !spc_file::is_valid(file, size_t(size))) return 0;
    info = spc_file::read_tags(file, size_t(size));
    return 1;
}
GM_EXPORT const char* __spc_native_info_string(double field) {
    switch (int(field)) {
    case 0: return info.title.c_str();
    case 1: return info.game.c_str();
    case 2: return info.artist.c_str();
    case 3: return info.dumper.c_str();
    case 4: return info.comment.c_str();
    default: return "";
    }
}
GM_EXPORT double __spc_native_info_real(double field) {
    return int(field) == 0 ? info.seconds : info.fade_seconds;
}

// Web browsers can't hand over memory addresses, so there everything travels as
// text instead; see platform/web.js. These two only do something in that version.
GM_EXPORT double __spc_native_web_rate() { return 0; }
GM_EXPORT const char* __spc_native_web_fetch(double) { return ""; }
