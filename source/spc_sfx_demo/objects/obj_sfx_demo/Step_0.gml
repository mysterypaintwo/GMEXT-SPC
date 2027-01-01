if (!mouse_check_button(mb_left)) dragging = "";

if (keyboard_check_pressed(vk_space) && effect_row >= 0) play_effect(effect_row);
if (keyboard_check_pressed(vk_down)) step_effect(1);
if (keyboard_check_pressed(vk_up)) step_effect(-1);
if (keyboard_check_pressed(vk_right)) step_effect(ROWS_PER_JUMP);
if (keyboard_check_pressed(vk_left)) step_effect(-ROWS_PER_JUMP);
if (keyboard_check_pressed(ord("S"))) spc_sfx_stop();
if (keyboard_check_pressed(ord("M"))) spc_stop();
if (keyboard_check_pressed(ord("0"))) channel = SPC_SFX_OWN_CHANNEL;
if (keyboard_check_pressed(ord("9"))) channel = SPC_SFX_FREE_CHANNEL;
if (keyboard_check_pressed(ord("E"))) channel = SPC_SFX_EXTRA_CHANNEL;
for (var _i = 0; _i < SPC_CHANNELS; _i++)
    if (keyboard_check_pressed(ord("1") + _i)) channel = _i;
