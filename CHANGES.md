# Changes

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
