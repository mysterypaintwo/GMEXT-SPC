# GMEXT-SPC

Plays SNES music (`.spc` files) in GameMaker. The extension emulates the SNES sound hardware and feeds the result to GameMaker's own audio engine.

```gml
spc_play("spc/my_game/title.spc"); // loops forever
spc_set_volume(80);                // 0 to 100 %
spc_set_echo(50);                  // 0 to 100 %, 100 = as composed
spc_set_normalize(true);           // make all songs equally loud
spc_set_gain(3);                   // then add 3 dB
spc_set_echo_feedback($50);        // change the echo itself, mid-song
spc_set_channel_mute(2, true);     // silence one of the 8 channels
spc_restore_song();                // undo all of that, keep playing
spc_stop();

spc_play(song, spc_find_position(SPC_LOOP_POINT)); // skip the intro
spc_play(song, spc_find_position(4, 6));           // start on the 6th note of channel 4
spc_play(song, 0, 1.5);                            // from the beginning, but louder
```

**Platforms:** Windows, macOS, Linux, HTML5, GX.games, Android, iOS and tvOS. Not all of them have been tested yet; see [Platforms](#platforms).

## Trying the demo

Open `source/spc_gml/SPC.yyp` and run it. The demo lists every song in `source/spc_gml/datafiles/spc/<game>/`. It shows the level, echo send and waveform of all eight channels, and has a control for everything the extension can do.

Songs are not part of this repository, because they are copyrighted. After cloning, the project still lists the author's songs as Included Files. Builds skip the missing ones with a warning. Remove those entries and add your own `.spc` files.

Android and HTML5 games can't list the files inside them. There the demo reads the names from the included file `spc_songs.txt`, so update that too.

## Adding it to your game

1. In the demo project, choose **Tools > Create Local Package** and select the extension `SPC`, the script `SPC_Functions` and the object `obj_spc_player`.
2. In your game, choose **Tools > Import Local Package** and import everything.
3. Add your `.spc` files as Included Files and call `spc_play()`. Don't use spaces in folder names: finished macOS builds can't find files in such folders.

You don't need to place `obj_spc_player` in a room. It is created when the first song plays, and it is persistent. If your game calls `instance_deactivate_all()`, call `instance_activate_object(obj_spc_player)` afterwards, otherwise the music breaks off and continues when the object is active again.

## Cheat sheet

Every function and constant. `[ ]` marks optional arguments with their defaults, and `->` what a function returns. The [Functions](#functions) section has the details.

```gml
// ---- Playing ----
spc_play(source, [position = 0], [gain = 1], [loop = true])  // -> true, or false if it can't be played
                                     // source: file name, or buffer with a whole .spc file
                                     // position: ticks, or spc_find_position(...)
                                     // gain: 0 to 16, for this song only; 1 = unchanged, 2 = twice the amplitude
                                     // loop: false = fade out at the length in the file's tags
spc_stop()
spc_pause()
spc_resume()
spc_is_playing()                     // -> bool; also true while paused or still preparing
spc_is_paused()                      // -> bool

// ---- Position ----
spc_get_position([in_seconds = false])  // -> ticks since the song's beginning, or seconds if true
                                     // keeps counting when the song repeats
spc_get_start_position()             // -> ticks: where the song started; 0 until it can be heard
spc_find_position(SPC_LOOP_POINT)    // -> position for spc_play(): the loop point, skipping the intro
spc_find_position(channel, [note = 1])  // -> position for spc_play(): the channel's 1st, 2nd, ... note

// ---- Sound (kept for later songs) ----
spc_set_volume(percent, [fade_ms = 20])  // 0 to 100
spc_get_volume()                     // -> 0 to 100
spc_set_gain(db)                     // -60 to 24 decibels; 0 = unchanged
spc_get_gain()                       // -> decibels
spc_set_normalize(enabled, [target_lufs = -18])  // make all songs equally loud; target -40 to -8
spc_get_normalize()                  // -> bool
spc_get_normalize_gain()             // -> decibels it gives the current song
spc_set_echo(percent)                // echo mix: 0 = none, 100 = as composed
spc_get_echo()                       // -> 0 to 100

// ---- Echo unit (kept for later songs; undefined = as the song wants) ----
// value: -128 to 127, or $00 to $FF, or text such as "$C0". Setters -> false if it makes no sense
spc_set_echo_volume(left, [right = left])
spc_set_echo_volume_left(value)
spc_set_echo_volume_right(value)
spc_set_echo_feedback(value)
spc_set_echo_delay(value)            // 0 to 15, in steps of 16 ms
spc_set_echo_fir(values)             // array of 8 values
spc_set_echo_fir_tap(tap, value)     // tap: 0 to 7
spc_get_echo_settings()              // -> { volume_left, volume_right, feedback, delay, fir }
spc_reset_echo()                     // give all of these, and channel echo, back to the song
spc_parse_byte(text)                 // "$C0", "0xC0" or "-64" -> number, or undefined

// ---- Channels (0 to 7) ----
spc_set_channel_mute(channel, muted)     // kept for later songs
spc_get_channel_mute(channel)            // -> bool
spc_set_channel_echo(channel, enabled)   // kept for later songs; undefined = as the song wants
spc_get_channel_echo(channel)            // -> bool

// ---- Visualizers ----
spc_get_channel_state(channel)       // -> { left, right, echo_left, echo_right, envelope, pitch, rate, sample }
spc_get_channel_scope(channel)       // -> waveform: SPC_SCOPE_POINTS values, -1 to 1
spc_get_echo_state()                 // -> { left, right }
spc_get_echo_scope()                 // -> waveform, as above

// ---- Other ----
spc_restore_song()                   // undo changes to echo, channels and spc_set_gain(); keep playing
spc_get_info(source)                 // -> { title, game, artist, dumper, comment, length, fade } or undefined
```

| Constant | Value | Use |
|---|---|---|
| `SPC_LOOP_POINT` | -1 | For `spc_find_position()`. |
| `SPC_TICKS_PER_SECOND` | 64000 | Converts: `ticks = seconds * SPC_TICKS_PER_SECOND`. |
| `SPC_CHANNELS` | 8 | Number of channels, for loops. |
| `SPC_SCOPE_POINTS` | 64 | Length of the waveform arrays. |
| `SPC_SAMPLE_RATE` | 32000 | Samples per second the SNES produces. |
| `SPC_BUFFER_COUNT` | 6 | Can be edited: more survives longer freezes, fewer reacts faster. See [Good to know](#good-to-know). |

`SPC_BUFFER_FRAMES`, `SPC_BUFFER_SETS`, `SPC_AUDIO_BYTES` and `SPC_MONITOR_BYTES` are internal. Don't change them.

Common recipes:

```gml
// Save your place and come back to it later
place = spc_get_position();
spc_play(song, place);

// Act when a song that doesn't loop is over
spc_play("spc/my_game/fanfare.spc", 0, 1, false);
if (!spc_is_playing()) room_goto_next();   // in a Step event

// Fade out over a second
spc_set_volume(0, 1000);
```

## Functions

| Function | What it does |
|---|---|
| `spc_play(source, [position], [gain], [loop])` | Plays a song, replacing the current one. `source` is a file name or a buffer containing a whole `.spc` file. `position` is where to [start](#starting-later-in-a-song), 0 by default. `gain` makes only this song louder or quieter: 1 is unchanged, 2 is twice the amplitude, up to 16. With `loop` set to `false`, the song fades out and stops at the length in its tags. Returns `false` if the file can't be played. |
| `spc_stop()` | Stops the song. |
| `spc_pause()`, `spc_resume()` | Pauses, and continues from the same place. |
| `spc_is_playing()`, `spc_is_paused()` | `spc_is_playing()` stays `true` while paused. |
| `spc_set_volume(percent, [fade_ms])`, `spc_get_volume()` | 0 to 100. `fade_ms` makes the change gradual. |
| `spc_set_echo(percent)`, `spc_get_echo()` | Scales the echo, 0 to 100. Has no effect on songs that don't use the SNES's echo. |
| `spc_set_gain(db)`, `spc_get_gain()` | -60 to +24 decibels. 0 leaves songs as they are. Peaks that would clip are limited. |
| `spc_set_normalize(enabled, [target_lufs])`, `spc_get_normalize()` | Plays all songs equally loud. The target is -40 to -8 LUFS, and -18 by default. |
| `spc_get_normalize_gain()` | The decibels that normalizing gives the current song. |
| `spc_restore_song()` | Undoes every change to how the song sounds: echo settings, channel echo, muted channels, `spc_set_echo()` and `spc_set_gain()`. Volume, normalizing, the gain given to `spc_play()` and the position stay as they are. |
| `spc_get_position([in_seconds])` | Where in the song you are, counted from its beginning: in ticks, which you can give to `spc_play()`, or in seconds with `spc_get_position(true)`. Keeps counting when the song repeats. |
| `spc_get_info(source)` | A struct with `title`, `game`, `artist`, `dumper`, `comment`, `length` and `fade` (in seconds), or `undefined` if it isn't an SPC. Doesn't affect the current song. |

### Starting later in a song

The `position` you give to `spc_play()` is one of these:

| Position | Where the song starts |
|---|---|
| A number | At this tick. A tick is 1/64000 of a second, so 1.5 seconds is `1.5 * SPC_TICKS_PER_SECOND`. |
| `spc_find_position(SPC_LOOP_POINT)` | Where the song goes back to when it repeats, which skips the intro. |
| `spc_find_position(channel, note)` | On a note of a channel. Channels are 0 to 7. Notes count from 1, so `spc_find_position(4, 6)` is the 6th note of channel 4. |

The song sounds exactly as it would if it had played until there, including notes and echo that are still ringing.

- **It takes a moment.** The song has to be played through in the background, much faster than it sounds. On an Apple silicon Mac, finding a loop point takes about half a second, or a second for long songs. In a browser it takes one to several seconds. The game keeps running meanwhile.
- **Later positions take longer.** `spc_get_position()` keeps counting while a song repeats, so returning to a place an hour in means playing through that hour (roughly half a minute of waiting).
- **The second time is quicker,** because places are remembered until the game closes. To never search at all, print `spc_get_start_position()` once the song can be heard, and give that number to `spc_play()` in the finished game.
- **If there is no such place,** because the song doesn't loop or has fewer notes, it plays from the beginning and a debug message says so. `spc_get_start_position()` is then 0.
- **Loop points are detected,** because SPC files don't contain them: the extension watches the song until it reads the same notes again. In a test with 121 songs from four games this found a loop in the 80 that have one. A music program that works very differently might defeat it.

### Echo unit

These functions take single settings of the SNES's echo unit over from the song. They work mid-song. The song can't change a setting you have set until you pass `undefined`, which gives that setting back. They return `false` and change nothing if a value makes no sense.

| Function | Values |
|---|---|
| `spc_set_echo_volume(left, [right])` | -128 to 127. `right` is the same as `left` if you leave it out. Negative values invert the wave. |
| `spc_set_echo_volume_left(value)`, `spc_set_echo_volume_right(value)` | -128 to 127. |
| `spc_set_echo_feedback(value)` | -128 to 127. How much of the echo repeats. Extreme values build up to a howl. |
| `spc_set_echo_delay(value)` | 0 to 15, in steps of 16 ms. |
| `spc_set_echo_fir(values)` | An array of eight values from -128 to 127: the filter each repeat passes through. `[127, 0, 0, 0, 0, 0, 0, 0]` is no filtering, and all zeros is no echo. |
| `spc_set_echo_fir_tap(tap, value)` | One of the eight filter values. `tap` is 0 to 7. |
| `spc_set_channel_echo(channel, enabled)`, `spc_get_channel_echo(channel)` | Whether a channel (0 to 7) is sent to the echo. |
| `spc_reset_echo()` | Gives everything above back to the song. |
| `spc_get_echo_settings()` | A struct with the settings in effect now: `volume_left`, `volume_right`, `feedback`, `delay` and `fir`. |

You can write values signed (`-64`) or as unsigned hex (`$C0`), and both mean the same. Text works as well: `"-64"`, `"$C0"` or `"0xC0"`. Use `spc_parse_byte(text)` to check what a player typed.

A song that has no echo of its own needs all of them: volume, delay, filter, and at least one channel switched on. See `echo_preset` in the demo's `obj_spc_demo`.

### Channels

| Function | What it does |
|---|---|
| `spc_set_channel_mute(channel, muted)`, `spc_get_channel_mute(channel)` | Silences one of the channels, 0 to 7. |
| `spc_get_channel_state(channel)` | For visualizers: a struct with `left`, `right`, `echo_left`, `echo_right` (peak levels, 0 to 1), `envelope` (0 to 1), `pitch` (the SNES's pitch register, `$0000` to `$3FFF`; `$1000` is normal speed), `rate` (the same as a factor, 1 is normal speed) and `sample` (its number). |
| `spc_get_channel_scope(channel)` | The current waveform: an array of `SPC_SCOPE_POINTS` values from -1 to 1. |
| `spc_get_echo_state()`, `spc_get_echo_scope()` | The same for the echo: `left` and `right` levels, and the waveform. |

Volume, echo, muted channels, gain and normalizing keep their settings from song to song. They are applied in this order: echo, normalizing and gain, limiter, volume.

### Good to know

- **Delay:** volume, pause and stop are immediate. Echo, mute, gain and normalizing are heard about 0.1 seconds after you change them, because that much sound is prepared in advance. Lower `SPC_BUFFER_COUNT` in `SPC_Functions` to shorten this. Raise it if the music has gaps when your game freezes briefly, for example while loading a room.
- **Normalizing** measures up to the first 30 seconds of a song in the background. The first time a song is played this delays its start a little (about a quarter of a second on an Apple silicon Mac). Songs with sharp peaks may end up quieter than the target, because they are never pushed into clipping.
- **Changing the echo is safe for the song.** On a real SNES the echo shares memory with the song, so a longer delay would destroy it. Here your echo gets memory of its own.
- **Restoring is instant and exact.** The song's own settings and echo keep running unheard while yours are active. After `spc_restore_song()` it sounds exactly as if you had never changed anything, however long it has been playing or looping.
- **Normalizing ignores your changes.** It measures the song as composed, without muted channels or changed echo settings.
- **One song plays at a time.**

## Platforms

| Platform | State |
|---|---|
| macOS (Apple silicon and Intel) | Tested in GameMaker, VM and YYC. |
| GX.games | Tested in GameMaker's own runner, in WebKit (Safari's engine). |
| HTML5 | Tested with GameMaker's compiler and open-source HTML5 runner, in WebKit. |
| Linux x64 | The library passes its tests on Linux. Not tried in GameMaker yet. |
| Linux ARM64 | The library passes its tests on Linux. Not tried in GameMaker yet. |
| Windows x64 | Compiled, never run. |
| Linux ARM (32-bit) | Compiled, never run. |
| Android (arm64-v8a, armeabi-v7a, x86_64) | Compiled. The Java and native parts work together in a desktop Java VM. Never run on Android. |
| iOS, tvOS (devices and simulators) | Compiled. The same code works on macOS. Never run on a device. |
| Consoles | Not supported. They need libraries built with each console's private SDK. The C++ code has no dependencies, so licensed developers can compile it themselves. |

If you try one of the untested platforms, please open an issue and say how it went.

On the web:

- Browsers only allow sound after the player has clicked or pressed a key, so start the music after that.
- Normalizing takes about a second to measure a song the first time, because browsers have no background threads for it.
- HTML5 logs "Audio queue has no queued buffers" when a song starts. It is harmless.

## Building the native library

The finished libraries are included, so you only need this if you change the C++ code in `source/spc_native`.

```sh
source/spc_native/build.sh                # everything
source/spc_native/build.sh mac web        # just these
```

The script runs on macOS and lists the targets and what each one needs. On Windows you can use CMake with `source/spc_native/CMakeLists.txt` and copy the resulting `SPC_x64.dll` to `source/spc_gml/extensions/SPC`.

### Tests

Configure CMake with `-DSPC_TESTS=ON` to build these:

- `api_test <song.spc>...` runs the exported functions on real songs.
- `node tests/web_test.js <song.spc>...` does the same for the web version, `SPC.js`. It needs no CMake.
- `cpu_vectors` checks the SPC700 processor core, including the timing of each memory access, against the [SingleStepTests](https://github.com/SingleStepTests/spc700) vectors. Run it with `tests/run_cpu_vectors.py`.

## Licence

[MIT](LICENSE). Songs are not covered.

The emulator was written for this project and contains no code from other players. [spcplay](https://github.com/dgrfactory/spcplay) (GPL-2.0-or-later) and Shay Green's SPC_DSP as shipped in [Furnace](https://github.com/tildearrow/furnace) (LGPL-2.1-or-later) were consulted as references. SPC_DSP was read to learn how the hardware behaves, and its output was compared with this emulator's during development.
