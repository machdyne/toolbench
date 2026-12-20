# Toolbench: host tests (no board, no SDK): make -C test
TOOLBELT ?= ../toolbelt
CC ?= cc
CFLAGS = -std=c99 -O1 -g -Wall -Wextra -Werror -Wno-format-truncation -D_DEFAULT_SOURCE \
         -I../apps/bridge -I../apps/capture -I../apps/prog -I../apps/probe -I../apps/gen -I../apps/scope -I../apps/usbhost -I../lib/tbn -I$(TOOLBELT)/lib/tbui -I$(TOOLBELT)/test

TBUI = $(TOOLBELT)/lib/tbui/tbui.c
BRIDGE = ../apps/bridge/cfg.c ../apps/bridge/menu.c ../apps/bridge/board_werkzeug.c $(TBUI)
CAPTURE = ../apps/capture/sump.c ../apps/capture/console.c ../lib/tbn/tbn_form.c $(TBUI)
PROG = ../apps/prog/serprog.c ../apps/prog/console.c ../lib/tbn/tbn_form.c $(TBUI)
PROBE = ../apps/probe/dap.c ../apps/probe/console.c ../lib/tbn/tbn_form.c $(TBUI)
GEN = ../apps/gen/console.c ../lib/tbn/tbn_form.c $(TBUI)
SCOPE = ../apps/scope/console.c ../lib/tbn/tbn_form.c $(TBUI)
UH = ../apps/usbhost/console.c ../apps/usbhost/keys.c ../apps/usbhost/describe.c ../lib/tbn/tbn_form.c $(TBUI)

BOARDS = $(patsubst ../apps/bridge/board_%.c,%,$(wildcard ../apps/bridge/board_*.c))
CBOARDS = $(patsubst ../apps/capture/board_%.c,%,$(wildcard ../apps/capture/board_*.c))
PBOARDS = $(patsubst ../apps/prog/board_%.c,%,$(wildcard ../apps/prog/board_*.c))
DBOARDS = $(patsubst ../apps/probe/board_%.c,%,$(wildcard ../apps/probe/board_*.c))
GBOARDS = $(patsubst ../apps/gen/board_%.c,%,$(wildcard ../apps/gen/board_*.c))
SBOARDS = $(patsubst ../apps/scope/board_%.c,%,$(wildcard ../apps/scope/board_*.c))
UBOARDS = $(patsubst ../apps/usbhost/board_%.c,%,$(wildcard ../apps/usbhost/board_*.c))

all: test_bridge test_capture test_prog test_probe test_gen test_scope test_usbhost test_tbnboot $(BOARDS:%=board_%) $(CBOARDS:%=capboard_%) $(PBOARDS:%=progboard_%) $(DBOARDS:%=probeboard_%) $(GBOARDS:%=genboard_%) $(SBOARDS:%=scopeboard_%) $(UBOARDS:%=usbhostboard_%)
	./test_bridge
	./test_capture
	./test_prog
	./test_probe
	./test_gen
	./test_scope
	./test_usbhost
	./test_tbnboot
	@for b in $(BOARDS); do ./board_$$b || exit 1; done
	@for b in $(CBOARDS); do ./capboard_$$b || exit 1; done
	@for b in $(PBOARDS); do ./progboard_$$b || exit 1; done
	@for b in $(DBOARDS); do ./probeboard_$$b || exit 1; done
	@for b in $(GBOARDS); do ./genboard_$$b || exit 1; done
	@for b in $(SBOARDS); do ./scopeboard_$$b || exit 1; done
	@for b in $(UBOARDS); do ./usbhostboard_$$b || exit 1; done

board_%: test_board.c ../apps/bridge/cfg.c ../apps/bridge/board_%.c ../apps/bridge/bridge.h
	$(CC) $(CFLAGS) -o $@ test_board.c ../apps/bridge/cfg.c ../apps/bridge/board_$*.c

capboard_%: test_capboard.c ../apps/capture/board_%.c ../lib/tbn/boards/%.c $(CAPTURE) ../apps/capture/*.h
	$(CC) $(CFLAGS) -o $@ test_capboard.c ../apps/capture/board_$*.c ../lib/tbn/boards/$*.c $(CAPTURE)

progboard_%: test_progboard.c ../apps/prog/board_%.c ../lib/tbn/boards/%.c $(PROG) ../apps/prog/*.h
	$(CC) $(CFLAGS) -o $@ test_progboard.c ../apps/prog/board_$*.c ../lib/tbn/boards/$*.c $(PROG)

probeboard_%: test_probeboard.c ../apps/probe/board_%.c ../lib/tbn/boards/%.c $(PROBE) ../apps/probe/*.h
	$(CC) $(CFLAGS) -o $@ test_probeboard.c ../apps/probe/board_$*.c ../lib/tbn/boards/$*.c $(PROBE)

genboard_%: test_genboard.c ../apps/gen/board_%.c ../lib/tbn/boards/%.c $(GEN) ../apps/gen/*.h
	$(CC) $(CFLAGS) -o $@ test_genboard.c ../apps/gen/board_$*.c ../lib/tbn/boards/$*.c $(GEN) -lm

scopeboard_%: test_scopeboard.c ../apps/scope/board_%.c ../lib/tbn/boards/%.c $(SCOPE) ../apps/scope/*.h
	$(CC) $(CFLAGS) -o $@ test_scopeboard.c ../apps/scope/board_$*.c ../lib/tbn/boards/$*.c $(SCOPE)

usbhostboard_%: test_usbhostboard.c ../apps/usbhost/board_%.c ../lib/tbn/boards/%.c $(UH) ../apps/usbhost/*.h
	$(CC) $(CFLAGS) -o $@ test_usbhostboard.c ../apps/usbhost/board_$*.c ../lib/tbn/boards/$*.c $(UH)

test_bridge: test_bridge.c $(BRIDGE) ../apps/bridge/*.h $(TOOLBELT)/lib/tbui/tbui.h $(TOOLBELT)/test/vt.h
	$(CC) $(CFLAGS) -o $@ test_bridge.c $(BRIDGE)

test_capture: test_capture.c $(CAPTURE) ../apps/capture/board_werkzeug.c ../lib/tbn/boards/werkzeug.c ../apps/capture/*.h ../lib/tbn/*.h $(TOOLBELT)/test/vt.h
	$(CC) $(CFLAGS) -o $@ test_capture.c $(CAPTURE) ../apps/capture/board_werkzeug.c ../lib/tbn/boards/werkzeug.c

test_prog: test_prog.c $(PROG) ../apps/prog/board_werkzeug.c ../lib/tbn/boards/werkzeug.c ../apps/prog/*.h ../lib/tbn/*.h $(TOOLBELT)/test/vt.h
	$(CC) $(CFLAGS) -o $@ test_prog.c $(PROG) ../apps/prog/board_werkzeug.c ../lib/tbn/boards/werkzeug.c

test_probe: test_probe.c $(PROBE) ../apps/probe/board_werkzeug.c ../lib/tbn/boards/werkzeug.c ../apps/probe/*.h ../lib/tbn/*.h $(TOOLBELT)/test/vt.h
	$(CC) $(CFLAGS) -o $@ test_probe.c $(PROBE) ../apps/probe/board_werkzeug.c ../lib/tbn/boards/werkzeug.c

test_gen: test_gen.c $(GEN) ../apps/gen/board_werkzeug.c ../lib/tbn/boards/werkzeug.c ../apps/gen/*.h ../lib/tbn/*.h $(TOOLBELT)/test/vt.h
	$(CC) $(CFLAGS) -o $@ test_gen.c $(GEN) ../apps/gen/board_werkzeug.c ../lib/tbn/boards/werkzeug.c -lm

test_scope: test_scope.c $(SCOPE) ../apps/scope/board_werkzeug.c ../lib/tbn/boards/werkzeug.c ../apps/scope/*.h ../lib/tbn/*.h vtb.h
	$(CC) $(CFLAGS) -o $@ test_scope.c $(SCOPE) ../apps/scope/board_werkzeug.c ../lib/tbn/boards/werkzeug.c -lm

test_usbhost: test_usbhost.c $(UH) ../apps/usbhost/board_werkzeug.c ../lib/tbn/boards/werkzeug.c ../apps/usbhost/*.h ../lib/tbn/*.h vtb.h
	$(CC) $(CFLAGS) -o $@ test_usbhost.c $(UH) ../apps/usbhost/board_werkzeug.c ../lib/tbn/boards/werkzeug.c

test_tbnboot: test_tbnboot.c ../lib/tbn/tbn_boot.h
	$(CC) $(CFLAGS) -o $@ test_tbnboot.c

clean:
	rm -f test_tbnboot test_bridge test_capture test_prog test_probe test_gen test_scope test_usbhost board_* capboard_* progboard_* probeboard_* genboard_* scopeboard_* usbhostboard_*

.PHONY: all clean
