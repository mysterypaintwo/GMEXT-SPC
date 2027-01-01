var _on = #207040, _off = #404040, _red = #903030;
hint = "";

// ---- Song list ----
var _list_w = list.w - SCROLLBAR_WIDTH;
scroll = ui_scrollbar("song list", list.x + _list_w, list.y, list.rows * row_height, scroll, array_length(rows), list.rows);
for (var _i = 0; _i < list.rows && scroll + _i < array_length(rows); _i++)
{
    var _row = scroll + _i, _y = list.y + _i * row_height;
    var _heading = rows[_row].file == "";
    if (_row == selected) ui_box(list.x, _y, _list_w, row_height, #404040);
    var _indent = _heading ? 4 : 18;
    ui_text(list.x + _indent, _y, rows[_row].label,
        _heading ? c_yellow : (_row == current && spc_is_playing() ? c_aqua : c_white), _list_w - _indent - 4);
}

if (array_length(rows) == 0) draw_text_ext(list.x + 4, list.y, "No songs found.\n\n" + NO_SPC_HELP, row_height, _list_w - 8);

// ---- Song and overall sound ----
var _x = 355, _y = 10;
var _state = !spc_is_playing() ? "Stopped" : (spc_is_paused() ? "Paused" : "Playing");
var _time = "";
if (info != undefined)
{
    // Songs from tools/dump_spc.py have no artist or length in their tags.
    _state += ": " + info.title + (info.artist != "" ? " - " + info.artist : "");
    _time = time_text(spc_get_position(true));
    if (info.length > 0) _time += " / " + time_text(info.length + info.fade);
}
if (message != "") ui_text(_x, _y, message, #FF8080, 640);
else
{
    // The time stays in view while a long title scrolls.
    var _title_w = min(string_width(_state), 640 - string_width("   " + _time));
    ui_text(_x, _y, _state, c_white, _title_w);
    ui_text(_x + _title_w, _y, "   " + _time);
}

if (ui_button(1010, _y, 60, 20, spc_is_paused() ? "Resume" : "Pause", _off)) { if (spc_is_paused()) spc_resume(); else spc_pause(); }
if (ui_button(1075, _y, 45, 20, "Stop", _off)) spc_stop();
if (ui_button(1125, _y, 45, 20, "Loop", loop ? _on : _off)) loop = !loop; // for the next song
if (ui_button(1175, _y, 95, 20, "Normalize", spc_get_normalize() ? _on : _off)) spc_set_normalize(!spc_get_normalize());

ui_text(_x, 42, "Volume " + string(round(spc_get_volume())) + "%", c_white, 103);
var _new = ui_slider("volume", _x + 105, 42, 180, 20, spc_get_volume(), 0, 100);
if (_new != undefined) spc_set_volume(_new);
ui_text(_x + 310, 42, "Echo mix " + string(round(spc_get_echo())) + "%", c_white, 123);
_new = ui_slider("echo", _x + 435, 42, 165, 20, spc_get_echo(), 0, 100);
if (_new != undefined) spc_set_echo(_new);
ui_text(_x + 625, 42, "Gain " + string(round(spc_get_gain())) + " dB", c_white, 100);
_new = ui_slider("gain", _x + 725, 42, 190, 20, spc_get_gain(), -24, 24);
if (_new != undefined) spc_set_gain(round(_new));

// ---- Channels ----
ui_text(_x + 170, 74, "Level (L / R)", c_ltgray, 138);
ui_text(_x + 310, 74, "Echo send (L / R)", c_ltgray, 168);
ui_text(_x + 480, 74, "Waveform", c_ltgray, 290);
ui_text(_x + 780, 74, "Sample   Pitch", c_ltgray);
for (var _i = 0; _i < SPC_CHANNELS; _i++)
{
    var _cy = 96 + _i * 40;
    var _channel = spc_get_channel_state(_i);
    var _muted = spc_get_channel_mute(_i), _echo = spc_get_channel_echo(_i);
    ui_text(_x, _cy + 7, string(_i + 1), c_white, 14);
    if (ui_button(_x + 16, _cy + 3, 60, 28, _muted ? "Muted" : "Mute", _muted ? _red : _off)) spc_set_channel_mute(_i, !_muted);
    if (ui_button(_x + 80, _cy + 3, 80, 28, _echo ? "Echo on" : "Echo off", _echo ? _on : _off)) spc_set_channel_echo(_i, !_echo);
    ui_meter("L" + string(_i), _x + 170, _cy + 4, 130, 12, _channel.left, #40C060);
    ui_meter("R" + string(_i), _x + 170, _cy + 18, 130, 12, _channel.right, #40C060);
    ui_meter("EL" + string(_i), _x + 310, _cy + 4, 160, 12, _channel.echo_left, #C08030);
    ui_meter("ER" + string(_i), _x + 310, _cy + 18, 160, 12, _channel.echo_right, #C08030);
    ui_scope(_x + 480, _cy, 290, 34, spc_get_channel_scope(_i), _muted ? c_gray : #40C060);
    if (_channel.envelope > 0)
        ui_text(_x + 780, _cy + 7, hex_text(_channel.sample, 2) + "      " + hex_text(_channel.pitch, 4));
}

// ---- Echo unit ----
var _echo = spc_get_echo_settings();
_y = 424;
ui_text(_x, _y, "Echo unit", c_yellow, 88);
if (ui_button(_x + 90, _y, 110, 20, link_volume ? "L/R linked" : "L/R separate", link_volume ? _on : _off)) link_volume = !link_volume;
if (ui_button(_x + 206, _y, 144, 20, "Try an echo", _off)) echo_preset();
if (ui_button(_x + 400, _y, 230, 20, "Use the song's own echo", _off)) { spc_reset_echo(); message = ""; }
if (ui_button(_x + 640, _y, 110, 20, "Unmute all", _off)) for (var _i = 0; _i < SPC_CHANNELS; _i++) spc_set_channel_mute(_i, false);
if (ui_button(_x + 760, _y, 155, 20, "Restore song (R)", _off)) { spc_restore_song(); message = ""; }

echo_row("Volume L", _x, 454, _echo.volume_left, -128, 127, set_volume_left);
echo_row("Volume R", _x, 480, _echo.volume_right, -128, 127, set_volume_right);
echo_row("Feedback", _x, 506, _echo.feedback, -128, 127, spc_set_echo_feedback);
echo_row("Delay", _x, 532, _echo.delay, 0, 15, spc_set_echo_delay);
ui_text(_x + 90, 556, string(_echo.delay * 16) + " ms between repeats", c_white, 300);

ui_text(_x + 400, 454, "Filter (FIR)", c_ltgray);
for (var _i = 0; _i < 8; _i++)
{
    var _fx = _x + 400 + _i * 65, _name = "FIR " + string(_i);
    _new = ui_slider(_name, _fx, 476, 61, 76, _echo.fir[_i], -128, 127, true);
    if (_new != undefined) spc_set_echo_fir_tap(_i, round(_new));
    _new = ui_value(_name, _fx, 554, 61, 42, _echo.fir[_i], "\n");
    if (_new != undefined) message = spc_set_echo_fir_tap(_i, _new) ? "" : "Not a valid value: " + _new;
}

var _heard = spc_get_echo_state();
ui_text(_x, 596, "Echo L", c_white, 86);
ui_text(_x, 620, "Echo R", c_white, 86);
ui_meter("echo L", _x + 90, 598, 260, 16, _heard.left, #C08030);
ui_meter("echo R", _x + 90, 622, 260, 16, _heard.right, #C08030);
ui_scope(_x + 400, 602, 516, 48, spc_get_echo_scope(), #C08030);

ui_text(_x, 664, hint != "" ? hint : "Click a song to play it, or arrow keys and Enter.  Space: pause  S: stop  R: restore  1-8: mute", c_ltgray);

// ---- Where songs start ----
_y = 690;
ui_text(_x, _y, "Start at", c_white, 78);
var _places = ["Beginning", "Loop point", "Note"], _px = _x + 80;
for (var _i = 0; _i < 3; _i++)
{
    var _w = _i == 2 ? 55 : 95;
    if (ui_button(_px, _y, _w, 20, _places[_i], start_from == _places[_i] ? _on : _off))
    {
        start_from = _places[_i];
        play_row(selected);
    }
    _px += _w + 5;
}
start_note = ui_stepper(_px, _y, start_note, 1, 999);
ui_text(_px + 80, _y, "of channel", c_white, 93);
start_channel = ui_stepper(_px + 175, _y, start_channel + 1, 1, 8) - 1; // shown as 1 to 8
ui_text(_x + 600, _y, "Song gain " + string_format(song_gain, 1, 1), c_white, 138);
_new = ui_slider("song gain", _x + 740, _y, 175, 20, song_gain, 0, 4);
if (_new != undefined) song_gain = round(_new * 10) / 10; // for the next song
