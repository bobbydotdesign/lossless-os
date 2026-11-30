# Roadmap to version 1

Version 1: a player you can hand to someone. Each step is tested on the
H2 before the next. 0.9, the first public release, is out, and 0.9.1
and 0.9.2 after it.

## Done (in 0.9)

- Starts at power-on, straight into the app (no menu), our own screen
  driver; key lock and a lock screen that dims and sleeps
- Our own bootloader in flash: installed through the original firmware's
  recovery, updates itself from the card, puts HiFi Walker's back to
  uninstall, and writes only with USB power in or the battery at 30% or
  more. A rescue kit for USB boot mode in every release
- Installs itself from the card at the first start, updates only to a
  newer version, keeps the version before, and puts it back after three
  failed starts
- Library from the card (albums with covers, artists, songs), Now Playing,
  repeat and shuffle, scrubbing with the wheel; a library cache for big
  libraries; FAT32 and exFAT cards
- Resume where you left off after switching off
- Bit-perfect FLAC / WAV / AIFF to the ES9018K2M DAC, volume in the DAC
- Gapless playback (a change of sample rate still has a short gap: the
  DAC is set again)
- ALAC (Apple Lossless, `.m4a`), our own decoder
- MP3 (Android's decoder), Ogg Vorbis (Tremor), Opus (libopus): fixed
  point (the build has no hardware floating point); MP3 seeks are exact
  for one bit rate, within about half a second for VBR
- AAC from Apple and others (`.m4a`; Android's decoder, plain AAC),
  gapless and seeking exactly; whatever can't be added is listed, with why
- Bluetooth with lbt, our own stack: headphones (AirPods Pro, Powerbeats
  Pro, Bose QuietComfort 35), a speaker (Sonos) and a car (Volvo XC90).
  Pairing with a code on screen where the other side has one, several
  remembered, buttons, one volume, the song's details on a car's screen,
  covers for cars that ask over Bluetooth (AVRCP 1.6 cover art). The
  chip's patch is copied from the player's own original firmware
- Battery level and charging on screen; switching off safely when it's low
- Screen timeout on every screen (dim, then off), brightness
- Clock, date and time setting; settings and pairings saved to the card
  (only ever inside `/.lossless`)
- Settings: clock 12 / 24 hours, what the wheel does on Now Playing
  (scrub or volume), sleep timer, switching off when idle (5 to 60 minutes,
  or never), About (version, card, battery)
- Playlists on the player: Favourites (hold Play on Now Playing), Add to
  playlist, Play next, Remove from playlist, Delete playlist (hold Play on
  a song or a playlist for its panel); plain `.m3u8` files in `/Playlists`.
  M3U playlists from a computer
- EQ: off by default (bit-perfect); when on, applied at 24 bits with
  headroom, and the format chip says so; presets you can adjust and reset,
  three custom EQs. A mono switch, also off by default
- Themes: Graphite, Gallery, Backlight and Classic, and your own in
  `/Themes`
- USB from Lossless OS: the player as a drive on a computer (Transfer
  files), with an Ask / Transfer / DAC / Charge setting and a way to choose
  again from Settings
- USB DAC: the player as a computer's sound card (USB Audio Class 2,
  asynchronous, 44.1 to 384 kHz, 16 / 24 / 32-bit, bit-perfect, volume in
  the DAC). Tested with macOS at every rate and depth, switching between
  them (32-bit reaches the DAC as its top 24 bits: the X1000's I2S carries
  24)
- Published: a fresh public repository, releases built on GitHub

## Done in 0.9.1

- A card with no music says so ("No music yet. Copy albums to the card
  from your computer.") instead of empty lists; a card with only music it
  can't play points to Couldn't add
- Reading the library shows the mark and the albums so far instead of a
  black screen, when it takes a moment (the first start, a big card)
- Pulling the card out stops playback and says "Card removed" instead of
  freezing; putting it (or another) back reads it again and carries on
  from Home

## Done in 0.9.2

- USB-C DACs (dongles) as an output: the player powers the DAC and plays
  through it, bit-perfect, with the volume in the DAC. USB Audio Class 1
  and 2, high speed; tested with a CrinEar Protocol Micro (USB Audio
  Class 2) at 44.1 to 96 kHz, 16 and 24-bit. A rate the DAC hasn't is
  converted to its closest, at 16 bits; a DAC with no volume gets the
  player's. Pulling it out pauses the music
- Volume in 1 dB steps, with a Mute step at the bottom, on the jack,
  Bluetooth and a USB-C DAC
- Turning the EQ on or off no longer skips ahead in the song

## Version 1 (left)

1. Our own USB IDs from pid.codes, in place of the test ID (asked for,
   waiting on their review)
2. USB DAC tested with Windows and Linux
3. More H2 versions: V1.9 to V2.2, and the AIGO Eros Q and Surfans F20,
   once their makers' firmware files are checked for the way back
4. USB-C DACs: full-speed ones (older, often 16-bit), and a second model
   tested
5. The way back without a download: at its first start, Lossless OS saves
   the player's own factory bootloader (the start of its flash, about
   350 KB) to the card, and uninstalling puts that back. Only HiFi
   Walker's bootloader is replaced on install, so it's all that's needed
6. A Low / High gain setting, as the original firmware has. First, find
   out what the original's changes (the headphone amp, the DAC chip or the
   samples) and whether it reaches a USB-C DAC, and measure both settings.
   Low is the default and as loud as now. High is only ever the
   listener's choice, and turning it on never makes the music jump in
   volume. It mustn't clip, and if it has to change the samples, it's off
   by default and says so on screen

## After version 1

- Listen with a friend: two pairs of Bluetooth headphones (or speakers)
  at once (two links in lbt). The jack and headphones together was tried
  and taken out: their delays never quite matched.
- HE-AAC files
- More players: the Innioasis Y2 and the HiBy R1, then a smaller edition
  for the Fosi Audio DAP Neo ([players.md](players.md)); layouts that fit
  any screen size come first ([porting.md](porting.md))
- Lossless Locker sync over USB
