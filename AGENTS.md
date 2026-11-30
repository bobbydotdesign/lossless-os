# Working on Lossless OS with an agent

This file is for coding agents (and the people driving them). People
working without one will find the same things in
[CONTRIBUTING.md](CONTRIBUTING.md).

Lossless OS is firmware for portable music players, on Zephyr. The first
player is the HiFi Walker H2 (Ingenic X1000, MIPS). Everything above the
hardware also runs in a Mac simulator, so most work needs no player.

## Where things are

| Folder | What's there |
|---|---|
| `app/` | Screens (LVGL), library, playback, decoders, output, settings. Knows nothing about Zephyr or the Mac: it only uses `app/los.h` and `app/los_sys.h` |
| `platform/host/` | The Mac simulator: `los_sys.h` on SDL |
| `platform/h2/` | The H2's hardware side: audio, buttons, USB, the card |
| `lib/lbt/` | Our Bluetooth stack, with host tests |
| `boot/` | The bootloader |
| `soc/`, `drivers/`, `boards/`, `dts/` | The X1000 and the H2 for Zephyr |
| `docs/` | Install, build, hardware facts, card layout, roadmap |

## Build and check

```bash
# once
brew install cmake ninja sdl2 pkg-config
git clone https://github.com/zephyrproject-rtos/lvgl ../lvgl && git -C ../lvgl checkout 85aa60d

# the simulator
cmake -S platform/host -B build/host -G Ninja -DLVGL_DIR=$PWD/../lvgl && ninja -C build/host

# tests that need no player
make -C lib/lbt/test
```

To see a change, drive the simulator with a script and look at the
screenshots ([docs/simulator.md](docs/simulator.md)):

```bash
tools/make_demo_library.sh build/sim-music     # made-up albums, once
printf 'wait 800\ndump\nkey enter\nwait 400\ndump\nquit\n' > build/try.txt
LOS_NO_AUDIO=1 ./build/host/los-sim --script build/try.txt --name try --shots build/shots
```

Building for the H2 needs Zephyr and its SDK ([docs/building.md](docs/building.md)).
If you can't build it, say so in the pull request rather than guessing.

## Rules that matter here

- **Sound stays bit-perfect.** No resampling, dither or volume scaling on
  the way to the DAC unless the listener turned on something that needs it
  (EQ, mono). New sound features are off by default.
- **No code from other firmware, and no GPL code.** Apache-2.0, MIT, BSD
  or zlib only, listed in `NOTICE`. Drivers are written from the facts in
  `docs/h2-hardware.md`, each with its source. A new hardware fact goes
  there first, with where it came from.
- **The card:** the player writes only inside `/.lossless/`, playlist
  files in `/Playlists`, and removes `/update.upt`. Nothing writes a
  player's flash outside the bootloader's own update path.
- **Small, plain changes.** C11, small files, comments that say why.
  Match the style of the file you're in (`app/` uses 4 spaces,
  `platform/h2/` tabs).
- **Words on screen and in docs:** plain and short. Say what happens, not
  how great it is. No em dashes.
- **The screen is 320 x 240.** No big panels that stay up; check a new
  screen in each of the four built-in themes (Settings > Theme).

## Pull requests

Say that an agent helped, and which parts. A person owns every pull
request: they've read the diff, run what it touches, and can answer
questions about it. Include simulator screenshots for anything on screen,
and say what was and wasn't tried on a real player.
