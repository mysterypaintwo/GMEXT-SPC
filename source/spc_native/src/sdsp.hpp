// SPDX-License-Identifier: MIT
// Copyright (c) 2026 mysterypaint
//
// Sony S-DSP: eight BRR sample voices, envelopes, noise, and the echo unit.
//
// Works one 32 kHz stereo sample at a time. Within a sample, everything uses
// the chip's own integer arithmetic (truncation, wrapping and clamping).
#pragma once
#include <cstdint>

class SDsp {
public:
    explicit SDsp(uint8_t* ram64k) : ram(ram64k) {}

    void load(const uint8_t* registers128);
    uint8_t read(uint8_t reg) const { return regs[reg & 0x7F]; }
    void write(uint8_t reg, uint8_t value);

    // Produces one stereo sample.
    void tick(int16_t out[2]);

    // Channels that the last tick started a note on, one bit each.
    uint8_t notes_started() const { return poll_keys ? kon_now : 0; }

    // While silent, only what steers the song is worked out, not how it sounds.
    void set_silent(bool on) { silent = on; }

    // Takes over everything from another chip except the user's settings. That
    // chip must not have been given any.
    void continue_from(const SDsp& other);

    // Loudness of the echo in the final mix, 0..1. 1 is what the song asks for.
    // Only the output is scaled: the echo written back to RAM is untouched, so
    // turning echo down and up again is seamless and never disturbs the song.
    void set_echo_level(double level, bool immediate);

    // Echo settings that can be taken over from the song. Underneath, the song's
    // own echo carries on unheard, exactly as if nothing had been changed. So
    // giving everything back restores the song as it should be at that moment,
    // at no cost, however long it has been playing.
    enum EchoSetting {
        EchoVolumeLeft, EchoVolumeRight, EchoFeedback, EchoDelay,
        EchoFir0,                       // to EchoFir0 + 7
        EchoChannel0 = EchoFir0 + 8,    // to EchoChannel0 + 7; 0 or 1
        EchoSettingCount = EchoChannel0 + 8
    };
    void override_echo(int setting, uint8_t value);
    void release_echo(int setting);         // give it back to the song
    uint8_t echo_setting(int setting) const { return echo[setting]; } // in effect now

    // Silences a voice, including what it sends to the echo.
    void set_mute(int voice, bool muted) { user.muted[voice] = muted; refresh_echo(); }

    // Sound effects that play on the song's channels; see sfx_mixer.hpp. Set
    // before each tick. A song's voice makes room for an effect's at once, and is
    // heard again from its next note on, as when a game's own sound program does
    // this. It keeps running meanwhile, so the song never loses its place.
    // Channels 8 to 15 are extra ones that no SNES has. Each has the echo settings of
    // the channel 8 below it, but leaves the song's voice there alone.
    static constexpr int kTakeoverChannels = 16;
    struct Takeover {
        uint16_t taken = 0, sends = 0;  // one bit per channel; sends: to the echo
        uint16_t follows = 0;           // to the echo if the song's own voice is
        int amp[kTakeoverChannels][2] = {};         // after the voice's own volume
        int echo_amp[kTakeoverChannels][2] = {};    // the same for what goes to the echo
    } takeover;

    // What a voice contributed to the last tick, before the main volume.
    const int* voice_output(int voice) const { return last_amp[voice]; }
    int with_main_volume(int amp, int side) const {
        return regs[FLG] & 0x40 ? 0 : amp * s8(uint8_t(MVOLL + side * 16)) >> 7;
    }

    // Changes how the voices are played, for sound effects. Everything stays within
    // what the chip's registers can hold. Loading a file undoes all three.
    void set_pitch(double factor) { pitch_factor = factor; } // samples and noise
    void set_envelope_speed(double factor) { envelope_speed = factor; }
    // Moves every voice sideways from where it is. -1 takes one from the middle to
    // the far left, 1 to the far right; none goes further than that.
    void set_pan(double offset);
    int playback_pitch(int voice) const;    // what the pitch register comes down to

    // Has an idle chip treat its echo like another one does.
    void copy_echo_setup(const SDsp& other);

    // What has been heard since the last call to clear_monitor().
    static constexpr int kScopePoints = 64;
    struct Monitor {
        struct Channel {
            int left, right, send_left, send_right;     // peaks
            bool sends;                                 // to the echo
        } channel[8];
        int echo_left, echo_right;
        int16_t scope[9][kScopePoints];     // the eight voices, then the echo
    };
    const Monitor& monitor() const { return meters; }
    void clear_monitor(int frames) { meters = Monitor(); meter_pos = 0; meter_frames = frames; }
    int envelope(int voice) const { return voices[voice].env; }

private:
    enum Global : uint8_t {
        MVOLL = 0x0C, MVOLR = 0x1C, EVOLL = 0x2C, EVOLR = 0x3C,
        KON = 0x4C, KOFF = 0x5C, FLG = 0x6C, ENDX = 0x7C,
        EFB = 0x0D, PMON = 0x2D, NON = 0x3D, EON = 0x4D,
        DIR = 0x5D, ESA = 0x6D, EDL = 0x7D, FIR = 0x0F
    };
    enum VoiceReg : uint8_t { VOLL, VOLR, PITCHL, PITCHH, SRCN, ADSR1, ADSR2, GAIN, ENVX, OUTX };
    enum class Stage : uint8_t { Attack, Decay, Sustain, Release };

    struct Voice {
        int history[12] = {};     // last twelve decoded samples, circular
        int head = 0;             // oldest sample; also where decoding writes
        int phase = 0;            // 4.12 fixed-point position from head
        uint16_t block = 0;       // address of the current BRR block
        int next_byte = 1;        // next data byte within the block, 1..8
        int start_delay = 0;      // samples left before a keyed-on voice sounds
        Stage stage = Stage::Release;
        int env = 0;              // 11-bit envelope
        int env_unclamped = 0;    // bent-line gain mode looks at this one
    };

    static constexpr int kHighestPitch = 0x3FFF;    // what fits into the register
    static constexpr int kEchoUnity = 1 << 15;
    static constexpr int kMuteSteps = 64;       // samples taken to mute, to avoid a click
    static constexpr int kUserMix = 256;        // samples taken to crossfade the echoes
    static constexpr int kMaxEchoBytes = 15 * 0x800;

    // Survives loading another song.
    struct UserSettings {
        bool overridden[EchoSettingCount] = {};
        uint8_t value[EchoSettingCount] = {};
        bool muted[8] = {};
    };

    int s8(uint8_t reg) const { return int8_t(regs[reg]); }
    uint16_t ram16(uint16_t a) const { return uint16_t(ram[a] | ram[uint16_t(a + 1)] << 8); }
    // The state of an echo unit. Its memory and settings are passed in.
    struct EchoUnit {
        int fir_history[8][2] = {};
        int fir_pos = 0;
        int offset = 0, length = 0;
    };

    static bool rate_fires(int rate, int counter);
    void clock_noise();
    void refresh_volume(int voice);
    int run_voice(int index, int previous_output);
    void run_envelope(Voice& v, const uint8_t* r, int counter);
    void decode_four(Voice& v, uint8_t header);
    int interpolate(const Voice& v) const;
    uint8_t song_echo_setting(int setting) const;
    void refresh_echo();
    void start_user_echo();
    static void filter_echo(EchoUnit& unit, const uint8_t* settings, const int16_t stored[2],
                            const int send[2], int wet[2], int16_t back[2]);
    void run_song_echo(const int send[2], int part[2]);
    void run_user_echo(const int send[2], int part[2]);
    bool send_effect(int channel, int song_send[2], int user_send[2]);
    void record(int row, int left, int right);
    void mix(const int dry[2], const int song_send[2], const int user_send[2], int16_t out[2]);

    uint8_t* ram;
    uint8_t regs[128] = {};
    Voice voices[8];

    double pitch_factor = 1, envelope_speed = 1, pan = 0;
    int volume[8][2] = {};        // the volume registers with pan applied
    double noise_due = 0;         // part of a noise step, if the pitch is changed
    double envelope_due = 0;      // the same for envelopes and their speed
    int envelope_steps = 1;       // in this sample
    int envelope_counter = 0;     // like rate_counter, but at the envelopes' speed

    int rate_counter = 0;
    int noise = 0x4000;
    bool poll_keys = true;        // toggles; KON and KOFF are read every other sample
    uint8_t kon_pending = 0, kon_now = 0, koff_now = 0;

    bool silent = false;
    EchoUnit song_unit;
    uint8_t echo_page = 0;
    int echo_level = kEchoUnity, echo_target = kEchoUnity;

    UserSettings user;
    uint8_t song_echo[EchoSettingCount] = {};   // what the song wants
    uint8_t echo[EchoSettingCount] = {};        // the same with overrides applied
    int last_amp[8][2] = {};
    uint8_t waiting = 0;                        // channels an effect has left, up to the next note
    int yielded[8] = {};                        // 0: the song's voice is heard; kMuteSteps: it made room
    int loudness_of[8] = { kMuteSteps, kMuteSteps, kMuteSteps, kMuteSteps,
                           kMuteSteps, kMuteSteps, kMuteSteps, kMuteSteps };

    // A second echo unit, heard instead of the song's while the user has changed
    // or muted anything. It has memory of its own: the song's buffer is in the RAM
    // that also holds its code and samples, and is only as big as the song needs.
    bool tweaked = false;
    int user_mix = 0;                           // 0: song's echo heard; kUserMix: user's
    EchoUnit user_unit;
    uint8_t user_echo_ram[kMaxEchoBytes] = {};

    Monitor meters = {};
    int meter_pos = 0, meter_frames = 0;
};
