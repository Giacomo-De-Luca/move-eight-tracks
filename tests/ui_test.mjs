// Tests ui.js with stand-ins for Schwung: what it draws and what it says.
// Needs Node. No Move is needed.
import { readFileSync } from "node:fs";
import assert from "node:assert/strict";

const file = new URL("../src/ui.js", import.meta.url);
const lines = readFileSync(file, "utf8").split("\n");
const at = lines.findIndex((l) => l.startsWith("import "));
const rest = lines.filter((l, i) => i !== at);
assert.equal(lines[at], "import { announce } from '/data/UserData/schwung/shared/screen_reader.mjs';");

function open(status, path = "") {
    const s = { status, said: [], drawn: [], sent: [], files: {}, closed: 0 };
    const g = {
        host_tool_file_path: path,
        host_module_get_param: () => s.status,
        host_module_set_param: (k, v) => s.sent.push(k + " " + v),
        host_exit_module: () => s.closed++,
        shadow_request_exit: () => {},
        host_write_file: (name, text) => { s.files[name] = text; },
        clear_screen: () => { s.drawn = []; },
        print: (x, y, text) => s.drawn.push(text),
        announce: (text) => s.said.push(text),
    };
    new Function("globalThis", ...Object.keys(g).filter((k) => k !== "host_tool_file_path"), rest.join("\n"))(
        g, ...Object.entries(g).filter(([k]) => k !== "host_tool_file_path").map(([, v]) => v));
    g.init();
    s.tick = (n = 1) => { while (n--) g.tick(); };
    s.press = (cc) => { g.onMidiMessageInternal([0xB0, cc, 127]); g.onMidiMessageInternal([0xB0, cc, 0]); };
    s.init = g.init;
    return s;
}

const HELP = "Minus shows tracks 5 to 8. Plus shows tracks 1 to 4. Back closes this page";
let s = open("Maximum is already 8|Showing tracks 1-4");
assert.deepEqual(s.said, []);
s.tick(5);
assert.deepEqual(s.said, ["8 Tracks. Maximum is already 8. Showing tracks 1 to 4. " + HELP]);
assert.ok(s.drawn.includes("Showing tracks 1-4"));
s.press(54); s.press(55);
assert.deepEqual(s.sent, ["show 5-8", "show 1-4"]);
s.status = "Maximum is already 8|Showing tracks 5-8"; s.tick(5);
s.status = "Maximum is already 8|Showing tracks 1-4"; s.tick(5);
assert.deepEqual(s.said.slice(1), ["Showing tracks 5 to 8", "Showing tracks 1 to 4"]);
s.init(); s.tick();
assert.equal(s.said.length, 4);
assert.ok(s.said[3].startsWith("8 Tracks. "));
s.press(51);
assert.equal(s.closed, 1);

s = open("", ""); s.tick(3);
assert.deepEqual(s.said, []);

// Opened by the start-up script: silent when all is well, spoken when not.
s = open("Maximum: 4 -> 8|Showing tracks 1-4", "startup"); s.tick();
assert.deepEqual([s.said, s.closed, Object.keys(s.files).length], [[], 1, 1]);
s = open("Not Move 2.1.6|Nothing changed|", "startup"); s.tick(60);
assert.deepEqual([s.said, s.closed, Object.keys(s.files).length], [["8 Tracks. Not Move 2.1.6. Nothing changed. " + HELP], 1, 0]);

console.log("ui.js: all checks passed");
