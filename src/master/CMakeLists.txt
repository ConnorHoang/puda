add_executable(master
    main.c
    ../common/core1.c
    scheduler.c
    master_bus.c
    worker_comm.c
    drivers/sd_card.c
    ../common/nibble_bus.c
)

pico_generate_pio_header(master ${CMAKE_CURRENT_LIST_DIR}/../common/nibble_bus.pio)
pico_generate_pio_header(master ${CMAKE_CURRENT_LIST_DIR}/drivers/sd_card.pio)

target_include_directories(master PRIVATE 
    ${CMAKE_CURRENT_LIST_DIR}
    ${CMAKE_CURRENT_LIST_DIR}/../common
    ${CMAKE_CURRENT_BINARY_DIR}
    ${CMAKE_CURRENT_BINARY_DIR}/drivers
)


target_link_libraries (master
    pico_stdlib
    pico_multicore
    hardware_clocks
    hardware_pio
    hardware_dma
)

pico_enable_stdio_usb(master 1)
pico_enable_stdio_uart(master 0)
pico_add_extra_outputs(master)
