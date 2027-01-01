# GMEXT-SPC

Plays SNES music (`.spc` files) in GameMaker. The extension emulates the SNES sound hardware and feeds the result to GameMaker's own audio engine.

**[Quickstart: every function and constant at a glance](#cheat-sheet)**

**Platforms:** Windows, macOS, Linux, HTML5, GX.games, Android, iOS and tvOS. Not all of them have been tested yet; see [Platforms](#platforms).

## Trying the demo

Open `source/spc_gml/SPC.yyp` and run it. The demo lists every song in `source/spc_gml/datafiles/spc/<game>/music/`. [Below](#getting-songs-and-effects-from-your-own-roms) is how to make them from your own ROMs. It shows the level, echo send and waveform of all eight channels, and has a control for everything the extension can do.

Songs are not part of this repository, because they are copyrighted. After cloning, [make them](#getting-songs-and-effects-from-your-own-roms) **before you open the project**: GameMaker takes files that don't exist off the project's list of Included Files. If that has happened, the same script puts them back. To use other `.spc` files, put them in the same folders and add them as Included Files.

Android and HTML5 games can't list the files inside them. There the demo reads the names from the included file `spc_songs.txt`, so update that too.

### The sound effects demo

`source/spc_sfx_demo/SPC_SFX.yyp` is a separate project that plays sound effects on top of songs. Click a song, then an effect, and choose which channel effects play on. Channels that an effect has taken over are shown in orange. With **Extra**, effects take none. The sliders for pitch, speed and pan change the effect while it plays.

It expects songs in `source/spc_sfx_demo/datafiles/spc/<game>/music/` and effects in `source/spc_sfx_demo/datafiles/spc/<game>/sfx/`. The next section shows how to make them. Android and HTML5 games read the names from `spc_files.txt`.

### The Zdoi sound test

`source/zdoi_sound_test/ZDoI_Sound_Test.yyp` plays every song and sound effect of Zdoi (Dungeons of Infinity) through copies of the game's own sound scripts, so it sounds like the game. While a sound plays you can change everything in the game's table, `sounds.json`: gains, timing, pitch and speed, and the echo of each song with its volume, feedback, delay and filter.

Get the scripts, the table and the `.spc` files from the game first, with GameMaker closed. Run this again when they have changed:

```sh
python3 source/zdoi_sound_test/sync_from_game.py [folder of the game's repository]
```

The folder can be left out if it is `dungeons-of-infinity`, next to this repository.

- Click a song and an effect. **Each second** plays the effect again and again, and **Position** is where it is on the game's screen.
- **Copy echo** and **Paste echo** give a song the echo of another one. **Own** gives a setting back to the song.
- Blue settings are the song's own, orange ones are yours. **C** switches between the table as it was saved and your version.
- **Save** writes only the entries you changed, straight into the game's `sounds.json`. The game uses them the next time it is built.
- Muted channels and the music and SFX volumes are only for listening, and are not saved.

## Getting songs and effects from your own ROMs

`tools/dump_spc.py` makes `.spc` files of all the music and sound effects in a game, straight from a ROM that you own. It needs Python 3.8 or newer and nothing else. No game data comes with it.

Put your ROMs (`.sfc` or `.smc`) in the `tools` folder and run:

```sh
python3 tools/dump_spc.py
```

It recognizes them by their CRC32, whatever they are called, and ignores all other ROMs. It also looks in the folder you run it from. To use a ROM from elsewhere, or another version of a game, name it: `python3 tools/dump_spc.py "SimCity (USA).sfc"`.

This fills all three projects at once. Close GameMaker first. Each project gets the files that it needs, according to `spc_songs.txt`, `spc_files.txt` or `sounds.json`, and has them put back on its list of Included Files if GameMaker took them off:

| Project | Gets |
|---|---|
| Music demo | all songs |
| Sound effects demo | all songs and effects |
| Zdoi sound test | what the game uses |

At the end it says which games each project still lacks, and which files are there that the project doesn't need. Files with the capitals and spaces that earlier versions of the script used are renamed. `.spc` files are not in Git, so run it once more after pulling a change of names. To fill the game itself too, add `--also ../dungeons-of-infinity`. To get every file in a folder of your own instead, add `-o folder`.

| Game | Songs | Effects | Tried with | CRC32 |
|---|---|---|---|---|
| The Legend of Zelda: A Link to the Past | 33 | 154 | USA, Japan 1.0 | `777AAC2F`, `3322EFFC` |
| Kirby Super Star | 65 | 246 | USA | `89D0F7DC` |
| Pilotwings | 21 | 36 | USA | `266C44ED` |
| SimCity | 19 | 52 | USA | `8AEDD3A1` |
| Super Mario All-Stars | 76 | 142 | USA | `925637C7` |
| Super Mario World | 40 | 93 | USA | `B19ED489` |
| Super Metroid | 39 | 220 | Japan/USA | `D63ED5F8` |
| Teenage Mutant Ninja Turtles IV: Turtles in Time | 35 | 120 | USA | `5940BD99` |

- `--only music` or `--only sfx` dumps just one kind.
- Files are named after the number the game itself uses, in hex, and the title: `zelda3/music/02_hyrule_field.spc`. Names are the same in every project, always lowercase and without spaces. In names such as `2-0a`, the first digit is the port of the sound chip that the game sends the number to. Songs of games that load them in sets have the set in front, as in `2-0e_p_switch` or `smb3-10_airship`. The files are tagged with title and game, but not with a length, so `spc_play()` never fades them out.
- Numbers that make no sound are skipped and listed.
- Other games need to be added to `tools/games.py`: where the game keeps its sound data, and how its sound program is told to play something.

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

// ---- Sound effects ----
spc_sfx_play(source, [channel = SPC_SFX_OWN_CHANNEL], [gain = 1], [pitch = 1], [pan = 0], [speed = 1],
             [delay = 0], [length = 0], [repeat_after = 0], [echo = SPC_SFX_ECHO_AS_MADE])
                                     // -> number of the effect, or 0 if it can't be played
                                     // channel: 0 to 7; effects that need several also take the ones after it
                                     // or SPC_SFX_FREE_CHANNEL: channels no other effect is on
                                     // or SPC_SFX_EXTRA_CHANNEL: beside the song, which keeps all of its channels
                                     // delay, length, repeat_after: seconds, 0 = none
spc_sfx_set_pitch(effect, pitch)     // 1/16 to 16: 2 = an octave higher, same speed. Setters -> false if the effect is over
spc_sfx_set_pan(effect, pan)         // -1 to 1: moves it left or right of where it was made to be
spc_sfx_set_speed(effect, speed)     // 0.25 to 4: 2 = twice as fast, same pitch
spc_sfx_set_gain(effect, gain, [seconds = 0]) // 0 to 16, as in spc_sfx_play(). seconds: how long the change takes
spc_sfx_set_echo(effect, echo)       // SPC_SFX_ECHO_AS_MADE, _AS_SONG, _ON or _OFF
spc_sfx_set_repeat(effect, seconds)  // as repeat_after. 0 = stop repeating and play to the end
spc_sfx_pause(effect)
spc_sfx_resume(effect)
spc_sfx_stop([effect])               // one effect, or all
spc_sfx_is_playing([effect])         // -> bool; one effect, or any
spc_set_buffers(count)               // only for old browsers: 2 to SPC_BUFFER_COUNT_MAX, 16 ms each: fewer = effects start sooner
spc_get_buffers()                    // -> count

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
spc_set_song_gain(gain)              // changes the gain given to spc_play(); effects stay as they are
spc_get_song_gain()                  // -> 0 to 16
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
spc_get_channel_state(channel)       // -> { left, right, echo_left, echo_right, envelope, pitch, rate, sample, effect }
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
| `SPC_SFX_OWN_CHANNEL` | -1 | For `spc_sfx_play()`: the channels the effect was made for. |
| `SPC_SFX_FREE_CHANNEL` | -2 | For `spc_sfx_play()`: each voice takes the last channel that no other effect is on, or that of the oldest effect if there is none. Many effects of a game were made for the same channel, so use this to hear several at once. |
| `SPC_SFX_EXTRA_CHANNEL` | -3 | For `spc_sfx_play()`: the same as `SPC_SFX_FREE_CHANNEL`, but on eight more channels that only effects have. The song is never cut off, which no real SNES can do. See [below](#effects-that-dont-interrupt-the-song). |
| `SPC_SFX_ECHO_AS_MADE`, `SPC_SFX_ECHO_AS_SONG`, `SPC_SFX_ECHO_ON`, `SPC_SFX_ECHO_OFF` | 0 to 3 | For the echo of effects. See [below](#timing-and-echo-of-an-effect). |
| `SPC_BUFFER_COUNT` | 6 | Where `spc_set_buffers()` starts out. Can be edited: more survives longer freezes, fewer reacts faster. See [Good to know](#good-to-know). |
| `SPC_BUFFER_COUNT_MAX` | 16 | The most that `spc_set_buffers()` takes. |

`SPC_BUFFER_FRAMES`, `SPC_BUFFER_SETS`, `SPC_AUDIO_BYTES` and `SPC_MONITOR_BYTES` are internal. Don't change them.

Common recipes:

```gml
// Save your place and come back to it later
place = spc_get_position();
spc_play(song, place);

// Act when a song that doesn't loop is over
spc_play("spc/my_game/fanfare.spc", 0, 1, false);
if (!spc_is_playing()) room_goto_next();   // in a Step event

// A jump sound that takes over channel 7, from memory so that it starts at once
jump = buffer_load("spc/my_game/jump.spc");   // once
spc_sfx_play(jump, 6);                        // every time

// The same a fourth higher, on the right
spc_sfx_play(jump, 6, 1, power(2, 5 / 12), 0.8);

// A door: a click, and a tenth of a second later the hinge, a little lower
spc_sfx_play(click, SPC_SFX_FREE_CHANNEL);
spc_sfx_play(hinge, SPC_SFX_FREE_CHANNEL, 1, 0.9, 0, 1, 0.1);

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
| `spc_set_song_gain(gain)`, `spc_get_song_gain()` | Changes the gain that was given to `spc_play()`, while the song plays. Effects keep their loudness, but their echo gets quieter with the song. For a fade, call it every step. |
| `spc_set_normalize(enabled, [target_lufs])`, `spc_get_normalize()` | Plays all songs equally loud. The target is -40 to -8 LUFS, and -18 by default. |
| `spc_get_normalize_gain()` | The decibels that normalizing gives the current song. |
| `spc_restore_song()` | Undoes every change to how the song sounds: echo settings, channel echo, muted channels, `spc_set_echo()` and `spc_set_gain()`. Volume, normalizing, the gain given to `spc_play()` and the position stay as they are. |
| `spc_get_position([in_seconds])` | Where in the song you are, counted from its beginning: in ticks, which you can give to `spc_play()`, or in seconds with `spc_get_position(true)`. Keeps counting when the song repeats. |
| `spc_get_info(source)` | A struct with `title`, `game`, `artist`, `dumper`, `comment`, `length` and `fade` (in seconds), or `undefined` if it isn't an SPC. Doesn't affect the current song. |

### Sound effects

An effect is an `.spc` file like any other. It plays on some of the eight channels, and the song's notes there are silent until it is over, as in SNES games.

| Function | What it does |
|---|---|
| `spc_sfx_play(source, [channel], [gain], [pitch], [pan], [speed], [delay], [length], [repeat_after], [echo])` | Plays an effect, on top of the song if there is one. `source` is a file name or a buffer containing a whole `.spc` file. `channel` is 0 to 7. An effect that needs several channels also takes the ones after it, and continues at 0 after 7. Without `channel` it plays on the channels it was made for. `gain` works as in `spc_play()`, and `pitch`, `pan` and `speed` as in the functions below. The last four are explained [below](#timing-and-echo-of-an-effect). Up to 16 effects play at once; one more ends the oldest. Returns a number for the functions below, or 0 if the file can't be played. |
| `spc_sfx_set_pitch(effect, pitch)` | Plays the effect higher or lower at the same speed. 1 is unchanged, 2 an octave higher, 0.5 an octave lower; from 1/16 to 16. For semitones, use `power(2, semitones / 12)`. Noise changes too. The SNES can't play samples faster than 4 times their own rate, so notes that would have to be higher stay there. |
| `spc_sfx_set_pan(effect, pan)` | Moves the effect to the left (down to -1) or right (up to 1) of where it was made to be. 0 is unchanged, and -1 takes what is in the middle to the far left. Channels stop at the edges, so they never come out on the other side, and stay about as loud as they were. *A Link to the Past* pans its effects by about 0.865. |
| `spc_sfx_set_speed(effect, speed)` | Plays the effect faster or slower at the same pitch, from 0.25 to 4. Pitch and speed with the same factor sound like a tape at another speed. |
| `spc_sfx_set_gain(effect, gain, [seconds])` | Makes the effect louder or quieter, from 0 to 16. For a fade, give the `seconds` it should take. |
| `spc_sfx_set_echo(effect, echo)` | Chooses whether the effect goes to the echo, as [explained below](#timing-and-echo-of-an-effect). |
| `spc_sfx_set_repeat(effect, seconds)` | Changes `repeat_after` while the effect plays. With 0 it doesn't start over again and plays to its end, which often sounds better than stopping it. |
| `spc_sfx_pause(effect)`, `spc_sfx_resume(effect)` | Pauses one effect and continues it from the same place. Meanwhile the song is heard on its channels, and it still counts as playing. |
| `spc_sfx_stop([effect])` | Stops an effect, or all of them. Engines, rain and the like never end by themselves. |
| `spc_sfx_is_playing([effect])` | Whether an effect is playing, or any at all. An effect counts as over after a second of silence, because it might only be pausing. |

#### Timing and echo of an effect

These are given to `spc_sfx_play()`. Times are in seconds and exact to the sample, whatever the frame rate of the game.

| Argument | What it does |
|---|---|
| `delay` | Waits before the effect starts. To play several effects as a sequence, start them all at once with different delays. An effect that is waiting counts as playing, and pausing it also stops the wait. |
| `length` | Ends the effect after this time, which includes the delay. An effect that is silent earlier still counts as playing until then. |
| `repeat_after` | Starts the effect over each time this has passed, until it is stopped or its `length` is over. At least 0.02. |
| `echo` | `SPC_SFX_ECHO_AS_MADE`: the effect goes to the echo if it was made to. `SPC_SFX_ECHO_AS_SONG`: if the song's notes on the same channel do, as in many SNES games. `SPC_SFX_ECHO_ON`: always. `SPC_SFX_ECHO_OFF`: never. The echo itself is always the song's, so without one there is nothing to hear. |

An effect whose gain is 0 plays on without taking a channel from the song.
| `spc_set_buffers(count)`, `spc_get_buffers()` | How much sound is prepared in advance where GameMaker plays it, in steps of 16 ms. It changes nothing where the extension [plays the sound itself](#good-to-know). It decides how soon an effect is heard: with the usual 6, about 0.1 seconds after the call. The sound effects demo uses 4. It changes the next time playing starts after silence. |

- **The song keeps its place.** It continues unheard on the channels an effect has taken, and is heard there again from its next note on, not in the middle of one.
- **The echo is as limited as on a real SNES.** Songs and effects share its 16 bits, and too many loud effects overflow it, which cracks. Lower the gain of the effects if that happens.
- **Effects can come from any game,** not just the one the song is from. They use the song's echo, if they were made to be echoed.
- **Up to eight at once.** Where two want the same channel, the newer one gets it. A ninth effect ends the oldest.
- **Keep a channel free** for effects with `spc_set_channel_mute()`: muting silences only the song.
- **Volume and `spc_set_gain()` apply to effects too.** The gain given to `spc_play()` and normalizing don't, so effects are equally loud over every song.
- **`spc_stop()` and `spc_play()` let effects finish.** While one is playing, the old song stops about 0.1 seconds late. `spc_pause()` pauses effects as well.

#### Effects that don't interrupt the song

A song and its effects share eight channels on a real SNES, so every effect silences some of the song's notes. With `SPC_SFX_EXTRA_CHANNEL` effects play on eight channels of their own instead:

```gml
spc_sfx_play(jump, SPC_SFX_EXTRA_CHANNEL);
```

- Apart from that, an effect sounds the same as with `SPC_SFX_FREE_CHANNEL`. It uses the song's echo, and with `SPC_SFX_ECHO_AS_SONG` each extra channel does what the song's channel in its place does.
- When more than eight voices play there, the oldest effect loses its channel.
- You choose this for each effect, so both kinds can play at once.
- `spc_get_channel_state()` describes the song's channels only, so these effects don't show up there.
- More is heard at once, so the limiter is more likely to turn loud moments down.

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
| `spc_get_channel_state(channel)` | For visualizers: a struct with `left`, `right`, `echo_left`, `echo_right` (peak levels, 0 to 1), `envelope` (0 to 1), `pitch` (the SNES's pitch register, `$0000` to `$3FFF`; `$1000` is normal speed), `rate` (the same as a factor, 1 is normal speed) `sample` (its number) and `effect` (the sound effect on the channel, as returned by `spc_sfx_play()`, or 0). |
| `spc_get_channel_scope(channel)` | The current waveform: an array of `SPC_SCOPE_POINTS` values from -1 to 1. |
| `spc_get_echo_state()`, `spc_get_echo_scope()` | The same for the echo: `left` and `right` levels, and the waveform. |

Volume, echo, muted channels, gain and normalizing keep their settings from song to song. They are applied in this order: echo, normalizing and gain, limiter, volume.

### Good to know

- **Sound goes on while your game is busy.** The extension plays the sound itself, on a thread of its own, so freezes such as loading a room don't interrupt it, and everything you change is heard within a few hundredths of a second. This sound doesn't go through GameMaker's audio engine: `audio_master_gain()`, `audio_stop_all()` and the like don't affect it, so use the `spc_` functions. On Android, iOS and tvOS it falls silent while the player is in another app, and then goes on. Browsers do the same with hidden tabs.
- **Where that isn't possible,** GameMaker plays the sound, and it has to be kept supplied. That happens on web pages that are not served over HTTPS (or from `localhost`), in old browsers, and if no sound output can be opened. Volume, pause and stop are immediate. Echo, mute, gain and normalizing are heard about 0.1 seconds after you change them, because that much sound is prepared in advance. Lower this with `spc_set_buffers()`, or for good with `SPC_BUFFER_COUNT` in `SPC_Functions`. Raise it if the music has gaps when your game freezes briefly.
- **Replacing an effect:** if you stop an effect and start another one with `SPC_SFX_FREE_CHANNEL`, the new one gets the old one's channel, so no further one is taken from the song.
- **Normalizing** measures up to the first 30 seconds of a song in the background. The first time a song is played this delays its start a little (about a quarter of a second on an Apple silicon Mac). Songs with sharp peaks may end up quieter than the target, because they are never pushed into clipping.
- **Changing the echo is safe for the song.** On a real SNES the echo shares memory with the song, so a longer delay would destroy it. Here your echo gets memory of its own.
- **Restoring is instant and exact.** The song's own settings and echo keep running unheard while yours are active. After `spc_restore_song()` it sounds exactly as if you had never changed anything, however long it has been playing or looping.
- **Normalizing ignores your changes.** It measures the song as composed, without muted channels or changed echo settings.
- **One song plays at a time,** with up to eight [sound effects](#sound-effects) on top.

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
| Consoles | Not supported. They need libraries built with each console's private SDK. Without the sound output, the C++ code has no dependencies, so licensed developers can compile it themselves. |

The extension's own sound output, on its own thread, has been tested on macOS with `output_test`, but not in GameMaker yet. On GX.games it has been tested in GameMaker's runner in WebKit, with `spc_play()`, effects, pausing and a frozen game. HTML5 uses the same code, but has not been tried with it. On all other platforms it is only compiled.

Sound effects, and the changes to playback that came with them, have been tested in GameMaker on macOS (VM) only. On the web, the library passes its tests.

If you try one of the untested platforms, please open an issue and say how it went.

On the web:

- Browsers only allow sound after the player has clicked or pressed a key, so start the music after that.
- Normalizing takes about half a second to measure a song the first time, or a second where GameMaker plays the sound.
- Where GameMaker plays the sound, HTML5 logs "Audio queue has no queued buffers" when a song starts. It is harmless.

## Building the native library

The finished libraries are included, so you only need this if you change the C++ code in `source/spc_native`.

```sh
source/spc_native/build.sh                # everything
source/spc_native/build.sh mac web        # just these
```

At the end it copies the extension, `SPC_Functions` and `obj_spc_player` from `source/spc_gml` to `source/spc_sfx_demo` and `source/zdoi_sound_test`. If you change one of those yourself, run `source/spc_native/build.sh copy`.

The script runs on macOS and lists the targets and what each one needs. On Windows you can use CMake with `source/spc_native/CMakeLists.txt` and copy the resulting `SPC_x64.dll` to `source/spc_gml/extensions/SPC`.

### Tests

Configure CMake with `-DSPC_TESTS=ON` to build these:

- `api_test <song.spc>...` runs the exported functions on real songs.
- `sfx_test <song.spc> <effect.spc>...` plays sound effects over a song, on every channel.
- `output_test <song.spc> <effect.spc>` checks that sound goes on by itself while nothing else runs. It needs a sound output, but is silent.
- `node tests/web_test.js <song.spc>...` does the same for the web version, `SPC.js`. It needs no CMake.
- `node tests/web_output_test.js <song.spc> <effect.spc>` checks the sound output of `SPC.js`, with one of Node's threads in place of the browser's audio thread.
- `cpu_vectors` checks the SPC700 processor core, including the timing of each memory access, against the [SingleStepTests](https://github.com/SingleStepTests/spc700) vectors. Run it with `tests/run_cpu_vectors.py`.

## Licence

[MIT](LICENSE). Songs are not covered.

The sound output uses [miniaudio](https://miniaud.io) by David Reid, which is in the public domain, or [MIT No Attribution](source/spc_native/third_party/miniaudio/LICENSE) if you prefer.

The emulator was written for this project and contains no code from other players. [spcplay](https://github.com/dgrfactory/spcplay) (GPL-2.0-or-later) and Shay Green's SPC_DSP as shipped in [Furnace](https://github.com/tildearrow/furnace) (LGPL-2.1-or-later) were consulted as references. SPC_DSP was read to learn how the hardware behaves, and its output was compared with this emulator's during development.
