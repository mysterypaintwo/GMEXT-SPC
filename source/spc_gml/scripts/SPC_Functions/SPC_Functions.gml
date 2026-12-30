// SPDX-License-Identifier: MIT
// Copyright (c) 2026 mysterypaint
//
// SPC player for GameMaker. The extension emulates the SNES sound hardware and
// writes samples into buffers; GameMaker's own audio engine plays them through
// an audio queue. obj_spc_player keeps the queue topped up, and is created for
// you the first time a song is played.

// Sound is prepared this far ahead: 6 buffers x 512 samples / 32000 Hz = 96 ms.
// More buffers survive longer frame hitches; fewer make echo, mute, normalize
// and gain changes respond faster. (Volume, pause and stop are immediate.)
#macro SPC_BUFFER_COUNT 6
#macro SPC_BUFFER_FRAMES 512
#macro SPC_SAMPLE_RATE 32000
#macro SPC_BUFFER_SETS 4
#macro SPC_AUDIO_BYTES (SPC_BUFFER_FRAMES * 8) // room for more frames: browsers play at a higher rate
#macro SPC_MONITOR_BYTES 2568
#macro SPC_CHANNELS 8
#macro SPC_SCOPE_POINTS 64
#macro SPC_TICKS_PER_SECOND 64000 // positions in a song are counted in these
#macro SPC_LOOP_POINT -1          // for spc_find_position()

global.__spc = {
    volume: 100,
    echo: 100,
    gain: 0,
    song_gain: 1,           // given to spc_play()
    normalize: false,
    target_lufs: -18,
    playing: false,
    paused: false,
    ending: false,          // the last of the song has been queued
    queue: -1,              // -1 while playing: the song is still being prepared
    start_tick: 0,          // where the song started
    voice: -1,
    // Buffers are reused for every song. GameMaker also reuses queue ids, so an
    // event from the previous queue can arrive looking like it is from the new
    // one. Consecutive queues use different buffers to tell them apart.
    sets: [],               // SPC_BUFFER_SETS arrays of SPC_BUFFER_COUNT buffers
    set: 0,                 // the one in use
    head: 0,                // the buffer in the set that is being heard
    in_flight: 0,           // buffers queued and not yet heard
    muted: array_create(8, false),
    frames_heard: 0,
    // 0, or in web browsers the rate to play at. There the extension can't reach
    // GameMaker's memory, so files and sound go back and forth as base64 text.
    // Unknown until the first file is opened: extensions can't be called yet here.
    web_rate: undefined,
    silent_steps: 0,        // web only: how long nothing has been playing
};

/// @desc Plays an SPC song, replacing any current one.
/// Starting later in the song takes a moment, because it has to be worked out in the background what it sounds like there.
/// @param {String|Id.Buffer} source  File name, or a buffer holding a whole .spc file
/// @param {Real|Struct} [position]  Where to start: a number of ticks (SPC_TICKS_PER_SECOND make a second), or what spc_find_position() returns
/// @param {Real} [gain]  Makes only this song louder or quieter: 1 is unchanged, 2 is twice the amplitude, up to 16. Comes on top of spc_set_gain() and normalizing
/// @param {Bool} [loop]  true: play forever. false: fade out and stop at the length in the file's tags (forever if it has none)
/// @returns {Bool} false if the file is missing or is not an SPC; nothing plays in that case
function spc_play(_source, _position = 0, _gain = 1, _loop = true)
{
    spc_stop();

    var _is_file = is_string(_source);
    if (_is_file && !file_exists(_source)) return false;
    var _data = _is_file ? buffer_load(_source) : _source;
    if (!buffer_exists(_data)) return false;

    var _ok = __spc_native_load(__spc_file_argument(_data), buffer_get_size(_data), _loop);
    if (_is_file) buffer_delete(_data);
    if (!_ok) return false;

    global.__spc.song_gain = clamp(_gain, 0, 16);
    __spc_apply_gain();
    if (is_struct(_position)) __spc_native_start_at(_position.kind, _position.channel, _position.note);
    else if (_position == SPC_LOOP_POINT) __spc_native_start_at(1, 0, 0);
    else if (_position > 0) __spc_native_start_at(0, _position, 0);

    if (instance_number(obj_spc_player) == 0)
    {
        instance_activate_object(obj_spc_player);
        if (instance_number(obj_spc_player) == 0) instance_create_depth(0, 0, 0, obj_spc_player);
    }

    with (global.__spc)
    {
        playing = true;
        paused = false;
        ending = false;
        frames_heard = 0;
        start_tick = 0;
    }
    __spc_start_when_ready();
    return true;
}

/// @desc Describes a place in a song, for spc_play() to start from. It works for any song: spc_play() finds out where that place is.
///   spc_play(song, spc_find_position(SPC_LOOP_POINT)) skips the intro
///   spc_play(song, spc_find_position(4, 6)) starts on the 6th note of channel 4
/// If the song has no such place, because it doesn't loop or has fewer notes, it plays from the beginning.
/// @param {Real} channel  0 to 7, or SPC_LOOP_POINT for the place the song goes back to when it repeats
/// @param {Real} [note]  1 for the channel's first note, 2 for the second, and so on
/// @returns {Struct}
function spc_find_position(_channel, _note = 1)
{
    if (_channel == SPC_LOOP_POINT) return { kind: 1, channel: 0, note: 0 };
    return { kind: 2, channel: floor(_channel), note: floor(_note) };
}

/// @desc Where the current song started, in ticks. Pass this number to spc_play() to start there again without a search. 0 until the song can be heard.
/// @returns {Real}
function spc_get_start_position()
{
    return global.__spc.start_tick;
}

/// @desc Stops the song.
function spc_stop()
{
    with (global.__spc)
    {
        if (!playing) return;
        playing = false;
        paused = false;
    }
    __spc_close_queue();
    __spc_native_unload();
}

/// @desc Pauses the song. spc_resume() continues from the same place.
function spc_pause()
{
    with (global.__spc)
    {
        if (!playing || paused) return;
        paused = true;
        if (queue != -1) audio_pause_sound(voice);
    }
}

/// @desc Continues a paused song.
function spc_resume()
{
    with (global.__spc)
    {
        if (!playing || !paused) return;
        paused = false;
        if (queue != -1) audio_resume_sound(voice);
    }
}

/// @desc True from spc_play() until the song stops or ends, including while paused.
/// @returns {Bool}
function spc_is_playing()
{
    return global.__spc.playing;
}

/// @desc True while the song is paused.
/// @returns {Bool}
function spc_is_paused()
{
    return global.__spc.paused;
}

/// @desc Undoes everything you changed about how the song sounds: echo settings, channel echo, muted channels, spc_set_echo() and spc_set_gain(). Volume, normalizing, the gain given to spc_play() and the position in the song stay as they are.
/// The song continues exactly as if it had never been changed, including anything it changed itself in the meantime. This is instant no matter how long it has been playing.
function spc_restore_song()
{
    spc_reset_echo();
    for (var _i = 0; _i < SPC_CHANNELS; _i++) spc_set_channel_mute(_i, false);
    spc_set_echo(100);
    spc_set_gain(0);
}

/// @desc Sets the player's volume. Kept for later songs.
/// @param {Real} percent  0 (silent) to 100 (full)
/// @param {Real} [fade_ms]  Time to glide to the new volume
function spc_set_volume(_percent, _fade_ms = 20)
{
    with (global.__spc)
    {
        volume = clamp(_percent, 0, 100);
        if (queue != -1) audio_sound_gain(voice, volume / 100, _fade_ms);
    }
}

/// @returns {Real} 0 to 100
function spc_get_volume()
{
    return global.__spc.volume;
}

/// @desc Scales the song's echo, whatever its own settings are. Kept for later songs. Has no effect on songs that do not use the SNES's echo.
/// @param {Real} percent  0 (no echo) to 100 (as composed)
function spc_set_echo(_percent)
{
    global.__spc.echo = clamp(_percent, 0, 100);
    __spc_native_set_echo(global.__spc.echo / 100);
}

/// @returns {Real} 0 to 100
function spc_get_echo()
{
    return global.__spc.echo;
}

// ---- Echo settings ----
//
// These take single settings of the SNES's echo unit over from the song. The
// song can no longer change a setting you have set, until you pass undefined to
// give it back. They work mid-song and are kept for later songs.
//
// Values are the SNES's own bytes. Write them signed (-64) or unsigned, which is
// usual in hex ($C0): both mean the same. Strings work too: "-64", "$C0", "0xC0".
// Setters return false, and change nothing, if a value makes no sense.

/// @desc Sets the echo's volume. Negative values invert the wave, which widens the sound.
/// @param {Real|String|Undefined} left  -128 to 127 (or $00 to $FF). undefined: as the song wants
/// @param {Real|String|Undefined} [right]  Same as left if not given
/// @returns {Bool}
function spc_set_echo_volume(_left, _right = _left)
{
    if (!__spc_is_byte(_left) || !__spc_is_byte(_right)) return false;
    spc_set_echo_volume_left(_left);
    return spc_set_echo_volume_right(_right);
}

/// @param {Real|String|Undefined} value  -128 to 127 (or $00 to $FF)
/// @returns {Bool}
function spc_set_echo_volume_left(_value) { return __spc_set_echo_byte(0, _value); }

/// @param {Real|String|Undefined} value  -128 to 127 (or $00 to $FF)
/// @returns {Bool}
function spc_set_echo_volume_right(_value) { return __spc_set_echo_byte(1, _value); }

/// @desc Sets how much of the echo is fed back into itself. Higher values repeat for longer; extreme ones build up to a howl.
/// @param {Real|String|Undefined} value  -128 to 127 (or $00 to $FF)
/// @returns {Bool}
function spc_set_echo_feedback(_value) { return __spc_set_echo_byte(2, _value); }

/// @desc Sets the time between repeats.
/// @param {Real|String|Undefined} value  0 to 15 ($0 to $F), in steps of 16 ms
/// @returns {Bool}
function spc_set_echo_delay(_value)
{
    if (!__spc_is_byte(_value)) return false;
    var _number = is_string(_value) ? spc_parse_byte(_value) : _value;
    if (!is_undefined(_number) && (_number < 0 || _number > 15)) return false;
    return __spc_set_echo_byte(3, _number);
}

/// @desc Sets one of the eight values of the filter that every repeat passes through. All eight at 0 silence the echo; 127 in the first and 0 in the rest leave it unfiltered.
/// @param {Real} tap  0 to 7
/// @param {Real|String|Undefined} value  -128 to 127 (or $00 to $FF)
/// @returns {Bool}
function spc_set_echo_fir_tap(_tap, _value)
{
    if (_tap < 0 || _tap > 7) return false;
    return __spc_set_echo_byte(4 + floor(_tap), _value);
}

/// @desc Sets the whole echo filter.
/// @param {Array|Undefined} values  Eight values, each as for spc_set_echo_fir_tap(). undefined: as the song wants
/// @returns {Bool}
function spc_set_echo_fir(_values)
{
    if (_values == undefined) _values = array_create(8, undefined);
    if (!is_array(_values) || array_length(_values) != 8) return false;
    for (var _i = 0; _i < 8; _i++) if (!__spc_is_byte(_values[_i])) return false;
    for (var _i = 0; _i < 8; _i++) __spc_set_echo_byte(4 + _i, _values[_i]);
    return true;
}

/// @desc Chooses whether a channel is sent to the echo.
/// @param {Real} channel  0 to 7
/// @param {Bool|Undefined} enabled  undefined: as the song wants
/// @returns {Bool}
function spc_set_channel_echo(_channel, _enabled)
{
    if (_channel < 0 || _channel >= SPC_CHANNELS) return false;
    return __spc_set_echo_byte(12 + floor(_channel), _enabled == undefined ? undefined : (_enabled ? 1 : 0));
}

/// @desc True if the channel is sent to the echo at the moment, by the song or by you.
/// @param {Real} channel  0 to 7
/// @returns {Bool}
function spc_get_channel_echo(_channel)
{
    return __spc_native_echo_param(12 + clamp(floor(_channel), 0, 7)) != 0;
}

/// @desc Gives every echo setting back to the song. Does not change spc_set_echo() or muted channels.
function spc_reset_echo()
{
    for (var _i = 0; _i < 20; _i++) __spc_set_echo_byte(_i, undefined);
}

/// @desc The echo settings in effect at the moment, set by the song or by you. Bytes are signed.
/// @returns {Struct} { volume_left, volume_right, feedback, delay, fir }, where fir is an array of 8
function spc_get_echo_settings()
{
    var _fir = array_create(8);
    for (var _i = 0; _i < 8; _i++) _fir[_i] = __spc_signed(__spc_native_echo_param(4 + _i));
    return {
        volume_left: __spc_signed(__spc_native_echo_param(0)),
        volume_right: __spc_signed(__spc_native_echo_param(1)),
        feedback: __spc_signed(__spc_native_echo_param(2)),
        delay: __spc_native_echo_param(3),
        fir: _fir,
    };
}

/// @desc Reads a byte from text: signed decimal ("-64") or unsigned hex ("$C0" or "0xC0").
/// @param {String} text
/// @returns {Real|Undefined} -128 to 255, or undefined if the text is not a byte
function spc_parse_byte(_text)
{
    _text = string_upper(string_replace_all(_text, " ", ""));
    var _digits = "0123456789", _sign = 1;
    if (string_starts_with(_text, "$")) { _digits += "ABCDEF"; _text = string_delete(_text, 1, 1); }
    else if (string_starts_with(_text, "0X")) { _digits += "ABCDEF"; _text = string_delete(_text, 1, 2); }
    else if (string_starts_with(_text, "-")) { _sign = -1; _text = string_delete(_text, 1, 1); }

    var _length = string_length(_text);
    if (_length < 1 || _length > 3) return undefined;
    var _value = 0;
    for (var _i = 1; _i <= _length; _i++)
    {
        var _digit = string_pos(string_char_at(_text, _i), _digits) - 1;
        if (_digit < 0) return undefined;
        _value = _value * string_length(_digits) + _digit;
    }
    _value *= _sign;
    return (_value < -128 || _value > 255) ? undefined : _value;
}

// ---- Channels ----

/// @desc Mutes or unmutes one of the song's eight channels. Kept for later songs. What the channel already sent to the echo fades naturally.
/// @param {Real} channel  0 to 7
/// @param {Bool} muted
function spc_set_channel_mute(_channel, _muted)
{
    if (_channel < 0 || _channel >= SPC_CHANNELS) return;
    _channel = floor(_channel);
    global.__spc.muted[_channel] = bool(_muted);
    __spc_native_set_channel_mute(_channel, _muted);
}

/// @param {Real} channel  0 to 7
/// @returns {Bool}
function spc_get_channel_mute(_channel)
{
    return global.__spc.muted[clamp(floor(_channel), 0, 7)];
}

/// @desc What a channel sounds like right now, for visualizers. All zero when stopped.
/// @param {Real} channel  0 to 7
/// @returns {Struct} { left, right, echo_left, echo_right, envelope, pitch, rate, sample }. left and right are peak levels from 0 to 1, echo_left and echo_right the part sent to the echo; envelope is 0 to 1; pitch is the SNES's pitch register, $0000 to $3FFF, where $1000 plays the sample at 32 kHz; rate is the same as a factor: the sample's playback speed (1 = 32 kHz); sample is its number
function spc_get_channel_state(_channel)
{
    var _at = clamp(floor(_channel), 0, 7) * 8;
    return {
        left: __spc_monitor(_at),
        right: __spc_monitor(_at + 1),
        echo_left: __spc_monitor(_at + 2),
        echo_right: __spc_monitor(_at + 3),
        envelope: __spc_monitor(_at + 4),
        pitch: round(__spc_monitor(_at + 5) * $1000),
        rate: __spc_monitor(_at + 5),
        sample: __spc_monitor(_at + 6),
    };
}

/// @desc The waveform a channel is playing right now.
/// @param {Real} channel  0 to 7
/// @returns {Array<Real>} SPC_SCOPE_POINTS values from -1 to 1, covering 16 ms
function spc_get_channel_scope(_channel)
{
    return __spc_scope(clamp(floor(_channel), 0, 7));
}

/// @desc How loud the echo is right now.
/// @returns {Struct} { left, right }, peak levels from 0 to 1
function spc_get_echo_state()
{
    return { left: __spc_monitor(64), right: __spc_monitor(65) };
}

/// @desc The waveform of the echo right now.
/// @returns {Array<Real>} SPC_SCOPE_POINTS values from -1 to 1, covering 16 ms
function spc_get_echo_scope()
{
    return __spc_scope(8);
}

/// @desc Makes songs louder or quieter than they were made, on top of volume and normalizing. Kept for later songs. Peaks that would clip are limited.
/// @param {Real} db  -60 to +24 decibels. 0 leaves songs as they are; +6 is twice the amplitude
function spc_set_gain(_db)
{
    global.__spc.gain = clamp(_db, -60, 24);
    __spc_apply_gain();
}

/// @returns {Real} Decibels, -60 to 24
function spc_get_gain()
{
    return global.__spc.gain;
}

/// @desc Plays every song equally loud. Kept for later songs, and applies to the current one.
/// The first 30 seconds of a song are measured in the background the first time it is played, which delays its start by a fraction of a second. spc_set_gain() is applied afterwards.
/// @param {Bool} enabled
/// @param {Real} [target_lufs]  Loudness to aim for, -40 to -8. Higher is louder. Songs with sharp peaks may end up quieter, to avoid clipping
function spc_set_normalize(_enabled, _target_lufs = -18)
{
    with (global.__spc)
    {
        normalize = bool(_enabled);
        target_lufs = clamp(_target_lufs, -40, -8);
        __spc_native_set_normalize(normalize, target_lufs);
    }
}

/// @returns {Bool}
function spc_get_normalize()
{
    return global.__spc.normalize;
}

/// @desc The gain that normalizing gives the current song. 0 when off, or not measured yet.
/// @returns {Real} Decibels
function spc_get_normalize_gain()
{
    return __spc_native_normalize_db();
}

/// @desc Where in the current song we are, counted from its beginning. Keeps counting when the song repeats. Advances in steps of 16 ms.
/// @param {Bool} [in_seconds]  false: in ticks, as spc_play() takes them. true: in seconds
/// @returns {Real}
function spc_get_position(_in_seconds = false)
{
    var _seconds = global.__spc.frames_heard / SPC_SAMPLE_RATE;
    return _in_seconds ? _seconds : _seconds * SPC_TICKS_PER_SECOND;
}

/// @desc Reads a song's tags. Does not affect the song that is playing.
/// @param {String|Id.Buffer} source  File name, or a buffer holding a whole .spc file
/// @returns {Struct|Undefined} { title, game, artist, dumper, comment, length, fade }, times in seconds, or undefined if it is not an SPC
function spc_get_info(_source)
{
    var _is_file = is_string(_source);
    if (_is_file && !file_exists(_source)) return undefined;
    var _data = _is_file ? buffer_load(_source) : _source;
    if (!buffer_exists(_data)) return undefined;

    var _ok = __spc_native_info_load(__spc_file_argument(_data), buffer_get_size(_data));
    if (_is_file) buffer_delete(_data);
    if (!_ok) return undefined;

    return {
        title: __spc_native_info_string(0),
        game: __spc_native_info_string(1),
        artist: __spc_native_info_string(2),
        dumper: __spc_native_info_string(3),
        comment: __spc_native_info_string(4),
        length: __spc_native_info_real(0),
        fade: __spc_native_info_real(1),
    };
}

// ---- Internal: called by obj_spc_player and the functions above ----

/// @ignore A whole file in a buffer, in the form the extension takes it.
function __spc_file_argument(_buffer)
{
    global.__spc.web_rate ??= __spc_native_web_rate();
    if (global.__spc.web_rate > 0) return buffer_base64_encode(_buffer, 0, buffer_get_size(_buffer));
    return buffer_get_address(_buffer);
}

/// @ignore
function __spc_apply_gain()
{
    with (global.__spc) __spc_native_set_gain(gain + 20 * log10(max(song_gain, 0.00001)));
}

/// @ignore Opens the queue once the song has been measured and has got to where it starts.
function __spc_start_when_ready()
{
    if (!__spc_native_ready()) return; // __spc_step() asks again
    var _tick = __spc_native_start_tick();
    if (_tick < 0) show_debug_message("SPC: the song has no such position, so it plays from the beginning.");
    with (global.__spc)
    {
        start_tick = max(_tick, 0);
        frames_heard = start_tick * SPC_SAMPLE_RATE / SPC_TICKS_PER_SECOND;
    }
    __spc_open_queue();
}

/// @ignore undefined counts: it hands the setting back to the song.
function __spc_is_byte(_value)
{
    if (is_string(_value)) return spc_parse_byte(_value) != undefined;
    return is_undefined(_value) || (is_numeric(_value) && _value >= -128 && _value <= 255);
}

/// @ignore Setting numbers are those of SDsp::EchoSetting.
function __spc_set_echo_byte(_setting, _value)
{
    if (!__spc_is_byte(_value)) return false;
    if (is_string(_value)) _value = spc_parse_byte(_value);
    if (is_undefined(_value)) __spc_native_set_echo_param(_setting, 0, false);
    else __spc_native_set_echo_param(_setting, floor(_value) & 255, true);
    return true;
}

/// @ignore
function __spc_signed(_byte)
{
    return _byte < 128 ? _byte : _byte - 256;
}

/// @ignore One number from the meters of the buffer being heard.
function __spc_monitor(_index)
{
    with (global.__spc)
    {
        if (queue == -1) return 0;
        return buffer_peek(sets[set][head], SPC_AUDIO_BYTES + _index * 4, buffer_f32);
    }
}

/// @ignore
function __spc_scope(_row)
{
    var _points = array_create(SPC_SCOPE_POINTS, 0);
    for (var _i = 0; _i < SPC_SCOPE_POINTS; _i++) _points[_i] = __spc_monitor(66 + _row * SPC_SCOPE_POINTS + _i);
    return _points;
}

/// @ignore
function __spc_create_buffers()
{
    var _sets = [];
    for (var _s = 0; _s < SPC_BUFFER_SETS; _s++)
        for (var _i = 0; _i < SPC_BUFFER_COUNT; _i++)
        {
            var _buffer = buffer_create(SPC_AUDIO_BYTES + SPC_MONITOR_BYTES, buffer_fixed, 1);
            // The extension writes straight to memory, which GameMaker does not
            // notice; without this it treats the buffer as empty.
            buffer_set_used_size(_buffer, SPC_AUDIO_BYTES + SPC_MONITOR_BYTES);
            _sets[_s][_i] = _buffer;
        }
    return _sets;
}

/// @ignore Starts a voice with every buffer filled from the song's current point.
function __spc_open_queue()
{
    with (global.__spc)
    {
        if (array_length(sets) == 0) sets = __spc_create_buffers();
        set = (set + 1) mod SPC_BUFFER_SETS;
        head = 0;
        in_flight = 0;
        silent_steps = 0;
        queue = audio_create_play_queue(buffer_s16, web_rate > 0 ? web_rate : SPC_SAMPLE_RATE, audio_stereo);
        for (var _i = 0; _i < SPC_BUFFER_COUNT; _i++) __spc_queue_buffer(sets[set][_i]);
        __spc_start_voice();
    }
}

/// @ignore
function __spc_start_voice()
{
    with (global.__spc)
    {
        if (web_rate > 0)
        {
            // The HTML5 runner has no voice handles for queues. The queue itself
            // is the handle there, and carries the volume.
            audio_play_sound(queue, 100, false);
            voice = queue;
            audio_sound_gain(voice, volume / 100, 0);
        }
        else voice = audio_play_sound(queue, 100, false, volume / 100);
    }
}

/// @ignore
function __spc_close_queue()
{
    with (global.__spc)
    {
        if (queue == -1) return;
        audio_stop_sound(voice);
        audio_free_play_queue(queue);
        voice = -1;
        queue = -1;
    }
}

/// @ignore
function __spc_queue_buffer(_buffer)
{
    with (global.__spc)
    {
        var _web = web_rate > 0;
        var _frames = __spc_native_render(_web ? "" : buffer_get_address(_buffer), SPC_BUFFER_FRAMES);
        if (_frames < SPC_BUFFER_FRAMES) ending = true;
        if (_frames <= 0) return;

        // Meters for this stretch of sound travel behind it in the same buffer.
        var _bytes = SPC_BUFFER_FRAMES * 4;
        if (_web)
        {
            var _sound = __spc_native_web_fetch(0);
            _bytes = string_length(_sound) div 4 * 3 - string_count("=", _sound);
            buffer_base64_decode_ext(_buffer, _sound, 0);
            buffer_base64_decode_ext(_buffer, __spc_native_web_fetch(1), SPC_AUDIO_BYTES);
        }
        else __spc_native_monitor(buffer_get_address(_buffer), SPC_AUDIO_BYTES);

        audio_queue_sound(queue, _buffer, 0, _bytes);
        in_flight++;
    }
}

/// @ignore Async Audio Playback event: a buffer has been heard and can be refilled.
function __spc_on_audio_playback()
{
    var _queue = async_load[? "queue_id"];
    var _buffer = async_load[? "buffer_id"];
    var _shutdown = async_load[? "queue_shutdown"];
    with (global.__spc)
    {
        if (!playing || _shutdown || _queue != queue) return;
        var _current = false;
        for (var _i = 0; _i < SPC_BUFFER_COUNT; _i++) _current |= sets[set][_i] == _buffer;
        if (!_current) return;

        in_flight--;
        head = (head + 1) mod SPC_BUFFER_COUNT; // buffers are heard in order
        frames_heard += SPC_BUFFER_FRAMES;
        if (!ending) __spc_queue_buffer(_buffer);
        if (in_flight <= 0) spc_stop();
    }
}

/// @ignore Step event. Starts a song once it is ready. If the queue ran dry (a long freeze, or obj_spc_player was
/// deactivated for a while), carries on from where the sound broke off.
function __spc_step()
{
    with (global.__spc)
    {
        if (!playing || paused) return;
        if (queue == -1)
        {
            __spc_start_when_ready();
            return;
        }
        if (audio_is_playing(voice))
        {
            silent_steps = 0;
            return;
        }
        // Browsers decode queued sound in the background, and a queue can't start
        // (or go on, after running dry) before that is done. So keep asking.
        if (web_rate > 0 && silent_steps < 30)
        {
            silent_steps++;
            audio_stop_sound(voice);
            __spc_start_voice();
            return;
        }
        if (ending) { spc_stop(); return; }
        frames_heard += in_flight * SPC_BUFFER_FRAMES; // their events were missed
        __spc_close_queue();
        __spc_open_queue();
    }
}
