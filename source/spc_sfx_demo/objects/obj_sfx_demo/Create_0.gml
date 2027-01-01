// Plays sound effects on top of songs. Both come from the included files folder
// "spc", as tools/dump_spc.py writes them: spc/<game>/music and spc/<game>/sfx.

// Effects should be heard soon after the click, so prepare less sound in advance.
spc_set_buffers(4);

// Shown when there are no SPC files.
#macro NO_SPC_HELP "Put your own game ROMs (.sfc or .smc) in this repository's \"tools\" folder, close GameMaker, and run: python3 tools/dump_spc.py"

// ---- What there is to play ----
songs = { title: "Songs", rows: [], scroll: 0, x: 10, w: 300 };
effects = { title: "Sound effects", rows: [], scroll: 0, x: 320, w: 250 };
list_top = 34;
list_rows = 33;
row_height = 20;
#macro SCROLLBAR_WIDTH 12
#macro TICKER_SPEED 50         // pixels per second, for text that is too long
#macro TICKER_GAP 60           // pixels between its end and its beginning
#macro TICKER_WAIT 1500        // milliseconds before it starts to move
#macro ROWS_PER_JUMP 5         // for the left and right arrow keys
read_tags = true;

// Adds a game's files to a list, under a heading. A row is { label, file, data };
// a heading has no file. Effects are kept in memory, so that they start at once.
add_files = function(_list, _game, _files)
{
    if (array_length(_files) == 0) return;
    array_sort(_files, true);
    array_push(_list.rows, { label: _game, file: "", data: -1 });
    var _heading = array_last(_list.rows);
    for (var _i = 0; _i < array_length(_files); _i++)
    {
        // Labels come from the files' own tags: some platforms rename included files.
        var _info = read_tags ? spc_get_info(_files[_i]) : undefined;
        var _label = _info == undefined ? "" : _info.title;
        if (_label == "") _label = string_replace_all(filename_change_ext(filename_name(_files[_i]), ""), "_", " ");
        else if (_info.game != "") _heading.label = _info.game;
        array_push(_list.rows, { label: _label, file: _files[_i], data: -1 });
    }
}

find_files = function(_folder)
{
    var _files = [];
    for (var _file = file_find_first(_folder + "*.spc", 0); _file != ""; _file = file_find_next())
        array_push(_files, _folder + _file);
    file_find_close();
    return _files;
}

var _games = [];
for (var _dir = file_find_first("spc/*", fa_directory); _dir != ""; _dir = file_find_next())
    if (directory_exists("spc/" + _dir)) array_push(_games, _dir);
file_find_close();
array_sort(_games, true);
for (var _i = 0; _i < array_length(_games); _i++)
{
    add_files(songs, _games[_i], find_files("spc/" + _games[_i] + "/music/"));
    add_files(effects, _games[_i], find_files("spc/" + _games[_i] + "/sfx/"));
}

// Android and web browsers can't list included files. There, take the names from
// a text file with one per line, such as spc/zelda3/sfx/1-01.spc.
if (array_length(songs.rows) + array_length(effects.rows) == 0 && file_exists("spc_files.txt"))
{
    read_tags = false; // too slow for so many files there
    var _names = {};
    var _text = file_text_open_read("spc_files.txt");
    while (!file_text_eof(_text))
    {
        var _name = string_trim(file_text_readln(_text));
        var _parts = string_split(_name, "/");
        if (array_length(_parts) != 4) continue;
        // The list has every game, also those that were never dumped.
        _names[$ _parts[1]] ??= { music: [], sfx: [], found: file_exists(_name) };
        array_push(_names[$ _parts[1]][$ _parts[2]], _name);
    }
    file_text_close(_text);
    _games = struct_get_names(_names);
    array_sort(_games, true);
    for (var _i = 0; _i < array_length(_games); _i++)
    {
        if (!_names[$ _games[_i]].found) continue;
        add_files(songs, _games[_i], _names[$ _games[_i]].music);
        add_files(effects, _games[_i], _names[$ _games[_i]].sfx);
    }
}

// ---- Playing ----
channel = SPC_SFX_OWN_CHANNEL;  // where effects play
sfx_gain = 1;
sfx_semitones = 0;              // pitch, up or down
sfx_speed = 1;
sfx_pan = 0;
sfx_paused = false;
tape = false;                   // speed follows pitch
song_row = -1;
effect_row = -1;
last_effect = 0;
effect_names = {};              // by the number spc_sfx_play() returned
message = array_length(songs.rows) + array_length(effects.rows) > 0 ? ""
    : "Nothing to play yet. " + NO_SPC_HELP;

play_song = function(_row)
{
    var _song = songs.rows[_row];
    message = spc_play(_song.file) ? "" : "Could not play " + _song.file;
    song_row = _row;
}

play_effect = function(_row)
{
    var _effect = effects.rows[_row];
    if (_effect.data == -1 && file_exists(_effect.file)) _effect.data = buffer_load(_effect.file);
    last_effect = _effect.data == -1 ? 0 : spc_sfx_play(_effect.data, channel, sfx_gain, sfx_pitch(), sfx_pan, sfx_speed);
    message = last_effect != 0 ? "" : "Could not play " + _effect.file;
    if (last_effect != 0) effect_names[$ string(last_effect)] = _effect.label;
    effect_row = _row;
    sfx_paused = false;
}

// Semitones as the factor that the extension takes.
sfx_pitch = function()
{
    return power(2, sfx_semitones / 12);
}

// Passes the sliders on to the effect that is playing.
update_effect = function()
{
    if (tape) sfx_speed = sfx_pitch();
    spc_sfx_set_pitch(last_effect, sfx_pitch());
    spc_sfx_set_speed(last_effect, sfx_speed);
    spc_sfx_set_pan(last_effect, sfx_pan);
    spc_sfx_set_gain(last_effect, sfx_gain);
}

// Plays the effect a number of rows further down the list, stepping over headings.
step_effect = function(_distance)
{
    var _count = array_length(effects.rows), _direction = sign(_distance);
    if (_count == 0) return;
    var _row = clamp(effect_row + _distance, 0, _count - 1);
    while (_row >= 0 && effects.rows[_row].file == "") _row += _direction;
    if (_row < 0) _row = 1; // the first row is a heading
    if (_row == effect_row) return;
    play_effect(_row);
    effects.scroll = clamp(effects.scroll, _row - list_rows + 1, max(0, _row - 1));
}

// ---- A tiny user interface, drawn and clicked in the Draw event ----
dragging = "";
tickers = {};                   // text that scrolls, by its place
drag_offset = 0;                // where on a scrollbar's handle the mouse is
levels = {};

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

// Returns true when clicked.
ui_button = function(_x, _y, _w, _h, _label, _on = false)
{
    var _colour = _on ? #207040 : #404040;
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

// Returns the value, changed while it is being dragged.
ui_slider = function(_name, _x, _y, _w, _value, _high)
{
    ui_box(_x, _y, _w, 20, #303030);
    if (ui_over(_x, _y, _w, 20) && mouse_check_button_pressed(mb_left)) dragging = _name;
    if (dragging == _name) _value = _high * clamp((mouse_x - _x) / _w, 0, 1);
    if (_value > 0) ui_box(_x, _y, _w * _value / _high, 20, #30A0C0);
    return _value;
}

// A slider with its neutral value in the middle.
ui_centre_slider = function(_name, _x, _y, _w, _value, _reach)
{
    ui_box(_x, _y, _w, 20, #303030);
    if (ui_over(_x, _y, _w, 20) && mouse_check_button_pressed(mb_left)) dragging = _name;
    if (dragging == _name) _value = _reach * clamp((mouse_x - _x) / _w * 2 - 1, -1, 1);
    var _middle = _x + _w / 2, _length = _w / 2 * _value / _reach;
    if (abs(_length) >= 1) ui_box(min(_middle, _middle + _length), _y, abs(_length), 20, #30A0C0);
    ui_box(_middle, _y, 1, 20, #808080);
    return _value;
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

// Returns the row that was clicked, or -1.
ui_list = function(_list, _playing_row, _playing)
{
    ui_text(_list.x, 10, _list.title, c_yellow, _list.w - 10);
    var _count = array_length(_list.rows);
    if (_count == 0) draw_text_ext(_list.x + 4, list_top, "None found.\n\n" + NO_SPC_HELP, row_height, _list.w - 20);
    var _h = list_rows * row_height, _w = _list.w - SCROLLBAR_WIDTH;
    if (ui_over(_list.x, list_top, _list.w, _h)) _list.scroll += 3 * (mouse_wheel_down() - mouse_wheel_up());
    _list.scroll = clamp(_list.scroll, 0, max(0, _count - list_rows));
    _list.scroll = ui_scrollbar("scroll " + _list.title, _list.x + _w, list_top, _h, _list.scroll, _count, list_rows);
    var _clicked = -1;
    for (var _i = 0; _i < list_rows && _list.scroll + _i < _count; _i++)
    {
        var _row = _list.scroll + _i, _y = list_top + _i * row_height;
        var _heading = _list.rows[_row].file == "";
        var _hover = !_heading && ui_over(_list.x, _y, _w, row_height);
        if (_row == _playing_row) ui_box(_list.x, _y, _w, row_height, #404040);
        else if (_hover) ui_box(_list.x, _y, _w, row_height, #282828);
        var _indent = _heading ? 4 : 18;
        ui_text(_list.x + _indent, _y, _list.rows[_row].label,
            _heading ? c_ltgray : (_row == _playing_row && _playing ? c_aqua : c_white), _w - _indent - 4);
        if (_hover && mouse_check_button_pressed(mb_left)) _clicked = _row;
    }
    return _clicked;
}
