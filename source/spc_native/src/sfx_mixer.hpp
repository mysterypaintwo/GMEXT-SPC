// SPDX-License-Identifier: MIT
// Copyright (c) 2026 mysterypaint
//
// Sound effects on top of a song. Each effect is an .spc file with a machine of
// its own, so it can come from any game. Its voices take the place of the song's
// voices, one for one, as if both were played by the same chip.
#pragma once
#include "apu.hpp"
#include <memory>
#include <vector>

class SfxMixer {
public:
    // At `channel` 0..7 the effect's voices take that channel and the next ones,
    // in the order in which they first play a note. At -1 they take the channels
    // the effect was made for. Returns a number to refer to it by, 0 if the data
    // is not an .spc file.
    // At kFreeChannel, each voice takes the channel of an effect that has just been
    // stopped, so that replacing an effect takes no further channel from the song. Or
    // else the last channel that no effect is on, or that of the oldest effect if
    // there is none, much like A Link to the Past does.
    static constexpr int kFreeChannel = -2;
    // At kExtraChannel it is the same with eight more channels that only effects play
    // on, so that nothing is taken from the song. Each has the echo of the song's
    // channel in its place, so an effect sounds the same on either.
    static constexpr int kExtraChannel = -3;
    int play(const uint8_t* file, size_t size, int channel, double gain);

    // Settings of a single effect, also while it plays. Pitch and speed are factors
    // that don't affect each other; for pan, see SDsp::set_pan. While paused, 0 or 1,
    // an effect gives its channels back to the song.
    // The times are in seconds, and 0 turns them off. Delay: it waits this long from
    // now. Length: it ends this long after play(), no sooner and no later. Repeat: it
    // starts over each time this has passed. GainTime: how long the next changes of
    // the gain take. Echo: one of the modes below.
    enum Setting { Pitch, Speed, Pan, Gain, Paused, Delay, Length, Repeat, GainTime, Echo };

    // Whether an effect goes to the song's echo: if it was made to, if the song's own
    // voice on the same channel does, always, or never.
    enum EchoMode { EchoAsMade, EchoAsSong, EchoOn, EchoOff };

    // Makes up for a gain that is applied to the echo later. See OutputStage.
    double echo_scale = 1;
    bool set(int id, int setting, double value);    // false if there is no such effect

    void stop(int id);                      // 0: all. Fades out within 8 ms
    bool playing(int id) const;
    bool active() const { return !effects.empty(); } // also while fading out
    // The effect on one of the song's channels, 0 to 7. 0 if there is none.
    int on_channel(int channel) const { return owners[channel].id; }

    // Advances every effect by one sample. Writes the voices that take part in
    // the song's sound into `takeover` and adds the rest of their sound to `dry`.
    void tick(SDsp::Takeover& takeover, int dry[2]);

    // The chip of the newest effect. Null if none is playing.
    const SDsp* newest() const { return effects.empty() ? nullptr : &effects.back()->apu.dsp; }
    // The effect's voice that is heard on one of the song's channels, if any.
    const SDsp* chip_on(int channel, int& voice) const;

private:
    static constexpr size_t kMost = 16;     // at once; then the oldest has to go
    static constexpr int kFade = 256;       // samples

    struct Effect {
        Apu apu;
        std::vector<uint8_t> file;          // to start over
        int id = 0, channel = -1, voices_used = 0;
        double pitch = 1, speed = 1, pan = 0;
        double gain = 1, gain_target = 1;   // glides, so that fades are smooth
        int gain_time = 0, gain_left = 0;   // samples; 0: as quick as is smooth
        bool paused = false;
        int presence = kFade;               // goes to 0 when paused, then it stands still
        int target[8];                      // for each voice; -1: no note yet
        int notes[8] = {};
        double pace = 1;                    // the speed, but at most 1
        int silence = 0;                    // samples since anything was heard
        bool heard = false;
        int fade = kFade;                   // counts down once stopped
        uint8_t on = 0;                     // bit per voice: it has a channel, or had when it was stopped
        // In samples. The last two are 0 if not set.
        int64_t delay = 0, age = 0, since_start = 0, length = 0, repeat = 0;
        int echo = EchoAsMade;
    };
    struct Owner { int id = 0, voice = 0, silence = 0; };

    static bool start(Effect& effect);
    static void glide(Effect& effect);
    static bool new_note(Effect& effect, int voice);
    void claim(Effect& effect, int voice);
    int free_channel(const Effect& effect) const;
    void release_channels(int id);
    void remove(int id);

    std::vector<std::unique_ptr<Effect>> effects; // oldest first
    Owner owners[SDsp::kTakeoverChannels]; // the song's channels, then the extra ones
    int last_id = 0;
};
