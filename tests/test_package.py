"""Tests for the package, the version checks in entry.sh, and uninstall.sh.
Run scripts/build.sh first, then scripts/test.sh, which runs all the tests.
Everything runs in temporary folders. No Move is needed."""
import json, os, re, stat, subprocess, tarfile, tempfile, time, unittest
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SRC, DIST = ROOT / "src", ROOT / "dist"
BUILD_ID = "1115f15680b9a8d0f134e1208dc9e5f30471ed66"
# Pixels each character from space to ~ takes in Schwung 1.12.0's font.
WIDTHS = "62466663446636366466666666335656666666666466666666666666666464664665666664554666666666666664246"
# What dsp.so may ask of the C library already loaded in Move.
LIBC = set("""close dlopen fclose fgets fopen free getpagesize getpid malloc memcmp memcpy memset mmap mprotect
munmap open process_vm_readv process_vm_writev pthread_create pthread_join sched_setaffinity
sched_setscheduler snprintf strcmp strlen strstr usleep""".split())


def script(path, text):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text("#!/bin/sh\n" + text)
    path.chmod(0o755)


def undefined(elf):
    """Names in the dynamic symbol table that the file does not define itself."""
    u = lambda at, n: int.from_bytes(elf[at:at + n], "little")
    table, size, count = u(0x28, 8), u(0x3A, 2), u(0x3C, 2)
    sections = [table + i * size for i in range(count)]
    sym = next(s for s in sections if u(s + 4, 4) == 11)
    names = u(sections[u(sym + 40, 4)] + 24, 8)
    out = set()
    for at in range(u(sym + 24, 8) + 24, u(sym + 24, 8) + u(sym + 32, 8), 24):
        if u(at + 6, 2) == 0:
            start = names + u(at, 4)
            out.add(elf[start:elf.index(b"\0", start)].decode())
    return out


class Package(unittest.TestCase):
    def test_archive(self):
        with tarfile.open(DIST / "eight-tracks-module.tar.gz") as t:
            files = {m.name: m for m in t if m.isfile()}
        self.assertEqual(set(files), {"eight-tracks/" + n for n in
                         ("module.json", "ui.js", "help.json", "dsp.so", "octopus", "entry.sh", "LICENSE")})
        for n in ("dsp.so", "octopus", "entry.sh"):
            self.assertTrue(files["eight-tracks/" + n].mode & 0o111, n)

    def test_programs_are_for_the_move(self):
        for n in ("dsp.so", "octopus"):
            b = (DIST / "eight-tracks" / n).read_bytes()
            self.assertEqual((b[:4], b[4], b[18]), (b"\x7fELF", 2, 183), n)
        self.assertLessEqual(undefined((DIST / "eight-tracks/dsp.so").read_bytes()), LIBC)

    def test_module_json(self):
        text = (SRC / "module.json").read_text()
        m = json.loads(text)
        self.assertEqual(m["id"], "eight-tracks")
        self.assertRegex(m["version"], r"^\d+\.\d+\.\d+$")
        self.assertLessEqual(len(m["boot_target"]["name"]), 24)
        # Schwung reads the first "name" in the text, so the block has to come last.
        self.assertGreater(text.index('"boot_target"'), max(text.index('"%s"' % k) for k in m if k != "boot_target"))

    def test_versions_agree(self):
        dsp, entry = (SRC / "dsp.c").read_text(), (SRC / "entry.sh").read_text()
        block = re.search(r"BUILD_ID\[20\] = \{(.*?)\}", dsp, re.S).group(1)
        self.assertEqual("".join(re.findall(r"0x(\w\w)", block)), BUILD_ID)
        self.assertIn("MOVE_OK=%s\n" % BUILD_ID, entry)
        schwung = re.search(r'#define SCHWUNG_OK\s+"(.*?)"', dsp).group(1)
        self.assertIn("SCHWUNG_OK=%s\n" % schwung, entry)
        self.assertEqual(json.loads((SRC / "module.json").read_text())["min_host_version"], schwung)

    def test_release_json(self):
        version = json.loads((SRC / "module.json").read_text())["version"]
        self.assertEqual(json.loads((ROOT / "release.json").read_text()), {
            "version": version, "download_url": "https://github.com/Giacomo-De-Luca/move-eight-tracks/releases/"
            "download/v%s/eight-tracks-module.tar.gz" % version})

    def test_help_fits_the_screen(self):
        """Schwung cuts long lines off without a word, and ignores a file without "children"."""
        def leaves(node):
            for c in node["children"]:
                yield from leaves(c) if "children" in c else [c]
        pages = list(leaves(json.loads((SRC / "help.json").read_text())))
        self.assertTrue(pages)
        for page in pages:
            self.assertTrue(page["lines"], page["title"])
            for line in [page["title"], *page["lines"]]:
                self.assertRegex(line, r"^[ -~]*$")
                self.assertLessEqual(sum(int(WIDTHS[ord(c) - 32]) for c in line), 124, line)


class Entry(unittest.TestCase):
    def start(self, build=BUILD_ID, schwung="1.12.0\n", off=False):
        """Starts entry.sh among stand-ins. Returns what ran, and whether it asked for the module."""
        with tempfile.TemporaryDirectory() as d:
            d = Path(d); mod = d / "module"; sch = d / "schwung"
            script(sch / "schwung-entry.sh", 'echo schwung >> "%s/ran"\n' % d)
            script(mod / "octopus", 'echo octopus >> "%s/ran"\n' % d)
            script(mod / "entry.sh", (SRC / "entry.sh").read_text().split("\n", 1)[1])
            (mod / "started").write_text("old")
            if off: (mod / "octopus-off").mkdir()
            if schwung is not None:
                (sch / "host").mkdir(); (sch / "host/version.txt").write_text(schwung)
            if build is not None:
                (d / "Move").write_bytes(bytes(844) + bytes.fromhex(build) + bytes(50))
            control = d / "control"; control.write_bytes(b"\1" + bytes(255))
            subprocess.run([str(mod / "entry.sh")], check=True, timeout=20, env={**os.environ, "SCHWUNG_DIR": str(sch),
                           "CONTROL": str(control), "MOVE": str(d / "Move"), "STEP": "0.1", "LIMIT": "0.5"})
            request = sch / "open_tool_cmd.json"
            for _ in range(30):
                if request.exists(): break
                time.sleep(0.1)
            asked = request.exists()
            if asked:
                time.sleep(0.2)
                self.assertEqual(json.loads(request.read_text())["tool_id"], "eight-tracks")
                self.assertEqual(control.read_bytes()[56], 1)
            else:
                self.assertFalse((mod / "started").exists())
                self.assertIn("not started", (mod / "last-start.txt").read_text())
            (mod / "started").write_text("stop")   # ends the script's own loop
            time.sleep(0.3)
            return sorted((d / "ran").read_text().split()), asked

    def test_tested_versions(self):
        self.assertEqual(self.start(), (["octopus", "schwung"], True))

    def test_octopus_switched_off(self):
        self.assertEqual(self.start(off=True), (["schwung"], True))

    def test_anything_else_is_plain_schwung(self):
        cases = [dict(build="00" * 20), dict(build=None)]
        cases += [dict(schwung=v) for v in ("1.12.1\n", "1.13.0\n", "1.12.0-beta.1\n", "", None)]
        with ThreadPoolExecutor(len(cases)) as pool:   # each one waits, so all at once
            for case, result in zip(cases, pool.map(lambda c: self.start(**c), cases)):
                self.assertEqual(result, (["schwung"], False), case)


class Uninstall(unittest.TestCase):
    def setUp(self):
        t = tempfile.TemporaryDirectory(); self.addCleanup(t.cleanup)
        self.d = Path(t.name); self.data = self.d / "data"
        script(self.d / "ssh", 'echo "$1" > "%s/host"\nshift\nDATA="%s" exec "$@"\n' % (self.d, self.data))
        for f in ("schwung/modules/tools/other/module.json", "schwung/host/version.txt",
                  "boot-targets/schwung/boot.json", "boot-targets/movy/boot.json", "UserLibrary/Sets/a/Song.abl"):
            self.put(f)

    def put(self, name, text="x"):
        p = self.data / name; p.parent.mkdir(parents=True, exist_ok=True); p.write_text(text)

    def files(self):
        return {str(p.relative_to(self.data)): p.read_text() for p in self.data.rglob("*") if p.is_file()}

    def run_it(self, *args):
        return subprocess.run(["sh", str(ROOT / "scripts/uninstall.sh"), *args], check=True, capture_output=True,
                              text=True, env={**os.environ, "SSH": str(self.d / "ssh")}).stdout

    def install(self, module, default="eight-tracks\n"):
        self.put("boot-targets/default", default)
        before = self.files()
        for f in ("dsp.so", "module.json", "started", "last-start.txt"):
            self.put("schwung/modules/tools/%s/%s" % (module, f))
        self.put("boot-targets/eight-tracks/boot.json")
        self.put("schwung/open_tool_cmd.json", '{"file_path": "startup", "tool_id": "%s"}' % module)
        return before

    def test_removes_only_its_own(self):
        for module in ("eight-tracks", "eight-tracks-test"):
            before = self.install(module)
            out = self.run_it()
            self.assertEqual(self.files(), {**before, "boot-targets/default": "schwung\n"})
            self.assertFalse((self.data / "boot-targets/eight-tracks").exists())
            self.assertIn("off and on", out)
        self.assertEqual((self.d / "host").read_text(), "ableton@move.local\n")

    def test_keeps_another_choice(self):
        before = self.install("eight-tracks", default="movy\n")
        self.run_it("192.168.1.20")
        self.assertEqual(self.files(), before)
        self.assertEqual((self.d / "host").read_text(), "ableton@192.168.1.20\n")

    def test_nothing_installed(self):
        self.put("schwung/open_tool_cmd.json", '{"tool_id": "other"}')
        before = self.files()
        self.assertIn("not installed", self.run_it())
        self.assertEqual(self.files(), before)


if __name__ == "__main__":
    unittest.main()
