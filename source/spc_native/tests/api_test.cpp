// SPDX-License-Identifier: MIT
// Usage: api_test <song.spc>...
// Exercises the functions GameMaker calls, on real songs.
#include "../src/loudness.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>

extern "C" {
double __spc_native_load(const char*, double, double);
double __spc_native_render(char*, double);
double __spc_native_set_echo(double);
double __spc_native_unload();
double __spc_native_start_at(double, double, double);
double __spc_native_start_tick();
double __spc_native_set_echo_param(double, double, double);
double __spc_native_echo_param(double);
double __spc_native_set_channel_mute(double, double);
double __spc_native_monitor(char*, double);
double __spc_native_set_gain(double);
double __spc_native_set_normalize(double, double);
double __spc_native_ready();
double __spc_native_normalize_db();
double __spc_native_info_load(const char*, double);
const char* __spc_native_info_string(double);
double __spc_native_info_real(double);
}

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { failures++; printf("FAILED line %d: %s (%s)\n", __LINE__, #cond, name); } } while (0)

static std::vector<int16_t> render(int frames) {
    std::vector<int16_t> v(size_t(frames) * 2);
    for (int done = 0; done < frames;) { // odd chunk size on purpose
        int n = frames - done < 777 ? frames - done : 777;
        __spc_native_render(reinterpret_cast<char*>(&v[size_t(done) * 2]), n);
        done += n;
    }
    return v;
}
static double rms(const std::vector<int16_t>& v) {
    double s = 0;
    for (int x : v) s += double(x) * x;
    return std::sqrt(s / double(v.size()));
}

static Loudness measure(const std::vector<int16_t>& v) {
    LoudnessMeter m(32000);
    m.add(v.data(), v.size() / 2);
    return m.result();
}

static void wait_until_ready() {
    while (!__spc_native_ready()) std::this_thread::sleep_for(std::chrono::milliseconds(2));
}

int main(int argc, char** argv) {
    int echo_changed = 0;
    for (int i = 1; i < argc; i++) {
        const char* slash = strrchr(argv[i], '/');
        const char* name = slash ? slash + 1 : argv[i];
        std::vector<char> file(1 << 17);
        FILE* f = fopen(argv[i], "rb");
        if (!f) { printf("cannot open %s\n", argv[i]); return 1; }
        file.resize(fread(file.data(), 1, file.size(), f));
        fclose(f);
        const double size = double(file.size());

        CHECK(__spc_native_info_load(file.data(), size) == 1);
        const double seconds = __spc_native_info_real(0), fade = __spc_native_info_real(1);
        CHECK(*__spc_native_info_string(0) && *__spc_native_info_string(1));
        CHECK(seconds > 0 && seconds < 1200 && fade >= 0 && fade < 60);

        // Full echo is deterministic and audible.
        __spc_native_set_echo(1);
        CHECK(__spc_native_load(file.data(), size, 1) == 1);
        const auto full = render(32000 * 5);
        CHECK(rms(full) > 20);
        CHECK(__spc_native_load(file.data(), size, 1) == 1);
        CHECK(full == render(32000 * 5));

        // No echo is a different, still audible mix (unless the song has none).
        __spc_native_set_echo(0);
        __spc_native_load(file.data(), size, 1);
        const auto dry = render(32000 * 5);
        CHECK(rms(dry) > 5);
        echo_changed += dry != full;
        __spc_native_set_echo(1);

        // Taking over a setting without changing it moves the echo to private
        // memory, which must sound identical if the song uses echo itself.
        const bool song_writes_echo = !(uint8_t(file[0x1016C]) & 0x20);
        const auto set = [](int i, int v) { __spc_native_set_echo_param(i, v, 1); };
        const auto release_all = [] { for (int i = 0; i < 20; i++) __spc_native_set_echo_param(i, 0, 0); };
        if (song_writes_echo) {
            __spc_native_load(file.data(), size, 1);
            render(32000);
            const double feedback = __spc_native_echo_param(2);
            set(2, int(feedback));
            auto same = render(32000); // short, so the song does not change it
            if (__spc_native_echo_param(2) == feedback)
                CHECK(std::equal(same.begin(), same.end(), full.begin() + 64000));
            release_all();
        }

        // Any song can be given an echo, and the longest delay with wild
        // settings must not damage the song itself.
        __spc_native_load(file.data(), size, 1);
        for (int ch = 0; ch < 8; ch++) set(12 + ch, 1);
        set(0, 64); set(1, 256 - 64); set(2, 90); set(3, 15); set(4, 127);
        for (int tap = 1; tap < 8; tap++) set(4 + tap, 0);
        CHECK(__spc_native_echo_param(1) == 192 && __spc_native_echo_param(3) == 15);
        CHECK(render(32000 * 5) != full);
        for (int i = 0; i < 40; i++) { set(3, i * 7 % 16); set(2, i * 37); set(4 + i % 8, i * 53); render(800); }
        std::vector<char> monitor(64 * 1024);
        CHECK(__spc_native_monitor(monitor.data(), 16) == (64 + 2 + 9 * 64 + 8) * 4);
        // Giving it all back restores the song exactly as it would have been at
        // this point, echo tail included, once the 8 ms crossfade is over.
        __spc_native_set_channel_mute(0, 1);
        __spc_native_set_channel_mute(5, 1);
        render(6400);
        for (int ch = 0; ch < 8; ch++) __spc_native_set_channel_mute(ch, 0);
        release_all();
        render(256);
        const auto restored = render(32000);
        __spc_native_load(file.data(), size, 1);
        render(32000 * 5 + 800 * 40 + 6400 + 256);
        CHECK(restored == render(32000));

        // Muting everything leaves silence once the echo has died away; and
        // unmuting restores the song exactly.
        for (int ch = 0; ch < 8; ch++) __spc_native_set_channel_mute(ch, 1);
        set(0, 0); set(1, 0);
        __spc_native_load(file.data(), size, 1);
        CHECK(rms(render(32000)) == 0);
        for (int ch = 0; ch < 8; ch++) __spc_native_set_channel_mute(ch, 0);
        release_all();
        __spc_native_load(file.data(), size, 1);
        CHECK(full == render(32000 * 5));

        // +6 dB doubles the samples unless the limiter has to step in.
        __spc_native_set_gain(20 * std::log10(2.0));
        __spc_native_load(file.data(), size, 1);
        const auto doubled = render(32000 * 5);
        const double full_peak = measure(full).peak, doubled_peak = measure(doubled).peak;
        CHECK(doubled_peak < 0.991);
        if (full_peak < 0.49) CHECK(std::fabs(rms(doubled) / rms(full) - 2) < 0.001);

        // A brutal boost must never exceed the ceiling.
        __spc_native_set_gain(40);
        CHECK(measure(render(32000)).peak < 0.991);
        __spc_native_set_gain(0);

        // Normalizing hits the target, or stops at -1 dBFS peaks.
        __spc_native_set_normalize(1, -18);
        CHECK(__spc_native_load(file.data(), size, 1) == 1);
        wait_until_ready();
        const double applied = __spc_native_normalize_db();
        const double span = seconds < 30 ? seconds : 30;
        const Loudness after = measure(render(int(std::ceil(span * 32000 / 1024)) * 1024));
        const bool on_target = std::fabs(after.lufs + 18) < 0.1, capped = std::fabs(20 * std::log10(after.peak) + 1) < 0.05;
        CHECK(on_target || (capped && after.lufs < -18));
        printf("%+6.1f dB -> %.1f LUFS%s  %s\n", applied, after.lufs, on_target ? "" : " (peak-limited)", name);

        // Already measured, so instantly ready the second time.
        CHECK(__spc_native_load(file.data(), size, 1) == 1 && __spc_native_ready() == 1);
        CHECK(__spc_native_normalize_db() == applied);
        __spc_native_set_normalize(0, -18);
        CHECK(__spc_native_normalize_db() == 0);
        // Turned off again, output is bit-exact.
        __spc_native_load(file.data(), size, 1);
        CHECK(full == render(32000 * 5));
        __spc_native_unload();
        CHECK(rms(render(100)) == 0);

        // Started at a tick, a song continues as if it had played until there,
        // with the user's settings in place from the start.
        const auto start_at = [&](double kind, double a, double b) {
            CHECK(__spc_native_load(file.data(), size, 1) == 1);
            CHECK(__spc_native_start_at(kind, a, b) == 1);
            wait_until_ready();
            return __spc_native_start_tick();
        };
        CHECK(start_at(0, 2 * 64000 + 2, 0) == 2 * 64000 + 2);
        const auto later = render(32000 * 2);
        CHECK(std::equal(later.begin(), later.end(), full.begin() + (2 * 32000 + 1) * 2));
        for (int ch = 0; ch < 8; ch++) __spc_native_set_channel_mute(ch, 1);
        set(0, 0); set(1, 0);
        start_at(0, 64000, 0);
        CHECK(rms(render(32000)) == 0);
        for (int ch = 0; ch < 8; ch++) __spc_native_set_channel_mute(ch, 0);
        release_all();
        CHECK(start_at(0, 0, 0) == 0);
        CHECK(full == render(32000 * 5));

        // Notes come in order, and a place found once is the same the next time.
        double previous = -1;
        for (int note = 1; note <= 4; note++) {
            const double tick = start_at(2, 0, note);
            if (tick < 0) { CHECK(render(32000 * 5) == full); break; } // no such note
            CHECK(tick > previous);
            previous = tick;
            const auto found = render(3200);
            CHECK(start_at(2, 0, note) == tick && found == render(3200));
            CHECK(start_at(0, tick, 0) == tick && found == render(3200));
        }

        // The song sounds much the same one round after its loop point. Which
        // notes come is exact, but envelopes and echo need not be.
        const double loop_tick = start_at(1, 0, 0);
        printf("       loop point: %.3f s%s\n", loop_tick < 0 ? 0 : loop_tick / 64000, loop_tick < 0 ? " (none)" : "");
        if (loop_tick < 0) CHECK(render(32000 * 5) == full);
        else CHECK(rms(render(32000)) > 5);
        CHECK(start_at(1, 0, 0) == loop_tick);

        // Nonsense, and changing one's mind halfway.
        __spc_native_load(file.data(), size, 1);
        CHECK(__spc_native_start_at(2, 8, 1) == 0 && __spc_native_start_tick() == -1 && __spc_native_ready() == 1);
        CHECK(__spc_native_start_at(0, NAN, 0) == 1 && __spc_native_ready() == 1);
        __spc_native_start_at(0, 1e300, 0);
        CHECK(__spc_native_ready() == 0);
        __spc_native_load(file.data(), size, 1);
        CHECK(__spc_native_ready() == 1 && __spc_native_start_tick() == 0);
        CHECK(full == render(32000 * 5));

        // Without looping, a song ends at its tagged length and then is silent.
        if (seconds + fade < 40) {
            __spc_native_load(file.data(), size, 0);
            std::vector<int16_t> chunk(2048);
            double played = 0, got;
            while ((got = __spc_native_render(reinterpret_cast<char*>(chunk.data()), 1024)) > 0) played += got;
            CHECK(std::fabs(played / 32000 - (seconds + fade)) < 0.01);
            CHECK(rms(chunk) == 0);
        }
        // Damaged input is refused.
        CHECK(__spc_native_load(file.data(), 1000, 1) == 0);
        CHECK(rms(render(100)) == 0);
        file[0] = 'X';
        CHECK(__spc_native_load(file.data(), size, 1) == 0);
    }
    printf("%d songs, %d use echo, %d failures\n", argc - 1, echo_changed, failures);
    return failures != 0 || argc < 2;
}
