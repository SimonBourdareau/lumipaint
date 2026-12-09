#!/bin/bash
#
#  Compiles the device program with ROLI's own Littlefoot compiler and runs it in ROLI's
#  own interpreter, to check two things that cannot be seen from the plugin:
#
#    - code plus heap fits the 7200 bytes a LUMI Keys / Piano M gives a program; over that
#      the keyboard refuses the upload and quietly keeps the program it already has
#    - the program answers to a keyboard and ignores everything else, so a Lightpad or a
#      Seaboard chained to it is not driven by LumiPaint's colour messages
#
#  Needs git, g++ and python3, and fetches JUCE 6.1.6 and ROLI's blocks module once into
#  $WORK. Run it from the project directory:  tests/device/check.sh
#
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
PROJECT="$(cd "$HERE/../.." && pwd)"
WORK=${WORK:-/tmp/lumipaint-device-check}
LIMIT=7200
mkdir -p "$WORK"
cd "$WORK"

[ -d juce6 ] || git clone --quiet --depth 1 --branch 6.1.6 https://github.com/juce-framework/JUCE.git juce6
[ -d rbb ] || git clone --quiet --depth 1 https://github.com/WeAreROLI/roli_blocks_basics.git rbb

python3 - <<'PY'
import re
t = open('rbb/protocol/roli_BlocksProtocolDefinitions.h', encoding='utf-8', errors='ignore').read().replace('\r', '')
i = t.index('ledProgramLittleFootFunctions[]')
body = t[i:t.index('nullptr', i)]
open('protos.inc', 'w').write(',\n'.join('"%s"' % p for p in re.findall(r'"([^"]+)"', body)) + ',\nnullptr\n')
PY

FLAGS="-std=c++17 -O1 -w -DJUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1 -DJUCE_STANDALONE_APPLICATION=1 -DJUCE_USE_CURL=0 -DJUCE_WEB_BROWSER=0 -DRUNNING_ON_REAL_BLOCK_DEVICE=0 -I. -Ijuce6/modules -Irbb"
[ -f juce_core.o ] || g++ $FLAGS -c juce6/modules/juce_core/juce_core.cpp -o juce_core.o
g++ $FLAGS "$HERE/block_type_test.cpp" juce_core.o -o device_test -lpthread -ldl

for program in "$PROJECT/device/lumipaint_lumi_keys.littlefoot" "$PROJECT/device/lumipaint_roli_piano.littlefoot"; do
    echo "== $(basename "$program")"
    ./device_test "$program"
done
