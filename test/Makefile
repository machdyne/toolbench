# Toolbench: host tests (no board, no SDK): make -C test
TOOLBELT ?= ../toolbelt
CC ?= cc
CFLAGS = -std=c99 -O1 -g -Wall -Wextra -Werror -Wno-format-truncation \
         -I../apps/bridge -I$(TOOLBELT)/lib/tbui -I$(TOOLBELT)/test

BRIDGE = ../apps/bridge/cfg.c ../apps/bridge/menu.c ../apps/bridge/board_werkzeug.c $(TOOLBELT)/lib/tbui/tbui.c

BOARDS = $(patsubst ../apps/bridge/board_%.c,%,$(wildcard ../apps/bridge/board_*.c))

all: test_bridge $(BOARDS:%=board_%)
	./test_bridge
	@for b in $(BOARDS); do ./board_$$b || exit 1; done

board_%: test_board.c ../apps/bridge/cfg.c ../apps/bridge/board_%.c ../apps/bridge/bridge.h
	$(CC) $(CFLAGS) -o $@ test_board.c ../apps/bridge/cfg.c ../apps/bridge/board_$*.c

test_bridge: test_bridge.c $(BRIDGE) ../apps/bridge/*.h $(TOOLBELT)/lib/tbui/tbui.h $(TOOLBELT)/test/vt.h
	$(CC) $(CFLAGS) -o $@ test_bridge.c $(BRIDGE)

clean:
	rm -f test_bridge board_*

.PHONY: all clean
