#!/bin/sh
# Toolbench: the emulator tests (docs/testing.md).
#
# Runs the built tools in rp2040js (github.com/wokwi/rp2040js) with
# Toolbelt's flash and board model (toolbelt/test/emu/tb-emu.ts), PIO run
# on the simulated clock, and a USB host for every serial port:
#   bridge-emu.ts        the bridge on its own (the Werkzeug's pins)
#   bridge-toolbelt.ts   the bridge as a Toolbelt app, and back to Toolbelt
#   capture-emu.ts       capture: SUMP as sigrok speaks it, against a counter on the pins
#   capture-toolbelt.ts  capture as a Toolbelt app
#   prog-emu.ts          prog: serprog as flashrom speaks it, against an SPI flash on the pins
#   prog-toolbelt.ts     prog as a Toolbelt app
#   probe-emu.ts         probe: CMSIS-DAP v2 packets against an SWD target on the pins
#   probe-toolbelt.ts    probe as a Toolbelt app
#   gen-emu.ts           gen: the outputs on the pins, the counter reading one back
#   gen-toolbelt.ts      gen as a Toolbelt app
#   scope-emu.ts         scope: a signal on ADC0, measured, triggered, sent as text
#   scope-toolbelt.ts    scope as a Toolbelt app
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
# (the tests run from inside rp2040js: a relative path from here first)
[ -n "$TOOLBELT_UF2" ] && TOOLBELT_UF2=$(cd "$(dirname "$TOOLBELT_UF2")" && pwd)/$(basename "$TOOLBELT_UF2")
RP_COMMIT=a4068f7b65aafd313a9bf41c1256252f7a0df0c6     # rp2040js 1.4.3, as Toolbelt's tests
BUILD=${TBN_BUILD_ROOT:-$TBN/build}/werkzeug

if [ ! -d "$RP" ]; then
	git clone -q https://github.com/wokwi/rp2040js "$RP"
	git -C "$RP" checkout -q $RP_COMMIT
fi
[ -d "$RP/node_modules" ] || (cd "$RP" && npm install --silent)
cp "$TB/test/emu/tb-emu.ts" "$RP/demo/"
cp "$HERE"/*.ts "$RP/demo/"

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
CAP=$BUILD/apps/capture/capture-werkzeug.uf2
echo "== capture (werkzeug)"
CAPTURE_UF2=$CAP npx tsx demo/capture-emu.ts || fail=1
if [ -n "$TOOLBELT_UF2" ]; then
	echo "== capture under Toolbelt (werkzeug, 4 MB)"
	"$TB/test/mkimage" 4m "$W/c.img" "CONFIG.TXT=$(printf 'timeout = 0\r\ndefault = capture.uf2\r\nui = plain\r\n')" \
		"apps/capture.uf2=$CAP" >/dev/null
	FLASH_MB=4 TB_IMAGE="$W/c.img" TB_INSTALLER="$TOOLBELT_UF2" npx tsx demo/capture-toolbelt.ts || fail=1
fi
PRG=$BUILD/apps/prog/prog-werkzeug.uf2
echo "== prog (werkzeug)"
PROG_UF2=$PRG npx tsx demo/prog-emu.ts || fail=1
if [ -n "$TOOLBELT_UF2" ]; then
	echo "== prog under Toolbelt (werkzeug, 4 MB)"
	"$TB/test/mkimage" 4m "$W/p.img" "CONFIG.TXT=$(printf 'timeout = 0\r\ndefault = prog.uf2\r\nui = plain\r\n')" \
		"apps/prog.uf2=$PRG" >/dev/null
	FLASH_MB=4 TB_IMAGE="$W/p.img" TB_INSTALLER="$TOOLBELT_UF2" npx tsx demo/prog-toolbelt.ts || fail=1
fi
PRB=$BUILD/apps/probe/probe-werkzeug.uf2
echo "== probe (werkzeug)"
PROBE_UF2=$PRB npx tsx demo/probe-emu.ts || fail=1
if [ -n "$TOOLBELT_UF2" ]; then
	echo "== probe under Toolbelt (werkzeug, 4 MB)"
	"$TB/test/mkimage" 4m "$W/d.img" "CONFIG.TXT=$(printf 'timeout = 0\r\ndefault = probe.uf2\r\nui = plain\r\n')" \
		"apps/probe.uf2=$PRB" >/dev/null
	FLASH_MB=4 TB_IMAGE="$W/d.img" TB_INSTALLER="$TOOLBELT_UF2" npx tsx demo/probe-toolbelt.ts || fail=1
fi
GEN=$BUILD/apps/gen/gen-werkzeug.uf2
echo "== gen (werkzeug)"
GEN_UF2=$GEN npx tsx demo/gen-emu.ts || fail=1
if [ -n "$TOOLBELT_UF2" ]; then
	echo "== gen under Toolbelt (werkzeug, 4 MB)"
	"$TB/test/mkimage" 4m "$W/g.img" "CONFIG.TXT=$(printf 'timeout = 0\r\ndefault = gen.uf2\r\nui = plain\r\n')" \
		"apps/gen.uf2=$GEN" >/dev/null
	FLASH_MB=4 TB_IMAGE="$W/g.img" TB_INSTALLER="$TOOLBELT_UF2" npx tsx demo/gen-toolbelt.ts || fail=1
fi
SCO=$BUILD/apps/scope/scope-werkzeug.uf2
echo "== scope (werkzeug)"
SCOPE_UF2=$SCO npx tsx demo/scope-emu.ts || fail=1
if [ -n "$TOOLBELT_UF2" ]; then
	echo "== scope under Toolbelt (werkzeug, 4 MB)"
	"$TB/test/mkimage" 4m "$W/s.img" "CONFIG.TXT=$(printf 'timeout = 0\r\ndefault = scope.uf2\r\nui = plain\r\n')" \
		"apps/scope.uf2=$SCO" >/dev/null
	FLASH_MB=4 TB_IMAGE="$W/s.img" TB_INSTALLER="$TOOLBELT_UF2" npx tsx demo/scope-toolbelt.ts || fail=1
fi
[ $fail = 0 ] && echo "emulator tests: all passed" || { echo "emulator tests: FAILED"; exit 1; }
