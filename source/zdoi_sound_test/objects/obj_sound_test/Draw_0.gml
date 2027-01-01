// A click elsewhere, or on another number, ends typing.
if (mouse_check_button_pressed(mb_left)) editing = "";

var _clicked = ui_list(songs, song);
if (_clicked != "") play_song(_clicked);
_clicked = ui_list(effects, effect);
if (_clicked != "")
{
    if (_clicked != effect) sound_stop(effect);
    play_effect(_clicked);
}

var _x = 520, _compare = false;
var _state = global.spc_song == noone ? "Click a song and an effect to play them." : "Playing " + song + (spc_is_paused() ? " (paused)" : "");
if (no_spc_files) _state = "No SPC files found. " + NO_SPC_HELP;
ui_text(_x, 10, _state, no_spc_files ? #FF8080 : c_white, 410);
if (ui_button(_x + 420, 10, 70, 20, spc_is_paused() ? "Resume" : "Pause"))
{
    if (spc_is_paused()) sound_resume(song); else sound_pause(song);
}
if (ui_button(_x + 496, 10, 90, 20, "Stop song")) sound_stop(song);
if (ui_button(_x + 592, 10, 104, 20, "Stop SFX")) stop_effects();
if (ui_button(_x + 702, 10, 208, 20, comparing ? "Now: original (C)" : "Now: your version (C)", comparing ? #705020 : UI_OFF)) _compare = true;

draw_mix(_x, 40);
draw_song(_x, 70);
draw_channels(_x, 146);
draw_echo(_x, 392);
draw_effect(_x, 592);
draw_files(10, 704);
ui_text(_x, 778, "Numbers: type and Enter, or mouse wheel. Space: effect again, Arrows: others, S/M: stop effects/song", c_ltgray);

if (editing == "")
{
    if (keyboard_check_pressed(vk_space)) play_effect(effect);
    if (keyboard_check_pressed(vk_down)) step_effect(1);
    if (keyboard_check_pressed(vk_up)) step_effect(-1);
    if (keyboard_check_pressed(vk_right)) step_effect(ROWS_PER_JUMP);
    if (keyboard_check_pressed(vk_left)) step_effect(-ROWS_PER_JUMP);
    if (keyboard_check_pressed(ord("S"))) stop_effects();
    if (keyboard_check_pressed(ord("M"))) sound_stop(song);
    if (keyboard_check_pressed(ord("C"))) _compare = true;
}
if (_compare) compare();
if (!mouse_check_button(mb_left)) dragging = "";
