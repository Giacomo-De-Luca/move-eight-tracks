#!/usr/bin/env python3
"""Runs src/entry.sh against a stand-in for Schwung, all cases at once (about 6 seconds).

entry.sh must start Schwung at once, and ask for the module only when Schwung's logo has
gone. Schwung's control file: byte 0 = Schwung has the screen, byte 22 = a module is open,
byte 56 = 1 asks for the tool named in open_tool_cmd.json.
"""
import json, os, re, shutil, subprocess, sys, tempfile, threading, time

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, "..", "src")
with open(os.path.join(SRC, "module.json")) as f:
    MODULE = json.load(f)["id"]
with open(os.path.join(SRC, "entry.sh")) as f:
    ENTRY = f.read()
BUILD_ID, SCHWUNG = (re.search(f"^{k}=(.*)$", ENTRY, re.M).group(1) for k in ("MOVE_OK", "SCHWUNG_OK"))
STEP, LIMIT, RUN = 0.8, 2.0, 6.0  # seconds; STEP and LIMIT replace entry.sh's 4 and 12
SCREEN, OPEN, ASK = 0, 22, 56
NEW = "new"  # in a plan: Schwung creates its control file


def control(screen, module=0):
    b = bytearray(128)
    b[SCREEN], b[OPEN] = screen, module
    return bytes(b)


def script(path, text):
    with open(path, "w") as f:
        f.write("#!/bin/sh\n" + text + "\n")
    os.chmod(path, 0o755)


def run_case(root, plan, answer_at):
    """Plays the plan [(seconds, what, value)] and returns what entry.sh did."""
    module = os.path.join(root, "modules", "tools", MODULE)
    os.makedirs(module)
    ctl, started = os.path.join(root, "control"), os.path.join(module, "started")
    with open(started, "w") as f:
        f.write("left from the last start")
    # Links to shared stand-ins: macOS checks every new program, which would look slow here.
    os.symlink(os.path.join(root, "..", "schwung"), os.path.join(root, "schwung-entry.sh"))
    os.symlink(os.path.join(root, "..", "octopus"), os.path.join(module, "octopus"))
    shutil.copy(os.path.join(SRC, "entry.sh"), module)
    # The versions entry.sh accepts; test_package.py covers the ones it refuses.
    os.makedirs(os.path.join(root, "host"))
    with open(os.path.join(root, "host", "version.txt"), "w") as f:
        f.write(SCHWUNG + "\n")
    with open(os.path.join(root, "Move"), "wb") as f:
        f.write(bytes(844) + bytes.fromhex(BUILD_ID) + bytes(50))

    def do(what, value):
        if what == NEW:
            with open(ctl, "wb") as f:
                f.write(value)
        else:
            with open(ctl, "r+b", buffering=0) as f:
                f.seek(what)
                f.write(bytes([value]))

    plan = sorted(plan, key=lambda p: p[0])
    while plan and plan[0][0] < 0:
        do(*plan.pop(0)[1:])
    env = dict(os.environ, SCHWUNG_DIR=root, CONTROL=ctl, STEP=str(STEP), LIMIT=str(LIMIT),
               MOVE=os.path.join(root, "Move"))
    begin = time.monotonic()
    subprocess.run(["sh", os.path.join(module, "entry.sh")], env=env, check=True)
    delay = time.monotonic() - begin
    asks, good = [], True
    while (t := time.monotonic() - begin) < RUN:
        while plan and plan[0][0] <= t:
            do(*plan.pop(0)[1:])
        if os.path.exists(ctl):
            with open(ctl, "rb") as f:
                c = f.read()
            if len(c) > ASK and c[ASK] == 1:
                with open(os.path.join(root, "open_tool_cmd.json")) as f:
                    good &= json.load(f) == {"file_path": "startup", "tool_id": MODULE}
                good &= len(c) == 128
                asks.append((round(t, 2), c[SCREEN]))
                do(ASK, 0)
                if len(asks) >= answer_at:
                    with open(started, "w") as f:
                        f.write("ok")
        time.sleep(0.004)
    good &= os.path.exists(os.path.join(root, "schwung-ran")) and delay < 0.6
    good &= os.path.exists(os.path.join(module, "last-start.txt"))
    return asks, delay, good


def once(low, high, screen=0):
    return lambda asks: len(asks) == 1 and low <= asks[0][0] <= high and asks[0][1] == screen


# name: (plan, what the requests must look like, the request that is answered)
CASES = {
    "the logo shows, then goes": ([(.4, NEW, control(1)), (1.2, SCREEN, 0)], once(1.2, 1.55), 1),
    "old control file, screen off": ([(-1, NEW, control(0)), (.6, SCREEN, 1), (1.3, SCREEN, 0)], once(1.3, 1.65), 1),
    "old control file, screen on": ([(-1, NEW, control(1)), (1.3, SCREEN, 0)], once(1.3, 1.65), 1),
    "the screen drops for a moment": ([(.3, NEW, control(1)), (.9, SCREEN, 0), (.91, SCREEN, 1), (1.5, SCREEN, 0)], once(1.5, 1.85), 1),
    "the logo never goes": ([(.3, NEW, control(1))], once(LIMIT, LIMIT + .35, 1), 1),
    "the logo never shows": ([(.3, NEW, control(0))], once(LIMIT, LIMIT + .35), 1),
    "Schwung never comes": ([], lambda asks: not asks, 1),
    "Schwung comes late": ([(2.5, NEW, control(0))], once(2.5, 3.7), 1),
    "another module is open": ([(.3, NEW, control(1, 2)), (.6, SCREEN, 0), (2.0, OPEN, 0)], once(2.0, 3.0), 1),
    "only the third request works": ([(.3, NEW, control(1)), (.8, SCREEN, 0)], lambda asks: len(asks) == 3, 3),
}


def main():
    results = {}
    with tempfile.TemporaryDirectory() as tmp:
        script(os.path.join(tmp, "schwung"), 'echo yes > "$SCHWUNG_DIR/schwung-ran"')
        script(os.path.join(tmp, "octopus"), 'echo yes > "$1"')
        subprocess.run([os.path.join(tmp, "schwung")], env=dict(os.environ, SCHWUNG_DIR=tmp), check=True)
        subprocess.run([os.path.join(tmp, "octopus"), os.path.join(tmp, "x")], check=True)

        def work(i, name, plan, expect, answer_at):
            try:
                asks, delay, good = run_case(os.path.join(tmp, str(i)), plan, answer_at)
                results[name] = good and bool(expect(asks))
                note = f"asked at {asks}, Schwung started after {delay:.2f} s"
            except Exception as e:
                results[name], note = False, repr(e)
            print("ok  " if results[name] else "FAIL", f"{name}: {note}", flush=True)

        threads = [threading.Thread(target=work, args=(i, n, *c)) for i, (n, c) in enumerate(CASES.items())]
        for t in threads: t.start()
        for t in threads: t.join()
        time.sleep(1.2)  # lets the last entry.sh helpers end before their folder goes
    failed = [n for n in CASES if not results.get(n)]
    print(f"FAILED {len(failed)} of {len(CASES)}" if failed else f"ALL PASSED {len(CASES)}")
    return bool(failed)


if __name__ == "__main__":
    sys.exit(main())
