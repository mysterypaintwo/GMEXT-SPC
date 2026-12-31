var _clicked = ui_list(songs, song_row, spc_is_playing());
if (_clicked >= 0) play_song(_clicked);
_clicked = ui_list(effects, effect_row, spc_sfx_is_playing(last_effect));
if (_clicked >= 0) play_effect(_clicked);

// ---- What effects play on ----
var _x = 590, _y = 10;
ui_text(_x, _y, "Play effects on channel", c_yellow);
_y += 24;
if (ui_button(_x, _y, 140, 28, "Its own (0)", channel == SPC_SFX_OWN_CHANNEL)) channel = SPC_SFX_OWN_CHANNEL;
for (var _i = 0; _i < SPC_CHANNELS; _i++)
    if (ui_button(_x + 150 + _i * 50, _y, 44, 28, string(_i + 1), channel == _i)) channel = _i;
_y += 34;
ui_text(_x, _y, "Effects that need several channels also take the ones after it.", c_ltgray);

// ---- Channels ----
_y += 34;
ui_text(_x + 24, _y, "Heard on it", c_ltgray);
ui_text(_x + 270, _y, "Level (L / R)", c_ltgray);
ui_text(_x + 420, _y, "Waveform", c_ltgray);
for (var _i = 0; _i < SPC_CHANNELS; _i++)
{
    var _cy = _y + 26 + _i * 46;
    var _state = spc_get_channel_state(_i);
    var _colour = _state.effect != 0 ? #F0A030 : #40C060;
    var _name = "-";
    if (_state.effect != 0) _name = effect_names[$ string(_state.effect)] ?? "Effect";
    else if (spc_is_playing()) _name = "Song";
    if (channel == _i) ui_box(_x - 6, _cy - 3, 682, 40, #202830);
    ui_text(_x, _cy + 8, string(_i + 1));
    ui_text(_x + 24, _cy + 8, ui_fit(_name, 180), _state.effect != 0 ? _colour : c_white);
    var _muted = spc_get_channel_mute(_i); // leaves the channel free for effects
    if (ui_button(_x + 208, _cy + 4, 54, 26, "Mute", _muted)) spc_set_channel_mute(_i, !_muted);
    ui_meter("L" + string(_i), _x + 270, _cy + 4, 140, 12, _state.left, _colour);
    ui_meter("R" + string(_i), _x + 270, _cy + 18, 140, 12, _state.right, _colour);
    ui_scope(_x + 420, _cy, 250, 34, spc_get_channel_scope(_i), _colour);
}

// ---- Everything else ----
_y = 504;
ui_text(_x, _y, "Volume " + string(round(spc_get_volume())) + "%");
var _volume = ui_slider("volume", _x + 130, _y, 200, spc_get_volume(), 100);
if (dragging == "volume") spc_set_volume(_volume);
ui_text(_x + 350, _y, "Effects x " + string_format(sfx_gain, 1, 1));
sfx_gain = ui_slider("sfx_gain", _x + 480, _y, 190, sfx_gain, 4); // for the next effect

_y += 32;
if (ui_button(_x, _y, 130, 24, "Stop song (M)")) spc_stop();
if (ui_button(_x + 140, _y, 130, 24, spc_is_paused() ? "Resume song" : "Pause song"))
{
    if (spc_is_paused()) spc_resume(); else spc_pause();
}
if (ui_button(_x + 280, _y, 150, 24, "Stop effects (S)")) spc_sfx_stop();
ui_text(_x + 450, _y + 3, "Prepared: " + string(spc_get_buffers() * 16) + " ms");
if (ui_button(_x + 600, _y, 30, 24, "-")) spc_set_buffers(spc_get_buffers() - 1);
if (ui_button(_x + 636, _y, 30, 24, "+")) spc_set_buffers(spc_get_buffers() + 1);

_y += 36;
ui_text(_x, _y, "Less prepared: effects start sooner. More: no gaps if the game stutters.\nIt changes the next time playing starts after silence.", c_ltgray);
_y += 54;
ui_text(_x, _y, "Click a song or an effect.   Space: effect again   Up/Down: other effects\n0-8: channel for effects   S: stop effects   M: stop song", c_ltgray);
if (message != "") ui_text(_x, _y + 48, message, #FF8080);
