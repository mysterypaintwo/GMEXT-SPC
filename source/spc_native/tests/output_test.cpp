// SPDX-License-Identifier: MIT
// Usage: output_test <song.spc> <effect.spc>
// Needs a sound output. Makes no sound: the volume is 0. Checks that sound goes on
// by itself while the "game" does nothing, and that the two threads get along.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>

#ifdef _WIN32
#define IMPORT extern "C" __declspec(dllimport)
#else
#define IMPORT extern "C"
#endif
IMPORT double __spc_native_output(double, double, double);
IMPORT double __spc_native_load(const char*, double, double);
IMPORT double __spc_native_unload();
IMPORT double __spc_native_start_at(double, double, double);
IMPORT double __spc_native_ready();
IMPORT double __spc_native_sfx_play(const char*, double, double, double);
IMPORT double __spc_native_sfx_set(double, double, double);
IMPORT double __spc_native_sfx_stop(double);
IMPORT double __spc_native_sfx_playing(double);
IMPORT double __spc_native_monitor(char*, double);

enum { Open, Close, Running, Hold, Release, Pause, Volume, Position, SongOver, Suspend };

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { failures++; printf("FAILED line %d: %s\n", __LINE__, #cond); } } while (0)

static double output(int command, double a = 0, double b = 0) { return __spc_native_output(command, a, b); }
static void freeze(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

static std::vector<char> read(const char* path) {
    std::vector<char> file(1 << 17);
    FILE* f = fopen(path, "rb");
    if (!f) { printf("cannot open %s\n", path); exit(1); }
    file.resize(fread(file.data(), 1, file.size(), f));
    fclose(f);
    return file;
}

int main(int argc, char** argv) {
    if (argc < 3) return 1;
    const auto song = read(argv[1]), effect = read(argv[2]);
    output(Volume, 0);
    if (!output(Open)) { printf("no sound output\n"); return 1; }
    CHECK(output(Open) && output(Running));

    CHECK(__spc_native_load(song.data(), double(song.size()), 1));
    double before = output(Position);
    freeze(1500);
    const double seconds = (output(Position) - before) / 32000;
    printf("frozen for 1.5 s, the song went on for %.2f s\n", seconds);
    CHECK(seconds > 1.35 && seconds < 1.65);

    const double id = __spc_native_sfx_play(effect.data(), double(effect.size()), -2, 1);
    __spc_native_sfx_set(id, 6, 0.3);
    CHECK(__spc_native_sfx_playing(id));
    freeze(500);
    CHECK(!__spc_native_sfx_playing(id));

    output(Pause, 1);
    freeze(50);
    before = output(Position);
    freeze(200);
    CHECK(output(Position) == before);
    output(Pause, 0);
    freeze(200);
    CHECK(output(Position) > before);

    // Suspended, like when the player leaves the app on a phone. Not mistaken for a lost device.
    output(Suspend, 1);
    CHECK(output(Running));
    before = output(Position);
    freeze(200);
    CHECK(output(Position) == before);
    output(Close);
    CHECK(output(Open) && output(Running)); // stays silent if it is opened meanwhile
    freeze(100);
    CHECK(output(Position) == before);
    output(Suspend, 0);
    freeze(200);
    CHECK(output(Running) && output(Position) > before);

    // Held, nothing of a new song is heard before it is told where to start.
    output(Hold);
    __spc_native_load(song.data(), double(song.size()), 1);
    freeze(100);
    CHECK(output(Position) == 0);
    __spc_native_start_at(0, 64000 * 5, 0);
    output(Release);
    while (!__spc_native_ready()) freeze(1);
    CHECK(output(Position) >= 5 * 32000);

    // Everything at once, many times.
    std::vector<char> meters(4096);
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    int rounds = 0;
    std::atomic<bool> stop{false};
    std::thread system([&] { // suspends it on another thread, as Android does
        for (int i = 1; !stop; i ^= 1) { output(Suspend, i); freeze(30); }
        output(Suspend, 0);
    });
    for (double last = 0; std::chrono::steady_clock::now() < end; rounds++) {
        output(Hold);
        __spc_native_sfx_stop(last);
        last = __spc_native_sfx_play(effect.data(), double(effect.size()), -2, 1);
        __spc_native_sfx_set(last, 7, 0.07);
        output(Release);
        __spc_native_monitor(meters.data(), 0);
        if (rounds % 50 == 0) __spc_native_load(song.data(), double(song.size()), 1);
        if (rounds % 70 == 0) __spc_native_unload();
        if (rounds % 200 == 0) { output(Close); CHECK(!output(Running)); CHECK(output(Open)); }
        freeze(2);
    }
    stop = true;
    system.join();
    CHECK(output(Running));
    output(Close);
    printf("%d rounds, %d failures\n", rounds, failures);
    return failures != 0;
}
