// Reads and writes the game's sounds.json. GameMaker does not keep the order of what
// is in a struct, so entries are written with a fixed order, and only those that
// have changed are replaced in the file. The rest of it stays as it is.

global.sound_table_order = [
    "Level", "VolumeLeft", "VolumeRight", "Feedback", "File", "Gain", "Pitch", "Speed", "Start", "Delay",
    "Length", "Repeat", "Endless", "FadeOut", "Centered", "EffectEcho", "Echo", "Filter", "ChannelsOn",
    "ChannelsOff", "Background", "Channel", "RepeatAfter", "Parts"
];

function sound_table_read_text(_path)
{
    var _buffer = buffer_load(_path);
    if (_buffer == -1) return "";
    var _text = buffer_get_size(_buffer) > 0 ? buffer_read(_buffer, buffer_text) : "";
    buffer_delete(_buffer);
    return _text;
}

function sound_table_write_text(_path, _text)
{
    var _buffer = buffer_create(string_byte_length(_text), buffer_fixed, 1);
    buffer_write(_buffer, buffer_text, _text);
    buffer_save(_buffer, _path);
    buffer_delete(_buffer);
}

/// @desc A number without needless zeros, with up to four decimals.
function sound_table_number(_value)
{
    var _text = string_trim(string_format(_value, 1, 4));
    while (string_ends_with(_text, "0")) _text = string_delete(_text, string_length(_text), 1);
    if (string_ends_with(_text, ".")) _text = string_delete(_text, string_length(_text), 1);
    return _text == "-0" ? "0" : _text;
}

/// @desc A value as JSON, on one line. Only the parts of a sound get a line each, if there are several.
function sound_table_value(_value)
{
    if (is_string(_value)) return "\"" + _value + "\"";
    if (is_bool(_value)) return _value ? "true" : "false";
    if (is_array(_value))
    {
        var _items = "";
        for (var _i = 0; _i < array_length(_value); _i++)
            _items += (_i > 0 ? ", " : "") + sound_table_value(_value[_i]);
        return "[" + _items + "]";
    }
    if (!is_struct(_value)) return sound_table_number(_value);

    var _names = [], _all = struct_get_names(_value);
    for (var _i = 0; _i < array_length(global.sound_table_order); _i++)
        if (struct_exists(_value, global.sound_table_order[_i])) array_push(_names, global.sound_table_order[_i]);
    for (var _i = 0; _i < array_length(_all); _i++) // what this project does not know yet
        if (!array_contains(_names, _all[_i])) array_push(_names, _all[_i]);

    var _text = "";
    for (var _i = 0; _i < array_length(_names); _i++)
    {
        var _member = _value[$ _names[_i]];
        var _json = sound_table_value(_member);
        if (_names[_i] == "Parts" && array_length(_member) > 1)
        {
            _json = "[";
            for (var _k = 0; _k < array_length(_member); _k++)
                _json += (_k > 0 ? "," : "") + "\n      " + sound_table_value(_member[_k]);
            _json += "\n    ]";
        }
        _text += (_i > 0 ? ", " : "") + "\"" + _names[_i] + "\": " + _json;
    }
    return "{" + _text + "}";
}

/// @desc An entry as it is in the file, without the comma after it.
function sound_table_entry(_name, _entry)
{
    return "\"" + _name + "\": " + sound_table_value(_entry);
}

/// @desc Puts an entry in the place of the one with the same name.
/// @returns {String|Undefined} The new text of the file. undefined if the entry is not in it
function sound_table_replace(_text, _name, _entry)
{
    var _start = string_pos("\n    \"" + _name + "\":", _text);
    if (_start == 0) return undefined;
    _start += 5;

    var _rest = string_copy(_text, _start, 4000); // much longer than any entry
    var _depth = 0, _length = 0;
    for (var _i = string_pos("{", _rest); _i <= string_length(_rest); _i++)
    {
        var _char = string_char_at(_rest, _i);
        if (_char == "{") _depth++;
        if (_char == "}" && --_depth == 0)
        {
            _length = _i;
            break;
        }
    }
    if (_length == 0) return undefined;
    return string_insert(sound_table_entry(_name, _entry), string_delete(_text, _start, _length), _start);
}

/// @desc Changes the gain that everything has in common.
/// @returns {String|Undefined} The new text of the file. undefined if it has none
function sound_table_replace_gain(_text, _gain)
{
    var _before = "\n  \"Gain\": ";
    var _start = string_pos(_before, _text);
    if (_start == 0) return undefined;
    _start += string_length(_before);
    var _end = string_pos_ext(",", _text, _start);
    return string_insert(sound_table_number(_gain), string_delete(_text, _start, _end - _start), _start);
}
