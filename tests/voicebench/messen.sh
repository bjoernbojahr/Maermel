#!/bin/bash
# messen.sh <quellordner> [sekunden]: baut voicebench gegen den Quellordner und misst alle Fälle
# Beispiel: ./messen.sh ~/Maermel-1.0.4 6 > alt.txt ; ./messen.sh ~/Maermel-neu 6 > neu.txt ; diff alt.txt neu.txt
SRC=$1; SEK=${2:-6}; HIER=$(cd "$(dirname "$0")" && pwd)
c++ -std=c++17 -O2 -DNDEBUG -I"$SRC/Source/engine" -I"$SRC/Source" "$HIER/voicebench.cpp" \
    "$SRC"/Source/engine/*.cpp "$SRC"/Source/engine/exs/*.cpp -o "$HIER/voicebench" || exit 1
cd "$HIER"; [ -f stereo16.wav ] || python3 erzeugen.py
for sfz in stereo.sfz mono.sfz shortloop.sfz; do for f in 0 2; do ./voicebench $sfz $f 0 $SEK; done; done
./voicebench stereo.sfz 2 0.5 $SEK
