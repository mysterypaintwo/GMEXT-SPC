// SPDX-License-Identifier: MIT
// Usage: node web_test.js <song.spc>...
// Runs the finished SPC.js the way GameMaker's web targets call it. Prints a hash
// of the first 15 seconds of each song, to compare with other platforms.
const fs = require("fs"), path = require("path"), vm = require("vm");
const source = fs.readFileSync(path.join(__dirname, "../../spc_gml/extensions/SPC/SPC.js"), "utf8");
let failures = 0;
function check(ok, what) { if (!ok) { failures++; console.log("FAILED: " + what); } }

// sample_rate 0 stands for GX.games, which mixes by itself.
function open(sample_rate) {
    const world = { atob, btoa, TextDecoder, WebAssembly, console };
    if (sample_rate) world.AudioContext = function () { this.sampleRate = sample_rate; this.close = () => {}; };
    else world.g_stackEXTEnv = [];
    world.window = world;
    vm.runInNewContext(source, world);
    return world;
}

function sound(world, seconds) {
    const parts = [];
    for (let i = 0; i < seconds * 32000 / 512; i++) {
        check(world.__spc_native_render("", 512) === 512, "render");
        parts.push(Buffer.from(world.__spc_native_web_fetch(0), "base64"));
    }
    const all = Buffer.concat(parts);
    return new Int16Array(all.buffer, all.byteOffset, all.length / 2);
}

// Lets the extension prepare a song, like the game does every step.
function ready(world) {
    let steps = 0, slowest = 0;
    for (; steps < 2000; steps++) {
        const start = performance.now(), done = world.__spc_native_ready();
        slowest = Math.max(slowest, performance.now() - start);
        if (done) return [steps, slowest];
    }
    check(false, "ready");
    return [steps, slowest];
}

const gx = open(0);
check(gx.__spc_native_web_rate() === 32000, "GX.games rate");
check(gx.__spc_native_load(btoa("not a song"), 10, true) === 0, "rejects other files");
for (const file of process.argv.slice(2)) {
    const song = fs.readFileSync(file).toString("base64");
    check(gx.__spc_native_info_load(song, 0) === 1, "tags of " + file);
    check(typeof gx.__spc_native_info_string(0) === "string", "title of " + file);
    check(gx.__spc_native_load(song, 0, true) === 1, "load " + file);
    let hash = 14695981039346656037n;
    for (const s of sound(gx, 15).subarray(0, 960000)) hash = BigInt.asUintN(64, (hash ^ BigInt(s & 0xffff)) * 1099511628211n);
    console.log(hash.toString(16).padStart(16, "0") + " " + file);
    // Starting later: the same sound as when playing until there.
    gx.__spc_native_load(song, 0, true);
    const whole = sound(gx, 5);
    gx.__spc_native_load(song, 0, true);
    gx.__spc_native_start_at(0, 3.2 * 64000, 0);
    ready(gx);
    check(gx.__spc_native_start_tick() === 3.2 * 64000, "start tick");
    const part = sound(gx, 1);
    check(part.every((x, i) => x === whole[3.2 * 64000 + i]), "start at a tick: " + file);
    gx.__spc_native_load(song, 0, true);
    gx.__spc_native_start_at(1, 0, 0);
    const [steps, slowest] = ready(gx);
    console.log(`  loop point ${(gx.__spc_native_start_tick() / 64000).toFixed(3)} s, found in ${steps} steps, ${slowest.toFixed(1)} ms at most`);
    gx.__spc_native_load(song, 0, true);
    sound(gx, 1);
    const meters = Buffer.from(gx.__spc_native_web_fetch(1), "base64");
    check(meters.length === 2600, "meters");
    for (let i = 0; i < 66; i++) check(Number.isFinite(meters.readFloatLE(i * 4)), "meter " + i);
}

// A sound effect, first alone and then on the song's fourth channel.
if (process.argv[2]) {
    const file = fs.readFileSync(process.argv[2]).toString("base64");
    const level = s => Math.sqrt(s.reduce((sum, x) => sum + x * x, 0) / s.length);
    gx.__spc_native_unload();
    const id = gx.__spc_native_sfx_play(file, 0, 3, 1);
    check(id > 0 && gx.__spc_native_sfx_playing(id) === 1, "effect");
    for (const setting of [0, 1, 2]) check(gx.__spc_native_sfx_set(id, setting, setting === 2 ? 0 : 1) === 1, "effect setting");
    let peak = 0;
    for (let i = 0; i < 300; i++) {
        check(gx.__spc_native_render("", 512) === 0, "no song");
        const part = Buffer.from(gx.__spc_native_web_fetch(0), "base64");
        for (let at = 0; at < part.length; at += 2) peak = Math.max(peak, Math.abs(part.readInt16LE(at)));
    }
    check(peak > 100, "effect is heard");
    gx.__spc_native_load(file, 0, true);
    sound(gx, 1);
    const meters = Buffer.from(gx.__spc_native_web_fetch(1), "base64");
    check(meters.readFloatLE((66 + 9 * 64 + 3) * 4) === id, "effect is on its channel");
    gx.__spc_native_sfx_stop(0);
    sound(gx, 1);
    check(gx.__spc_native_sfx_playing(0) === 0, "effect stops");
}

// Other rates: the right length, the same loudness, and normalizing in steps.
for (const rate of process.argv[2] ? [48000, 44100] : []) {
    const song = fs.readFileSync(process.argv[2]).toString("base64");
    const level = s => Math.sqrt(s.reduce((sum, x) => sum + x * x, 0) / s.length);
    const world = open(rate);
    gx.__spc_native_load(song, 0, true);
    world.__spc_native_load(song, 0, true);
    const a = sound(gx, 8), b = sound(world, 8);
    check(Math.abs(b.length / 2 - a.length / 2 * rate / 32000) < 40, "length at " + rate);
    check(Math.abs(20 * Math.log10(level(b) / level(a))) < 0.5, "loudness at " + rate + ": " + 20 * Math.log10(level(b) / level(a)));
    world.__spc_native_set_normalize(true, -18);
    const [steps, slowest] = ready(world);
    check(world.__spc_native_normalize_db() !== 0, "normalizing");
    console.log(`${rate} Hz: measured in ${steps} steps, ${slowest.toFixed(1)} ms at most; gain ${world.__spc_native_normalize_db().toFixed(2)} dB`);
}
console.log(failures + " failures");
process.exit(failures ? 1 : 0);
