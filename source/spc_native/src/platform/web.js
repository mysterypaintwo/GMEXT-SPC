// SPDX-License-Identifier: MIT
// Copyright (c) 2026 mysterypaint
//
// SPC player for GameMaker's HTML5 and GX.games targets. Built by
// spc_native/build.sh from src/platform/web.js; edit that, not the copy in the
// extension.
//
// GameMaker calls the global functions at the end. They are the ones in
// gm_api.cpp, except that files arrive as base64 text instead of an address,
// and that sound and meters are collected with __spc_native_web_fetch().

var __spc_web = (function () {
    var wasm = null, memory = null;

    function bytes_of(text) {
        var raw = atob(text), bytes = new Uint8Array(raw.length);
        for (var i = 0; i < raw.length; i++) bytes[i] = raw.charCodeAt(i);
        return bytes;
    }

    // Memory can move when it grows, so views must not be kept.
    function view(address, size) { return new Uint8Array(memory.buffer, address, size); }

    function base64(address, size) {
        return btoa(String.fromCharCode.apply(null, view(address, size)));
    }

    function string_at(address) {
        var all = new Uint8Array(memory.buffer), end = address;
        while (all[end]) end++;
        return new TextDecoder().decode(all.subarray(address, end));
    }

    // Calls run(address, size) with a copy of the file.
    function with_file(text, run) {
        if (!wasm) return 0;
        var bytes = bytes_of(text), address = wasm.web_alloc(bytes.length);
        if (!address) return 0;
        view(address, bytes.length).set(bytes);
        var result = run(address, bytes.length);
        wasm.web_free(address);
        return result;
    }

    // The rate GameMaker should play at. GX.games mixes like the desktop
    // versions do. The HTML5 runner is best served with the browser's own rate;
    // its queues go no higher than 48000.
    var rate = 32000;
    if (typeof g_stackEXTEnv === "undefined") { // only exists on GX.games
        try {
            var context = new (window.AudioContext || window.webkitAudioContext)();
            rate = Math.min(context.sampleRate, 48000);
            if (context.close) context.close();
        } catch (e) {} // no sound at all, then
    }

    function start(instance) {
        wasm = instance.exports;
        memory = wasm.memory;
        wasm._initialize();
        wasm.web_set_rate(rate);
    }

    var imports = { wasi_snapshot_preview1: {} };
    var code = bytes_of("@WASM@");
    function import_stubs(module) { // system calls that are never reached
        WebAssembly.Module.imports(module).forEach(function (i) {
            imports[i.module][i.name] = function () { throw new Error("SPC: unexpected call of " + i.name); };
        });
        return imports;
    }
    try {
        var module = new WebAssembly.Module(code);
        start(new WebAssembly.Instance(module, import_stubs(module)));
    } catch (e) { // some browsers insist on doing this in the background
        WebAssembly.compile(code).then(function (module) {
            return WebAssembly.instantiate(module, import_stubs(module));
        }).then(start).catch(function (e) { console.error("SPC: can't start:", e); });
    }

    var monitor_bytes = 2600, monitor = 0;

    return {
        rate: rate,
        // Plain functions: only numbers go in and out.
        call: function (name, a, b, c) { return wasm ? wasm[name](+a, +b, +c) : 0; },
        load: function (file, loop) {
            return with_file(file, function (address, size) {
                // Sound effects carry on across songs, and must not be interrupted.
                if (!wasm.__spc_native_sfx_playing(-1)) wasm.web_set_rate(rate);
                return wasm.__spc_native_load(address, size, +loop);
            });
        },
        sfx_play: function (file, channel, gain) {
            return with_file(file, function (address, size) {
                return wasm.__spc_native_sfx_play(address, size, +channel, +gain);
            });
        },
        info_load: function (file) {
            return with_file(file, function (address, size) { return wasm.__spc_native_info_load(address, size); });
        },
        info_string: function (field) { return wasm ? string_at(wasm.__spc_native_info_string(+field)) : ""; },
        render: function (frames) { return wasm ? wasm.web_render(frames) : 0; },
        fetch: function (what) {
            if (!wasm) return "";
            if (what == 0) return base64(wasm.web_sound(), wasm.web_sound_bytes());
            monitor = monitor || wasm.web_alloc(monitor_bytes);
            wasm.__spc_native_monitor(monitor, 0);
            return base64(monitor, monitor_bytes);
        }
    };
})();

function __spc_native_load(file, size, loop) { return __spc_web.load(file, loop); }
function __spc_native_unload() { return __spc_web.call("__spc_native_unload"); }
function __spc_native_start_at(kind, a, b) { return __spc_web.call("__spc_native_start_at", kind, a, b); }
function __spc_native_start_tick() { return __spc_web.call("__spc_native_start_tick"); }
function __spc_native_render(unused, frames) { return __spc_web.render(frames); }
function __spc_native_output(command, a, b) { return 0; } // the queue plays the sound here
function __spc_native_sfx_play(file, size, channel, gain) { return __spc_web.sfx_play(file, channel, gain); }
function __spc_native_sfx_stop(effect) { return __spc_web.call("__spc_native_sfx_stop", effect); }
function __spc_native_sfx_playing(effect) { return __spc_web.call("__spc_native_sfx_playing", effect); }
function __spc_native_sfx_set(effect, setting, value) { return __spc_web.call("__spc_native_sfx_set", effect, setting, value); }
function __spc_native_sfx_set_gain(db) { return __spc_web.call("__spc_native_sfx_set_gain", db); }
function __spc_native_set_echo(level) { return __spc_web.call("__spc_native_set_echo", level); }
function __spc_native_set_echo_param(setting, value, enabled) { return __spc_web.call("__spc_native_set_echo_param", setting, value, enabled); }
function __spc_native_echo_param(setting) { return __spc_web.call("__spc_native_echo_param", setting); }
function __spc_native_set_channel_mute(channel, muted) { return __spc_web.call("__spc_native_set_channel_mute", channel, muted); }
function __spc_native_monitor(unused, offset) { return 0; }
function __spc_native_set_gain(db) { return __spc_web.call("__spc_native_set_gain", db); }
function __spc_native_set_normalize(enabled, target) { return __spc_web.call("__spc_native_set_normalize", enabled, target); }
function __spc_native_ready() { return __spc_web.call("__spc_native_ready"); }
function __spc_native_normalize_db() { return __spc_web.call("__spc_native_normalize_db"); }
function __spc_native_info_load(file, size) { return __spc_web.info_load(file); }
function __spc_native_info_string(field) { return __spc_web.info_string(field); }
function __spc_native_info_real(field) { return __spc_web.call("__spc_native_info_real", field); }
function __spc_native_web_rate() { return __spc_web.rate; }
function __spc_native_web_fetch(what) { return __spc_web.fetch(what); }
