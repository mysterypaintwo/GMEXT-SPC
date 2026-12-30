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
    const meters = Buffer.from(gx.__spc_native_web_fetch(1), "base64");
    check(meters.length === 2568, "meters");
    for (let i = 0; i < 66; i++) check(Number.isFinite(meters.readFloatLE(i * 4)), "meter " + i);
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
    let steps = 0, slowest = 0;
    for (; steps < 1000; steps++) {
        const start = performance.now(), ready = world.__spc_native_ready();
        slowest = Math.max(slowest, performance.now() - start);
        if (ready) break;
    }
    check(steps < 1000 && world.__spc_native_normalize_db() !== 0, "normalizing");
    console.log(`${rate} Hz: measured in ${steps} steps, ${slowest.toFixed(1)} ms at most; gain ${world.__spc_native_normalize_db().toFixed(2)} dB`);
}
console.log(failures + " failures");
process.exit(failures ? 1 : 0);
