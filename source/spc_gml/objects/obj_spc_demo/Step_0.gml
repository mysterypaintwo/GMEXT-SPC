if (!mouse_check_button(mb_left)) dragging = "";

// Keyboard, unless a value is being typed
if (editing == "")
{
    if (keyboard_check_pressed(vk_up)) move_selection(-1);
    if (keyboard_check_pressed(vk_down)) move_selection(1);
    if (keyboard_check_pressed(vk_left)) move_selection(-ROWS_PER_JUMP);
    if (keyboard_check_pressed(vk_right)) move_selection(ROWS_PER_JUMP);
    if (keyboard_check_pressed(vk_enter)) play_row(selected);
    if (keyboard_check_pressed(ord("S"))) spc_stop();
    if (keyboard_check_pressed(ord("R"))) spc_restore_song();
    if (keyboard_check_pressed(vk_space))
    {
        if (spc_is_paused()) spc_resume(); else spc_pause();
    }
    for (var _i = 0; _i < SPC_CHANNELS; _i++)
        if (keyboard_check_pressed(ord("1") + _i)) spc_set_channel_mute(_i, !spc_get_channel_mute(_i));
}

// Song list
scroll += 3 * (mouse_wheel_down() - mouse_wheel_up());
scroll = clamp(scroll, 0, max(0, array_length(rows) - list.rows));
if (mouse_check_button_pressed(mb_left)
    && point_in_rectangle(mouse_x, mouse_y, list.x, list.y, list.x + list.w - SCROLLBAR_WIDTH - 1, list.y + list.rows * row_height - 1))
    play_row(scroll + (mouse_y - list.y) div row_height);
