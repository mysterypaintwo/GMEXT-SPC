// SPDX-License-Identifier: MIT
// Copyright (c) 2026 mysterypaint
//
// SPC player for GameMaker's HTML5 and GX.games targets. Built by
// spc_native/build.sh from src/platform/web.js; edit that, not the copy in the
// extension.
//
// Where the browser allows it, the player runs in an AudioWorklet, which is on the
// browser's audio thread, so sound goes on while the game is busy. Otherwise
// GameMaker's audio queue plays it, as fetched from the player on the page's thread.
//
// GameMaker calls the global functions at the end. They are the ones in
// gm_api.cpp, except that files arrive as base64 text instead of an address,
// and that sound and meters are collected with __spc_native_web_fetch().

var __spc_web = (function () {
    var wasm = null, memory = null;
    var code = bytes_of("@WASM@");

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

    // ---- The extension's own sound output ----

    // Runs on the browser's audio thread, so it must not use anything from outside.
    // Carries out the commands of the game. Returns the function that makes sound.
    // (Not a Web Worker: in Safari, what one sends to the audio thread has to wait
    // while the page is busy.)
    function audio_thread_player(port, rate) {
        var CHUNK = 320;                // frames at the SNES's rate, rendered at once: 10 ms
        var METERS = 2600, ECHO_SETTINGS = 20;
        // How much of a song to work through each time while getting it ready, in seconds.
        // Less while effects are heard, which must not break up.
        var PREPARE = 0.15, PREPARE_BESIDES = 0.03;
        var wasm = null, meters, preparing = false;
        var left = new Float32Array(0), right = left, at = 0; // what has been rendered
        var done = 0;                   // the last commands carried out
        var effects = [];

        function with_file(bytes, run) {
            var address = wasm.web_alloc(bytes.length);
            new Uint8Array(wasm.memory.buffer, address, bytes.length).set(bytes);
            run(address, bytes.length);
            wasm.web_free(address);
        }

        // The game can't wait for answers, so it is told everything it might ask.
        function report() {
            effects = effects.filter(function (id) { return wasm.__spc_native_sfx_playing(id); });
            wasm.__spc_native_monitor(meters, 0);
            var echo = [];
            for (var i = 0; i < ECHO_SETTINGS; i++) echo.push(wasm.__spc_native_echo_param(i));
            port.postMessage({
                done: done,
                ready: !preparing,
                start_tick: wasm.__spc_native_start_tick(),
                normalize_db: wasm.__spc_native_normalize_db(),
                position: wasm.__spc_native_output(7, 0, 0),
                song_over: wasm.__spc_native_output(8, 0, 0),
                effects: effects,
                sounding: wasm.__spc_native_sfx_playing(-1),
                echo: echo,
                meters: new Uint8Array(wasm.memory.buffer, meters, METERS).slice()
            });
        }

        function carry_out(command) {
            var name = command[0];
            if (name === "load") with_file(command[1], function (address, size) {
                wasm.__spc_native_load(address, size, command[2]);
            });
            else if (name === "sfx_play") with_file(command[1], function (address, size) {
                effects.push(wasm.__spc_native_sfx_play(address, size, command[2], command[3]));
            });
            else wasm[name](command[1], command[2], command[3]);
        }

        function render() {
            wasm.web_play(CHUNK);
            var frames = wasm.web_sound_bytes() / 4;
            var sound = new Int16Array(wasm.memory.buffer, wasm.web_sound(), frames * 2);
            if (left.length !== frames) { left = new Float32Array(frames); right = new Float32Array(frames); }
            for (var i = 0; i < frames; i++) {
                left[i] = sound[i * 2] / 32768;
                right[i] = sound[i * 2 + 1] / 32768;
            }
            at = 0;
        }

        port.onmessage = function (e) {
            if (e.data.commands) {
                e.data.commands.forEach(carry_out);
                done = e.data.number;
                preparing = !wasm.web_prepare(0);
                report();
                return;
            }
            Promise.resolve().then(function () { // so that it is caught if there is no WebAssembly
                return WebAssembly.compile(e.data.code);
            }).then(function (module) {
                var imports = {};
                WebAssembly.Module.imports(module).forEach(function (i) {
                    imports[i.module] = imports[i.module] || {};
                    imports[i.module][i.name] = function () { throw new Error("SPC: unexpected call of " + i.name); };
                });
                return WebAssembly.instantiate(module, imports);
            }).then(function (instance) {
                instance.exports._initialize();
                instance.exports.web_set_rate(rate);
                meters = instance.exports.web_alloc(METERS);
                wasm = instance.exports;
                port.postMessage("started");
            }).catch(function (e) { port.postMessage("failed: " + e); });
        };

        return function (out) {
            if (!wasm) return;
            if (preparing) {
                preparing = !wasm.web_prepare(wasm.__spc_native_sfx_playing(-1) ? PREPARE_BESIDES : PREPARE);
                if (!preparing) report();
            }
            for (var i = 0, size = out[0].length; i < size;) {
                if (at >= left.length) {
                    render();
                    report();
                }
                var n = Math.min(size - i, left.length - at);
                out[0].set(left.subarray(at, at + n), i);
                if (out[1]) out[1].set(right.subarray(at, at + n), i);
                i += n;
                at += n;
            }
        };
    }

    // The class is text, because GameMaker's compiler may not know classes.
    function worklet_code() {
        return "registerProcessor('spc', class extends AudioWorkletProcessor {" +
            "constructor() { super(); this.play = (" + audio_thread_player + ")(this.port, sampleRate); }" +
            "process(inputs, outputs) { this.play(outputs[0]); return true; }" +
            "});";
    }

    function url_of(text) { return URL.createObjectURL(new Blob([text], { type: "text/javascript" })); }

    // Starts the player. Commands given meanwhile are kept until it is ready.
    function new_output(context) {
        var opened = false, failed = false, started = false;
        var held = 0, commands = [];        // not sent yet
        var number = 0;                     // of the last commands sent
        var waiting = [];                   // sent before the player had started
        var state = { done: 0, ready: false, start_tick: 0, normalize_db: 0, position: 0, song_over: 0, effects: [], sounding: 0, echo: [], meters: null };
        var song = null, song_number = 0;   // what was loaded last, and in which commands
        var effects = {}, last_effect = 0;  // effects that may be playing, and in which commands they started
        var echo = {};                      // settings the player has not reported back yet
        var node;

        // Something isn't possible here after all. The game notices that running() is
        // false, and has GameMaker play the sound from then on.
        function fail(why) {
            if (failed) return;
            failed = true;
            console.log("SPC: GameMaker plays the sound, as the browser can't do it on its own thread (" + why + ").");
            if (context.close) context.close();
            if (!song || !wasm) return;
            load_here(song.file, song.loop);
            if (song.start) wasm.__spc_native_start_at(song.start[0], song.start[1], song.start[2]);
        }

        // Browsers want a click or key press first, and phones also stop the sound for calls.
        // In a hidden tab the game stands still, so the sound does too.
        function update_context() {
            if (failed) return;
            var wanted = opened && !document.hidden;
            if (wanted === (context.state === "running")) return;
            var change = wanted ? context.resume() : context.suspend();
            if (change && change.catch) change.catch(function () {});
        }
        ["pointerdown", "pointerup", "mousedown", "touchend", "keydown"].forEach(function (name) {
            window.addEventListener(name, update_context, true);
        });
        document.addEventListener("visibilitychange", update_context);

        function send() {
            if (held > 0 || !commands.length) return;
            var message = { commands: commands, number: ++number };
            commands = [];
            if (started) node.port.postMessage(message);
            else waiting.push(message);
        }
        function command(list) {
            if (failed) return;
            commands.push(list);
            send();
        }
        // The number the commands given now are going to have.
        function next_number() { return number + 1; }

        function on_state(new_state) {
            state = new_state;
            Object.keys(effects).forEach(function (id) {
                if (state.done >= effects[id] && state.effects.indexOf(+id) < 0) delete effects[id];
            });
            Object.keys(echo).forEach(function (i) { if (state.done >= echo[i].number) delete echo[i]; });
        }

        context.audioWorklet.addModule(url_of(worklet_code())).then(function () {
            node = new AudioWorkletNode(context, "spc", { numberOfInputs: 0, outputChannelCount: [2] });
            node.onprocessorerror = function () { fail("audio thread"); };
            node.port.onmessage = function (e) {
                if (typeof e.data !== "string") on_state(e.data);
                else if (e.data === "started") {
                    started = true;
                    waiting.forEach(function (message) { node.port.postMessage(message); });
                    waiting = [];
                } else fail(e.data);
            };
            node.connect(context.destination);
            node.port.postMessage({ code: code });
        }).catch(fail);

        return {
            is_open: function () { return opened && !failed; },
            command: command,
            // Numbered as in Output::Command in gm_api.cpp.
            control: function (what, a, b) {
                switch (what) {
                case 0: opened = !failed; update_context(); return opened ? 1 : 0;
                case 1: opened = false; update_context(); return 1;
                case 2: return opened && !failed ? 1 : 0;
                case 3: held++; return 1;
                case 4: held = Math.max(held - 1, 0); send(); return 1;
                case 7: return state.done >= song_number ? state.position : 0;
                case 8: return state.done >= song_number ? state.song_over : 0;
                default: command(["__spc_native_output", what, a, b]); return 1;
                }
            },
            load: function (file, loop) {
                song = { file: file, loop: loop };
                song_number = next_number();
                command(["load", bytes_of(file), loop]);
                return 1;
            },
            unload: function () {
                song = null;
                command(["__spc_native_unload"]);
                return 1;
            },
            start_at: function (kind, a, b) {
                if (song) song.start = [kind, a, b];
                command(["__spc_native_start_at", kind, a, b]);
                return 1;
            },
            ready: function () { return state.done >= song_number && state.ready ? 1 : 0; },
            start_tick: function () { return state.start_tick; },
            normalize_db: function () { return state.done >= song_number ? state.normalize_db : 0; },
            // The player counts effects the same way.
            sfx_play: function (file, channel, gain) {
                effects[++last_effect] = next_number();
                command(["sfx_play", bytes_of(file), channel, gain]);
                return last_effect;
            },
            sfx_stop: function (effect) {
                if (effect == 0) effects = {};
                else delete effects[effect];
                command(["__spc_native_sfx_stop", effect]);
                return 1;
            },
            sfx_playing: function (effect) {
                if (effect > 0) return effects[effect] ? 1 : 0;
                return Object.keys(effects).length || (effect < 0 && state.sounding) ? 1 : 0;
            },
            sfx_set: function (effect, setting, value) {
                if (!effects[effect] || value !== value) return 0;
                command(["__spc_native_sfx_set", effect, setting, value]);
                return 1;
            },
            set_echo_param: function (setting, value, enabled) {
                delete echo[setting];
                if (enabled >= 0.5) echo[setting] = { number: next_number(), value: value };
                command(["__spc_native_set_echo_param", setting, value, enabled]);
            },
            echo_param: function (setting) { return echo[setting] ? echo[setting].value : state.echo[setting] || 0; },
            meters: function () { return state.meters; }
        };
    }

    // Null if the browser can't play the extension's own sound output, see below.
    var output = null;

    // The rate GameMaker should play at, if it does. GX.games mixes like the desktop
    // versions do. The HTML5 runner is best served with the browser's own rate;
    // its queues go no higher than 48000.
    var rate = 32000;
    try {
        // 20 ms leave the audio thread some room when an effect or a song starts.
        var context = new (window.AudioContext || window.webkitAudioContext)({ latencyHint: 0.02 });
        if (typeof g_stackEXTEnv === "undefined") rate = Math.min(context.sampleRate, 48000); // only exists on GX.games
        // Browsers only offer audioWorklet to pages from https or localhost.
        if (context.audioWorklet) output = new_output(context);
        else if (context.close) context.close();
    } catch (e) {} // no sound at all, then

    function start(instance) {
        wasm = instance.exports;
        memory = wasm.memory;
        wasm._initialize();
        wasm.web_set_rate(rate);
    }

    var imports = { wasi_snapshot_preview1: {} };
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

    function text_of(bytes) { return btoa(String.fromCharCode.apply(null, bytes)); }

    function load_here(file, loop) {
        return with_file(file, function (address, size) {
            // Sound effects carry on across songs, and must not be interrupted.
            if (!wasm.__spc_native_sfx_playing(-1)) wasm.web_set_rate(rate);
            return wasm.__spc_native_load(address, size, loop);
        });
    }

    function is_spc(file) { return with_file(file, function (address, size) { return wasm.web_is_spc(address, size); }); }

    var monitor_bytes = 2600, monitor = 0;

    // Plain functions: only numbers go in and out.
    function call(name, a, b, c) { return wasm ? wasm[name](+a, +b, +c) : 0; }

    function is_open() { return output && output.is_open(); }

    return {
        rate: rate,
        call: call,
        // A setting that is kept for later. Both players get it, whichever is in use.
        set: function (name, a, b, c) {
            if (output) output.command([name, +a, +b, +c]);
            return call(name, a, b, c);
        },
        // What only the player in use has to do or know.
        ask: function (what, a, b, c) {
            return is_open() ? output[what](+a, +b, +c) : call("__spc_native_" + what, a, b, c);
        },
        control: function (what, a, b) { return output ? output.control(+what, +a, +b) : 0; },
        load: function (file, loop) {
            if (!is_open()) return load_here(file, +loop);
            return is_spc(file) ? output.load(file, +loop) : 0;
        },
        sfx_play: function (file, channel, gain) {
            if (is_open()) return is_spc(file) ? output.sfx_play(file, +channel, +gain) : 0;
            return with_file(file, function (address, size) {
                return wasm.__spc_native_sfx_play(address, size, +channel, +gain);
            });
        },
        set_echo_param: function (setting, value, enabled) {
            if (output) output.set_echo_param(+setting, +value, +enabled);
            return call("__spc_native_set_echo_param", setting, value, enabled);
        },
        info_load: function (file) {
            return with_file(file, function (address, size) { return wasm.__spc_native_info_load(address, size); });
        },
        info_string: function (field) { return wasm ? string_at(wasm.__spc_native_info_string(+field)) : ""; },
        render: function (frames) { return wasm ? wasm.web_render(frames) : 0; },
        fetch: function (what) {
            if (!wasm) return "";
            if (what == 0) return base64(wasm.web_sound(), wasm.web_sound_bytes());
            if (is_open()) return text_of(output.meters() || new Uint8Array(monitor_bytes));
            monitor = monitor || wasm.web_alloc(monitor_bytes);
            wasm.__spc_native_monitor(monitor, 0);
            return base64(monitor, monitor_bytes);
        }
    };
})();

function __spc_native_load(file, size, loop) { return __spc_web.load(file, loop); }
function __spc_native_unload() { return __spc_web.ask("unload"); }
function __spc_native_start_at(kind, a, b) { return __spc_web.ask("start_at", kind, a, b); }
function __spc_native_start_tick() { return __spc_web.ask("start_tick"); }
function __spc_native_render(unused, frames) { return __spc_web.render(frames); }
function __spc_native_output(command, a, b) { return __spc_web.control(command, a, b); }
function __spc_native_sfx_play(file, size, channel, gain) { return __spc_web.sfx_play(file, channel, gain); }
function __spc_native_sfx_stop(effect) { return __spc_web.ask("sfx_stop", effect); }
function __spc_native_sfx_playing(effect) { return __spc_web.ask("sfx_playing", effect); }
function __spc_native_sfx_set(effect, setting, value) { return __spc_web.ask("sfx_set", effect, setting, value); }
function __spc_native_sfx_set_gain(db) { return __spc_web.set("__spc_native_sfx_set_gain", db); }
function __spc_native_set_echo(level) { return __spc_web.set("__spc_native_set_echo", level); }
function __spc_native_set_echo_param(setting, value, enabled) { return __spc_web.set_echo_param(setting, value, enabled); }
function __spc_native_echo_param(setting) { return __spc_web.ask("echo_param", setting); }
function __spc_native_set_channel_mute(channel, muted) { return __spc_web.set("__spc_native_set_channel_mute", channel, muted); }
function __spc_native_monitor(unused, offset) { return 0; }
function __spc_native_set_gain(db) { return __spc_web.set("__spc_native_set_gain", db); }
function __spc_native_set_normalize(enabled, target) { return __spc_web.set("__spc_native_set_normalize", enabled, target); }
function __spc_native_ready() { return __spc_web.ask("ready"); }
function __spc_native_normalize_db() { return __spc_web.ask("normalize_db"); }
function __spc_native_info_load(file, size) { return __spc_web.info_load(file); }
function __spc_native_info_string(field) { return __spc_web.info_string(field); }
function __spc_native_info_real(field) { return __spc_web.call("__spc_native_info_real", field); }
function __spc_native_web_rate() { return __spc_web.rate; }
function __spc_native_web_fetch(what) { return __spc_web.fetch(what); }
