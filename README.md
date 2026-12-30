# 8 Tracks for Ableton Move

Gives Move 8 tracks that play its own instruments, on Move's own screen. In Session view, **−** shows tracks 5-8 and **+** shows tracks 1-4.

> **This is a beta, tested on one Move so far.** It is unofficial, not made or supported by Ableton, and it changes Move's program in memory while it runs. Back up your Sets first. You use it at your own risk.

![The start-up animation: an octopus with sunglasses on eight pads](docs/octopus.gif)

## What you need

- Move **2.1.6**
- [Schwung](https://schwung.dev) **1.12.0**

On any other version, 8 Tracks changes nothing and your Move starts as plain Schwung. When either one updates, wait for a new version of 8 Tracks.

## Install

1. Back up your Sets.
2. Open Schwung Manager at http://move.local:7700 and go to Modules.
3. Open **Install Custom Module**, paste `https://github.com/Giacomo-De-Luca/move-eight-tracks` under **From GitHub URL**, and press **Install from GitHub**.
4. Switch the Move off and on. While it says "press Back to change", press **Back** and choose **Move 8 tracks**.

Move remembers that choice for the next starts.

## Use

- New Sets have 8 tracks. Tracks 5-8 start with a lead, a bass and two melodic sounds.
- **−** and **+** switch in Session view. The one you can press is lit.
- Sets with 4 tracks work as before, and stay at 4 tracks.
- With Schwung's screen reader on, the Move says which tracks show after **−** and **+**.
- There is help on the Move too: in Schwung, open Global Settings, System, Help, and find **8 Tracks** under Modules.

## If Move doesn't start

Switch it off and on, press **Back** while it says "press Back to change", and choose **Schwung**. Don't wait for that menu to open by itself: if the screen just stays black, it may not.

The octopus is the part with the least proof. It uses the screen just before Move needs it, and we have only timed that in a few starts of one Move. To keep 8 tracks without it, open Files in Schwung Manager, go to `schwung/modules/tools/eight-tracks`, and make a new folder there called `octopus-off`. Please [report it](https://github.com/Giacomo-De-Luca/move-eight-tracks/issues/new?template=test-report.md) too, with the file `last-start.txt` from the same place.

## Remove

1. In Schwung Manager, open **8 Tracks** under Modules and press **Uninstall**. This also removes "Move 8 tracks" from the start-up menu.
2. Switch the Move off and on. Until then it keeps running with 8 tracks.

If Schwung Manager doesn't open, run [`scripts/uninstall.sh`](scripts/uninstall.sh) on a computer that has SSH access to the Move:

```bash
sh uninstall.sh
```

**Your 8-track Sets:** without 8 Tracks, Move shows its "Can only use tracks 1-4" warning, and tracks 5-8 are hidden and silent. In our test with one Set they were still in the file after Move saved it. Keep a backup anyway.

## Known limits

- − and + work only in Sets with exactly 8 tracks. Sets with 5, 6 or 7 tracks are untested.
- 8 tracks need more of the processor. Our heaviest test (2 drum racks and 6 synths) used 59-65% on average and 73% in the busiest second, without crackling. Heavier Sets are untested.
- Ableton Cloud, Ableton Note and exporting from Move Manager are untested with 8-track Sets. An 8-track Set we packed by hand opened in Live 12.4 with all 8 tracks.

## Tell us how it went

Reports from other Moves are the point of this beta, also when everything works. [Open a test report](https://github.com/Giacomo-De-Luca/move-eight-tracks/issues/new?template=test-report.md).

## How it works

None of Ableton's or Schwung's programs are changed on disk. The start-up choice runs [`entry.sh`](src/entry.sh), which checks both versions, shows the octopus while the screen would be black, starts Schwung as usual, and then opens the module once.

The module, [`dsp.c`](src/dsp.c), runs inside Move. It checks the version again, and the exact instructions it is about to replace. Then it raises the audio engine's limit from 4 tracks to 8, and redirects a few places in Move's program: the track lookup for the screen, the button lights, the 4-track warning, and the making of new Sets. All of that is gone after a restart.

[`octopus.c`](src/octopus.c) draws the animation. Only one program can use the screen at a time, so it lets go before Move needs it, and a timer ends it if it hangs.

## Build

You need `clang`, `python3` and LLVM's linker (`ld.lld`, or the `rust-lld` that comes with Rust). The tests also need Node.

```bash
./scripts/build.sh
./scripts/test.sh
```

## Licence

[MIT](LICENSE). It includes [one header from Schwung](vendor/schwung), also MIT. It contains no Ableton software. Ableton, Move and Live belong to Ableton AG.
