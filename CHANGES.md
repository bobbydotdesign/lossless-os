# Changes

## 0.9.2

- USB-C DACs (dongles): plug one into the player's port and the music
  moves to it, bit-perfect, with the volume in the DAC. Pull it out and
  the music pauses. Tested with a CrinEar Protocol Micro. Full-speed
  DACs (older, often 16-bit) aren't played yet: the music stays on the
  player's own jack.
  [The install guide](https://github.com/bobbydotdesign/lossless-os/blob/main/docs/install.md#usb-c-dacs-dongles) has the details.
- The volume goes in 1 dB steps, and its lowest step is Mute, on the
  jack, Bluetooth and a USB-C DAC.
- Turning the EQ on or off no longer skips a second or so of the song.

Updating from 0.9 or 0.9.1: unzip the release, open the folder that
makes, and copy its `Lossless` folder to the top of the card in place of
the old one. Then switch on, and press Play when it asks to update.
The bootloader is the same as 0.9's, so `update.upt` isn't needed.

## 0.9.1

- A card with no music says so ("No music yet. Copy albums to the card
  from your computer.") instead of showing empty lists. A card with only
  music it can't play points to Couldn't add, which says why.
- Reading the library shows the lossless mark and the albums found so far
  instead of a black screen, when it takes a moment (the first start, a
  big card).
- Pulling the card out stops playback and says "Card removed" instead of
  skipping through songs it can't read. Putting it (or another card) back
  reads it again and carries on from Home.

Updating from 0.9: unzip the release, open the folder that makes, and
copy its `Lossless` folder to the top of the card in place of the old one.
Then switch on, and press Play when it asks to update.
The bootloader is the same as 0.9's, so `update.upt` isn't needed.

## 0.9

The first public release.
