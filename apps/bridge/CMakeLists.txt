# Toolbench bridge: USB to UARTs (docs/bridge.md)
set(APP bridge-${TBN_BOARD})
add_executable(${APP}
	main.c port.c usb.c cfg.c menu.c board_${TBN_BOARD}.c
	${TOOLBELT_DIR}/lib/tbui/tbui.c
	${TBN}/lib/tbn/tbn.c)
if (NOT EXISTS ${CMAKE_CURRENT_LIST_DIR}/board_${TBN_BOARD}.c)
	message(FATAL_ERROR "the bridge has no apps/bridge/board_${TBN_BOARD}.c (its defaults for the board)")
endif()
pico_generate_pio_header(${APP} ${CMAKE_CURRENT_LIST_DIR}/bridge.pio)
target_include_directories(${APP} PRIVATE ${CMAKE_CURRENT_LIST_DIR} ${TOOLBELT_DIR}/lib/tbui ${TBN}/lib/tbn)
target_compile_definitions(${APP} PRIVATE ${TBN_DEFS})
target_link_libraries(${APP} pico_stdlib pico_unique_id hardware_pio hardware_uart hardware_flash
	tinyusb_device tinyusb_board)
pico_set_program_name(${APP} "Toolbench bridge")
pico_set_program_version(${APP} "${TBN_VERSION}")
pico_add_extra_outputs(${APP})
# a tool stays under 252 KB: its settings are at 252 KB (lib/tbn/tbn.h)
add_custom_command(TARGET ${APP} POST_BUILD
	COMMAND ${CMAKE_COMMAND} -DBIN=$<TARGET_FILE_DIR:${APP}>/${APP}.bin -DMAX=258048
	        -P ${TBN}/tools/size_check.cmake)
