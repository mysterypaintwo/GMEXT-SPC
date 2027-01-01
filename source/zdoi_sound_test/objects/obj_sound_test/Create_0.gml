// Plays every song and sound effect of the game through the game's own sound scripts,
// and changes the values in its table, sounds.json, while they play.

// ---- The game's side ----
// The game pans a sound by where the instance that plays it is on the screen. This
// object is that instance: x is the position, from 0 to 256.
x = 120;
instance_create_depth(120, 120, 0, obj_link);
instance_create_depth(0, 0, 0, obj_camera);
sound_spc_load();
sound_update_volumes();

// Shown when there are no SPC files.
#macro NO_SPC_HELP "Put your own game ROMs (.sfc or .smc) in this repository's \"tools\" folder, close GameMaker, and run: python3 tools/dump_spc.py"

// ---- The table ----
original = json_parse(sound_table_read_text(GAME_FILE_SOUNDS));
table = json_parse(sound_table_read_text(GAME_FILE_SOUNDS));
files = {};                     // SPC files in memory, by name
changed = {};                   // names of the entries that were changed
comparing = false;              // hear the original instead
message = global.sounds_file_is_games ? "Opened the game's own table."
    : "Opened this project's copy of the table: run sync_from_game.py to open the game's own.";
message_colour = c_ltgray;
no_spc_files = struct_names_count(global.spc_songs) + struct_names_count(global.spc_sounds) == 0;
if (no_spc_files)
{
    message = "No SPC files found. " + NO_SPC_HELP;
    message_colour = #FF8080;
}

list_top = 34;
list_rows = 33;
row_height = 20;
#macro SCROLLBAR_WIDTH 12
#macro TICKER_SPEED 50         // pixels per second, for text that is too long
#macro TICKER_GAP 60           // pixels between its end and its beginning
#macro TICKER_WAIT 1500        // milliseconds before it starts to move
#macro ROWS_PER_JUMP 5         // for the left and right arrow keys

make_list = function(_title, _entries, _x, _w)
{
    var _names = struct_get_names(_entries);
    array_sort(_names, true);
    return { title: _title, names: _names, scroll: 0, x: _x, w: _w };
}
songs = make_list("Songs", table.Songs, 10, 220);
effects = make_list("Sound effects", table.Sounds, 240, 260);
song = array_contains(songs.names, "mus_village") ? "mus_village" : songs.names[0];
effect = effects.names[0];
song_loop = true;
effect_loop = false;
effect_again = false;           // play it again every second
again_in = 0;
copied_echo = undefined;
copied_from = "";
link_volume = true;

say = function(_text, _colour = c_ltgray)
{
    message = _text;
    message_colour = _colour;
}

entries_of = function(_table, _name)
{
    return struct_exists(_table.Songs, _name) ? _table.Songs : _table.Sounds;
}

shown_entry = function(_name)
{
    return entries_of(comparing ? original : table, _name)[$ _name];
}

// Hands an entry to the game's sound scripts, also while it plays.
apply_entry = function(_name)
{
    var _entry = shown_entry(_name);
    if (struct_exists(table.Songs, _name))
    {
        var _entries = {};
        _entries[$ _name] = _entry;
        sound_spc_load_songs(_entries, files);
        if (global.spc_song != noone && song == _name)
        {
            global.spc_song.entry = global.spc_songs[$ _name];
            global.spc_song.applied_gain = -1;
            sound_spc_song_set_echo(global.spc_song.entry.echo);
        }
        return;
    }
    // As in sound_spc_load()
    global.spc_sounds[$ _name] = {
        length: _entry.Length,
        repeat_after: _entry[$ "Repeat"] ?? _entry.Length,
        endless: _entry[$ "Endless"] ?? false,
        parts: sound_spc_load_parts(_entry.Parts, files)
    };
    if (effect_loop && effect == _name && sound_is_playing(_name)) play_effect(_name);
}

can_edit = function()
{
    if (comparing) say("This is the original. Press C to go back to your version first.", #FFB060);
    return !comparing;
}

// Call it after changing an entry of the table.
entry_changed = function(_name)
{
    var _new = sound_table_entry(_name, entries_of(table, _name)[$ _name]);
    var _old = sound_table_entry(_name, entries_of(original, _name)[$ _name]);
    if (_new == _old) struct_remove(changed, _name); else changed[$ _name] = true;
    apply_entry(_name);
}

// Sets a value. One that the game assumes anyway is left out of the table.
set_field = function(_struct, _key, _value, _default)
{
    if (_value == _default) struct_remove(_struct, _key); else _struct[$ _key] = _value;
}

reset_entry = function(_name)
{
    if (!can_edit()) return;
    entries_of(table, _name)[$ _name] = json_parse(json_stringify(entries_of(original, _name)[$ _name]));
    entry_changed(_name);
    say(_name + " is as in the file again.");
}

compare = function()
{
    comparing = !comparing;
    global.sound_gain = comparing ? original.Gain : table.Gain;
    sound_update_volumes();
    struct_foreach(changed, function(_name) { apply_entry(_name); });
    say(comparing ? "You hear the original." : "You hear your version.");
}

is_changed = function()
{
    return struct_names_count(changed) > 0 || table.Gain != original.Gain;
}

// ---- Echo of the song ----
// Changes one setting. undefined gives it back to the song.
set_echo = function(_key, _value)
{
    if (!can_edit()) return;
    var _entry = table.Songs[$ song];
    _entry[$ "Echo"] ??= {};
    set_field(_entry.Echo, _key, _value, undefined);
    if (struct_names_count(_entry.Echo) == 0) struct_remove(_entry, "Echo");
    entry_changed(song);
}

set_echo_tap = function(_tap, _value)
{
    var _own = shown_entry(song)[$ "Echo"] ?? {};
    var _filter = variable_clone(_own[$ "Filter"] ?? spc_get_echo_settings().fir);
    _filter[_tap] = _value;
    set_echo("Filter", _filter);
}

// From the song's choice to always on, to always off, and back.
cycle_channel_echo = function(_channel)
{
    var _echo = shown_entry(song)[$ "Echo"] ?? {};
    var _on = _echo[$ "ChannelsOn"] ?? [], _off = _echo[$ "ChannelsOff"] ?? [];
    var _was_on = array_contains(_on, _channel), _was_off = array_contains(_off, _channel);
    var _new_on = [], _new_off = [];
    for (var _i = 0; _i < SPC_CHANNELS; _i++)
    {
        var _this = _i == _channel;
        if (_this ? (!_was_on && !_was_off) : array_contains(_on, _i)) array_push(_new_on, _i);
        if (_this ? _was_on : array_contains(_off, _i)) array_push(_new_off, _i);
    }
    set_echo("ChannelsOn", array_length(_new_on) > 0 ? _new_on : undefined);
    set_echo("ChannelsOff", array_length(_new_off) > 0 ? _new_off : undefined);
}

copy_echo = function()
{
    var _echo = spc_get_echo_settings();
    copied_echo = {
        VolumeLeft: _echo.volume_left, VolumeRight: _echo.volume_right,
        Feedback: _echo.feedback, Delay: _echo.delay, Filter: _echo.fir
    };
    copied_from = song;
    say("Copied the echo of " + song + ". Play another song and paste it there.");
}

paste_echo = function()
{
    if (copied_echo == undefined || !can_edit()) return;
    var _entry = table.Songs[$ song];
    var _echo = json_parse(json_stringify(copied_echo));
    var _own = _entry[$ "Echo"] ?? {};
    var _kept = ["Level", "ChannelsOn", "ChannelsOff"];
    for (var _i = 0; _i < array_length(_kept); _i++)
        if (struct_exists(_own, _kept[_i])) _echo[$ _kept[_i]] = _own[$ _kept[_i]];
    _entry.Echo = _echo;
    entry_changed(song);
    say(song + " has the echo of " + copied_from + " now.");
}

// How strongly the filter lets a frequency through, 1 being unchanged.
filter_response = function(_fir, _hertz)
{
    var _re = 0, _im = 0;
    for (var _i = 0; _i < 8; _i++)
    {
        var _angle = 2 * pi * _hertz / 32000 * _i;
        _re += _fir[_i] / 128 * cos(_angle);
        _im += _fir[_i] / 128 * sin(_angle);
    }
    return sqrt(_re * _re + _im * _im);
}

// ---- Playing ----
play_song = function(_name)
{
    song = _name;
    sound_play(_name, song_loop);
}

play_effect = function(_name)
{
    effect = _name;
    again_in = game_get_speed(gamespeed_fps);
    sound_play(_name, effect_loop);
}

stop_effects = function()
{
    effect_again = false;
    for (var _i = 0; _i < array_length(effects.names); _i++) sound_stop(effects.names[_i]);
}

step_effect = function(_distance)
{
    var _row = clamp(array_get_index(effects.names, effect) + _distance, 0, array_length(effects.names) - 1);
    sound_stop(effect);
    play_effect(effects.names[_row]);
    effects.scroll = clamp(effects.scroll, _row - list_rows + 1, _row);
}

// What is heard on a channel.
channel_text = function(_effect)
{
    if (_effect == 0) return spc_is_playing() ? "song" : "-";
    for (var _i = 0; _i < array_length(global.sounds_started); _i++)
    {
        var _started = global.sounds_started[_i];
        if (_started.player != global.sound_players[SOUND_PLAYER.SPC]) continue;
        for (var _k = 0; _k < array_length(_started.id.effects); _k++)
            if (_started.id.effects[_k].id == _effect) return _started.sound;
    }
    return "background";
}

// ---- Saving ----
save_to = function(_path)
{
    if (_path == "") return;
    if (!is_changed()) { say("Nothing has changed."); return; }

    // Only the changed entries are replaced, so what else has changed in the file stays.
    var _source = file_exists(_path) ? _path : GAME_FILE_SOUNDS;
    var _text = sound_table_read_text(_source), _names = struct_get_names(changed);
    if (table.Gain != original.Gain) _text = sound_table_replace_gain(_text, table.Gain);
    for (var _i = 0; _i < array_length(_names) && _text != undefined; _i++)
        _text = sound_table_replace(_text, _names[_i], entries_of(table, _names[_i])[$ _names[_i]]);

    var _valid = _text != undefined;
    if (_valid) try { json_parse(_text); } catch (_error) { _valid = false; }
    if (!_valid)
    {
        say("Not saved: the entries were not found in " + _path, #FF8080);
        return;
    }
    sound_table_write_text(_path, _text);
    if (sound_table_read_text(_path) != _text)
    {
        say("Could not write " + _path, #FF8080);
        return;
    }
    say("Saved " + string(array_length(_names)) + " entries to " + _path, #80FF80);
    if (_path != GAME_FILE_SOUNDS) return;
    original = json_parse(_text);
    changed = {};
}

// ---- User interface ----
dragging = "";
tickers = {};                   // text that scrolls, by its place
drag_offset = 0;                // where on a scrollbar's handle the mouse is
editing = "";
levels = {};

#macro UI_ON #207040
#macro UI_OFF #404040
#macro UI_OWN #30A0C0
#macro UI_CHANGED #E09030

ui_over = function(_x, _y, _w, _h)
{
    return point_in_rectangle(mouse_x, mouse_y, _x, _y, _x + _w - 1, _y + _h - 1);
}

ui_box = function(_x, _y, _w, _h, _colour)
{
    draw_set_colour(_colour);
    draw_rectangle(_x, _y, _x + _w - 1, _y + _h - 1, false);
    draw_set_colour(c_white);
}

// Draws text in a width in pixels, by default up to the edge of the room. Text that
// is too long for it scrolls to the left like a news ticker, and comes back in on the right.
ui_text = function(_x, _y, _text, _colour = c_white, _w = room_width - _x)
{
    draw_set_colour(_colour);
    var _length = string_width(_text);
    if (_length <= _w) draw_text(_x, _y, _text);
    else
    {
        // New text starts at its beginning and waits a moment.
        var _place = string(_x) + "," + string(_y), _ticker = tickers[$ _place];
        if (_ticker == undefined || _ticker.text != _text)
        {
            _ticker = { text: _text, start: current_time + TICKER_WAIT };
            tickers[$ _place] = _ticker;
        }
        var _round = _length + TICKER_GAP;
        var _moved = floor(max(0, current_time - _ticker.start) * TICKER_SPEED / 1000) mod _round;

        // Clips in pixels of the surface, which can have another size than the room.
        var _old = gpu_get_scissor();
        var _scale_x = surface_get_width(application_surface) / room_width;
        var _scale_y = surface_get_height(application_surface) / room_height;
        gpu_set_scissor(_x * _scale_x, _y * _scale_y, _w * _scale_x, string_height(_text) * _scale_y);
        draw_text(_x - _moved, _y, _text);
        draw_text(_x - _moved + _round, _y, _text);
        gpu_set_scissor(_old);
    }
    draw_set_colour(c_white);
}

// What is being typed, with a cursor. Shows the end of it if it is too long.
ui_typed = function(_x, _y, _w)
{
    var _text = keyboard_string;
    while (_text != "" && string_width(_text + "_") > _w) _text = string_delete(_text, 1, 1);
    draw_text(_x, _y, _text + (current_time mod 600 < 300 ? "_" : ""));
}

// Returns true when clicked.
ui_button = function(_x, _y, _w, _h, _label, _colour = UI_OFF)
{
    var _over = ui_over(_x, _y, _w, _h);
    ui_box(_x, _y, _w, _h, _over ? merge_colour(_colour, c_white, 0.25) : _colour);
    var _room = _w - 4; // for the label
    ui_text(_x + 2 + max(0, _room - string_width(_label)) div 2, _y + (_h - string_height(_label)) div 2, _label, c_white, _room);
    return _over && mouse_check_button_pressed(mb_left);
}

// A scrollbar to drag or click. Returns the first row to show.
ui_scrollbar = function(_name, _x, _y, _h, _scroll, _count, _rows)
{
    if (_count <= _rows) return _scroll;
    var _length = max(20, _h * _rows / _count), _room = _h - _length, _last = _count - _rows;
    var _handle = _y + _room * _scroll / _last;
    var _over = ui_over(_x, _y, SCROLLBAR_WIDTH, _h);
    if (_over && mouse_check_button_pressed(mb_left))
    {
        // A click beside the handle brings its middle there.
        var _on_handle = mouse_y >= _handle && mouse_y < _handle + _length;
        drag_offset = _on_handle ? mouse_y - _handle : _length / 2;
        dragging = _name;
    }
    if (dragging == _name)
    {
        _scroll = clamp(round((mouse_y - drag_offset - _y) / _room * _last), 0, _last);
        _handle = _y + _room * _scroll / _last;
    }
    ui_box(_x, _y, SCROLLBAR_WIDTH, _h, #202020);
    ui_box(_x, _handle, SCROLLBAR_WIDTH, _length, dragging == _name || _over ? #909090 : #606060);
    return _scroll;
}

// Returns the new value while dragged, otherwise undefined.
ui_slider = function(_name, _x, _y, _w, _h, _value, _low, _high, _colour = UI_OWN, _vertical = false)
{
    ui_box(_x, _y, _w, _h, #303030);
    if (ui_over(_x, _y, _w, _h) && mouse_check_button_pressed(mb_left)) dragging = _name;
    var _at = clamp((_value - _low) / (_high - _low), 0, 1);
    var _zero = clamp(-_low / (_high - _low), 0, 1);
    var _from = min(_at, _zero), _to = max(_at, _zero);
    if (_vertical)
    {
        ui_box(_x, _y + _h * (1 - _to), _w, _h * (_to - _from), _colour);
        ui_box(_x, _y + _h * (1 - _at) - 1, _w, 2, c_white);
    }
    else
    {
        ui_box(_x + _w * _from, _y, _w * (_to - _from), _h, _colour);
        ui_box(_x + _w * _at - 1, _y, 2, _h, c_white);
    }
    if (dragging != _name) return undefined;
    var _part = _vertical ? 1 - (mouse_y - _y) / _h : (mouse_x - _x) / _w;
    return lerp(_low, _high, clamp(_part, 0, 1));
}

// A number to type over or to change with the mouse wheel. Returns the new one, or undefined.
ui_number = function(_name, _x, _y, _w, _value, _step, _low, _high, _colour = c_white)
{
    var _active = editing == _name, _over = ui_over(_x, _y, _w, 20), _new = undefined;
    ui_box(_x, _y, _w, 20, _active ? #604000 : (_over ? #383838 : #202020));
    if (_active)
    {
        ui_typed(_x + 4, _y, _w - 6);
        if (keyboard_check_pressed(vk_enter))
        {
            editing = "";
            try { _new = real(keyboard_string); }
            catch (_error) { say("Not a number: " + keyboard_string, #FF8080); }
        }
        else if (keyboard_check_pressed(vk_escape)) editing = "";
    }
    else
    {
        ui_text(_x + 4, _y, sound_table_number(_value), _colour, _w - 6);
        var _notches = _over ? mouse_wheel_up() - mouse_wheel_down() : 0;
        if (_notches != 0) _new = round((_value + _notches * _step) / _step) * _step;
    }
    if (_over && mouse_check_button_pressed(mb_left))
    {
        editing = _name;
        keyboard_string = "";
    }
    if (_new == undefined) return undefined;
    _new = clamp(_new, _low, _high);
    return _new == _value ? undefined : _new;
}

// Label and number for one value of an entry. Returns the x after it.
ui_field = function(_name, _x, _y, _label, _struct, _key, _default, _step, _low, _high, _w = 56)
{
    if (_label != "")
    {
        ui_text(_x, _y, _label, c_ltgray);
        _x += string_width(_label) + 6;
    }
    var _new = ui_number(_name + " " + _key, _x, _y, _w, _struct[$ _key] ?? _default, _step, _low, _high);
    if (_new != undefined && can_edit())
    {
        set_field(_struct, _key, _new, _default);
        entry_changed(string_split(_name, " ")[0]);
    }
    return _x + _w + 14;
}

// A button for a value that is true or false. Returns the x after it.
ui_switch = function(_name, _x, _y, _w, _label, _struct, _key, _default)
{
    var _value = _struct[$ _key] ?? _default;
    if (ui_button(_x, _y, _w, 20, _label, _value ? UI_ON : UI_OFF) && can_edit())
    {
        set_field(_struct, _key, bool(!_value), _default);
        entry_changed(_name);
    }
    return _x + _w + 8;
}

// Level from 0 to 1, on a scale that shows quiet sounds too. Falls back slowly.
ui_meter = function(_name, _x, _y, _w, _h, _level, _colour)
{
    _level = max(_level, 0.88 * (levels[$ _name] ?? 0));
    levels[$ _name] = _level;
    ui_box(_x, _y, _w, _h, #202020);
    var _length = _w * clamp(1 + log10(max(_level, 0.0001)) / 2.4, 0, 1); // 48 dB
    if (_length >= 1) ui_box(_x, _y, _length, _h, _colour);
}

ui_scope = function(_x, _y, _w, _h, _points, _colour)
{
    ui_box(_x, _y, _w, _h, #181818);
    draw_set_colour(_colour);
    draw_primitive_begin(pr_linestrip);
    var _count = array_length(_points);
    for (var _i = 0; _i < _count; _i++)
        draw_vertex(_x + _w * _i / (_count - 1), _y + _h / 2 - clamp(_points[_i] * 6, -1, 1) * (_h / 2 - 1));
    draw_primitive_end();
    draw_set_colour(c_white);
}

// Returns the name that was clicked, or "".
ui_list = function(_list, _selected)
{
    ui_text(_list.x, 10, _list.title, c_yellow, _list.w - 10);
    var _count = array_length(_list.names), _clicked = "";
    var _h = list_rows * row_height, _w = _list.w - SCROLLBAR_WIDTH;
    if (ui_over(_list.x, list_top, _list.w, _h))
        _list.scroll += 3 * (mouse_wheel_down() - mouse_wheel_up());
    _list.scroll = clamp(_list.scroll, 0, max(0, _count - list_rows));
    _list.scroll = ui_scrollbar("scroll " + _list.title, _list.x + _w, list_top, _h, _list.scroll, _count, list_rows);
    for (var _i = 0; _i < list_rows && _list.scroll + _i < _count; _i++)
    {
        var _name = _list.names[_list.scroll + _i], _y = list_top + _i * row_height;
        var _hover = ui_over(_list.x, _y, _w, row_height);
        if (_name == _selected) ui_box(_list.x, _y, _w, row_height, #404040);
        else if (_hover) ui_box(_list.x, _y, _w, row_height, #282828);
        var _colour = struct_exists(changed, _name) ? UI_CHANGED : c_white;
        if (sound_is_playing(_name)) _colour = c_aqua;
        ui_text(_list.x + 6, _y, (struct_exists(changed, _name) ? "* " : "") + _name, _colour, _w - 10);
        if (_hover && mouse_check_button_pressed(mb_left)) _clicked = _name;
    }
    return _clicked;
}

// ---- The panels ----
// Volumes that everything has in common. The game's options change the last two.
draw_mix = function(_x, _y)
{
    ui_text(_x, _y, "Total gain " + string_format(global.sound_gain, 1, 2), c_white, 176);
    var _new = ui_slider("gain", _x + 180, _y, 110, 20, global.sound_gain, 0, 1, table.Gain != original.Gain ? UI_CHANGED : UI_OWN);
    if (_new != undefined && can_edit())
    {
        table.Gain = round(_new * 100) / 100;
        global.sound_gain = table.Gain;
        sound_update_volumes();
    }
    ui_text(_x + 310, _y, "Music volume " + string(round(global.music_vol * 100)) + "%", c_white, 148);
    _new = ui_slider("music", _x + 460, _y, 130, 20, global.music_vol, 0, 1);
    if (_new != undefined) global.music_vol = round(_new * 20) / 20;
    ui_text(_x + 610, _y, "SFX volume " + string(round(global.sfx_vol * 100)) + "%", c_white, 156);
    _new = ui_slider("sfx", _x + 770, _y, 140, 20, global.sfx_vol, 0, 1);
    if (_new != undefined)
    {
        global.sfx_vol = round(_new * 20) / 20;
        sound_update_volumes();
    }
}

draw_song = function(_x, _y)
{
    var _entry = shown_entry(song);
    ui_text(_x, _y, "Song: " + song, c_yellow, 254);
    ui_text(_x + 260, _y, _entry.File, c_ltgray, 550);
    if (ui_button(_x + 820, _y, 90, 20, "Loop", song_loop ? UI_ON : UI_OFF))
    {
        song_loop = !song_loop;
        play_song(song);
    }
    _y += 25;
    var _at = ui_field(song, _x, _y, "Gain", _entry, "Gain", undefined, 0.05, 0, 16);
    _at = ui_field(song, _at, _y, "Start", _entry, "Start", 0, 0.1, 0, 600);
    _at = ui_field(song, _at, _y, "Length", _entry, "Length", 0, 0.5, 0, 600);
    _at = ui_field(song, _at, _y, "Fade out", _entry, "FadeOut", 0, 0.1, 0, 60);
    ui_switch(song, _at, _y, 160, "Effects get echo", _entry, "EffectEcho", true);
    if (!struct_exists(_entry, "Background")) return;
    _y += 24;
    ui_text(_x, _y, "Background: " + _entry.Background.File, c_ltgray, 374);
    _at = ui_field(song + " background", _x + 380, _y, "Gain", _entry.Background, "Gain", undefined, 0.05, 0, 16);
    _at = ui_field(song + " background", _at, _y, "Channel", _entry.Background, "Channel", undefined, 1, 0, 7, 30);
    ui_field(song + " background", _at, _y, "Repeat after", _entry.Background, "RepeatAfter", undefined, 0.1, 0, 600);
}

draw_channels = function(_x, _y)
{
    var _echo = shown_entry(song)[$ "Echo"] ?? {};
    ui_text(_x, _y, "Channel", c_ltgray, 210);
    ui_text(_x + 220, _y, "Level (L / R)", c_ltgray, 136);
    ui_text(_x + 360, _y, "Sent to echo (L / R)", c_ltgray, 186);
    ui_text(_x + 550, _y, "Heard on it", c_ltgray, 180);
    ui_text(_x + 740, _y, "Waveform", c_ltgray);
    for (var _i = 0; _i < SPC_CHANNELS; _i++)
    {
        var _cy = _y + 21 + _i * 27;
        var _state = spc_get_channel_state(_i), _muted = spc_get_channel_mute(_i);
        var _colour = _state.effect != 0 ? #F0A030 : #40C060;
        ui_text(_x, _cy + 3, string(_i), c_white, 14);
        if (ui_button(_x + 16, _cy + 1, 60, 22, _muted ? "Muted" : "Mute", _muted ? #903030 : UI_OFF)) spc_set_channel_mute(_i, !_muted);

        var _label = spc_get_channel_echo(_i) ? "Song: on" : "Song: off", _button = UI_OFF;
        if (array_contains(_echo[$ "ChannelsOn"] ?? [], _i)) { _label = "Always echo"; _button = UI_ON; }
        if (array_contains(_echo[$ "ChannelsOff"] ?? [], _i)) { _label = "Never echo"; _button = #903030; }
        if (ui_button(_x + 82, _cy + 1, 126, 22, _label, _button)) cycle_channel_echo(_i);

        ui_meter("L" + string(_i), _x + 220, _cy + 1, 130, 10, _state.left, _colour);
        ui_meter("R" + string(_i), _x + 220, _cy + 13, 130, 10, _state.right, _colour);
        ui_meter("EL" + string(_i), _x + 360, _cy + 1, 180, 10, _state.echo_left, #C08030);
        ui_meter("ER" + string(_i), _x + 360, _cy + 13, 180, 10, _state.echo_right, #C08030);
        ui_text(_x + 550, _cy + 3, channel_text(_state.effect), _state.effect != 0 ? _colour : c_white, 180);
        ui_scope(_x + 740, _cy, 170, 25, spc_get_channel_scope(_i), _colour);
    }
}

// One setting of the echo. Orange: in the table. Blue: the song's own.
draw_echo_row = function(_y, _x, _label, _key, _value, _low, _high)
{
    var _colour = struct_exists(shown_entry(song)[$ "Echo"] ?? {}, _key) ? UI_CHANGED : UI_OWN;
    ui_text(_x, _y, _label, c_white, 86);
    var _new = ui_slider(_key, _x + 90, _y, 180, 20, _value, _low, _high, _colour);
    _new ??= ui_number("echo " + _key, _x + 276, _y, 48, _value, 1, _low, _high, _colour);
    if (_key != "Level" && ui_button(_x + 330, _y, 50, 20, "Own")) set_echo(_key, undefined);
    if (_key == "Level" && ui_button(_x + 330, _y, 50, 20, "100")) set_echo(_key, undefined);
    if (_new == undefined || round(_new) == _value) return;
    set_echo(_key, round(_new));
    if (link_volume && _key == "VolumeLeft") set_echo("VolumeRight", round(_new));
    if (link_volume && _key == "VolumeRight") set_echo("VolumeLeft", round(_new));
}

draw_filter = function(_x, _y, _fir, _feedback)
{
    var _colour = struct_exists(shown_entry(song)[$ "Echo"] ?? {}, "Filter") ? UI_CHANGED : UI_OWN;
    ui_text(_x, _y, "Filter (FIR)", c_ltgray, 114);
    if (ui_button(_x + 116, _y, 50, 20, "Own")) set_echo("Filter", undefined);
    if (ui_button(_x + 172, _y, 96, 20, "No filter")) set_echo("Filter", [127, 0, 0, 0, 0, 0, 0, 0]);
    for (var _i = 0; _i < 8; _i++)
    {
        var _name = "tap " + string(_i), _fx = _x + _i * 42;
        var _new = ui_slider(_name, _fx, _y + 26, 38, 80, _fir[_i], -128, 127, _colour, true);
        _new ??= ui_number("number " + _name, _fx, _y + 110, 38, _fir[_i], 1, -128, 127, _colour);
        if (_new != undefined && round(_new) != _fir[_i]) set_echo_tap(_i, round(_new));
    }

    // What the filter does to low (left) and high (right) notes: 0 to 16 kHz, +12 to -36 dB.
    var _gx = _x + 344, _w = 176, _gy = _y + 26, _h = 80, _most = 0;
    ui_box(_gx, _gy, _w, _h, #181818);
    ui_box(_gx, _gy + _h / 4, _w, 1, #505050); // unchanged
    draw_set_colour(_colour);
    draw_primitive_begin(pr_linestrip);
    for (var _i = 0; _i <= 44; _i++)
    {
        var _response = filter_response(_fir, 16000 * _i / 44);
        _most = max(_most, _response);
        var _db = 20 * log10(max(_response, 0.0001));
        draw_vertex(_gx + _w * _i / 44, _gy + _h * clamp((12 - _db) / 48, 0, 1));
    }
    draw_primitive_end();
    draw_set_colour(c_white);
    ui_text(_gx, _y, "0 to 16 kHz", c_ltgray, 176);
    var _again = _most * abs(_feedback) / 128; // how much of a repeat is left in the next one, at most
    ui_text(_gx, _y + 110, "Next repeat " + string(round(_again * 100)) + "%", _again >= 1 ? #FF8080 : c_ltgray, 176);
}

draw_echo = function(_x, _y)
{
    var _echo = spc_get_echo_settings(), _own = shown_entry(song)[$ "Echo"] ?? {};
    ui_text(_x, _y, "Echo of the song", c_yellow, 148);
    if (ui_button(_x + 150, _y, 98, 20, link_volume ? "L/R linked" : "L/R apart", link_volume ? UI_ON : UI_OFF)) link_volume = !link_volume;
    if (ui_button(_x + 254, _y, 126, 20, "Copy echo")) copy_echo();
    if (ui_button(_x + 390, _y, 300, 20, copied_echo == undefined ? "Paste echo" : "Paste echo of " + copied_from)) paste_echo();
    if (ui_button(_x + 700, _y, 210, 20, "Song's own echo") && can_edit())
    {
        struct_remove(table.Songs[$ song], "Echo");
        entry_changed(song);
    }
    draw_echo_row(_y + 27, _x, "Level %", "Level", _own[$ "Level"] ?? 100, 0, 100);
    draw_echo_row(_y + 52, _x, "Volume L", "VolumeLeft", _echo.volume_left, -128, 127);
    draw_echo_row(_y + 77, _x, "Volume R", "VolumeRight", _echo.volume_right, -128, 127);
    draw_echo_row(_y + 102, _x, "Feedback", "Feedback", _echo.feedback, -128, 127);
    draw_echo_row(_y + 127, _x, "Delay", "Delay", _echo.delay, 0, 15);
    draw_filter(_x + 390, _y + 27, _echo.fir, _echo.feedback);

    var _heard = spc_get_echo_state();
    ui_text(_x, _y + 156, "Heard", c_white, 86);
    ui_meter("echo L", _x + 90, _y + 156, 180, 9, _heard.left, #C08030);
    ui_meter("echo R", _x + 90, _y + 167, 180, 9, _heard.right, #C08030);
    ui_text(_x + 276, _y + 156, string(_echo.delay * 16) + " ms", c_white, 104);
    ui_scope(_x + 390, _y + 162, 520, 24, spc_get_echo_scope(), #C08030);
}

draw_effect = function(_x, _y)
{
    var _entry = shown_entry(effect);
    ui_text(_x, _y, "Effect: " + effect, c_yellow, 344);
    var _pan = sound_get_pan();
    ui_text(_x + 350, _y, "Position: " + (_pan < 0 ? "left" : (_pan > 0 ? "right" : "center")), c_white, 166);
    var _new = ui_slider("position", _x + 520, _y, 180, 20, x, 0, 256);
    if (_new != undefined) x = _new;
    if (ui_button(_x + 710, _y, 90, 20, "Loop", effect_loop ? UI_ON : UI_OFF))
    {
        effect_loop = !effect_loop;
        effect_again = false;
        if (effect_loop) play_effect(effect); else sound_finish(effect);
    }
    if (ui_button(_x + 806, _y, 104, 20, "Each second", effect_again ? UI_ON : UI_OFF))
    {
        effect_again = !effect_again;
        if (effect_loop) sound_stop(effect);
        effect_loop = false;
        again_in = 0;
    }
    _y += 25;
    var _at = ui_field(effect, _x, _y, "Length", _entry, "Length", undefined, 0.01, 0.01, 600);
    _at = ui_field(effect, _at, _y, "Repeat", _entry, "Repeat", _entry.Length, 0.01, 0.01, 600);
    ui_switch(effect, _at, _y, 90, "Endless", _entry, "Endless", false);

    var _names = ["Gain", "Pitch", "Speed", "Delay", "Length"], _defaults = [undefined, 1, 1, 0, 0];
    var _steps = [0.05, 0.01, 0.01, 0.01, 0.01], _lows = [0, 0.05, 0.05, 0, 0], _highs = [16, 8, 8, 60, 60];
    _y += 24;
    ui_text(_x, _y, "Parts", c_ltgray);
    for (var _k = 0; _k < 5; _k++) ui_text(_x + 340 + _k * 74, _y, _names[_k], c_ltgray, 70);
    for (var _i = 0; _i < array_length(_entry.Parts); _i++)
    {
        var _part = _entry.Parts[_i], _name = effect + " " + string(_i);
        _y += 22;
        ui_text(_x, _y, _part.File, c_white, 330);
        for (var _k = 0; _k < 5; _k++)
            ui_field(_name, _x + 340 + _k * 74, _y, "", _part, _names[_k], _defaults[_k], _steps[_k], _lows[_k], _highs[_k], 66);
        ui_switch(effect, _x + 714, _y, 94, "Centered", _part, "Centered", false);
        ui_switch(effect, _x + 816, _y, 94, "Echo", _part, "Echo", true);
    }
}

draw_files = function(_x, _y)
{
    var _count = struct_names_count(changed) + (table.Gain != original.Gain);
    if (ui_button(_x, _y, 160, 22, "Save (" + string(_count) + " changed)", _count > 0 ? UI_ON : UI_OFF)) save_to(GAME_FILE_SOUNDS);
    if (ui_button(_x + 166, _y, 98, 22, "Save as..."))
        save_to(get_save_filename("Sound table|*.json", "sounds.json"));
    if (ui_button(_x + 270, _y, 104, 22, "Copy song")) { clipboard_set_text(sound_table_entry(song, shown_entry(song))); say("Copied the entry of " + song + "."); }
    if (ui_button(_x + 380, _y, 112, 22, "Copy effect")) { clipboard_set_text(sound_table_entry(effect, shown_entry(effect))); say("Copied the entry of " + effect + "."); }
    _y += 27;
    if (ui_button(_x, _y, 243, 22, "Undo changes to the song")) reset_entry(song);
    if (ui_button(_x + 249, _y, 243, 22, "Undo changes to the effect")) reset_entry(effect);
    ui_text(_x, _y + 28, message, message_colour, 492);
}
