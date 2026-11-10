#!/bin/bash
#
#  Builds and runs the plugin's own tests - the parts that can be checked without a
#  keyboard. Currently: reading a keyboard's own SysEx announcements, against packets
#  captured from a chained pair of Piano Ms, so each block can be labelled with the name
#  printed on it.
#
#  Run it from the project directory, after fetch-deps.sh:  tests/plugin/check.sh
#
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
PROJECT="$(cd "$HERE/../.." && pwd)"
cd "$PROJECT"

g++ -std=c++17 -Wall -Wextra -Wno-unused-parameter -Isrc -Iclap-src/include -Irtmidi \
    -D__RTMIDI_DUMMY__ "$HERE/sysex_test.cpp" src/lumipaint.cpp src/device_claim.cpp \
    rtmidi/RtMidi.cpp -o "$PROJECT/lumipaint_sysex_test" -lpthread 2>&1 | grep -E 'error' || true

"$PROJECT/lumipaint_sysex_test"
status=$?
rm -f "$PROJECT/lumipaint_sysex_test"
exit $status
