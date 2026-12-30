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

    // Loudness of the echo in the final mix, 0..1. 1 is what the song asks for.
    // Only the output is scaled: the echo written back to RAM is untouched, so
    // turning echo down and up again is seamless and never disturbs the song.
    void set_echo_level(double level, bool immediate);

    // Echo settings that can be taken over from the song. The song still sees
    // its own values if it reads the registers back.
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
    void set_mute(int voice, bool muted) { user.muted[voice] = muted; }

    // What has been heard since the last call to clear_monitor().
    static constexpr int kScopePoints = 64;
    struct Monitor {
        struct Channel { int left, right, send_left, send_right; } channel[8]; // peaks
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

    static constexpr int kEchoUnity = 1 << 15;
    static constexpr int kMuteSteps = 64;       // samples taken to mute, to avoid a click
    static constexpr int kMaxEchoBytes = 15 * 0x800;

    // Survives loading another song.
    struct UserSettings {
        bool overridden[EchoSettingCount] = {};
        uint8_t value[EchoSettingCount] = {};
        bool muted[8] = {};
    };

    int s8(uint8_t reg) const { return int8_t(regs[reg]); }
    uint16_t ram16(uint16_t a) const { return uint16_t(ram[a] | ram[uint16_t(a + 1)] << 8); }
    bool rate_fires(int rate) const;
    int run_voice(int index, int previous_output);
    void run_envelope(Voice& v, const uint8_t* r);
    void decode_four(Voice& v, uint8_t header);
    int interpolate(const Voice& v) const;
    uint8_t song_echo_setting(int setting) const;
    void refresh_echo();
    void move_echo_buffer(bool to_private);
    void set_echo_length(int length);
    void record(int row, int left, int right);
    void run_echo(const int dry[2], const int send[2], int16_t out[2]);

    uint8_t* ram;
    uint8_t regs[128] = {};
    Voice voices[8];

    int rate_counter = 0;
    int noise = 0x4000;
    bool poll_keys = true;        // toggles; KON and KOFF are read every other sample
    uint8_t kon_pending = 0, kon_now = 0, koff_now = 0;

    int fir_history[8][2] = {};
    int fir_pos = 0;
    int echo_offset = 0, echo_length = 0;
    uint8_t echo_page = 0;
    int echo_level = kEchoUnity, echo_target = kEchoUnity;

    UserSettings user;
    uint8_t echo[EchoSettingCount] = {};    // the song's settings with overrides applied
    int loudness_of[8] = { kMuteSteps, kMuteSteps, kMuteSteps, kMuteSteps,
                           kMuteSteps, kMuteSteps, kMuteSteps, kMuteSteps };

    // The chip keeps its echo buffer in the RAM it shares with the song, at a
    // place and size the song has reserved. With user settings that would
    // overwrite the song, so the echo then moves to memory of its own.
    bool echo_is_private = false;
    uint8_t private_echo[kMaxEchoBytes] = {};

    Monitor meters = {};
    int meter_pos = 0, meter_frames = 0;
};
