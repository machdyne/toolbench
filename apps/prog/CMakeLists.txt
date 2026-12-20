# Toolbench prog: an SPI flash programmer for flashrom (docs/prog.md)
set(APP prog-${TBN_BOARD})
if (NOT EXISTS ${CMAKE_CURRENT_LIST_DIR}/board_${TBN_BOARD}.c)
	message(FATAL_ERROR "prog has no apps/prog/board_${TBN_BOARD}.c (its defaults for the board)")
endif()
add_executable(${APP}
	main.c serprog.c console.c usb.c board_${TBN_BOARD}.c
	${TBN}/lib/tbn/tbn.c ${TBN}/lib/tbn/tbn_form.c ${TBN}/lib/tbn/boards/${TBN_BOARD}.c
	${TOOLBELT_DIR}/lib/tbui/tbui.c)
pico_generate_pio_header(${APP} ${CMAKE_CURRENT_LIST_DIR}/spi.pio)
target_include_directories(${APP} PRIVATE ${CMAKE_CURRENT_LIST_DIR} ${TOOLBELT_DIR}/lib/tbui ${TBN}/lib/tbn)
target_compile_definitions(${APP} PRIVATE ${TBN_DEFS})
target_link_libraries(${APP} pico_stdlib pico_unique_id hardware_pio hardware_flash hardware_clocks
	tinyusb_device tinyusb_board)
pico_set_program_name(${APP} "Toolbench prog")
pico_set_program_version(${APP} "${TBN_VERSION}")
pico_add_extra_outputs(${APP})
# a tool stays under 252 KB: its settings are at 252 KB (lib/tbn/tbn.h)
add_custom_command(TARGET ${APP} POST_BUILD
	COMMAND ${CMAKE_COMMAND} -DBIN=$<TARGET_FILE_DIR:${APP}>/${APP}.bin -DMAX=258048
	        -P ${TBN}/tools/size_check.cmake)
