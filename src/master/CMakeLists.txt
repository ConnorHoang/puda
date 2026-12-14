add_executable(master
    main.c
    core1.c
)

target_include_directories(master PRIVATE ${CMAKE_CURRENT_LIST_DIR})

target_link_libraries(
    master
    pico_stdlib
    pico_multicore
    hardware_dma
    hardware_pio
)

#pico_generate_pio_header(master ${CMAKE_CURRENT_LIST_DIR}/drivers/nibble_rx.pio)

pico_enable_stdio_usb(master 1)
pico_enable_stdio_uart(master 0)
pico_add_extra_outputs(master)
