// Shown when there are no SPC files.
#macro NO_SPC_HELP "Put your own game ROMs (.sfc or .smc) in this repository's \"tools\" folder, close GameMaker, and run: python3 tools/dump_spc.py"

// Lists every song in the included files folder "spc", as tools/dump_spc.py writes
// them: spc/<game>/music.
rows = [];          // { label, file }; file is "" for a heading
var _games = [];
for (var _dir = file_find_first("spc/*", fa_directory); _dir != ""; _dir = file_find_next())
    if (directory_exists("spc/" + _dir)) array_push(_games, _dir);
file_find_close();
array_sort(_games, true);

for (var _g = 0; _g < array_length(_games); _g++)
{
    var _path = "spc/" + _games[_g] + "/music/";
    var _songs = [];
    for (var _file = file_find_first(_path + "*.spc", 0); _file != ""; _file = file_find_next())
        array_push(_songs, _file);
    file_find_close();
    array_sort(_songs, true);

    // Labels come from the songs' own tags: some platforms rename included files.
    for (var _s = 0; _s < array_length(_songs); _s++)
    {
        var _info = spc_get_info(_path + _songs[_s]);
        if (_info == undefined) continue; // not an SPC
        if (_s == 0) array_push(rows, { label: _info.game, file: "" });
        array_push(rows, { label: _info.title, file: _path + _songs[_s] });
    }
}

// Android and web browsers can't list included files. There, take the names from
// a text file with one song per line, such as spc/zelda3/music/01_title.spc, and don't open them all just for their tags.
if (array_length(rows) == 0 && file_exists("spc_songs.txt"))
{
    var _list = file_text_open_read("spc_songs.txt");
    var _game = "", _found = false;
    while (!file_text_eof(_list))
    {
        var _parts = string_split(string_trim(file_text_readln(_list)), "/");
        if (array_length(_parts) != 4 || _parts[2] != "music") continue;
        if (_parts[1] != _game)
        {
            // The list has every game, also those that were never dumped.
            _game = _parts[1];
            _found = file_exists(string_join_ext("/", _parts));
            if (_found) array_push(rows, { label: _game, file: "" });
        }
        if (!_found) continue;
        array_push(rows, { label: string_replace_all(filename_change_ext(_parts[3], ""), "_", " "), file: string_join_ext("/", _parts) });
    }
    file_text_close(_list);
}

selected = min(1, array_length(rows) - 1);
current = -1;
info = undefined;
message = array_length(rows) == 0 ? "No songs found. " + NO_SPC_HELP : "";
loop = true;
scroll = 0;
start_from = "Beginning"; // or "Loop point" or "Note"
start_channel = 0;
start_note = 1;
song_gain = 1;          // for the next song
link_volume = true;     // left and right echo volume move together

#macro SCROLLBAR_WIDTH 12
#macro TICKER_SPEED 50         // pixels per second, for text that is too long
#macro TICKER_GAP 60           // pixels between its end and its beginning
#macro TICKER_WAIT 1500        // milliseconds before it starts to move
#macro ROWS_PER_JUMP 5         // for the left and right arrow keys
row_height = 20;
list = { x: 10, y: 10, w: 330, rows: 35 };

play_row = function(_row)
{
    if (_row < 0 || _row >= array_length(rows) || rows[_row].file == "") return;
    selected = _row;
    var _position = 0;
    if (start_from == "Loop point") _position = spc_find_position(SPC_LOOP_POINT);
    if (start_from == "Note") _position = spc_find_position(start_channel, start_note);
    var _ok = spc_play(rows[_row].file, _position, song_gain, loop);
    current = _ok ? _row : -1;
    info = _ok ? spc_get_info(rows[_row].file) : undefined;
    message = _ok ? "" : "Could not play " + rows[_row].file;
}

// Moves the selection by a number of rows, stepping over headings.
move_selection = function(_distance)
{
    var _count = array_length(rows), _direction = sign(_distance);
    if (_count == 0) return;
    var _row = clamp(selected + _distance, 0, _count - 1);
    while (_row >= 0 && rows[_row].file == "") _row += _direction;
    if (_row < 0) _row = 1; // the first row is a heading
    selected = _row;
    scroll = clamp(scroll, selected - list.rows + 1, max(0, selected - 1));
}

time_text = function(_seconds)
{
    var _s = floor(_seconds);
    return string(_s div 60) + ":" + (_s mod 60 < 10 ? "0" : "") + string(_s mod 60);
}

// ---- A tiny user interface. Everything is drawn and clicked in the Draw event;
// a control is identified by a unique name. ----
dragging = "";          // slider or scrollbar being dragged
tickers = {};                   // text that scrolls, by its place
drag_offset = 0;        // where on the scrollbar's handle the mouse is
editing = "";           // value being typed
hint = "";
meter_levels = {};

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
ui_button = function(_x, _y, _w, _h, _label, _colour)
{
    var _over = ui_over(_x, _y, _w, _h);
    ui_box(_x, _y, _w, _h, _over ? merge_colour(_colour, c_white, 0.25) : _colour);
    var _room = _w - 4; // for the label
    ui_text(_x + 2 + max(0, _room - string_width(_label)) div 2, _y + (_h - string_height(_label)) div 2, _label, c_white, _room);
    return _over && mouse_check_button_pressed(mb_left);
}

// A number with buttons to change it. Returns the new number.
ui_stepper = function(_x, _y, _value, _low, _high)
{
    if (ui_button(_x, _y, 20, 20, "-", #404040)) _value--;
    if (ui_button(_x + 52, _y, 20, 20, "+", #404040)) _value++;
    _value = clamp(_value, _low, _high);
    ui_text(_x + 20 + max(0, 32 - string_width(string(_value))) div 2, _y, string(_value), c_white, 32);
    return _value;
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
ui_slider = function(_name, _x, _y, _w, _h, _value, _low, _high, _vertical = false)
{
    ui_box(_x, _y, _w, _h, #303030);
    if (ui_over(_x, _y, _w, _h) && mouse_check_button_pressed(mb_left)) dragging = _name;
    var _at = clamp((_value - _low) / (_high - _low), 0, 1);
    var _zero = clamp(-_low / (_high - _low), 0, 1);
    draw_set_colour(#30A0C0);
    if (_vertical) draw_rectangle(_x, _y + _h * (1 - max(_at, _zero)), _x + _w - 1, _y + _h * (1 - min(_at, _zero)), false);
    else draw_rectangle(_x + _w * min(_at, _zero), _y, _x + _w * max(_at, _zero), _y + _h - 1, false);
    draw_set_colour(c_white);
    if (_vertical) draw_rectangle(_x, _y + _h * (1 - _at) - 1, _x + _w - 1, _y + _h * (1 - _at), false);
    else draw_rectangle(_x + _w * _at - 1, _y, _x + _w * _at, _y + _h - 1, false);
    if (dragging != _name) return undefined;
    var _part = _vertical ? 1 - (mouse_y - _y) / _h : (mouse_x - _x) / _w;
    return lerp(_low, _high, clamp(_part, 0, 1));
}

// A number that can be clicked and typed over, in decimal or hex. Returns the
// text once Enter is pressed, otherwise undefined.
ui_value = function(_name, _x, _y, _w, _h, _value, _between = " ")
{
    var _active = editing == _name;
    ui_box(_x, _y, _w, _h, _active ? #604000 : #202020);
    if (_active)
    {
        ui_typed(_x + 4, _y, _w - 6);
        if (keyboard_check_pressed(vk_enter))
        {
            editing = "";
            return keyboard_string;
        }
        if (keyboard_check_pressed(vk_escape)) editing = "";
    }
    else ui_text(_x + 4, _y, byte_text(_value, _between), c_white, _w - 6);
    if (ui_over(_x, _y, _w, _h))
    {
        hint = "Click to type a value: decimal such as -64, or hex such as $C0. Enter to set, Escape to cancel.";
        if (mouse_check_button_pressed(mb_left))
        {
            editing = _name;
            keyboard_string = "";
        }
    }
    return undefined;
}

// Level from 0 to 1, on a scale that shows quiet sounds too. Falls back slowly,
// so that short notes can be seen.
ui_meter = function(_name, _x, _y, _w, _h, _level, _colour)
{
    _level = max(_level, 0.88 * (meter_levels[$ _name] ?? 0));
    meter_levels[$ _name] = _level;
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

hex_text = function(_value, _digits)
{
    var _text = "";
    repeat (_digits)
    {
        _text = string_char_at("0123456789ABCDEF", (_value & 15) + 1) + _text;
        _value = _value >> 4;
    }
    return "$" + _text;
}

byte_text = function(_value, _between)
{
    return hex_text(_value & 255, 2) + _between + string(_value);
}

// One echo setting: name, slider and value. _set is called with a new value.
echo_row = function(_name, _x, _y, _value, _low, _high, _set)
{
    ui_text(_x, _y, _name, c_white, 86);
    var _new = ui_slider(_name, _x + 90, _y, 170, 20, _value, _low, _high);
    if (_new != undefined) _set(round(_new));
    _new = ui_value(_name, _x + 266, _y, 84, 20, _value);
    if (_new != undefined) message = _set(_new) ? "" : "Not a valid value: " + _new;
}

set_volume_left = function(_v) { return link_volume ? spc_set_echo_volume(_v) : spc_set_echo_volume_left(_v); }
set_volume_right = function(_v) { return link_volume ? spc_set_echo_volume(_v) : spc_set_echo_volume_right(_v); }

// A plain, unfiltered echo on every channel, also for songs that have none.
echo_preset = function()
{
    spc_set_echo_volume(50);
    spc_set_echo_feedback(70);
    spc_set_echo_delay(6);
    spc_set_echo_fir([127, 0, 0, 0, 0, 0, 0, 0]);
    for (var _i = 0; _i < SPC_CHANNELS; _i++) spc_set_channel_echo(_i, true);
}
