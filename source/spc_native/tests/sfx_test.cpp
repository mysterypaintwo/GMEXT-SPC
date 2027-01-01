// SPDX-License-Identifier: MIT
// Usage: sfx_test <song.spc> <effect.spc>...
// Exercises sound effects on top of a song, and without one.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

extern "C" {
double __spc_native_load(const char*, double, double);
double __spc_native_unload();
double __spc_native_render(char*, double);
double __spc_native_monitor(char*, double);
double __spc_native_set_channel_mute(double, double);
double __spc_native_set_echo(double);
double __spc_native_set_echo_param(double, double, double);
double __spc_native_set_gain(double);
double __spc_native_sfx_play(const char*, double, double, double);
double __spc_native_sfx_stop(double);
double __spc_native_sfx_playing(double);
double __spc_native_sfx_set(double, double, double);
double __spc_native_sfx_set_gain(double);
}

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { failures++; printf("FAILED line %d: %s (%s)\n", __LINE__, #cond, name); } } while (0)

using File = std::vector<char>;
using Sound = std::vector<int16_t>;
static const int kChunk = 512;

static File read(const char* path) {
    File file(1 << 17);
    FILE* f = fopen(path, "rb");
    if (!f) { printf("cannot open %s\n", path); exit(1); }
    file.resize(fread(file.data(), 1, file.size(), f));
    fclose(f);
    return file;
}
static double song_frames; // of the last chunk
static void render(Sound& out) {
    out.resize(out.size() + kChunk * 2);
    song_frames = __spc_native_render(reinterpret_cast<char*>(&out[out.size() - kChunk * 2]), kChunk);
}
static Sound render_chunks(int chunks) { Sound s; while (chunks--) render(s); return s; }
static double rms(const Sound& v) {
    double s = 0;
    for (int x : v) s += double(x) * x;
    return v.empty() ? 0 : std::sqrt(s / double(v.size()));
}

struct Meters {
    float channel[8][8], echo[2], scope[9][64], effect[8];
    Meters() { __spc_native_monitor(reinterpret_cast<char*>(this), 0); }
    int taken() const { int bits = 0; for (int i = 0; i < 8; i++) bits |= (effect[i] != 0) << i; return bits; }
};
static double play(const File& f, int channel, double gain = 1) {
    return __spc_native_sfx_play(f.data(), double(f.size()), channel, gain);
}
enum { Pitch, Speed, Pan, Gain, Paused, Delay, Length, Repeat, GainTime, Echo };
static double level(const Sound& v, int side) {
    double s = 0;
    for (size_t k = size_t(side); k < v.size(); k += 2) s += double(v[k]) * v[k];
    return std::sqrt(s);
}
// How many chunks of an effect there are until it is silent for good. Without its echo.
static int length_of(const File& f, double factor, int most) {
    const double id = play(f, -1);
    __spc_native_sfx_set(id, Pitch, factor);
    __spc_native_sfx_set(id, Speed, factor);
    int last = 0;
    for (int k = 1; k <= most && __spc_native_sfx_playing(id); k++) if (rms(render_chunks(1)) > 2) last = k;
    __spc_native_sfx_stop(0);
    render_chunks(1);
    return last;
}
static void mute_song(bool on) { for (int i = 0; i < 8; i++) __spc_native_set_channel_mute(i, on); }

int main(int argc, char** argv) {
    if (argc < 3) return 1;
    const File song = read(argv[1]);
    const double song_size = double(song.size());
    const auto start_song = [&] { __spc_native_load(song.data(), song_size, 1); };
    int with_echo = 0, endless = 0;

    for (int i = 2; i < argc; i++) {
        const char* slash = strrchr(argv[i], '/');
        const char* name = slash ? slash + 1 : argv[i];
        const File file = read(argv[i]);
        __spc_native_unload();

        // Without a song an effect sounds as if it were the song, only that the
        // pause before its first note is left out. Rounding differs by a little.
        __spc_native_load(file.data(), double(file.size()), 1);
        const Sound as_song = render_chunks(200);
        __spc_native_unload();
        double id = play(file, -1);
        CHECK(id > 0 && __spc_native_sfx_playing(id) == 1 && __spc_native_sfx_playing(0) == 1);
        const Sound alone = render_chunks(190);
        CHECK(song_frames == 0 && rms(alone) > 1);
        int best = 1 << 30;
        for (int lead = 0; lead <= 3200 && best > 8; lead++) {
            int worst = 0;
            for (size_t k = 0; k < alone.size() && worst < best; k++)
                worst = std::max(worst, std::abs(alone[k] - as_song[k + size_t(lead) * 2]));
            best = std::min(best, worst);
        }
        if (best > 8) printf("differs by up to %d alone: %s\n", best, name);
        CHECK(best <= 8);

        // It is over by itself, or can be stopped.
        for (int k = 0; k < 62 * 20 && __spc_native_sfx_playing(id); k++) render_chunks(1);
        if (__spc_native_sfx_playing(id)) {
            endless++;
            __spc_native_sfx_stop(id);
            CHECK(__spc_native_sfx_playing(id) == 0);
            render_chunks(1);
        }
        CHECK(rms(render_chunks(2)) == 0);

        // On top of a song, on every channel in turn: the song's other channels
        // carry on untouched, and it goes on until the end.
        for (int channel = -1; channel < 8; channel++) {
            start_song();
            render_chunks(125);
            std::vector<Meters> plain;
            for (int k = 0; k < 60; k++) { render_chunks(1); plain.emplace_back(); }
            start_song();
            render_chunks(125);
            id = play(file, channel);
            int taken = 0;
            bool echoes = false;
            int before = 0; // the first bit of sound may still have some of the song in it
            for (const Meters& expected : plain) {
                render_chunks(1);
                CHECK(song_frames == kChunk);
                const Meters now;
                taken |= now.taken();
                for (int c = 0; c < 8; c++) echoes |= (before >> c & 1) && now.effect[c] && now.channel[c][2] > 0;
                for (int c = 0; c < 8; c++)
                    if (before >> c & 1 && now.effect[c]) CHECK(now.channel[c][7] >= (now.channel[c][2] > 0));
                before = now.taken();
                for (int c = 0; c < 8; c++) {
                    if (now.effect[c]) { CHECK(now.effect[c] == id); }
                    else if (!(taken >> c & 1)) CHECK(!memcmp(now.channel[c], expected.channel[c], sizeof now.channel[c]));
                }
            }
            CHECK(taken != 0);
            if (channel >= 0) { // one block of channels, beginning there
                const int turned = (taken >> channel | taken << (8 - channel)) & 0xFF;
                CHECK((turned & (turned + 1)) == 0);
            }
            if (channel < 0) with_echo += echoes;
            __spc_native_sfx_stop(0);
            render_chunks(1);
            CHECK(Meters().taken() == 0);
        }

        // On extra channels it takes nothing from the song, which goes on as if it were
        // alone. With the song muted, it sounds the same as on the song's channels.
        start_song();
        render_chunks(125);
        std::vector<Meters> all_channels;
        render_chunks(1); // the last effect's fading end is not part of this
        for (int k = 0; k < 60; k++) { render_chunks(1); all_channels.emplace_back(); }
        start_song();
        render_chunks(125);
        id = play(file, -3);
        CHECK(id > 0);
        render_chunks(1);
        for (const Meters& expected : all_channels) {
            render_chunks(1);
            const Meters now;
            CHECK(now.taken() == 0 && !memcmp(now.channel, expected.channel, sizeof now.channel));
            CHECK(!memcmp(now.scope, expected.scope, sizeof now.scope[0] * 8));
        }
        __spc_native_sfx_stop(0);
        render_chunks(1);
        mute_song(true);
        for (int mode = 0; mode < 4; mode++) {
            Sound on_song, on_extra;
            for (Sound* sound : { &on_song, &on_extra }) {
                __spc_native_unload();
                render_chunks(1);
                start_song();
                render_chunks(125);
                id = play(file, sound == &on_song ? -2 : -3);
                __spc_native_sfx_set(id, Echo, mode);
                *sound = render_chunks(60);
                __spc_native_sfx_stop(0);
                render_chunks(1);
            }
            CHECK(rms(on_extra) > 1 && on_extra == on_song);
        }
        mute_song(false);

        // Pitch, speed and pan. Neutral values change nothing at all.
        __spc_native_unload();
        __spc_native_sfx_stop(0);
        render_chunks(2);
        id = play(file, -1);
        for (int setting : { Pitch, Speed, Pan }) CHECK(__spc_native_sfx_set(id, setting, setting != Pan) == 1);
        CHECK(__spc_native_sfx_set(id, 10, 1) == 0 && __spc_native_sfx_set(id + 1, Pitch, 1) == 0);
        CHECK(__spc_native_sfx_set(0, Pitch, 1) == 0 && __spc_native_sfx_set(id, Pitch, NAN) == 0);
        CHECK(render_chunks(190) == alone);
        __spc_native_sfx_stop(0);
        render_chunks(1);

        // At another pitch it plays the same notes, but no faster than the chip can.
        std::vector<Meters> normal;
        play(file, -1);
        for (int k = 0; k < 60; k++) { render_chunks(1); normal.emplace_back(); }
        __spc_native_sfx_stop(0);
        render_chunks(1);
        id = play(file, -1);
        __spc_native_sfx_set(id, Pitch, 3);
        for (const Meters& expected : normal) {
            render_chunks(1);
            const Meters now;
            for (int c = 0; c < 8; c++)
                if (now.effect[c] && expected.effect[c])
                    CHECK(std::fabs(now.channel[c][5] - std::fmin(expected.channel[c][5] * 3, 0x3FFF / 4096.0)) < 0.001);
        }
        __spc_native_sfx_stop(0);
        __spc_native_set_echo(0);
        render_chunks(3);

        // The further it is moved, the more of it is on that side.
        double previous = -1;
        for (double pan : { -9.0, -0.5, 0.0, 0.5, 9.0 }) {
            id = play(file, -1);
            __spc_native_sfx_set(id, Pan, pan);
            const Sound moved = render_chunks(60);
            const double left = level(moved, 0), right = level(moved, 1), share = right / (left + right + 1e-9);
            CHECK(share >= previous - 0.001);
            previous = share;
            __spc_native_sfx_stop(0);
            render_chunks(1);
        }

        // Pitch and speed together are like a tape: at half speed, twice as long.
        const int usual = length_of(file, 1, 250);
        if (usual > 0 && usual < 180) {
            const int slow = length_of(file, 0.5, 500);
            if (std::abs(slow - usual * 2) > 8) printf("%d chunks, but %d at half speed: %s\n", usual, slow, name);
            CHECK(std::abs(slow - usual * 2) <= 8);
        }
        __spc_native_set_echo(1);
        render_chunks(3);

        // Paused, it is silent, leaves its channels, and goes on where it was. Its echo
        // would still ring, for some effects endlessly, so leave that out.
        __spc_native_unload();
        __spc_native_set_echo(0);
        render_chunks(2);
        id = play(file, -1);
        render_chunks(20);
        __spc_native_sfx_set(id, Paused, 1);
        render_chunks(1);
        CHECK(rms(render_chunks(80)) == 0 && Meters().taken() == 0 && __spc_native_sfx_playing(id) == 1);
        __spc_native_sfx_set(id, Paused, 0);
        render_chunks(1);
        const Sound after_pause = render_chunks(150);
        const bool more = rms(Sound(alone.begin() + 24 * kChunk * 2, alone.end())) > 20;
        if (more) CHECK(rms(after_pause) > 1);
        // It can be stopped while paused, and its gain can be changed.
        __spc_native_sfx_set(id, Paused, 1);
        render_chunks(1);
        __spc_native_sfx_stop(id);
        render_chunks(1);
        CHECK(__spc_native_sfx_playing(-1) == 0);
        id = play(file, -1);
        __spc_native_sfx_set(id, Gain, 0);
        render_chunks(16);
        CHECK(rms(render_chunks(60)) == 0);
        __spc_native_sfx_stop(0);
        __spc_native_set_echo(1);
        render_chunks(3);

        // A delayed one is the same, only later. The delay stands still while paused.
        __spc_native_set_echo(0);
        render_chunks(3);
        play(file, -1);
        const Sound undelayed = render_chunks(60);
        __spc_native_sfx_stop(0);
        render_chunks(2);
        id = play(file, -1);
        __spc_native_sfx_set(id, Delay, 10 * kChunk / 32000.0);
        CHECK(rms(render_chunks(10)) == 0 && __spc_native_sfx_playing(id) == 1);
        CHECK(render_chunks(60) == undelayed);
        __spc_native_sfx_stop(0);
        render_chunks(2);
        id = play(file, -1);
        __spc_native_sfx_set(id, Delay, 10 * kChunk / 32000.0);
        __spc_native_sfx_set(id, Paused, 1);
        CHECK(rms(render_chunks(40)) == 0);
        __spc_native_sfx_set(id, Paused, 0);
        CHECK(rms(render_chunks(9)) == 0);
        __spc_native_sfx_stop(0);
        render_chunks(2);

        // With a length it ends exactly then, even if it is silent before.
        id = play(file, -1);
        __spc_native_sfx_set(id, Length, 5 * kChunk / 32000.0);
        render_chunks(5);
        CHECK(__spc_native_sfx_playing(id) == 1);
        render_chunks(1);
        CHECK(__spc_native_sfx_playing(id) == 0 && __spc_native_sfx_playing(-1) == 0);
        id = play(file, -1);
        __spc_native_sfx_set(id, Gain, 0);
        __spc_native_sfx_set(id, Length, 20);
        render_chunks(62 * 19);
        CHECK(__spc_native_sfx_playing(id) == 1);
        render_chunks(80);
        CHECK(__spc_native_sfx_playing(id) == 0);

        // Each repetition sounds like the first, also at another pitch, and goes on.
        id = play(file, -1);
        __spc_native_sfx_set(id, Pitch, 0.5);
        __spc_native_sfx_set(id, Speed, 2);
        __spc_native_sfx_set(id, Repeat, 8 * kChunk / 32000.0);
        const Sound first = render_chunks(8), second = render_chunks(8);
        CHECK(first == second);
        render_chunks(200);
        CHECK(__spc_native_sfx_playing(id) == 1);
        __spc_native_sfx_stop(0);
        render_chunks(2);
        __spc_native_set_echo(1);
        render_chunks(3);

        // Muted channels are still free for effects.
        mute_song(true);
        start_song();
        CHECK(rms(render_chunks(20)) == 0);
        play(file, 3);
        const Sound only = render_chunks(100);
        CHECK(rms(only) > 1);
        __spc_native_sfx_stop(0);
        __spc_native_set_echo(0);
        render_chunks(3);
        CHECK(rms(render_chunks(10)) == 0);
        // Gains: its own, and the one for all effects. The song's does nothing.
        start_song();
        render_chunks(20);
        play(file, 3, 0.25);
        const double quiet = rms(render_chunks(100));
        __spc_native_sfx_stop(0);
        render_chunks(1);
        __spc_native_sfx_set_gain(20 * std::log10(0.25));
        __spc_native_set_gain(12);
        start_song();
        render_chunks(20);
        play(file, 3);
        const double quiet2 = rms(render_chunks(100));
        CHECK(std::fabs(quiet - quiet2) < 0.02 * quiet + 1);
        __spc_native_sfx_stop(0);
        render_chunks(1);
        __spc_native_sfx_set_gain(0);
        __spc_native_set_gain(0);
        __spc_native_set_echo(1);
        mute_song(false);
    }

    // The song gets its channels back: a while later it sounds like it would have.
    const char* name = argv[1];
    const File effect = read(argv[2]);
    start_song();
    render_chunks(125);
    const Sound untouched = render_chunks(1250);
    start_song();
    render_chunks(125);
    for (int channel = 0; channel < 8; channel++) play(effect, channel);
    render_chunks(10);
    __spc_native_sfx_stop(0);
    const Sound touched = render_chunks(1240);
    Sound difference;
    for (size_t k = touched.size() * 3 / 4; k < touched.size(); k++)
        difference.push_back(int16_t(std::abs(touched[k] - untouched[k + 10 * kChunk * 2]) / 2));
    printf("song: rms %.0f, difference afterwards %.2f\n", rms(untouched), rms(difference));
    CHECK(rms(difference) < 0.01 * rms(untouched));

    // On free channels they stay out of each other's way, from the last one down.
    __spc_native_unload();
    __spc_native_sfx_stop(0);
    render_chunks(2);
    std::vector<double> together;
    for (int k = 0; k < 3; k++) together.push_back(play(effect, -2));
    int most = 0;
    for (int k = 0; k < 60; k++) {
        render_chunks(1);
        const Meters now;
        int different = 0;
        for (double id : together) different += std::find(now.effect, now.effect + 8, float(id)) != now.effect + 8;
        if (now.taken()) CHECK(now.effect[7] != 0 || k > 5);
        most = std::max(most, different);
    }
    CHECK(most == 3);
    __spc_native_sfx_stop(0);
    render_chunks(2);
    start_song();

    // Effects on the song's channels and on extra ones don't get in each other's way.
    // A ninth voice on the extra ones ends the oldest there, not one of the song's.
    start_song();
    render_chunks(20);
    const double on_song = play(effect, 3);
    for (int k = 0; k < 12; k++) play(effect, -3);
    bool kept = false;
    for (int k = 0; k < 60; k++) {
        render_chunks(1);
        const Meters now;
        for (int c = 0; c < 8; c++) CHECK(now.effect[c] == 0 || now.effect[c] == float(on_song));
        kept |= now.effect[3] == float(on_song);
    }
    CHECK(kept);
    __spc_native_sfx_stop(0);
    render_chunks(2);

    // Told to, they go to the echo only where the song does.
    for (int channel = 0; channel < 8; channel++) {
        std::vector<Meters> plain;
        start_song();
        render_chunks(125);
        for (int k = 0; k < 60; k++) { render_chunks(1); plain.emplace_back(); }
        start_song();
        render_chunks(125);
        const double id = play(effect, channel);
        __spc_native_sfx_set(id, Echo, 1);
        bool steady = false; // the first and last bits have some of the song in them
        for (const Meters& expected : plain) {
            render_chunks(1);
            const Meters now;
            const bool on = now.effect[channel] == float(id);
            if (on && steady) CHECK(now.channel[channel][7] == expected.channel[channel][7]);
            steady = on;
        }
        __spc_native_sfx_stop(0);
        render_chunks(1);
    }

    // A song that starts later gets all its channels, wherever effects were before:
    // during the song before it, and while there was none.
    std::vector<Meters> fresh;
    start_song();
    for (int k = 0; k < 200; k++) { render_chunks(1); fresh.emplace_back(); }
    for (int gap : { 0, 1, 40 }) {
        start_song();
        render_chunks(20);
        for (int channel = 0; channel < 8; channel++) play(effect, channel);
        for (int k = 0; k < 60 && Meters().taken() == 0; k++) render_chunks(1);
        render_chunks(2);
        __spc_native_unload();
        if (gap) render_chunks(1);
        __spc_native_sfx_stop(0);
        if (gap > 1) render_chunks(gap);
        start_song();
        for (const Meters& expected : fresh) {
            render_chunks(1);
            const Meters now;
            if (&expected - &fresh[0] < 3) continue; // the effects may be fading out
            for (int c = 0; c < 8; c++) CHECK(std::fabs(now.channel[c][0] - expected.channel[c][0]) < 0.02 || &expected - &fresh[0] < 100);
        }
    }

    // One that is turned down to nothing leaves its channel to the song.
    start_song();
    render_chunks(20);
    const double unheard = play(effect, 3, 0);
    __spc_native_sfx_set(unheard, Repeat, 0.25);
    render_chunks(10);
    CHECK(Meters().taken() == 0 && __spc_native_sfx_playing(unheard) == 1);
    __spc_native_sfx_set(unheard, Gain, 1);
    bool came_back = false;
    for (int k = 0; k < 40; k++) { render_chunks(1); came_back |= Meters().effect[3] != 0; }
    CHECK(came_back);
    __spc_native_sfx_stop(0);
    render_chunks(2);

    // It can also be told to always or never go to the echo.
    for (int mode : { 2, 3 }) {
        start_song();
        render_chunks(125);
        const double id = play(effect, 3);
        __spc_native_sfx_set(id, Echo, mode);
        bool steady = false, heard = false;
        for (int k = 0; k < 60; k++) {
            render_chunks(1);
            const Meters now;
            const bool on = now.effect[3] == float(id);
            if (on && steady) { CHECK(now.channel[3][7] == (mode == 2)); heard = true; }
            steady = on;
        }
        CHECK(heard);
        __spc_native_sfx_stop(0);
        render_chunks(1);
    }

    // Their echo keeps its loudness too when the song gets quieter. Everything here
    // is muted but the effect, and all channels go to the echo.
    double with_echo_at[2];
    for (int quiet_song = 0; quiet_song < 2; quiet_song++) {
        __spc_native_unload();
        render_chunks(3);
        __spc_native_set_gain(quiet_song ? -12 : 0);
        start_song();
        mute_song(true);
        for (int c = 0; c < 8; c++) __spc_native_set_echo_param(c, 1, 1);
        render_chunks(60);
        play(effect, 3);
        with_echo_at[quiet_song] = rms(render_chunks(60));
        __spc_native_sfx_stop(0);
        render_chunks(1);
    }
    CHECK(std::fabs(with_echo_at[0] - with_echo_at[1]) < 0.03 * with_echo_at[0]);
    for (int c = 0; c < 8; c++) __spc_native_set_echo_param(c, 0, 0);
    mute_song(false);
    __spc_native_set_gain(0);

    // A change of the gain can take a set time.
    __spc_native_unload();
    __spc_native_set_echo(0);
    render_chunks(3);
    const auto over_time = [&](double seconds) {
        const double id = play(effect, -1);
        __spc_native_sfx_set(id, Repeat, 4 * kChunk / 32000.0); // steady enough to compare
        if (seconds > 0) __spc_native_sfx_set(id, GainTime, seconds);
        if (seconds > 0) __spc_native_sfx_set(id, Gain, 0);
        std::vector<double> levels;
        for (int k = 0; k < 20; k++) levels.push_back(rms(render_chunks(4)));
        __spc_native_sfx_stop(0);
        render_chunks(2);
        return levels;
    };
    const std::vector<double> steady_levels = over_time(0), fading = over_time(64 * kChunk / 32000.0);
    for (size_t k = 0; k < 20; k++) {
        const double wanted = std::fmax(0, 1 - (double(k) + 0.5) / 16);
        CHECK(std::fabs(fading[k] - steady_levels[k] * wanted) < 0.03 * steady_levels[k] + 1);
    }
    __spc_native_set_echo(1);
    render_chunks(3);
    start_song();

    // An effect that replaces another takes over its channel, not a further one.
    const auto taken_within = [&](int chunks) {
        int taken = 0;
        while (chunks--) {
            render_chunks(1);
            const Meters meters;
            for (int c = 0; c < 8; c++) if (meters.effect[c] != 0) taken |= 1 << c;
        }
        return taken;
    };
    double replaced = play(effect, -2);
    const int channels = taken_within(12);
    for (int k = 0; k < 6; k++) {
        __spc_native_sfx_stop(replaced);
        replaced = play(effect, -2);
        CHECK((taken_within(12) & ~channels) == 0);
    }
    __spc_native_sfx_stop(0);
    render_chunks(2);

    // One that no longer repeats plays to its end.
    if (length_of(effect, 1, 400) < 400) {
        const double id = play(effect, -1);
        __spc_native_sfx_set(id, Repeat, 0.1);
        render_chunks(100);
        CHECK(__spc_native_sfx_playing(id) == 1);
        __spc_native_sfx_set(id, Repeat, 0);
        render_chunks(3);
        CHECK(__spc_native_sfx_playing(id) == 1);
        render_chunks(500);
        CHECK(__spc_native_sfx_playing(id) == 0);
    }
    start_song();

    // Newer effects win a channel, and too many at once push out the oldest.
    std::vector<double> ids;
    for (int k = 0; k < 20; k++) ids.push_back(play(effect, 5));
    for (int k = 0; k < 100 && Meters().effect[5] == 0; k++) render_chunks(1);
    CHECK(Meters().effect[5] == ids.back());
    CHECK(__spc_native_sfx_playing(ids[0]) == 0 && __spc_native_sfx_playing(ids[19]) == 1);
    // They outlive the song, and damaged files are refused.
    play(effect, 5);
    __spc_native_unload();
    bool audible = false;
    for (int k = 0; k < 100 && !audible; k++) audible = rms(render_chunks(1)) > 1; // some swell slowly
    CHECK(audible && song_frames == 0);
    CHECK(__spc_native_sfx_play(effect.data(), 1000, -1, 1) == 0);
    CHECK(__spc_native_sfx_play(nullptr, 0, -1, 1) == 0);
    __spc_native_sfx_stop(0);
    render_chunks(1);
    CHECK(rms(render_chunks(4)) == 0);
    printf("%d effects, %d with echo over the song, %d endless, %d failures\n", argc - 2, with_echo, endless, failures);
    return failures != 0;
}
