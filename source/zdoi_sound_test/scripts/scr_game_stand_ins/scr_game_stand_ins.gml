// What the game's sound scripts expect from the rest of the game. Those scripts are
// exact copies: change them in the game and run sync_from_game.py.

#macro GAME_FILE_SOUNDS global.sounds_file
#macro GAME_DIR_SPC "spc\\"

// The game's own table if it is on this computer, or else the copy in this project.
global.sounds_file = "data/sounds.json";
global.sounds_file_is_games = false;
if (file_exists("game_table.txt"))
{
    var _path = string_trim(sound_table_read_text("game_table.txt"));
    if (file_exists(_path))
    {
        global.sounds_file = _path;
        global.sounds_file_is_games = true;
    }
}

// The volume settings the game has before the player changes them.
global.music_vol = 0.7;
global.sfx_cuts_bgm = false; // the game's SFX Cuts Off BGM option
global.sfx_vol = 1;
global.paused = false;

/// @desc The tester has no sprite, so its position is its center.
function obj_center_x()
{
    return x;
}
