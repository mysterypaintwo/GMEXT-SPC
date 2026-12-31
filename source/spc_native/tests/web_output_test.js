// SPDX-License-Identifier: MIT
// Usage: node web_output_test.js <song.spc> <effect.spc>
// Runs the sound output of the finished SPC.js, with one of Node's threads in
// place of the browser's audio thread. Checks that it sounds like the queue version, goes
// on while the game is busy, and gives way to the queue where it can't work.
const fs = require("fs"), path = require("path"), vm = require("vm");
const threads = require("worker_threads");
const source = fs.readFileSync(path.join(__dirname, "../../spc_gml/extensions/SPC/SPC.js"), "utf8");
const [song, effect] = process.argv.slice(2).map((file) => fs.readFileSync(file).toString("base64"));
const RATE = 48000, SECONDS = 4;
let failures = 0;
function check(ok, what) { if (!ok) { failures++; console.log("FAILED: " + what); } }
const sleep = (ms) => new Promise((done) => setTimeout(done, ms));
function freeze(ms) { const end = performance.now() + ms; while (performance.now() < end); }

const [Open, Close, Running, Hold, Release, Pause, Volume, Position] = [0, 1, 2, 3, 4, 5, 6, 7];

// Runs the AudioWorklet in real time and records what it plays.
const audio_thread = `
const { parentPort, workerData } = require("worker_threads"), vm = require("vm");
let Processor, processor, played = 0, running = false, last = 0;
const record = new Float32Array(workerData.record), port = { postMessage: (m) => parentPort.postMessage(m) };
class AudioWorkletProcessor { constructor() { this.port = port; } }
const world = { AudioWorkletProcessor, sampleRate: ${RATE}, registerProcessor: (n, c) => { Processor = c; } };
if (workerData.wasm) world.WebAssembly = WebAssembly;
vm.runInNewContext((workerData.wasm ? "" : "WebAssembly = undefined;") + workerData.code, world);
processor = new Processor();
parentPort.on("message", (m) => {
    if (m.running === undefined) port.onmessage({ data: m.data });
    else { running = m.running; last = performance.now(); }
});
setInterval(() => {
    if (!running) return;
    for (const now = performance.now(); last < now; last += 128000 / ${RATE}) {
        const out = [new Float32Array(128), new Float32Array(128)];
        processor.process([], [out]);
        for (let i = 0; i < 128 && played * 2 < record.length; i++, played++) {
            record[played * 2] = out[0][i];
            record[played * 2 + 1] = out[1][i];
        }
    }
}, 2);`;

function browser(can) {
    const record = new Float32Array(new SharedArrayBuffer(RATE * 2 * 4 * 20)), urls = [];
    let audio;
    class AudioContext {
        constructor() {
            this.sampleRate = RATE; this.state = "suspended"; this.destination = {};
            if (can.no_worklet) return;
            this.audioWorklet = { addModule: async (url) => {
                if (can.no_module) throw new Error("not allowed here");
                audio = new threads.Worker(audio_thread, { eval: true, workerData: { code: urls[url], record: record.buffer, wasm: !can.no_wasm } });
                audio.on("error", (e) => check(false, "audio thread: " + e));
                if (this.state === "running") this.resume();
            } };
        }
        async resume() { this.state = "running"; if (audio) audio.postMessage({ running: true }); }
        async suspend() { this.state = "suspended"; if (audio) audio.postMessage({ running: false }); }
        close() {}
    }
    class AudioWorkletNode {
        constructor() {
            this.port = { postMessage: (data) => audio.postMessage({ data }) };
            audio.on("message", (data) => this.port.onmessage({ data }));
        }
        connect() {}
    }
    const listeners = {}, listen = (name, run) => { listeners[name] = run; };
    const world = {
        atob, btoa, TextDecoder, WebAssembly, AudioContext, AudioWorkletNode,
        Blob: class { constructor(parts) { this.text = parts.join(""); } },
        URL: { createObjectURL: (blob) => urls.push(blob.text) - 1 },
        console: { log: (t) => { world.said = t; }, error: console.error },
        document: { hidden: false, addEventListener: listen }, addEventListener: listen
    };
    world.window = world;
    vm.runInNewContext(source, world);
    return { world, record, listeners, stop: () => audio && audio.terminate() };
}

async function until(ready, what) {
    for (let i = 0; i < 2000; i++) { if (ready()) return; await sleep(5); }
    check(false, "took too long: " + what);
}

async function test_output() {
    const { world: w, record, listeners, stop } = browser({});
    const output = (what, a = 0, b = 0) => w.__spc_native_output(what, a, b);
    check(w.__spc_native_info_load(song, 0) === 1, "tags");

    // All of this comes before the player has started, and must not get lost.
    w.__spc_native_set_normalize(1, -18);
    check(output(Open) === 1 && output(Running) === 1, "opens");
    check(w.__spc_native_load(btoa("not a song"), 10, 1) === 0, "rejects other files");
    check(w.__spc_native_sfx_play(btoa("not a song"), 10, -1, 1) === 0, "rejects other effects");
    output(Hold);
    check(w.__spc_native_load(song, 0, 1) === 1, "loads");
    w.__spc_native_start_at(0, 64000 * 3, 0);
    check(w.__spc_native_ready() === 0, "is not ready yet");
    output(Release);
    await until(() => w.__spc_native_ready(), "ready");
    check(w.__spc_native_start_tick() === 64000 * 3, "start tick");
    check(w.__spc_native_normalize_db() !== 0, "normalizes");
    const gain = w.__spc_native_normalize_db();

    await sleep(300);
    let before = output(Position);
    check(before >= 96000, "starts in the right place");
    freeze(1500); // the player goes on; the news about it comes in afterwards
    await sleep(20);
    const went_on = (output(Position) - before) / 32000;
    console.log("frozen for 1.5 s, the song went on for " + went_on.toFixed(2) + " s");
    check(went_on > 1.4 && went_on < 1.7, "goes on while the game is busy");
    await sleep(Math.max(0, SECONDS * 1000 - 1800));

    // The same as what the queue version gives GameMaker, sample for sample.
    const queue = browser({ no_worklet: true }), q = queue.world;
    q.__spc_native_set_normalize(1, -18);
    q.__spc_native_load(song, 0, 1);
    q.__spc_native_start_at(0, 64000 * 3, 0);
    while (!q.__spc_native_ready());
    check(q.__spc_native_normalize_db() === gain, "same normalizing");
    const parts = [];
    for (let i = 0; i < SECONDS * 125 / 2; i++) { q.__spc_native_render("", 512); parts.push(Buffer.from(q.__spc_native_web_fetch(0), "base64")); }
    const all = Buffer.concat(parts), expected = new Int16Array(all.buffer, all.byteOffset, all.length / 2);
    const got = Int16Array.from(record, (x) => x * 32768);
    const loud = (s) => s.findIndex((x) => Math.abs(x) > 200);
    const shift = loud(got) - loud(expected);
    let worst = 0;
    for (let i = loud(expected) + 2000; i < RATE * 2 * (SECONDS - 1.2); i++) worst = Math.max(worst, Math.abs(got[i + shift] - expected[i]));
    console.log("largest difference from the queue version: " + worst + " of 32768");
    check(shift % 2 === 0 && worst <= 64, "sounds the same, without gaps");

    // Effects. Answers are right at once, although the player is on another thread.
    const id = w.__spc_native_sfx_play(effect, 0, -2, 1);
    check(id === 1 && w.__spc_native_sfx_playing(id) === 1 && w.__spc_native_sfx_playing(0) === 1, "effect plays");
    check(w.__spc_native_sfx_set(id, 6, 0.2) === 1, "effect changes");
    await sleep(100);
    const meters = Buffer.from(w.__spc_native_web_fetch(1), "base64");
    check(meters.length === 2600, "meters");
    check([...Array(8).keys()].some((i) => meters.readFloatLE((642 + i) * 4) === id), "meters show the effect");
    await sleep(400);
    check(w.__spc_native_sfx_playing(id) === 0 && w.__spc_native_sfx_playing(-1) === 0, "effect ends");
    check(w.__spc_native_sfx_set(id, 0, 2) === 0, "effect is over");
    const second = w.__spc_native_sfx_play(effect, 0, -2, 1);
    w.__spc_native_sfx_stop(second);
    check(second === 2 && w.__spc_native_sfx_playing(second) === 0, "effect stops");

    const own = w.__spc_native_echo_param(2);
    w.__spc_native_set_echo_param(2, own ^ 1, 1);
    check(w.__spc_native_echo_param(2) === (own ^ 1), "echo setting at once");
    await sleep(100);
    check(w.__spc_native_echo_param(2) === (own ^ 1), "echo setting later");
    w.__spc_native_set_echo_param(2, 0, 0);

    output(Pause, 1);
    await sleep(100);
    before = output(Position);
    await sleep(150);
    check(output(Position) === before, "pauses");
    output(Pause, 0);
    await sleep(150);
    check(output(Position) > before, "goes on");

    w.document.hidden = true;
    listeners.visibilitychange();
    await sleep(100);
    before = output(Position);
    await sleep(200);
    check(output(Position) === before && output(Running) === 1, "silent in a hidden tab");
    w.document.hidden = false;
    listeners.visibilitychange();
    await sleep(200);
    check(output(Position) > before, "goes on in a visible one");

    w.__spc_native_load(song, 0, 1);
    check(output(Position) === 0 && w.__spc_native_ready() === 0, "nothing old is said about a new song");
    await until(() => w.__spc_native_ready(), "second song");
    check(output(Position) < 32000, "second song starts at its beginning");
    w.__spc_native_unload();
    output(Close);
    check(output(Running) === 0, "closes");
    stop();
    queue.stop();
}

// Where it turns out not to work, the queue has to get the song that was started.
async function test_fallback(can, name) {
    const { world: w, stop } = browser(can);
    w.__spc_native_output(Open, 0, 0);
    w.__spc_native_set_gain(3);
    w.__spc_native_load(song, 0, 1);
    w.__spc_native_start_at(0, 64000, 0);
    await sleep(200);
    check(w.__spc_native_output(Running, 0, 0) === 0 && w.__spc_native_output(Open, 0, 0) === 0, name + ": says so");
    check(/GameMaker plays the sound/.test(w.said || ""), name + ": log");
    await until(() => w.__spc_native_ready(), name + ": ready");
    check(w.__spc_native_start_tick() === 64000, name + ": start tick");
    check(w.__spc_native_render("", 512) === 512, name + ": renders the song");
    check(w.__spc_native_sfx_play(effect, 0, -2, 1) > 0, name + ": plays effects");
    stop();
}

(async () => {
    await test_output();
    await test_fallback({ no_module: true }, "module refused");
    await test_fallback({ no_wasm: true }, "no WebAssembly on the audio thread");
    console.log(failures + " failures");
    process.exit(failures ? 1 : 0);
})();
