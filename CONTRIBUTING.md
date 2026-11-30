# Contributing

Thanks for wanting to help. You don't need a player to start: the app
runs in a simulator on a Mac.

## Start here

1. Build the simulator and make a made-up library to try it with
   ([docs/simulator.md](docs/simulator.md)). It takes a few minutes.
2. Run the tests that need no player: `make -C lib/lbt/test`.
3. Pick something: an [issue](https://github.com/bobbydotdesign/lossless-os/issues),
   something on the [roadmap](docs/roadmap.md), or a bug you've hit. For
   anything big, open an issue first to say what you have in mind.

Places help is welcome without a player: screens and themes, the library,
decoders and their tests, the Bluetooth stack (`lib/lbt`, with simulated
headphones), docs. With a player: hardware checks, other H2 versions, and
ports to other players ([docs/porting.md](docs/porting.md)).

## Pull requests

- One change per pull request, small enough to read in one sitting.
- Say what it does and why, and how you checked it.
- Anything on screen: simulator screenshots, before and after. A
  script in `sim/` is a good way to make them.
- Say what was tried on a real player, and on which one. "Not tried on a
  player" is fine; it tells us what's left to check.
- CI builds the simulator, runs it through a few screens, runs the
  Bluetooth tests and builds for the H2 on every pull request.

## Using an agent

Agents are welcome. [AGENTS.md](AGENTS.md) gives them the layout, the
commands and the rules (Claude Code reads it through `CLAUDE.md`). In the
pull request, say an agent helped and with what. You own what you send:
you've read the diff, run it, and can answer questions about it.

## What keeps Lossless OS what it is

### Code from others

Lossless OS is Apache-2.0, so code from others has to fit: Apache-2.0,
MIT, BSD or zlib, with its licence and notice (add it to NOTICE). No GPL
code, and nothing from players' original firmware. How the hardware works
goes into `docs/h2-hardware.md` (or a new file for a new player) as facts
(addresses, bits, values, order, timing) with their source, and drivers are
written from those notes.

### Sound

The audio path stays bit-perfect unless the listener asks otherwise: no
resampling, dither or volume scaling on the way to the DAC. Anything that
changes samples (EQ, Bluetooth's resampling) is off by default or only
where it can't be avoided, and says so on screen.

### Code

- C11, small files that do one thing; comments say why, in plain words.
  Match the style of the file you're in (`app/` uses 4 spaces,
  `platform/h2/` tabs).
- Words on screen and in docs: plain and short, saying what happens. The
  screen is 320 x 240, so nothing big that stays up.
- `app/` knows nothing about Zephyr or the Mac: what it needs comes through
  `app/los.h` and `app/los_sys.h`.
- New behaviour gets a test where it can: host tests run on a Mac
  (`make -C lib/lbt/test`, `tests/audio/`), and the simulator can run
  scripts and take screenshots ([docs/simulator.md](docs/simulator.md)).
- Run AddressSanitizer on the simulator for anything touching memory
  (`cmake -DCMAKE_C_FLAGS=-fsanitize=address ...`).

### Hardware

Anything that writes a player's flash needs a tested way back first, and
says so in the pull request. Nothing in Lossless OS writes the flash: our
bootloader goes in and comes off through the original firmware's recovery.
Writes to the card stay inside `/.lossless/`. The installer
(app/install.c) goes through `bootfile_path_ok` (app/bootfile.c), which
allows only the boot file (`/.lossless/boot/lossless.bin`, with `.new` or
`.old`) and `/update.upt`, the one file outside `/.lossless/` it may
remove. Changes there keep the rules in docs/install.md and run
`tests/install/run.sh`.

## Licence

By contributing you agree your work is licensed under Apache-2.0, as the
rest of the project.
