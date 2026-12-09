#!/bin/zsh
# Runs the native tour from stop $1 (seconds) and converts the newest screenshot to $2 (jpg).
cd "${0:A:h}/../build"
SR_TOUR_AT=$1 perl -e 'alarm 75; exec @ARGV' ~/.local/bin/gamebridge run "$PWD/SundownRidge.exe" --tour > /dev/null 2>&1
pkill -f SundownRidge.exe
f=$(ls -t Screenshots/*.bmp | head -1)
sips -s format jpeg -Z 900 "$f" --out "$2" > /dev/null && echo "$f"
