# Toolbench usbhost: a board's USB-A port as a USB host (docs/usbhost.md),
# with Pico-PIO-USB (lib/pico-pio-usb, a submodule). Only for boards with
# such a port: apps/usbhost/board_NAME.c (the Werkzeug).
set(APP usbhost-${TBN_BOARD})
if (NOT EXISTS ${CMAKE_CURRENT_LIST_DIR}/board_${TBN_BOARD}.c)
	message(STATUS "usbhost: not for ${TBN_BOARD} (no USB-A port: no apps/usbhost/board_${TBN_BOARD}.c)")
	return()
endif()
if (NOT TARGET tinyusb_pico_pio_usb)
	message(FATAL_ERROR "usbhost needs Pico-PIO-USB in lib/pico-pio-usb: git submodule update --init")
endif()
add_executable(${APP}
	main.c console.c keys.c describe.c usb.c board_${TBN_BOARD}.c
	${TBN}/lib/tbn/tbn.c ${TBN}/lib/tbn/tbn_form.c ${TBN}/lib/tbn/boards/${TBN_BOARD}.c
	${TOOLBELT_DIR}/lib/tbui/tbui.c)
target_include_directories(${APP} PRIVATE ${CMAKE_CURRENT_LIST_DIR} ${TOOLBELT_DIR}/lib/tbui ${TBN}/lib/tbn)
target_compile_definitions(${APP} PRIVATE ${TBN_DEFS})
target_link_libraries(${APP} pico_stdlib pico_unique_id pico_multicore hardware_uart hardware_flash
	hardware_clocks tinyusb_device tinyusb_host tinyusb_pico_pio_usb)
pico_set_program_name(${APP} "Toolbench usbhost")
pico_set_program_version(${APP} "${TBN_VERSION}")
pico_add_extra_outputs(${APP})
# a tool stays under 252 KB: its settings are at 252 KB (lib/tbn/tbn.h)
add_custom_command(TARGET ${APP} POST_BUILD
	COMMAND ${CMAKE_COMMAND} -DBIN=$<TARGET_FILE_DIR:${APP}>/${APP}.bin -DMAX=258048
	        -P ${TBN}/tools/size_check.cmake)
