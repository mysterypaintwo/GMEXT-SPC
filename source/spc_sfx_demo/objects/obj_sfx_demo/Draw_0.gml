var _clicked = ui_list(songs, song_row, spc_is_playing());
if (_clicked >= 0) play_song(_clicked);
_clicked = ui_list(effects, effect_row, spc_sfx_is_playing(last_effect));
if (_clicked >= 0) play_effect(_clicked);

// ---- What effects play on ----
var _x = 590, _y = 10;
ui_text(_x, _y, "Play effects on channel", c_yellow);
_y += 24;
if (ui_button(_x, _y, 62, 28, "Own (0)", channel == SPC_SFX_OWN_CHANNEL)) channel = SPC_SFX_OWN_CHANNEL;
if (ui_button(_x + 66, _y, 68, 28, "Free (9)", channel == SPC_SFX_FREE_CHANNEL)) channel = SPC_SFX_FREE_CHANNEL;
if (ui_button(_x + 138, _y, 76, 28, "Extra (E)", channel == SPC_SFX_EXTRA_CHANNEL)) channel = SPC_SFX_EXTRA_CHANNEL;
for (var _i = 0; _i < SPC_CHANNELS; _i++)
    if (ui_button(_x + 222 + _i * 42, _y, 38, 28, string(_i + 1), channel == _i)) channel = _i;
_y += 34;
ui_text(_x, _y, "Effects that need several also take the ones after it. Extra: none of the song's.", c_ltgray);

// ---- Channels ----
_y += 34;
ui_text(_x + 24, _y, "Heard on it", c_ltgray);
ui_text(_x + 270, _y, "Level (L / R)", c_ltgray);
ui_text(_x + 420, _y, "Waveform", c_ltgray);
for (var _i = 0; _i < SPC_CHANNELS; _i++)
{
    var _cy = _y + 26 + _i * 42;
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
_y = 470;
ui_text(_x, _y, "Volume " + string(round(spc_get_volume())) + "%");
var _volume = ui_slider("volume", _x + 130, _y, 200, spc_get_volume(), 100);
if (dragging == "volume") spc_set_volume(_volume);
ui_text(_x + 350, _y, "Effects x " + string_format(sfx_gain, 1, 1));
sfx_gain = ui_slider("sfx_gain", _x + 480, _y, 190, sfx_gain, 4);

// These, like the gain, also change the effect that is playing.
_y += 28;
ui_text(_x, _y, "Pitch " + (sfx_semitones > 0 ? "+" : "") + string_format(sfx_semitones, 1, 1));
sfx_semitones = ui_centre_slider("sfx_semitones", _x + 130, _y, 200, sfx_semitones, 24);
ui_text(_x + 350, _y, "Speed x " + string_format(sfx_speed, 1, 2));
var _doublings = ui_centre_slider("sfx_speed", _x + 480, _y, 190, log2(sfx_speed), 2);
if (dragging == "sfx_speed") { sfx_speed = power(2, _doublings); tape = false; }

_y += 28;
ui_text(_x, _y, "Pan " + (sfx_pan < 0 ? "left " : (sfx_pan > 0 ? "right " : "")) + string_format(abs(sfx_pan), 1, 2));
sfx_pan = ui_centre_slider("sfx_pan", _x + 130, _y, 200, sfx_pan, 1);
var _switched = ui_button(_x + 350, _y - 2, 180, 24, "Speed follows pitch", tape);
if (_switched) tape = !tape;
var _reset = ui_button(_x + 540, _y - 2, 130, 24, "Reset (R)") || keyboard_check_pressed(ord("R"));
if (_reset) { sfx_semitones = 0; sfx_speed = 1; sfx_pan = 0; }
if (_switched || _reset || string_starts_with(dragging, "sfx_")) update_effect();

_y += 32;
if (ui_button(_x, _y, 112, 24, "Stop song (M)")) spc_stop();
if (ui_button(_x + 118, _y, 112, 24, spc_is_paused() ? "Resume song" : "Pause song"))
{
    if (spc_is_paused()) spc_resume(); else spc_pause();
}
if (ui_button(_x + 236, _y, 130, 24, "Stop effects (S)")) spc_sfx_stop();
if (ui_button(_x + 372, _y, 130, 24, sfx_paused ? "Resume effect (P)" : "Pause effect (P)", sfx_paused) || keyboard_check_pressed(ord("P")))
{
    sfx_paused = !sfx_paused;
    if (sfx_paused) spc_sfx_pause(last_effect); else spc_sfx_resume(last_effect);
}
ui_text(_x + 510, _y + 3, string(spc_get_buffers() * 16) + " ms ahead");
if (ui_button(_x + 610, _y, 28, 24, "-")) spc_set_buffers(spc_get_buffers() - 1);
if (ui_button(_x + 642, _y, 28, 24, "+")) spc_set_buffers(spc_get_buffers() + 1);

_y += 36;
ui_text(_x, _y, "Less prepared: effects start sooner. More: no gaps if the game stutters.\nIt changes the next time playing starts after silence.", c_ltgray);
_y += 54;
ui_text(_x, _y, "Click a song or an effect.   Space: effect again   Arrows: other effects\n0-9, E: channel for effects   S: stop effects   M: stop song", c_ltgray);
if (message != "") ui_text(_x, _y + 44, message, #FF8080);
