# The simulator

Lossless OS's app (`app/`) runs on a Mac in a 320 x 240 window, on the same
LVGL the player uses. Screens, the library, playback, settings, themes and
pretend Bluetooth headphones all work, so most changes can be made and
checked without a player.

## Build

```bash
brew install cmake ninja sdl2 pkg-config
git clone https://github.com/zephyrproject-rtos/lvgl ../lvgl && git -C ../lvgl checkout 85aa60d
cmake -S platform/host -B build/host -G Ninja -DLVGL_DIR=$PWD/../lvgl && ninja -C build/host
```

With Zephyr set up for the player ([building.md](building.md)), leave out
the clone and `-DLVGL_DIR`: it finds the LVGL there.

## Music

It reads a folder laid out like the player's card (`Artist/Album/`):

- `tools/make_demo_library.sh` makes a made-up library in
  `build/sim-music` (invented albums, generated covers, quiet FLAC at
  several rates). The README's screenshots use it. Needs
  `brew install ffmpeg flac imagemagick`.
- `tools/sim_library.sh ~/Music/Lossless` links your own albums from
  `Artist - Album` folders into the same layout.
- `--music DIR` points it anywhere else.

## Using it

```bash
./build/host/los-sim                       # build/sim-music
./build/host/los-sim --music ~/Music
```

| Key | On the player |
|---|---|
| Arrow keys | The wheel and its buttons |
| Return | Play / select |
| Esc or Backspace | Back |
| Home | Menu |
| + and - | Volume |
| L | A tap on Power: key lock |
| U | A computer plugged in; again, pulled out |

`LOS_NO_AUDIO=1` keeps it quiet.

## Scripts and screenshots

`--script FILE` runs without a window: it plays a list of button presses
and saves screenshots. Good for checking a change, comparing before and
after, and for agents.

```bash
LOS_NO_AUDIO=1 ./build/host/los-sim --script sim/tour.txt --name tour --shots build/shots
tools/run_sim.sh sim/tour.txt tour          # the same, as 2x PNGs in sim/shots
```

| Command | What it does |
|---|---|
| `wait MS` | Let the app run for MS of its own time |
| `sleep MS` | Wait in real time (for playback to move on) |
| `key NAME [N]` | Press a key, N times: `up`, `down`, `left`, `right`, `enter`, `back`, `menu`, `lock` |
| `hold NAME MS` | Hold a key that long |
| `vol DB` | Turn the volume up (or down, with a minus) by DB |
| `usb N` | The USB cable: 0 out, 1 a charger, 2 a computer, 3 the computer ejects |
| `card N` | The card: 0 out, 1 in |
| `dump` | Save a screenshot, `NAME-01.bmp` and on, in `--shots` (default `sim/shots`) |
| `quit` | Stop |

Lines starting with `#` are notes. `sim/` has examples. Screenshots are
BMP; `sips -s format png` turns one into a PNG.

## Memory checks

For anything touching memory, build it with AddressSanitizer too:

```bash
cmake -S platform/host -B build/asan -G Ninja -DLVGL_DIR=$PWD/../lvgl -DCMAKE_C_FLAGS=-fsanitize=address
ninja -C build/asan
```

## What it doesn't do

The hardware side (`platform/h2/`): the DAC, USB, the card driver, the
bootloader. Those need a player ([building.md](building.md)).
