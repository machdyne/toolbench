#!/bin/sh
# Toolbench: the emulator tests (docs/testing.md).
#
# Runs the built tools in rp2040js (github.com/wokwi/rp2040js) with
# Toolbelt's flash and board model (toolbelt/test/emu/tb-emu.ts), PIO run
# on the simulated clock, and a USB host for every serial port:
#   bridge-emu.ts        the bridge on its own (the Werkzeug's pins)
#   bridge-toolbelt.ts   the bridge as a Toolbelt app, and back to Toolbelt
#
# Needs: node 18 or later, git, a C compiler, the Werkzeug built in
# build/werkzeug (cmake -B build/werkzeug -DTBN_BOARD=werkzeug), and for
# the second, Toolbelt's installer for the Werkzeug: TOOLBELT_UF2=path
# (else that test is skipped).
#
# RP2040JS=dir: an rp2040js checkout to use. TBN_BUILD_ROOT: instead of build/.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
TBN=$(cd "$HERE/../.." && pwd)
TB=$TBN/toolbelt
RP=${RP2040JS:-$HERE/rp2040js}
RP_COMMIT=a4068f7b65aafd313a9bf41c1256252f7a0df0c6     # rp2040js 1.4.3, as Toolbelt's tests
BUILD=${TBN_BUILD_ROOT:-$TBN/build}/werkzeug

if [ ! -d "$RP" ]; then
	git clone -q https://github.com/wokwi/rp2040js "$RP"
	git -C "$RP" checkout -q $RP_COMMIT
fi
[ -d "$RP/node_modules" ] || (cd "$RP" && npm install --silent)
cp "$TB/test/emu/tb-emu.ts" "$RP/demo/"
cp "$HERE"/bridge-*.ts "$RP/demo/"

UF2=$BUILD/apps/bridge/bridge-werkzeug.uf2
[ -f "$UF2" ] || { echo "not built: $UF2 (cmake -B build/werkzeug -DTBN_BOARD=werkzeug)"; exit 1; }
cd "$RP"
fail=0
echo "== bridge (werkzeug)"
BRIDGE_UF2=$UF2 npx tsx demo/bridge-emu.ts || fail=1
if [ -n "$TOOLBELT_UF2" ]; then
	echo "== bridge under Toolbelt (werkzeug, 4 MB)"
	make -s -C "$TB/test" mkimage
	W=$(mktemp -d)
	trap 'rm -rf "$W"' EXIT
	"$TB/test/mkimage" 4m "$W/t.img" "CONFIG.TXT=$(printf 'timeout = 0\r\ndefault = bridge.uf2\r\nui = plain\r\n')" \
		"apps/bridge.uf2=$UF2" >/dev/null
	# a Toolbelt that reads apps' descriptions (1.4 and later): check them too
	grep -q TB_DESC_MAX "$TB/src/tb_image.h" && export TB_ABOUT=1
	FLASH_MB=4 TB_IMAGE="$W/t.img" TB_INSTALLER="$TOOLBELT_UF2" npx tsx demo/bridge-toolbelt.ts || fail=1
else
	echo "(bridge under Toolbelt: skipped, no TOOLBELT_UF2)"
fi
[ $fail = 0 ] && echo "emulator tests: all passed" || { echo "emulator tests: FAILED"; exit 1; }
