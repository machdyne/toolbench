# Toolbench: tools for RP2040 and RP2350 boards, as Toolbelt apps (README.md, docs/).
#
#   git submodule update --init      (Toolbelt, for lib/tbui)
#   cmake -B build/werkzeug -DTBN_BOARD=werkzeug && make -C build/werkzeug
#
# builds every tool in apps/ for the board in boards/TBN_BOARD.cmake:
#   bridge-BOARD.uf2       USB to UARTs (docs/bridge.md)
# Each runs on its own (drop it on the chip's own drive) or from Toolbelt
# (copy it into the Toolbelt drive's apps/). One build directory per board.
# The host tests are in test/ (make -C test).

cmake_minimum_required(VERSION 3.13)

set(TBN_BOARD "" CACHE STRING "the board: a file in boards/ (werkzeug, pico, ...)")
if (NOT TBN_BOARD)
	file(GLOB _b RELATIVE ${CMAKE_CURRENT_LIST_DIR}/boards ${CMAKE_CURRENT_LIST_DIR}/boards/*.cmake)
	string(REPLACE ".cmake" "" _b "${_b}")
	message(FATAL_ERROR "choose a board: -DTBN_BOARD=NAME, one of: ${_b}")
endif()
if (NOT EXISTS ${CMAKE_CURRENT_LIST_DIR}/boards/${TBN_BOARD}.cmake)
	message(FATAL_ERROR "no board ${TBN_BOARD}: no boards/${TBN_BOARD}.cmake")
endif()
set(TBN_LED_RUN -1)
set(TBN_LED_RUN_ACTIVE_LOW 0)
set(TBN_LED_ACT -1)
set(TBN_LED_ACT_ACTIVE_LOW 0)
include(${CMAKE_CURRENT_LIST_DIR}/boards/${TBN_BOARD}.cmake)
foreach(v TBN_BOARD_NAME TBN_PICO_BOARD)
	if (NOT DEFINED ${v})
		message(FATAL_ERROR "boards/${TBN_BOARD}.cmake does not set ${v}")
	endif()
endforeach()

set(TOOLBELT_DIR ${CMAKE_CURRENT_LIST_DIR}/toolbelt CACHE PATH "Toolbelt (the git submodule)")
if (NOT EXISTS ${TOOLBELT_DIR}/lib/tbui/tbui.c)
	message(FATAL_ERROR "no Toolbelt in ${TOOLBELT_DIR}: git submodule update --init")
endif()

# the version: here only (the release workflow checks a tag v1.0 against it)
set(TBN_VERSION 1.0)
# USB: Machdyne's 2E8A:1025, as Toolbelt and Müsli; bcdDevice 0x2Mmm for
# Toolbench M.mm tells them apart (Toolbelt 0x1Mmm, Müsli below 0x1000)
string(REGEX MATCH "^([0-9]+)\\.([0-9]+)" _v "${TBN_VERSION}")
math(EXPR TBN_USB_BCD "0x2000 + ${CMAKE_MATCH_1} * 256 + (${CMAKE_MATCH_2} / 10) * 16 + ${CMAKE_MATCH_2} % 10" OUTPUT_FORMAT HEXADECIMAL)

set(PICO_BOARD ${TBN_PICO_BOARD} CACHE STRING "Board type" FORCE)
# the chip: rp2040 unless the board file says (rp2350-arm-s: the RP2350's
# Arm cores; Toolbelt runs Arm apps only)
if (NOT DEFINED TBN_PICO_PLATFORM)
	set(TBN_PICO_PLATFORM rp2040)
endif()
set(PICO_PLATFORM ${TBN_PICO_PLATFORM} CACHE STRING "the chip" FORCE)
# Pico-PIO-USB (usbhost's USB-A port): the SDK's TinyUSB builds it from here
if (EXISTS ${CMAKE_CURRENT_LIST_DIR}/lib/pico-pio-usb/src/pio_usb.c)
	set(PICO_PIO_USB_PATH ${CMAKE_CURRENT_LIST_DIR}/lib/pico-pio-usb)
endif()
include(pico_sdk_import.cmake)
project(toolbench C CXX ASM)
pico_sdk_init()

set(TBN ${CMAKE_CURRENT_LIST_DIR})
set(TBN_DEFS
	TBN_BOARD_ID="${TBN_BOARD}" TBN_BOARD_NAME="${TBN_BOARD_NAME}" TBN_VERSION="${TBN_VERSION}"
	TBN_USB_BCD=${TBN_USB_BCD}
	TBN_LED_RUN=${TBN_LED_RUN} TBN_LED_RUN_ACTIVE_LOW=${TBN_LED_RUN_ACTIVE_LOW}
	TBN_LED_ACT=${TBN_LED_ACT} TBN_LED_ACT_ACTIVE_LOW=${TBN_LED_ACT_ACTIVE_LOW})

add_subdirectory(apps/bridge)
add_subdirectory(apps/capture)
add_subdirectory(apps/prog)
add_subdirectory(apps/probe)
add_subdirectory(apps/gen)
add_subdirectory(apps/scope)
add_subdirectory(apps/usbhost)
