/* Shows what dsp.so found and did. Minus shows tracks 5-8 on Move's screen, plus shows 1-4.
 * Opened by entry.sh, it closes itself and gives the screen back to Move. */
import { announce } from '/data/UserData/schwung/shared/screen_reader.mjs';

const CC_BACK = 51;
const CC_MINUS = 54;
const CC_PLUS = 55;
const STARTED = "/data/UserData/schwung/modules/tools/eight-tracks/started";
const CLOSE_AFTER = 40; /* ticks with an error on screen, a fraction of a second */
let shown = null;
let spoken = [];
let startup = false;
let ticks = 0;

function status() {
    if (typeof host_module_get_param !== "function") return "";
    return host_module_get_param("status") || "";
}

function draw(text) {
    const lines = (text || "Loading...").split("|");
    clear_screen();
    print(0, 0, "8 Tracks", 1);
    for (let i = 0; i < lines.length && i < 3; i++) print(0, 16 + i * 12, lines[i], 1);
    print(0, 56, "- 5-8  + 1-4  Back", 1);
}

/* Speaks the lines that are new on screen, and the buttons once. */
function speak(text) {
    const lines = text.split("|");
    const fresh = lines.filter(function(line) { return line && spoken.indexOf(line) < 0; });
    if (!spoken.length) {
        fresh.unshift("8 Tracks");
        fresh.push("Minus shows tracks 5-8", "Plus shows tracks 1-4", "Back closes this page");
    }
    spoken = lines;
    announce(fresh.join(". ").replace(/->/g, "to").replace(/(\d)-(\d)/g, "$1 to $2"));
}

globalThis.init = function() {
    shown = null;
    spoken = [];
    ticks = 0;
    startup = globalThis.host_tool_file_path === "startup";
    globalThis.host_tool_file_path = "";
    draw("");
};

function raised(s) {
    return s.indexOf("Maximum: 4 -> 8") === 0 || s.indexOf("Maximum is already 8") === 0;
}

function closeAfterStartup() {
    startup = false;
    host_exit_module();
    shadow_request_exit();
}

globalThis.tick = function() {
    const s = status();
    if (startup && raised(s)) {
        /* Without this file the start-up script opens the module again. */
        host_write_file(STARTED, s);
        closeAfterStartup();
        return;
    }
    if (s !== shown) { shown = s; draw(s); if (s) speak(s); }
    if (startup && s && ++ticks >= CLOSE_AFTER) closeAfterStartup();
};

globalThis.onMidiMessageInternal = function(data) {
    if (!data || (data[0] & 0xF0) !== 0xB0 || !(data[2] > 0)) return;
    if (data[1] === CC_BACK && typeof host_exit_module === "function") host_exit_module();
    if (typeof host_module_set_param !== "function") return;
    if (data[1] === CC_MINUS) host_module_set_param("show", "5-8");
    if (data[1] === CC_PLUS) host_module_set_param("show", "1-4");
};
