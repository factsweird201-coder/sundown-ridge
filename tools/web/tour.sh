#!/bin/zsh
# Waits for a web tour (open http://localhost:5196/?tour in the preview) and converts the shots to JPEG.
cd "${0:A:h}/../.."
S=${1:-/private/tmp/claude-501/s/591760599305/scratchpad/w}
perl -e 'select(undef,undef,undef,8)'
for i in $(seq 1 100); do n=$(ls build/webshots | grep -c png); [[ $n -ge 16 ]] && break; perl -e 'select(undef,undef,undef,5)'; done
mkdir -p $S
for f in build/webshots/*.png; do b=$(basename $f .png); sips -s format jpeg -Z 760 "$f" --out $S/${b#shot_}.jpg >/dev/null; done
ls build/webshots | grep -c png
