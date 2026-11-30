#!/bin/sh
# A made-up library for the simulator: invented artists and albums,
# generated covers, near-silent FLAC at several rates and depths. The
# README's screenshots use it. Needs ffmpeg, metaflac and ImageMagick:
#   brew install ffmpeg flac imagemagick
#
#   tools/make_demo_library.sh [build/sim-music]
#
# Each track is DEMO_SECONDS long (default 30; the screenshots used full
# lengths: DEMO_SECONDS=0).
#
# SPDX-License-Identifier: Apache-2.0
set -e
OUT=${1:-$(cd "$(dirname "$0")/.." && pwd)/build/sim-music}
SECONDS_EACH=${DEMO_SECONDS:-30}
for t in ffmpeg metaflac magick; do
    command -v $t >/dev/null || { echo "needs $t: brew install ffmpeg flac imagemagick"; exit 1; }
done
rm -rf "$OUT"; mkdir -p "$OUT"
album() { # artist album year rate bits cover-cmd... ; tracks from stdin
  a=$1; b=$2; y=$3; r=$4; bits=$5; shift 5
  d="$OUT/$a/$b"; mkdir -p "$d"
  magick "$@" "$d/cover.jpg"
  n=0
  while IFS='|' read -r t len; do
    [ "$SECONDS_EACH" -gt 0 ] && len=$SECONDS_EACH
    n=$((n+1)); f=$(printf '%s/%02d %s.flac' "$d" $n "$t")
    fmt=s16; [ "$bits" = 24 ] && fmt=s32
    ffmpeg -loglevel error -f lavfi -i "anoisesrc=r=$r:a=0.0005:d=$len" -sample_fmt $fmt -bits_per_raw_sample $bits -c:a flac "$f"
    metaflac --set-tag="TITLE=$t" --set-tag="ARTIST=$a" --set-tag="ALBUMARTIST=$a" --set-tag="ALBUM=$b" \
      --set-tag="DATE=$y" --set-tag="TRACKNUMBER=$n" --import-picture-from="$d/cover.jpg" "$f"
  done
}
G='-size 600x600'
album "Mira Vale" "Paper Lanterns" 2021 96000 24 $G radial-gradient:'#ffb36b-#7a1f3d' \( -size 600x600 xc:none -fill '#ffe9c7' -draw 'circle 300,300 300,170' \) -composite <<T
Paper Lanterns|251
Slow Kites|214
The Long Way Round|268
Harbour Lights|233
Small Hours|199
Fireflies in Jars|242
T
album "North of June" "Glasshouse" 2019 44100 16 $G gradient:'#1d3557-#a8dadc' -fill '#f1faee' -draw 'rectangle 120,120 480,480' -fill '#457b9d' -draw 'rectangle 170,170 430,430' <<T
Glasshouse|224
Weather Vane|201
Ceilings|187
Green Rooms|249
T
album "Saltwater Radio" "Night Drive" 2023 48000 24 $G gradient:'#0b0c2a-#3a1c71' -fill '#ff5e7e' -draw 'circle 300,420 300,330' -stroke '#ffd166' -strokewidth 6 -draw 'line 0,430 600,430' <<T
Night Drive|263
Neon Exit|219
Motorway Hymn|244
T
album "Kite Theory" "Signal Fires" 2018 44100 16 $G xc:'#f4d35e' -fill '#ee964b' -draw 'polygon 300,90 520,480 80,480' -fill '#0d3b66' -draw 'circle 300,350 300,300' <<T
Signal Fires|208
Paper Planes|192
Static|230
T
album "Ember & Oak" "Hollow Pines" 2020 192000 24 $G gradient:'#2d6a4f-#081c15' -fill '#d8f3dc' -draw 'polygon 300,110 420,330 180,330' -draw 'polygon 300,220 460,470 140,470' <<T
Hollow Pines|276
Woodsmoke|238
T
album "Juniper Lane" "Morning Static" 2022 44100 16 $G gradient:'#e0c3fc-#8ec5fc' -fill '#5f0f40' -draw 'roundrectangle 150,150 450,450 40,40' <<T
Morning Static|205
Postcards|189
T
album "Velvet Atlas" "Open Roads" 2017 88200 24 $G gradient:'#c1121f-#fdf0d5' -fill '#003049' -draw 'rectangle 0,380 600,600' -fill '#fdf0d5' -draw 'circle 420,220 420,160' <<T
Open Roads|257
Mile Markers|221
T
album "The Quiet Harbour" "Low Tide Songs" 2016 44100 16 $G gradient:'#caf0f8-#0077b6' -fill '#03045e' -draw 'ellipse 300,470 360,90 0,360' <<T
Low Tide Songs|233
Gulls|176
T
echo "made $OUT"
